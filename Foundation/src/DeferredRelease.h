//
// DeferredRelease.h
//
// Library: Foundation
// Package: Core
// Module:  DeferredRelease
//
// Definition of the DeferredRelease class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_DeferredRelease_INCLUDED
#define Foundation_DeferredRelease_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include <atomic>
#include <utility>
#include <vector>


namespace Poco {


class DeferredRelease
	/// Releases reference counted objects that readers on other threads
	/// may still use, once no such reader is left.
	///
	/// It is for a pointer that many threads read all the time and that
	/// is replaced rarely, like the channel of a Logger. Counting a
	/// reference for every use has all the readers write the same count,
	/// and guarding the pointer with a mutex has them wait for one
	/// another.
	///
	/// A reader is a Reader object for as long as it uses what it reads:
	/// it notes, in a record of its own thread, that the thread is
	/// reading, then loads the pointer and uses the object without
	/// counting a reference. Who replaces the pointer hands the object
	/// that was replaced to release(). It is released at once if no thread
	/// is reading, and otherwise as soon as every reader that was there at
	/// that moment is gone: a reader that came later cannot have loaded
	/// it. The thread of the last of those readers releases it.
	///
	/// The background thread of a channel can be a reader as well, behind
	/// its channel. The destructor of the channel waits for that thread,
	/// which makes a difference in two ways (see setOwner()):
	///   - The thread does not count as a reader of its own channel, so
	///     that who replaces the channel can release it at once. It does
	///     count if it has replaced the channel itself, since it may end
	///     the program next.
	///   - The thread never releases an object, which could be its channel
	///     or own it, unless it ends the program. What it is the last to use
	///     is left to the next other thread that is done reading or that
	///     hands over an object.
	///
	/// A reader also notes what it has loaded. That matters when the
	/// program ends while a thread is stuck: only what this thread has
	/// loaded is left alone then, and not everything that was handed over
	/// since it began to read (see releaseAtExit()).
	///
	/// The pointer that readers load must be a std::atomic. A reader
	/// loads it with Reader::load(), and who replaces it stores the new
	/// value before the object that it pointed to is handed to release(),
	/// with the default memory order.
	///
	/// This class is internal to the Foundation library.
{
public:
	using Ptr = AutoPtr<RefCountedObject>;

	class Reader
		/// Marks its thread as reading for as long as it lives.
		/// The readers of a thread may be within one another.
	{
	public:
		Reader();
		~Reader();

		Reader(const Reader&) = delete;
		Reader& operator = (const Reader&) = delete;

		template <class Object>
		[[nodiscard]] Object* load(const std::atomic<Object*>& pointer);
			/// Loads the pointer, and notes in the record of the thread that
			/// this reader uses the object. A reader loads one pointer.

	private:
		friend class DeferredRelease;

		class ThreadState;

		ThreadState& _thread;

		std::atomic<const RefCountedObject*>* const _pLoaded;
			/// Where the reader notes what it has loaded, or null if there
			/// is no room for that.
	};

	template <class Object>
	static void release(AutoPtr<Object>&& pObject);
		/// Releases the object when no reader can use it any more.
		/// Does nothing for a null pointer.
		///
		/// Takes the reference that pObject has: if the caller kept one,
		/// it could be the last, and the caller would destroy the object.

	static void release(std::vector<Ptr>& objects);
		/// Releases the objects when no reader can use them any more,
		/// and leaves the vector empty.

	[[nodiscard]] static bool releaseAll(std::vector<Ptr>& objects, bool wait);
		/// Releases the objects, together with those that still wait from
		/// earlier calls, and returns when all of them are released. Waits
		/// for the readers that may use them, and then releases them on
		/// the calling thread, except those that another thread is just
		/// releasing: it waits for that thread. Leaves the vector empty.
		///
		/// Waits for the readers for three seconds at most, but for a
		/// thread that is releasing an object for as long as that takes.
		/// After the three seconds the background thread of a channel does
		/// not count as a reader of it, even if it has replaced the channel
		/// itself: the calling thread releases the channel, and waits for that
		/// thread for as long as that takes.
		/// Does not wait at all if wait is false or the calling thread is
		/// reading, is a background thread or is just releasing an object,
		/// whose destructor makes the call. The objects that still have
		/// readers then are released as after release(). Returns true if
		/// it has waited until all were released.

	static void prepareExit();
		/// To be called by the thread that ends the program, before it lets go
		/// of anything. If it has called exit() in the middle of a message, it
		/// does not get back to that message, and does not count as a reader
		/// from here on. Objects that were handed over while it was using them
		/// are left alone for good: a destructor may need a mutex that the
		/// thread holds.

	static void releaseAtExit(std::vector<Ptr>& objects);
		/// Does the same as releaseAll() when the program ends, but always waits
		/// for the readers. The calling thread releases all objects itself, since
		/// the program would end before a thread that logs is done.
		///
		/// An object that a reader has loaded is left alone for good if the
		/// reader is still there after three seconds. All others are released: a
		/// thread that is stuck in a message must not keep an AsyncChannel from
		/// delivering its queue.
		///
		/// The three seconds are also the limit for a thread that is releasing an
		/// object: at exit such a thread may be gone, for example after a fork().
		/// If the calling thread is a background thread or is just releasing an
		/// object, it does not wait for such a thread, which may wait for it.

	[[nodiscard]] static const RefCountedObject* setOwner(const RefCountedObject* pOwner);
		/// Makes the calling thread a background thread of the object, whose
		/// destructor waits for the thread. A null pointer makes it an
		/// ordinary thread again. Returns the owner that was set before.
		///
		/// If the thread calls exit(), the object is left alone for good. Whoever
		/// releases it at exit does that on this thread, for which the destructor
		/// would wait.

	DeferredRelease() = delete;

private:
	static void releaseObject(Ptr pObject);
		/// Does the work of release() for one object.
};


//
// inlines
//


template <class Object>
Object* DeferredRelease::Reader::load(const std::atomic<Object*>& pointer)
{
	Object* pObject = pointer.load();
	if (_pLoaded != nullptr) _pLoaded->store(pObject, std::memory_order_release);
	return pObject;
}


template <class Object>
void DeferredRelease::release(AutoPtr<Object>&& pObject)
{
	// The conversion counts a reference, so the other one is given up here.
	AutoPtr<Object> pTaken(std::move(pObject));
	Ptr pConverted = pTaken;
	pTaken.reset();
	releaseObject(std::move(pConverted));
}


} // namespace Poco


#endif // Foundation_DeferredRelease_INCLUDED
