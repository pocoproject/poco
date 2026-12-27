//
// FormattingChannel.h
//
// Library: Foundation
// Package: Logging
// Module:  Formatter
//
// Definition of the FormattingChannel class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_FormattingChannel_INCLUDED
#define Foundation_FormattingChannel_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Channel.h"
#include "Poco/Formatter.h"
#include "Poco/AutoPtr.h"
#include "Poco/Mutex.h"
#include <atomic>


namespace Poco {


class Formatter;


class Foundation_API FormattingChannel: public Channel
	/// The FormattingChannel is a filter channel that routes
	/// a Message through a Formatter before passing it on
	/// to the destination channel.
{
public:
	using Ptr = AutoPtr<FormattingChannel>;

	FormattingChannel();
		/// Creates a FormattingChannel.

	explicit FormattingChannel(Formatter::Ptr pFormatter);
		/// Creates a FormattingChannel and attaches a Formatter.

	FormattingChannel(Formatter::Ptr pFormatter, Channel::Ptr pChannel);
		/// Creates a FormattingChannel and attaches a Formatter
		/// and a Channel.

	void setFormatter(Formatter::Ptr pFormatter);
		/// Sets the Formatter used to format the messages
		/// before they are passed on. If null, the message
		/// is passed on unmodified.
		///
		/// The formatter and the destination channel can be
		/// replaced while other threads log. A message that is
		/// on its way keeps the ones it started with, as one
		/// pair. The channel lets go of those at once if no
		/// thread is logging, and otherwise as soon as the
		/// messages that were on their way are through. A
		/// background thread of a channel (see
		/// Channel::BackgroundThread) leaves it to the next
		/// other thread that logs to release them.

	[[nodiscard]] Formatter::Ptr getFormatter() const;
		/// Returns the Formatter used to format messages,
		/// which may be null.

	void setChannel(Channel::Ptr pChannel);
		/// Sets the destination channel to which the formatted
		/// messages are passed on.

	[[nodiscard]] Channel::Ptr getChannel() const;
		/// Returns the channel to which the formatted
		/// messages are passed on.

	void log(const Message &msg) override;
		/// Formats the given Message using the Formatter and
		/// passes the formatted message on to the destination
		/// Channel.

	void log(Message&& msg) override;
		/// Formats the given Message in place using the Formatter
		/// and passes it on to the destination Channel as an rvalue.
		///
		/// A subclass that overrides log(const Message&) must also
		/// override this overload, which does not call it.

	void setProperty(const std::string& name, const std::string& value) override;
		/// Sets or changes a configuration property.
		///
		/// Only the "channel" and "formatter" properties are supported, which allow
		/// setting the target channel and formatter, respectively, via the LoggingRegistry.
		/// The "channel" and "formatter" properties are set-only.
		///
		/// Unsupported properties are passed to the attached Channel.

	void open() override;
		/// Opens the attached channel.

	void close() override;
		/// Closes the attached channel.

protected:
	~FormattingChannel() override;

private:
	struct Parts: public RefCountedObject
		/// The formatter and the destination channel of one moment.
		/// A thread that logs loads them as one, and a message that
		/// is on its way keeps both.
	{
		Parts(Formatter::Ptr pFormatter, Channel::Ptr pChannel);

		Formatter::Ptr pFormatter;
		Channel::Ptr   pChannel;

	protected:
		~Parts() override = default;
	};

	using PartsPtr = AutoPtr<Parts>;

	PartsPtr _pParts;
		/// The current parts, for getFormatter() and getChannel().

	std::atomic<Parts*> _pCurrentParts;
		/// The current parts for the threads that log, which load them
		/// without the mutex and without counting a reference.

	mutable FastMutex _mutex;
};


} // namespace Poco


#endif // Foundation_FormattingChannel_INCLUDED
