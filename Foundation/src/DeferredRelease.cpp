//
// DeferredRelease.cpp
//
// Library: Foundation
// Package: Core
// Module:  DeferredRelease
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DeferredRelease.h"
#include "Poco/Types.h"
#include "Poco/Bugcheck.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <forward_list>
#include <limits>
#include <list>
#include <mutex>
#include <new>


namespace Poco {


namespace
{
	// What every thread reads and hardly any writes is kept apart from
	// what a thread writes for every reader: threads that read do not
	// share a cache line that one of them writes.
	constexpr std::size_t CACHE_LINE = 128;

	constexpr std::chrono::seconds READER_TIMEOUT{3};
		/// How long releaseAll() and releaseAtExit() wait for readers to go.
		/// A program with a thread that is stuck waits twice, in
		/// Logger::shutdown() and at exit, and is commonly killed if it has
		/// not ended ten seconds after it was asked to.


	constexpr std::size_t NOTED_READERS = 8;
		/// The readers of a thread, one within the other, that can note what
		/// they have loaded.


	struct alignas(CACHE_LINE) ThreadRecord
		/// What a thread tells the others: whether it is reading, since
		/// when and what, and which object waits for it. Only its thread
		/// writes it.
	{
		[[nodiscard]] bool mayHaveLoaded(const RefCountedObject* pObject) const;
			/// Returns true if a reader of the thread has loaded the object,
			/// or if it is not known what one of them has loaded.

		std::atomic<Poco::UInt64> reading{0};
			/// 0, or the epoch at which the outermost reader of the
			/// thread began.

		std::atomic<std::size_t> depth{0};
			/// While the thread is reading: the number of its readers, one
			/// within the other.

		std::array<std::atomic<const RefCountedObject*>, NOTED_READERS> loaded{};
			/// What these readers have loaded, the outermost first. Null for
			/// one that has not loaded its pointer yet.

		bool taken = false;
			/// A thread has the record. Guarded by the mutex of the domain.

		std::atomic<const RefCountedObject*> pOwner{nullptr};
			/// The object whose destructor waits for the thread, or null.
	};


	struct alignas(CACHE_LINE) Shared
	{
		std::atomic<Poco::UInt64> epoch{1};
			/// Counts the times objects were handed over for release.

		std::atomic<std::size_t> pending{0};
			/// The number of objects that wait for their readers to go.

		std::atomic<bool> leftOver{false};
			/// A thread was done with some of them and did not release them.
	};


	bool ThreadRecord::mayHaveLoaded(const RefCountedObject* pObject) const
	{
		const std::size_t readers = depth.load();
		if (readers > loaded.size()) return true;
		return std::any_of(loaded.begin(), loaded.begin() + readers, [pObject](const auto& entry)
		{
			const RefCountedObject* pLoaded = entry.load();
			return pLoaded == nullptr || pLoaded == pObject;
		});
	}


	Shared shared;
		/// Has no destructor to speak of, so that a thread may read
		/// while the static objects of the process are destroyed.


	thread_local unsigned releasing = 0;
		/// The objects that the thread is releasing, one within the
		/// destructor of the other.


