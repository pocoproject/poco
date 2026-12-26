//
// AsyncChannel.h
//
// Library: Foundation
// Package: Logging
// Module:  AsyncChannel
//
// Definition of the AsyncChannel class.
//
// Copyright (c) 2004-2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AsyncChannel_INCLUDED
#define Foundation_AsyncChannel_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Channel.h"
#include "Poco/Thread.h"
#include "Poco/Mutex.h"
#include "Poco/Runnable.h"
#include "Poco/AutoPtr.h"
#include "Poco/Notification.h"
#include "Poco/NotificationQueue.h"
#include <atomic>


namespace Poco {


class Foundation_API AsyncChannel: public Channel, public Runnable
	/// A channel uses a separate thread for logging.
	///
	/// Using this channel can help to improve the performance of
	/// applications that produce huge amounts of log messages or
	/// that write log messages to multiple channels simultaneously.
	///
	/// All log messages are put into a queue and this queue is
	/// then processed by a separate thread.
	///
	/// Before the channel is destroyed, it delivers the messages in
	/// the queue, as close() does. At exit this includes a channel that
	/// is attached to a Logger, except in a Windows DLL build: there the
	/// system ends the thread before the channel is released, and the
	/// messages are lost unless the program has let go of the channel
	/// before, as described for Logger::shutdown(). They are also lost
	/// if the target channel calls exit(). It must not do that when the
	/// program is already ending, nor while another thread that a static
	/// object waits for is releasing this channel, for example in
	/// Logger::setChannel() or Logger::shutdown().
	///
	/// An exception thrown by the target channel is passed to the
	/// ErrorHandler and the message is dropped; the thread continues
	/// with the next message. Messages that the ErrorHandler logs
	/// through this channel while it handles such an exception are
	/// dropped.
{
public:
	using Ptr = AutoPtr<AsyncChannel>;

	explicit AsyncChannel(Channel::Ptr pChannel = nullptr, Thread::Priority prio = Thread::PRIO_NORMAL);
	/// Creates the AsyncChannel and connects it to
	/// the given channel.

	void setChannel(Channel::Ptr pChannel);
		/// Connects the AsyncChannel to the given target channel.
		/// All messages will be forwarded to this channel.
		///
		/// The target channel can be replaced while messages are
		/// logged. A message that is on its way to the channel
		/// that is replaced still gets there.

	[[nodiscard]] Channel::Ptr getChannel() const;
		/// Returns the target channel.

	void open() override;
	/// Opens the channel and creates the
	/// background logging thread.
	///
	/// open() after close() makes the channel accept messages again.

	void close() override;
	/// Closes the channel: delivers the queued messages and then
	/// stops the background logging thread.
	///
	/// A message logged after close() is discarded; a message logged
	/// while close() runs may be delivered only after a later open().

	void log(const Message& msg) override;
		/// Queues the message for processing by the
		/// background thread.
		///
		/// log() starts the background thread without calling open().

	void log(Message&& msg) override;
		/// Queues the message for processing by the
		/// background thread, moving the message to avoid copying.
		///
		/// log() starts the background thread without calling open().

	void setProperty(const std::string& name, const std::string& value) override;
	/// Sets or changes a configuration property.
	///
	/// The "channel" property allows setting the target
	/// channel via the LoggingRegistry.
	/// The "channel" property is set-only.
	///
	/// The "priority" property allows setting the thread
	/// priority. The following values are supported:
	///    * lowest
	///    * low
	///    * normal (default)
	///    * high
	///    * highest
	///
	/// The "priority" property is set-only.
	///
	/// The "queueSize" property allows to limit the number
	/// of messages in the queue. If the queue is full and
	/// new messages are logged, these are dropped until the
	/// queue has free capacity again. The number of dropped
	/// messages is recorded, and a log message indicating the
	/// number of dropped messages will be generated when the
	/// queue has free capacity again.
	/// In addition to an unsigned integer specifying the size,
	/// this property can have the values "none" or "unlimited",
	/// which disable the queue size limit. A size of 0 also
	/// removes the limit.
	///
	/// The "queueSize" property is set-only.
	///
	/// The "enableCpuAffinity" property pins the background
	/// logging thread to a specific CPU core (the last core by
	/// default). This can reduce latency variance by avoiding
	/// thread migration. Values: "true" or "false" (default).
	/// Only supported on Linux and Windows.
	///
	/// The "enableCpuAffinity" property is set-only.

protected:
	~AsyncChannel() override;
	void run() override;
	void setPriority(const std::string& value);

private:
	template <typename M>
	void logImpl(M&& msg);

	void startWorker();
		/// Starts the background logging thread unless the
		/// channel is closed or the thread is running.

	void startThread();
		/// Starts the background logging thread and marks it
		/// as running. The caller holds _threadMutex.

	Channel::Ptr _pChannel;
	Thread    _thread;
	FastMutex _threadMutex;
	mutable FastMutex _channelMutex;
	NotificationQueue _queue;
	std::atomic<std::size_t> _queueSize{0};
	std::atomic<std::size_t> _dropCount{0};
	std::atomic<bool> _closed;
	std::atomic<bool> _running{false};
	std::atomic<bool> _inErrorHandler{false};
	std::atomic<bool> _enableCpuAffinity{false};
	Notification::Ptr _pStop;
		/// Queued by close(), it ends the background thread after the
		/// messages queued before it.
};


} // namespace Poco


#endif // Foundation_AsyncChannel_INCLUDED
