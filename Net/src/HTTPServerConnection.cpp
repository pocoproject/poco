//
// HTTPServerConnection.cpp
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerConnection
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPServerConnection.h"
#include "Poco/Net/HTTPServerSession.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponseImpl.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPStream.h"
#include "Poco/Net/HTTPFixedLengthStream.h"
#include "Poco/Net/HTTPChunkedStream.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/Clock.h"
#include "Poco/Delegate.h"
#include "SocketWait.h"
#include <chrono>
#include <istream>
#include <limits>
#include <memory>
#include <optional>


using namespace std::string_literals;


namespace Poco::Net {


namespace
{
	// A larger unread remainder ends the connection.
	constexpr std::streamsize MAX_DRAIN_SIZE = 65536;

	constexpr std::chrono::seconds DISCARD_TIMEOUT {2};

	// Bytes of the request body left unread would be parsed as the next request,
	// so the connection can only be kept alive once the body is read to its end.
	bool drainRequestBody(std::istream& body)
	{
		try
		{
			if (body.bad()) return false;
			// A handler that read the body on a non-blocking socket and then made it blocking again can leave
			// eofbit set from a would-block; ignore() would then read nothing and the eof() test would report
			// the body as complete.
			body.clear();
			body.ignore(MAX_DRAIN_SIZE + 1);
			return body.eof() && !body.bad();
		}
		catch (std::exception&)
		{
			return false;
		}
	}


	// Returns true if no more of the body has to be received. Skips the rest of a
	// fixed-length body that is buffered; does not read from the socket.
	[[nodiscard]] bool bodyRead(std::istream& body)
	{
		const auto* pChunked = dynamic_cast<HTTPChunkedStreamBuf*>(body.rdbuf());
		if (pChunked != nullptr) return pChunked->isComplete();
		auto* pFixed = dynamic_cast<HTTPFixedLengthStreamBuf*>(body.rdbuf());
		return pFixed != nullptr && pFixed->skipBuffered();
	}