	class Domain
		/// The records of the threads and the objects that wait for
		/// their release.
	{
	public:
		static Domain& instance()
		{
			// Never destroyed, for the same reason: it is built in
			// storage that outlives every thread.
			alignas(Domain) static unsigned char storage[sizeof(Domain)];
			static Domain* const pDomain = ::new (static_cast<void*>(storage)) Domain;
			return *pDomain;
		}

		ThreadRecord& takeRecord()
			/// Returns a record for the calling thread: one that a thread
			/// has given back, or a new one. Records are never destroyed.
		{
			std::lock_guard<std::mutex> lock(_mutex);
			for (auto& record: _records)
			{
				if (!record.taken)
				{
					record.taken = true;
					return record;
				}
			}
			_records.emplace_front();
			_records.front().taken = true;
			return _records.front();
		}

		void giveBack(ThreadRecord& record)
		{
			std::lock_guard<std::mutex> lock(_mutex);
			record.taken = false;
		}

		void release(DeferredRelease::Ptr* pObjects, std::size_t count, const RefCountedObject* pOwner);
			/// Takes the objects, leaves null pointers in their place, and
			/// then does the same as reclaim(). The owner is the object whose
			/// destructor waits for the calling thread, or null.

		void reclaim(bool background);
			/// Releases the objects that no reader can use any more, except
			/// those that a thread in releaseAll() or releaseAtExit() waits
			/// for. A background thread leaves them all over for another thread.

		[[nodiscard]] bool releaseAll(DeferredRelease::Ptr* pObjects, std::size_t count);
			/// Takes the objects like release(), and returns true when they and
			/// all that were handed over before are released, or false if some
			/// still have readers after the timeout.

		void releaseAtExit(DeferredRelease::Ptr* pObjects, std::size_t count, bool waitForReleasing);
			/// Takes the objects like release(), and releases them and all that
			/// were handed over before, except those that a reader has loaded and
			/// is not done with after the timeout. Those are left alone for good.
			/// The timeout also holds for other threads that are releasing one of
			/// the objects. Waits for them only if waitForReleasing is true.
			///
			/// Does not wait for what is handed over meanwhile, but releases what
			/// no reader has loaded of that.

		void keep(const ThreadRecord& record);
			/// Leaves the objects alone for good that the readers of the thread
			/// may have loaded.

	private:
		struct Retired
		{
			DeferredRelease::Ptr pObject;
			Poco::UInt64 stamp = 0;
				/// The epoch at which the object was handed over.
			bool taken = false;
				/// A thread is releasing the object. No other one touches it.
			bool byOwnThread = false;
				/// The thread that its destructor waits for has handed it over.
		};

		struct Readers
			/// The epochs at which the oldest readers began.
		{
			static constexpr Poco::UInt64 NONE = std::numeric_limits<Poco::UInt64>::max();

			[[nodiscard]] bool operator () (const Retired& retired) const;
				/// Returns true if a reader may still use the object.

			Poco::UInt64 oldest = NONE;
			const RefCountedObject* pOwner = nullptr;
				/// The object whose destructor waits for the thread of that
				/// reader, or null.
			Poco::UInt64 oldestOther = NONE;
				/// The oldest reader in a thread that this object's
				/// destructor does not wait for.
			bool ownThreadCounts = true;
				/// A background thread counts as a reader of its own channel if
				/// it has handed the channel over itself.
		};

		Domain() = default;

		Poco::UInt64 retire(DeferredRelease::Ptr* pObjects, std::size_t count, const RefCountedObject* pOwner = nullptr);
			/// Takes the objects, and leaves null pointers in their place.
			/// Returns the epoch at which they were handed over. The caller
			/// holds the mutex.

		void reclaim(std::unique_lock<std::mutex>& lock, bool background);
			/// The same as the other one, for a caller that holds the mutex.

		[[nodiscard]] bool releaseUpTo(std::unique_lock<std::mutex>& lock, Poco::UInt64 stamp, bool ownThreadCounts);
			/// Releases the objects that no reader can use any more, among those
			/// that were handed over not later than at the epoch. Returns true if
			/// none of those is left, in the hands of another thread either. For
			/// ownThreadCounts see Readers.

		[[nodiscard]] bool isReleasing(Poco::UInt64 stamp) const;
			/// Returns true if a thread is just releasing one of these objects.

		void endWait();
			/// Lets the other threads release again what a caller of releaseAll()
			/// or releaseAtExit() has waited for.

		[[nodiscard]] Readers readers(bool ownThreadCounts = true) const;
			/// Returns the oldest readers there are.

		[[nodiscard]] bool isLoaded(const Retired& retired) const;
			/// Returns true if a reader may have loaded the object. That says more
			/// than Readers, for which a reader may use everything that is handed
			/// over while it is there, but it takes longer to find out.

		template <class MayUse>
		bool releaseUnused(std::unique_lock<std::mutex>& lock, const MayUse& mayUse, Poco::UInt64 after, Poco::UInt64 last);
			/// Releases the objects for which mayUse returns false, among
			/// those that were handed over later than at the epoch after, but
			/// not later than at the epoch last, which must be over. Unlocks
			/// the mutex meanwhile. Returns false if there is no such object.

		template <class Condition>
		void keepIf(const Condition& condition);
			/// Leaves the objects alone for good for which the condition returns
			/// true. The caller holds the mutex.

		std::mutex _mutex;
		std::forward_list<ThreadRecord> _records;
		std::list<Retired> _retired;
			/// In the order of their epochs.

		std::list<Retired> _kept;
			/// The objects that are left alone for good.

		unsigned _waiting = 0;
			/// The number of threads in releaseAll() and releaseAtExit().

		Poco::UInt64 _awaited = 0;
			/// The last epoch whose objects these threads wait for.

		std::condition_variable _changed;
			/// Wakes these threads up.
	};


	void Domain::release(DeferredRelease::Ptr* pObjects, std::size_t count, const RefCountedObject* pOwner)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		retire(pObjects, count, pOwner);
		reclaim(lock, pOwner != nullptr);
	}


