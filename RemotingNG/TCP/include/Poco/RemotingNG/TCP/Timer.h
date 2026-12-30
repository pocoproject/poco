//
// Timer.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Timer
//
// Definition of the Timer class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_Timer_INCLUDED
#define RemotingNG_TCP_Timer_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/TimedNotificationQueue.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include <atomic>


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API TimerTask: public Poco::RefCountedObject, public Poco::Runnable
	/// A task that can be scheduled for one-time or
	/// repeated execution by a Timer.
	///
	/// This is an abstract class. Subclasses must override the run() member
	/// function to implement the actual task logic.
{
public:
	using Ptr = Poco::AutoPtr<TimerTask>;

	TimerTask();
		/// Creates the TimerTask.

	TimerTask(const TimerTask&) = delete;
	TimerTask& operator = (const TimerTask&) = delete;

	void cancel();
		/// Cancels the execution of the timer.
		/// If the task has been scheduled for one-time execution and has
		/// not yet run, or has not yet been scheduled, it will never run.
		/// If the task has been scheduled for repeated execution, it will never
		/// run again. If the task is running when this call occurs, the task
		/// will run to completion, but will never run again.

	[[nodiscard]] bool isCancelled() const;
		/// Returns true iff the TimerTask has been cancelled by a call
		/// to cancel().

protected:
	~TimerTask() override;
		/// Destroys the TimerTask.

private:
	std::atomic<bool> _isCancelled{false};

	friend class TaskNotification;
};


class RemotingNGTCP_API Timer: protected Poco::Runnable
	/// A Timer allows to schedule tasks (TimerTask objects) for future execution
	/// in a background thread. Tasks may be scheduled for one-time execution,
	/// or for repeated execution at regular intervals.
	///
	/// The Timer object creates a thread that executes all scheduled tasks
	/// sequentially. Therefore, tasks should complete their work as quickly
	/// as possible, otherwise subsequent tasks may be delayed.
	///
	/// Timer is save for multithreaded use - multiple threads can schedule
	/// new tasks simultaneously.
	///
	/// This is a simplified version of the Poco::Util::Timer class.
{
public:
	Timer();
		/// Creates the Timer.

	~Timer() override;
		/// Destroys the Timer, cancelling all pending tasks.

	Timer(const Timer&) = delete;
	Timer& operator = (const Timer&) = delete;

	void cancel(bool wait = false);
		/// Cancels all pending tasks.
		///
		/// If a task is currently running, it is allowed to finish.
		///
		/// Task cancellation is done asynchronously. If wait
		/// is false, cancel() returns immediately and the
		/// task queue will be purged as soon as the currently
		/// running task finishes. If wait is true, waits
		/// until the queue has been purged.

	void scheduleAtFixedRate(TimerTask::Ptr pTask, long delay, long interval);
		/// Schedules a task for periodic execution at a fixed rate.
		///
		/// The task is first executed after the given delay.
		/// Subsequently, the task is executed periodically
		/// every number of milliseconds specified by interval.
		///
		/// If task execution takes longer than the given interval,
		/// further executions are delayed.

protected:
	void run() override final;
		/// Runs the timer. It is final because the thread, which
		/// the constructor starts, would not call an override.

private:
	Poco::TimedNotificationQueue _queue;
	Poco::Thread _thread;
};


//
// inlines
//
inline bool TimerTask::isCancelled() const
{
	return _isCancelled;
}


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_Timer_INCLUDED
