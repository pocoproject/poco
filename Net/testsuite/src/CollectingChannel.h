//
// CollectingChannel.h
//
// Definition of the CollectingChannel class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CollectingChannel_INCLUDED
#define CollectingChannel_INCLUDED


#include "Poco/Channel.h"
#include "Poco/Message.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>


class CollectingChannel: public Poco::Channel
	/// Keeps the messages logged to it in the order of their arrival
	/// and lets a test wait for them.
{
public:
	void log(const Poco::Message& msg) override;

	[[nodiscard]] bool waitFor(std::size_t count, int milliseconds = 10000);
		/// Waits until count messages have arrived.
		/// Returns false if they have not within the given time.

	[[nodiscard]] bool waitForText(const std::string& text, std::size_t count, int milliseconds = 10000);
		/// Waits until count messages with the given text have arrived.

	[[nodiscard]] std::vector<Poco::Message> messages() const;

	[[nodiscard]] std::vector<std::string> texts() const;
		/// Returns the texts of the messages in the order of their arrival.

	[[nodiscard]] std::size_t count(Poco::Message::Priority priority, const std::string& text) const;
		/// Returns the number of messages of the given priority that contain text.

	[[nodiscard]] bool containsErrors() const;
		/// Returns true if a message of error priority or above was logged.

private:
	std::vector<Poco::Message> _messages;
	mutable std::mutex _mutex;
	std::condition_variable _arrived;
};


//
// inlines
//
inline void CollectingChannel::log(const Poco::Message& msg)
{
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_messages.push_back(msg);
	}
	_arrived.notify_all();
}


inline bool CollectingChannel::waitFor(std::size_t count, int milliseconds)
{
	std::unique_lock<std::mutex> lock(_mutex);
	return _arrived.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, count] { return _messages.size() >= count; });
}


inline bool CollectingChannel::waitForText(const std::string& text, std::size_t count, int milliseconds)
{
	std::unique_lock<std::mutex> lock(_mutex);
	return _arrived.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, &text, count]
	{
		return static_cast<std::size_t>(std::count_if(_messages.begin(), _messages.end(),
			[&text](const Poco::Message& msg) { return msg.getText() == text; })) >= count;
	});
}


inline std::vector<Poco::Message> CollectingChannel::messages() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _messages;
}


inline std::vector<std::string> CollectingChannel::texts() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	std::vector<std::string> result;
	for (const auto& msg: _messages) result.push_back(msg.getText());
	return result;
}


inline std::size_t CollectingChannel::count(Poco::Message::Priority priority, const std::string& text) const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return static_cast<std::size_t>(std::ranges::count_if(_messages, [priority, &text](const Poco::Message& msg)
	{
		return msg.getPriority() == priority && msg.getText().find(text) != std::string::npos;
	}));
}


inline bool CollectingChannel::containsErrors() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return std::ranges::any_of(_messages, [](const Poco::Message& msg)
	{
		return msg.getPriority() <= Poco::Message::PRIO_ERROR;
	});
}


#endif // CollectingChannel_INCLUDED
