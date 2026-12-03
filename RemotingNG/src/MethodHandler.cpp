//
// MethodHandler.cpp
//
// Library: RemotingNG
// Package: ORB
// Module:  MethodHandler
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/SerializerBase.h"
#include "Poco/Exception.h"
#include <exception>


namespace Poco::RemotingNG {


namespace
{
	// C++20 can determine the type of the current exception only by rethrowing it.
	// With C++26, std::exception_ptr_cast<E>(std::current_exception()) can replace the rethrow.
	template <typename Handler>
	void handleCurrentException(const Handler& handler)
	{
		try
		{
			throw;
		}
		catch (const Poco::Exception& exc)
		{
			handler(exc);
		}
		catch (const std::exception& exc)
		{
			handler(Poco::Exception(exc.what()));
		}
		catch (...)
		{
			handler(Poco::Exception("Unknown Exception"));
		}
	}
}


MethodHandler::MethodHandler() = default;


MethodHandler::~MethodHandler() = default;


void MethodHandler::replyFault(ServerTransport& transport, const std::string& messageName)
{
	handleCurrentException([&](const Poco::Exception& exc)
	{
		transport.sendReply(SerializerBase::MESSAGE_FAULT).serializeFaultMessage(messageName, exc);
	});
}


void MethodHandler::reportAndReplyFault(ServerTransport& transport, const std::string& method, const std::string& messageName)
{
	handleCurrentException([&](const Poco::Exception& exc)
	{
		transport.reportException(method, exc);
		transport.sendReply(SerializerBase::MESSAGE_FAULT).serializeFaultMessage(messageName, exc);
	});
}


} // namespace Poco::RemotingNG
