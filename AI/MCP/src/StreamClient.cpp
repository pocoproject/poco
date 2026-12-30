//
// StreamClient.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  StreamClient
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/StreamClient.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include <istream>
#include <ostream>


namespace Poco::AI::MCP {


StreamClient::StreamClient(std::istream& in, std::ostream& out, std::size_t maxMessageSize, std::size_t maxMessageValues):
	_in(in),
	_out(out),
	_maxMessageSize(maxMessageSize),
	_maxMessageValues(maxMessageValues)
{
}


StreamClient::~StreamClient() = default;


Poco::JSON::Object::Ptr StreamClient::exchange(const Poco::JSON::Object::Ptr& request)
{
	const Request::Id id = request->get("id");
	writeMessage(_out, request);
	for (;;)
	{
		if (isCallCancelled())
		{
			writeMessage(_out, cancelNotification(id, "cancelled"));
			throw CallCancelledException(request->getValue<std::string>("method"));
		}
		Poco::JSON::Object::Ptr pMessage;
		try
		{
			pMessage = readMessage(_in, _maxMessageSize, _maxMessageValues);
		}
		catch (const MessageTooLargeException&)
		{
			// It may be the reply, which is then lost: the request fails
			// rather than waiting for the end of the stream.
			throw Poco::ProtocolException("A message of the server exceeds the size limit of " + Poco::NumberFormatter::format(_maxMessageSize) + " bytes");
		}
		catch (const UnreadableMessageException& exc)
		{
			// So may this one, unless the stream ended within it.
			if (!_in.eof()) throw Poco::ProtocolException("A message of the server cannot be read", exc.message());
			continue;
		}
		catch (const MCPException&)
		{
			// Not a message: passed over.
			continue;
		}
		if (pMessage == nullptr)
		{
			throw Poco::IOException("The MCP stream ended before the reply to " + request->getValue<std::string>("method"));
		}
		if (isReply(pMessage, id))
		{
			return pMessage;
		}
	}
}


} // namespace Poco::AI::MCP
