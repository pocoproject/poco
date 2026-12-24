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


	struct alignas(CACHE_LINE) ThreadRecord
		/// What a thread tells the others: whether it is reading, and
		/// since when, and which object waits for it. Only its thread
		/// writes it.
	{
		std::atomic<Poco::UInt64> reading{0};
			/// 0, or the epoch at which the outermost reader of the
			/// thread began.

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

		void release(DeferredRelease::Ptr* pObjects, std::size_t count, bool background);
			/// Takes the objects, leaves null pointers in their place, and
			/// then does the same as reclaim().

		void reclaim(bool background);
			/// Releases the objects that no reader can use any more, except
			/// those that a thread in releaseAll() waits for. A background
			/// thread leaves them all over for another thread.

		[[nodiscard]] bool releaseAll(DeferredRelease::Ptr* pObjects, std::size_t count);
			/// Takes the objects like release(), and returns true when they and
			/// all that were handed over before are released, or false if some
			/// still have readers after the timeout.

		[[nodiscard]] bool releaseAtExit(DeferredRelease::Ptr* pObjects, std::size_t count, bool wait);
			/// Does the same, but the timeout also holds for other threads that
			/// are releasing objects, there is no wait at all if wait is false,
			/// and what still has readers then is released as well. Threads that
			/// call release() or reclaim() meanwhile leave all objects to this one.

	private:
		struct Retired
		{
			DeferredRelease::Ptr pObject;
			Poco::UInt64 stamp = 0;
				/// The epoch at which the object was handed over.
			bool taken = false;
				/// A thread is releasing the object. No other one touches it.
		};

		struct Readers
			/// The epochs at which the oldest readers began.
		{
			static constexpr Poco::UInt64 NONE = std::numeric_limits<Poco::UInt64>::max();

			[[nodiscard]] bool mayUse(const Retired& retired) const;
				/// Returns true if a reader may still use the object.

			Poco::UInt64 oldest = NONE;
			const RefCountedObject* pOwner = nullptr;
				/// The object whose destructor waits for the thread of that
				/// reader, or null.
			Poco::UInt64 oldestOther = NONE;
				/// The oldest reader in a thread that this object's
				/// destructor does not wait for.
		};

		Domain() = default;

		Poco::UInt64 retire(DeferredRelease::Ptr* pObjects, std::size_t count);
			/// Takes the objects, and leaves null pointers in their place.
			/// Returns the epoch at which they were handed over. The caller
			/// holds the mutex.

		void reclaim(std::unique_lock<std::mutex>& lock, bool background);
			/// The same as the other one, for a caller that holds the mutex.

		[[nodiscard]] bool releaseUpTo(std::unique_lock<std::mutex>& lock, Poco::UInt64 stamp);
			/// Releases the objects that no reader can use any more, among those
			/// that were handed over not later than at the epoch. Returns true if
			/// none of those is left, in the hands of another thread either.

		[[nodiscard]] bool isReleasing(Poco::UInt64 stamp) const;
			/// Returns true if a thread is just releasing one of these objects.

		void endWait();
			/// Lets the other threads release again what a caller of releaseAll()
			/// or releaseAtExit() has waited for.

		[[nodiscard]] Readers readers() const;
			/// Returns the oldest readers there are.

		bool releaseUnused(std::unique_lock<std::mutex>& lock, const Readers& current, Poco::UInt64 after, Poco::UInt64 last);
			/// Releases the objects that the current readers cannot use, among
			/// those that were handed over later than at the epoch after, but
			/// not later than at the epoch last, which must be over. Unlocks
			/// the mutex meanwhile. Returns false if there is no such object.

		std::mutex _mutex;
		std::forward_list<ThreadRecord> _records;
		std::list<Retired> _retired;
			/// In the order of their epochs.

		unsigned _waiting = 0;
			/// The number of threads in releaseAll() and releaseAtExit().

		Poco::UInt64 _awaited = 0;
			/// The last epoch whose objects these threads wait for.

		std::condition_variable _changed;
			/// Wakes these threads up.
	};


	void Domain::release(DeferredRelease::Ptr* pObjects, std::size_t count, bool background)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		retire(pObjects, count);
		reclaim(lock, background);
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
		bool result = _changed.wait_for(lock, READER_TIMEOUT, [this, &lock, stamp] { return releaseUpTo(lock, stamp); });
		// The limit is for a reader that is stuck. A thread that is releasing an
		// AsyncChannel delivers its queue, however long that takes.
		while (!result && isReleasing(stamp))
		{
			_changed.wait(lock);
			result = releaseUpTo(lock, stamp);
		}
		endWait();
		return result;
	}


	bool Domain::releaseAtExit(DeferredRelease::Ptr* pObjects, std::size_t count, bool wait)
	{
		std::unique_lock<std::mutex> lock(_mutex);
		const Poco::UInt64 stamp = retire(pObjects, count);
		++_waiting;
		// The others leave everything to this thread: the program would end before
		// they are done.
		_awaited = std::numeric_limits<Poco::UInt64>::max();
		const bool result = wait && _changed.wait_for(lock, READER_TIMEOUT, [this, &lock, stamp] { return releaseUpTo(lock, stamp); });
		// Again after a release: a destructor may hand over an object.
		bool released = true;
		while (released) released = releaseUnused(lock, Readers(), 0, shared.epoch.load() - 1);
		endWait();
		return result;
	}


	bool Domain::releaseUpTo(std::unique_lock<std::mutex>& lock, Poco::UInt64 stamp)
	{
		// Again after a release: a reader may have gone meanwhile.
		bool released = true;
		while (released) released = releaseUnused(lock, readers(), 0, stamp);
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


	Poco::UInt64 Domain::retire(DeferredRelease::Ptr* pObjects, std::size_t count)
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
		}
		shared.pending.store(_retired.size());
		return stamp;
	}


	void Domain::reclaim(std::unique_lock<std::mutex>& lock, bool background)
	{
		if (_retired.empty()) return;

		// A thread in releaseAll() may wait for the reader that has gone.
		if (_waiting != 0) _changed.notify_all();

		shared.leftOver.store(background);
		if (!background) releaseUnused(lock, readers(), _awaited, shared.epoch.load() - 1);
	}


	bool Domain::Readers::mayUse(const Retired& retired) const
	{
		// An object is kept for a reader that began at its epoch or before,
		// but not for one in a thread that its destructor waits for.
		return retired.stamp >= (retired.pObject.get() == pOwner ? oldestOther : oldest);
	}


	Domain::Readers Domain::readers() const
	{
		Readers result;
		for (const auto& record: _records)
		{
			const Poco::UInt64 reading = record.reading.load();
			if (reading == 0) continue;

			const RefCountedObject* const pOwner = record.pOwner.load();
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


	bool Domain::releaseUnused(std::unique_lock<std::mutex>& lock, const Readers& current, Poco::UInt64 after, Poco::UInt64 last)
	{
		bool released = false;
		auto it = _retired.begin();
		while (it != _retired.end() && it->stamp <= last)
		{
			if (it->taken || it->stamp <= after || current.mayUse(*it))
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

	void enter()
		/// A reader of the thread begins.
	{
		if (_depth == 0)
		{
			if (!_pRecord) takeRecord();
			_began = shared.epoch.load();
			// Stored before the reader loads a pointer, and seen for that by
			// whoever replaces the pointer and then looks for readers.
			_pRecord->reading.store(_began);
		}
		++_depth;
	}

	void leave() noexcept
		/// A reader of the thread is gone.
	{
		if (--_depth == 0)
		{
			_pRecord->reading.store(0);
			if (shared.pending.load() != 0 || _ended) leaveWithWork();
		}
	}

	[[nodiscard]] const RefCountedObject* setOwner(const RefCountedObject* pOwner);
		/// Sets the object whose destructor waits for the thread, and
		/// returns the one that was set before.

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
		/// The thread is ending, and has given its record back.
};


const RefCountedObject* DeferredRelease::Reader::ThreadState::setOwner(const RefCountedObject* pOwner)
{
	if (_pRecord == nullptr) takeRecord();
	return _pRecord->pOwner.exchange(pOwner);
}


bool DeferredRelease::Reader::ThreadState::isBackground() const
{
	return _pRecord != nullptr && _pRecord->pOwner != nullptr;
}


bool DeferredRelease::Reader::ThreadState::mayWait() const
{
	return _depth == 0 && !isBackground() && releasing == 0;
}


DeferredRelease::Reader::Reader():
	_thread(ThreadState::current())
{
	_thread.enter();
}


DeferredRelease::Reader::~Reader()
{
	_thread.leave();
}


void DeferredRelease::releaseObject(Ptr pObject)
{
	if (!pObject) return;

	Domain::instance().release(&pObject, 1, Reader::ThreadState::current().isBackground());
}


void DeferredRelease::release(std::vector<Ptr>& objects)
{
	if (objects.empty()) return;

	Domain::instance().release(objects.data(), objects.size(), Reader::ThreadState::current().isBackground());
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


bool DeferredRelease::releaseAtExit(std::vector<Ptr>& objects, bool wait)
{
	const bool mayWait = Reader::ThreadState::current().mayWait();
	const bool result = Domain::instance().releaseAtExit(objects.data(), objects.size(), wait && mayWait);
	objects.clear();
	return result;
}


const RefCountedObject* DeferredRelease::setOwner(const RefCountedObject* pOwner)
{
	return Reader::ThreadState::current().setOwner(pOwner);
}


} // namespace Poco