	void Domain::reclaim(bool background)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		reclaim(lock, background);
	}


	bool Domain::releaseAll(DeferredRelease::Ptr* pObjects, std::size_t count)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		const Poco::UInt64 stamp = retire(pObjects, count);
		++_waiting;
		_awaited = std::max(_awaited, stamp);
		bool result = _changed.wait_for(lock, READER_TIMEOUT, [this, &lock, stamp] { return releaseUpTo(lock, stamp, true); });
		// From here on this thread also releases a channel that its background
		// thread has replaced, and waits there for the message and for the queue,
		// however long that takes. The other threads still do not.
		if (!result) result = releaseUpTo(lock, stamp, false);
		// The limit is for a reader that is stuck. A thread that is releasing an
		// AsyncChannel delivers its queue, however long that takes.
		while (!result && isReleasing(stamp))
		{
			_changed.wait(lock);
			result = releaseUpTo(lock, stamp, false);
		}
		endWait();
		return result;
	}


	void Domain::releaseAtExit(DeferredRelease::Ptr* pObjects, std::size_t count, bool waitForReleasing)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		const Poco::UInt64 stamp = retire(pObjects, count);
		++_waiting;
		// The others leave these objects to this thread: the program would end
		// before they are done. What they hand over from here on they release
		// themselves. Otherwise a thread that goes on replacing channels would
		// keep the program from ending.
		_awaited = std::max(_awaited, stamp);
		const auto isUsed = [this](const Retired& retired) { return isLoaded(retired); };
		(void) _changed.wait_for(lock, READER_TIMEOUT, [this, &lock, &isUsed, stamp, waitForReleasing]
		{
			// Again after a release: a reader may have gone meanwhile.
			bool released = true;
			while (released) released = releaseUnused(lock, isUsed, 0, stamp);
			return std::ranges::none_of(_retired, [stamp, waitForReleasing](const Retired& retired)
			{
				return retired.stamp <= stamp && (waitForReleasing || !retired.taken);
			});
		});
		keepIf([stamp](const Retired& retired) { return retired.stamp <= stamp; });
		// What a destructor or a background thread has handed over meanwhile, or
		// any thread while another one is stuck: nobody else would release it.
		releaseUnused(lock, isUsed, stamp, shared.epoch.load() - 1);
		endWait();
	}


	void Domain::keep(const ThreadRecord& record)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		keepIf([&record](const Retired& retired) { return record.mayHaveLoaded(retired.pObject.get()); });
	}


	template <class Condition>
	void Domain::keepIf(const Condition& condition)
	{
		for (auto it = _retired.begin(); it != _retired.end();)
		{
			const auto current = it++;
			if (!current->taken && condition(*current)) _kept.splice(_kept.end(), _retired, current);
		}
		shared.pending.store(_retired.size());
	}


	bool Domain::releaseUpTo(std::unique_lock<std::mutex>& lock, Poco::UInt64 stamp, bool ownThreadCounts)
	{
		// Again after a release: a reader may have gone meanwhile.
		bool released = true;
		while (released) released = releaseUnused(lock, readers(ownThreadCounts), 0, stamp);
		return _retired.empty() || _retired.front().stamp > stamp;
	}


	bool Domain::isReleasing(Poco::UInt64 stamp) const
	{
		return std::ranges::any_of(_retired, [stamp](const Retired& retired)
		{
			return retired.taken && retired.stamp <= stamp;
		});
	}


	void Domain::endWait()
	{
		if (--_waiting == 0) _awaited = 0;
		// The others have left alone what this thread was waiting for.
		if (!_retired.empty()) shared.leftOver.store(true);
	}


	Poco::UInt64 Domain::retire(DeferredRelease::Ptr* pObjects, std::size_t count, const RefCountedObject* pOwner)
	{
		// Readers that began at this epoch or before may use the
		// objects; those that begin from now on cannot have loaded them.
		const Poco::UInt64 stamp = shared.epoch.fetch_add(1);

		for (std::size_t i = 0; i < count; ++i)
		{
			if (pObjects[i] == nullptr) continue;
			try
			{
				_retired.emplace_back();
			}
			catch (...)
			{
				// There is no room to note the object. It is left alone
				// for good rather than released under a reader.
				(void) pObjects[i].duplicate();
				pObjects[i].reset();
				continue;
			}
			_retired.back().pObject.swap(pObjects[i]);
			_retired.back().stamp = stamp;
			_retired.back().byOwnThread = _retired.back().pObject.get() == pOwner;
		}
		shared.pending.store(_retired.size());
		return stamp;
	}


	void Domain::reclaim(std::unique_lock<std::mutex>& lock, bool background)
	{
		if (_retired.empty()) return;

		// A thread in releaseAll() or releaseAtExit() may wait for the reader
		// that has gone.
		if (_waiting != 0) _changed.notify_all();

		shared.leftOver.store(background);
		if (!background) releaseUnused(lock, readers(), _awaited, shared.epoch.load() - 1);
	}


	bool Domain::Readers::operator () (const Retired& retired) const
	{
		// An object is kept for a reader that began at its epoch or before,
		// but not for one in a thread that its destructor waits for. If that
		// thread has handed it over itself, it may be about to end the program:
		// who released the object then would wait for ever.
		const bool isWaitedFor = retired.pObject.get() == pOwner && !(retired.byOwnThread && ownThreadCounts);
		return retired.stamp >= (isWaitedFor ? oldestOther : oldest);
	}


	Domain::Readers Domain::readers(bool ownThreadCounts) const
	{
		Readers result;
		result.ownThreadCounts = ownThreadCounts;
		for (const auto& record: _records)
		{
			const Poco::UInt64 reading = record.reading.load();
			if (reading == 0) continue;

			const RefCountedObject* pOwner = record.pOwner.load();
			const bool other = pOwner != result.pOwner;
			if (reading < result.oldest)
			{
				if (other) result.oldestOther = result.oldest;
				result.oldest = reading;
				result.pOwner = pOwner;
			}
			else if (other && reading < result.oldestOther) result.oldestOther = reading;
		}
		return result;
	}


	bool Domain::isLoaded(const Retired& retired) const
	{
		return std::ranges::any_of(_records, [&retired](const ThreadRecord& record)
		{
			// A reader that began at a later epoch cannot have loaded the object.
			const Poco::UInt64 reading = record.reading.load();
			return reading != 0 && reading <= retired.stamp && record.mayHaveLoaded(retired.pObject.get());
		});
	}


	template <class MayUse>
	bool Domain::releaseUnused(std::unique_lock<std::mutex>& lock, const MayUse& mayUse, Poco::UInt64 after, Poco::UInt64 last)
	{
		bool released = false;
		auto it = _retired.begin();
		while (it != _retired.end() && it->stamp <= last)
		{
			if (it->taken || it->stamp <= after || mayUse(*it))
			{
				++it;
				continue;
			}
			// The mutex is free while the object is released: a destructor may
			// read, or hand over an object of its own.
			it->taken = true;
			lock.unlock();
			++releasing;
			it->pObject.reset();
			--releasing;
			lock.lock();
			it = _retired.erase(it);
			_changed.notify_all();
			released = true;
		}
		shared.pending.store(_retired.size());
		return released;
	}
}