	// Rethrows the network exception of the session if there is one, else the exception being handled.
	[[noreturn]] void rethrowException(const HTTPServerSession& session)
	{
		if (session.networkException() != nullptr)
		{
			session.networkException()->rethrow();
		}
		throw;
	}
}


HTTPServerConnection::HTTPServerConnection(const StreamSocket& socket, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory, const HTTPServer* pServer):
	TCPServerConnection(socket),
	_pParams(pParams),
	_pFactory(pFactory),
	_pServer(pServer),
	_stopped(false)
{
	poco_check_ptr (pFactory);

	_pFactory->serverStopped += Poco::delegate(this, &HTTPServerConnection::onFactoryServerStopped);
}


HTTPServerConnection::~HTTPServerConnection()
{
	try
	{
		_pFactory->serverStopped -= Poco::delegate(this, &HTTPServerConnection::onFactoryServerStopped);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void HTTPServerConnection::run()
{
	HTTPServerSession session(socket(), _pParams);
	std::optional<HTTPServerRequestImpl> request;
	try
	{
		handleRequests(session, request);
	}
	catch (...)
	{
		discardInput(session, request);
		throw;
	}
	discardInput(session, request);
}


void HTTPServerConnection::handleRequests(HTTPServerSession& session, std::optional<HTTPServerRequestImpl>& request)
{
	std::string server = _pParams->getSoftwareVersion();
	while (!_stopped)
	{
		request.reset();
		try
		{
			if (!session.hasMoreRequests()) break;
		}
		catch (Poco::Exception&)
		{
			// The server stopped the connection while it waited for the next request.
			if (_stopped) break;
			throw;
		}
		try
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			if (!_stopped)
			{
				std::optional<HTTPServerResponseImpl> response(std::in_place, session);
				request.emplace(*response, session, _pParams);

				Poco::Timestamp now;
				response->setDate(now);
				response->setVersion(request->getVersion());
				const bool keepAliveAllowed = _pParams->getKeepAlive() && request->getKeepAlive() && session.canKeepAlive();
				response->setKeepAlive(keepAliveAllowed);
				if (!server.empty())
					response->set("Server"s, server);
				try
				{
					session.requestTrailer().clear();
					session.responseTrailer().clear();
					std::unique_ptr<HTTPRequestHandler> pHandler(_pFactory->createRequestHandler(*request));
					if (pHandler != nullptr)
					{
						if (request->getExpectContinue() && response->getStatus() == HTTPResponse::HTTP_OK)
							response->sendContinue();

						pHandler->handleRequest(*request, *response);
						// A handler may have taken or closed the socket of the session.
						// After a 101 the client no longer sends HTTP requests.
						bool keepAlive = keepAliveAllowed && response->getKeepAlive() && session.connected() &&
							response->getStatus() != HTTPResponse::HTTP_SWITCHING_PROTOCOLS;
						// Destroying the response sends its buffered rest before the drain waits for the body.
						response.reset();
						if (keepAlive)
						{
							const Poco::Timespan drainTimeout = _pParams->getRequestHeaderTimeout();
							if (drainTimeout > 0)
								session.setReadDeadline(Poco::Clock() + drainTimeout.totalMicroseconds());
							// On a socket that the handler made non-blocking, a would-block also ends the body stream,
							// so the drain cannot tell whether the body was read to its end.
							keepAlive = session.socket().getBlocking() && drainRequestBody(request->stream());
							session.clearReadDeadline();
						}
						session.setKeepAlive(keepAlive && session.networkException() == nullptr);
					}
					else sendErrorResponse(session, HTTPResponse::HTTP_NOT_IMPLEMENTED);
				}
				catch (...)
				{
					if (response.has_value() && !response->sent() && session.connected())
					{
						try
						{
							sendErrorResponse(session, HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
						}
						catch (...)
						{
						}
					}
					throw;
				}
			}
		}
		catch (NoMessageException&)
		{
			if (request.has_value()) rethrowException(session);
			break;
		}
		catch (MessageException&)
		{
			// Only a request that cannot be read gets 400; the inner catch responds to one that was read.
			if (request.has_value()) rethrowException(session);
			_requestUnreadable = true;
			sendErrorResponse(session, HTTPResponse::HTTP_BAD_REQUEST);
		}
		catch (Poco::Exception&)
		{
			rethrowException(session);
		}
		// discardInput() needs the last request, which the next round would destroy.
		if (!session.getKeepAlive()) break;
	}
}


void HTTPServerConnection::discardInput(HTTPServerSession& session, std::optional<HTTPServerRequestImpl>& request) noexcept
{
	const auto inputWaiting = [&session]
	{
		return session.buffered() > 0 || session.socket().available() > 0;
	};

	try
	{
		if (_stopped || !session.connected() || session.socket().secure()) return;
		const bool bodyLeft = request.has_value() && !bodyRead(request->stream());
		if (!_requestUnreadable && !bodyLeft && !inputWaiting()) return;
		// A close with unread input resets the connection, which can destroy the last response.
		try
		{
			session.shutdownSend();
		}
		catch (Poco::Exception&)
		{
			// The sending side can be shut down already.
		}
		session.setReadDeadline(Poco::Clock() + Poco::Timespan(DISCARD_TIMEOUT).totalMicroseconds());
		if (bodyLeft)
		{
			std::istream& body = request->stream();
			// With eofbit or badbit left from an earlier read, ignore() would read nothing.
			body.clear();
			body.ignore(std::numeric_limits<std::streamsize>::max());
			if (bodyRead(body) && !inputWaiting()) return;
		}
		HTTPInputStream(session).ignore(std::numeric_limits<std::streamsize>::max());
	}
	catch (...)
	{
		// The connection closes, with or without the rest of the input.
	}
}


void HTTPServerConnection::sendErrorResponse(HTTPServerSession& session, HTTPResponse::HTTPStatus status)
{
	HTTPServerResponseImpl response(session);
	response.setVersion(HTTPMessage::HTTP_1_1);
	response.setStatusAndReason(status);
	response.setKeepAlive(false);
	response.send();
	session.setKeepAlive(false);
}


void HTTPServerConnection::onFactoryServerStopped(const void* pSender, const bool& abortCurrent)
{
	// The pointer only identifies the server, which the connection can outlive.
	if (_pServer == nullptr || pSender == _pServer) onServerStopped(abortCurrent);
}


void HTTPServerConnection::onServerStopped(const bool& abortCurrent)
{
	_stopped = true;
	if (abortCurrent)
	{
		endSocketWait(socket());
	}
	else
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		endSocketWait(socket());
	}
}


} // namespace Poco::Net
