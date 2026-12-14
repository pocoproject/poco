#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPReactorServerSession.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Exception.h"
#include <cstring>

namespace Poco::Net {

namespace {

HTTPServerParams::Ptr checkedParams(const HTTPServerParams::Ptr& pParams)
{
	if (pParams == nullptr) throw InvalidArgumentException("HTTPReactorServer requires server parameters");
	// The request handlers do not expect sendBytes() to send less than it was given.
	if (pParams->getNonBlocking()) throw InvalidArgumentException("HTTPReactorServer does not support non-blocking connections");
	return pParams;
}

} // namespace

HTTPReactorServer::HTTPReactorServer(int port, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory)
	: _tcpReactorServer(port, checkedParams(pParams))
{
	_pParams = pParams;
	_pFactory = pFactory;
	_tcpReactorServer.setRecvMessageCallback(
		[this](const TcpReactorConnectionPtr& conn)
		{
			this->onMessage(conn);
		});
	setDefaultSendTimeout();
}

HTTPReactorServer::HTTPReactorServer(const SocketAddress& address, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory)
	: _tcpReactorServer(address, checkedParams(pParams))
{
	_pParams = pParams;
	_pFactory = pFactory;
	_tcpReactorServer.setRecvMessageCallback(
		[this](const TcpReactorConnectionPtr& conn)
		{
			this->onMessage(conn);
		});
	setDefaultSendTimeout();
}

HTTPReactorServer::~HTTPReactorServer()
{
}

void HTTPReactorServer::start()
{
	_tcpReactorServer.start();
}

void HTTPReactorServer::stop()
{
	_tcpReactorServer.stop();
}

void HTTPReactorServer::onMessage(const TcpReactorConnectionPtr& conn)
{
	try
	{
		// Every complete request in the buffer: the socket is not reported
		// as readable again for data that was already read.
		while (!conn->buffer().empty())
		{
			HTTPReactorServerSession session(*conn, _pParams);
			if (!session.checkRequestComplete()) break;
			// The response is written with a blocking send: a request is handled only
			// while the socket can take more output, which canSend() checks after some output.
			if (!conn->canSend())
			{
				session.keepCompletedRequest();
				conn->suspendUntilWritable();
				break;
			}
			if (!handleRequest(conn, session)) break;
		}
	}
	catch (const Poco::Exception& ex)
	{
		onError(ex);
	}
}


bool HTTPReactorServer::handleRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session)
{
	bool upgraded = false;
	{
		HTTPServerResponseImpl response(session);
		HTTPServerRequestImpl request(response, session, _pParams);

		Poco::Timestamp now;
		response.setDate(now);
		response.setVersion(request.getVersion());
		const bool keepAliveAllowed = _pParams->getKeepAlive() && request.getKeepAlive();
		response.setKeepAlive(keepAliveAllowed);
		std::string server = _pParams->getSoftwareVersion();
		if (!server.empty())
		{
			response.set("Server", server);
		}

		try
		{
			session.requestTrailer().clear();
			session.responseTrailer().clear();
			std::unique_ptr<HTTPRequestHandler> pHandler(_pFactory->createRequestHandler(request));
			if (pHandler != nullptr)
			{
				if (request.getExpectContinue() && response.getStatus() == HTTPResponse::HTTP_OK)
					response.sendContinue();

				pHandler->handleRequest(request, response);
				session.setKeepAlive(keepAliveAllowed && response.getKeepAlive());
				session.popCompletedRequest();
			}
			else
			{
				sendErrorResponse(session, HTTPResponse::HTTP_NOT_IMPLEMENTED);
				session.popCompletedRequest();
			}
		}
		catch (Poco::Exception& e)
		{
			if (!response.sent())
			{
				try
				{
					sendErrorResponse(session, e.code() == 0 ? HTTPResponse::HTTP_INTERNAL_SERVER_ERROR
															 : HTTPResponse::HTTPStatus(e.code()));
					session.popCompletedRequest();
				}
				catch (...)
				{
				}
			}
			throw;
		}
		upgraded = (response.getStatus() == HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
	}
	// The block above ends before this check: the response stream writes the
	// rest of the body in its destructor, and that write can fail too.
	if (session.networkException() != nullptr)
	{
		pConnection->handleClose();
		return false;
	}
	if (upgraded) return false;
	if (!session.getKeepAlive())
	{
		pConnection->closeAfterResponse();
		return false;
	}
	return true;
}


void HTTPReactorServer::setDefaultSendTimeout()
{
	_tcpReactorServer.setAcceptCallback(
		[this](const TcpReactorConnectionPtr& conn)
		{
			if (_pParams->getSendTimeout().totalMicroseconds() == 0 && _pParams->getTimeout().totalMicroseconds() > 0)
			{
				StreamSocket socket = conn->socket();
				socket.setSendTimeout(_pParams->getTimeout());
			}
			return true;
		});
}


void HTTPReactorServer::sendErrorResponse(HTTPSession& session, HTTPResponse::HTTPStatus status)
{
	HTTPServerResponseImpl response(session);
	response.setVersion(HTTPMessage::HTTP_1_1);
	response.setStatusAndReason(status);
	response.setKeepAlive(false);
	response.setContentLength(0);
	response.send();

	session.setKeepAlive(false);
}

void HTTPReactorServer::onError(const Poco::Exception& ex)
{
	// rethrow(), not `throw ex`. The parameter is a Poco::Exception reference, so
	// `throw ex` copy-constructs a plain Poco::Exception and SLICES the dynamic
	// type away. Everything downstream that classifies the failure by type then
	// fails to recognize it: TCPReactorServerConnection dynamic_casts for
	// ConnectionReset/ConnectionAborted/Timeout to log routine client churn at
	// debug, and a sliced exception falls through to the error branch instead.
	// rethrow() is virtual and each POCO_DECLARE_EXCEPTION class implements it as
	// `throw *this`, preserving the derived type.
	ex.rethrow();
	// [[noreturn]] is not inherited, so an override may omit it and return; GCC
	// therefore does not carry the attribute of rethrow() across the virtual call
	// and warns that this function returns. The call cannot come back.
#if defined(_MSC_VER)
	__assume(0);
#elif defined(__GNUC__) || defined(__clang__)
	__builtin_unreachable();
#endif
}

} // namespace Poco::Net