class DeferredRelease::Reader::ThreadState
	/// What a thread keeps for itself.
{
public:
	static ThreadState& current()
		/// Returns the state of the calling thread. It needs no constructor
		/// and no destructor: it is there for a reader in the destructor
		/// of any other object of the thread.
	{
		static thread_local ThreadState state;
		return state;
	}

	[[nodiscard]] std::atomic<const RefCountedObject*>* enter()
		/// A reader of the thread begins. Returns where it notes what it
		/// has loaded, or null if there is no room for that.
	{
		if (_depth == 0 && _pRecord == nullptr) takeRecord();
		std::atomic<const RefCountedObject*>* pLoaded = _depth < NOTED_READERS ? &_pRecord->loaded[_depth] : nullptr;
		if (pLoaded != nullptr) pLoaded->store(nullptr, std::memory_order_relaxed);
		++_depth;
		// Stored before the reader loads a pointer, and seen for that by
		// whoever replaces the pointer and then looks for readers.
		if (_depth == 1)
		{
			_began = shared.epoch.load();
			_pRecord->depth.store(_depth, std::memory_order_relaxed);
			_pRecord->reading.store(_began);
		}
		else _pRecord->depth.store(_depth);
		return pLoaded;
	}

	void leave() noexcept
		/// A reader of the thread is gone.
	{
		if (--_depth == 0)
		{
			_pRecord->reading.store(0);
			if (shared.pending.load() != 0 || _ended) leaveWithWork();
		}
		else _pRecord->depth.store(_depth, std::memory_order_release);
	}

	void prepareExit();
		/// Does the work of DeferredRelease::prepareExit() for the thread.

	[[nodiscard]] const RefCountedObject* setOwner(const RefCountedObject* pOwner);
		/// Sets the object whose destructor waits for the thread, and
		/// returns the one that was set before.

	[[nodiscard]] const RefCountedObject* owner() const;
		/// Returns the object whose destructor waits for the thread, or null.

	[[nodiscard]] bool isBackground() const;
		/// Returns true if the destructor of an object waits for the thread.

	[[nodiscard]] bool mayWait() const;
		/// Returns false if the thread has a reader, is a background thread or
		/// is just releasing an object: if it waited for other threads, it
		/// would wait for itself, or for one that waits for it.

private:
	void takeRecord()
	{
		_pRecord = &Domain::instance().takeRecord();
		if (!_ended)
		{
			struct AtThreadEnd
			{
				~AtThreadEnd()
				{
					current().threadEnds();
				}
			};
			// Constructed with the first reader of a thread, and so
			// destroyed when the thread ends.
			thread_local AtThreadEnd atThreadEnd;
			(void) atThreadEnd;
		}
	}

	void giveRecordBack() noexcept
	{
		ThreadRecord& record = *_pRecord;
		_pRecord = nullptr;
		try
		{
			Domain::instance().giveBack(record);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	void threadEnds() noexcept
	{
		if (isBackground())
		{
			// The thread does not end, but has called exit(), which destroys what
			// is local to the thread before all static objects. The destructor of
			// the owner would wait for the thread: this reference is never given
			// back.
			owner()->duplicate();
			return;
		}
		_ended = true;
		if (_depth == 0 && _pRecord) giveRecordBack();
	}

	void leaveWithWork() noexcept
	{
		// An object that was handed over since this reader began may
		// have waited for it. A reader that began later is not what
		// an object waits for, and leaves the mutex alone, unless
		// something was left over that its thread can release.
		const bool awaited = shared.pending.load() != 0 &&
			(_began < shared.epoch.load() || (shared.leftOver.load() && !isBackground()));
		// A reader in a thread that is ending: nobody would give the
		// record back later.
		if (_ended) giveRecordBack();
		if (awaited)
		{
			try
			{
				Domain::instance().reclaim(isBackground());
			}
			catch (...)
			{
				poco_unexpected();
			}
		}
	}

	ThreadRecord* _pRecord = nullptr;
		/// The record of the thread in the domain, which owns it.

	Poco::UInt64 _began = 0;
		/// The epoch at which the outermost reader of the thread began.

	unsigned _depth = 0;
		/// The readers of the thread, one within the other.

	bool _ended = false;
		/// What is local to the thread is destroyed: it ends, or has called
		/// exit().
};


void DeferredRelease::Reader::ThreadState::prepareExit()
{
	if (_depth == 0) return;

	Domain::instance().keep(*_pRecord);
	_depth = 0;
	_pRecord->reading.store(0);
}


const RefCountedObject* DeferredRelease::Reader::ThreadState::setOwner(const RefCountedObject* pOwner)
{
	if (_pRecord == nullptr) takeRecord();
	return _pRecord->pOwner.exchange(pOwner);
}


const RefCountedObject* DeferredRelease::Reader::ThreadState::owner() const
{
	return _pRecord != nullptr ? _pRecord->pOwner.load() : nullptr;
}


bool DeferredRelease::Reader::ThreadState::isBackground() const
{
	return owner() != nullptr;
}


bool DeferredRelease::Reader::ThreadState::mayWait() const
{
	return _depth == 0 && !isBackground() && releasing == 0;
}


DeferredRelease::Reader::Reader():
	_thread(ThreadState::current()),
	_pLoaded(_thread.enter())
{
}


DeferredRelease::Reader::~Reader()
{
	_thread.leave();
}


void DeferredRelease::releaseObject(Ptr pObject)
{
	if (!pObject) return;

	Domain::instance().release(&pObject, 1, Reader::ThreadState::current().owner());
}


void DeferredRelease::release(std::vector<Ptr>& objects)
{
	if (objects.empty()) return;

	Domain::instance().release(objects.data(), objects.size(), Reader::ThreadState::current().owner());
	objects.clear();
}


bool DeferredRelease::releaseAll(std::vector<Ptr>& objects, bool wait)
{
	if (!wait || !Reader::ThreadState::current().mayWait())
	{
		release(objects);
		return false;
	}
	const bool result = Domain::instance().releaseAll(objects.data(), objects.size());
	objects.clear();
	return result;
}


void DeferredRelease::prepareExit()
{
	Reader::ThreadState::current().prepareExit();
}


void DeferredRelease::releaseAtExit(std::vector<Ptr>& objects)
{
	Domain::instance().releaseAtExit(objects.data(), objects.size(), Reader::ThreadState::current().mayWait());
	objects.clear();
}


const RefCountedObject* DeferredRelease::setOwner(const RefCountedObject* pOwner)
{
	return Reader::ThreadState::current().setOwner(pOwner);
}


} // namespace Poco
