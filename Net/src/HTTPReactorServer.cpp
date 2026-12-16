#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPReactorServerSession.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/AsyncNotificationCenter.h"
#include "Poco/BasicEvent.h"
#include "Poco/Bugcheck.h"
#include "Poco/Delegate.h"
#include "Poco/Exception.h"
#include "Poco/Notification.h"
#include "SocketWait.h"
#include "WebSocketHandshake.h"
#include <cstring>
#include <utility>

namespace Poco::Net {

namespace {

HTTPServerParams::Ptr checkedParams(const HTTPServerParams::Ptr& pParams)
{
	if (pParams == nullptr) throw InvalidArgumentException("HTTPReactorServer requires server parameters");
	// The request handlers do not expect sendBytes() to send less than it was given.
	if (pParams->getNonBlocking()) throw InvalidArgumentException("HTTPReactorServer does not support non-blocking connections");
#if !defined(POCO_HAVE_FD_EPOLL) && !defined(POCO_HAVE_FD_KQUEUE) && !defined(POCO_HAVE_FD_POLL)
	// A handler thread can close a socket that select() waits on.
	if (pParams->getHandlerThreads() > 0) throw NotImplementedException("HTTPReactorServer handler threads where PollSet uses select()");
#endif
	return pParams;
}


class HandlerSocket final
	/// Ends the wait of a request handler on its socket when the server stops.
{
public:
	POCO_NODISCARD_CTOR HandlerSocket(Poco::BasicEvent<void>& serverStopped, const StreamSocket& socket);

	~HandlerSocket();
		/// Waits for a running onServerStopped().

	HandlerSocket() = delete;
	HandlerSocket(const HandlerSocket&) = delete;
	HandlerSocket(HandlerSocket&&) = delete;
	HandlerSocket& operator = (const HandlerSocket&) = delete;
	HandlerSocket& operator = (HandlerSocket&&) = delete;

private:
	void onServerStopped();

	Poco::BasicEvent<void>& _serverStopped;
	StreamSocket _socket;
	Poco::BasicEvent<void>::DelegateHandle _pDelegate;
};


HandlerSocket::HandlerSocket(Poco::BasicEvent<void>& serverStopped, const StreamSocket& socket):
	_serverStopped(serverStopped),
	_socket(socket),
	_pDelegate(_serverStopped.add(Poco::delegate(this, &HandlerSocket::onServerStopped)))
{
}


HandlerSocket::~HandlerSocket()
{
	try
	{
		_serverStopped.remove(_pDelegate);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void HandlerSocket::onServerStopped()
{
	endSocketWait(_socket);
}

} // namespace


class HTTPReactorServer::RequestNotification: public Poco::Notification
{
public:
	RequestNotification() = delete;

	RequestNotification(const TcpReactorConnectionPtr& pConnection, std::unique_ptr<HTTPReactorServerSession> pSession);

	[[nodiscard]] const TcpReactorConnectionPtr& connection() const;

	[[nodiscard]] std::unique_ptr<HTTPReactorServerSession> takeSession();
		/// Called once.

protected:
	~RequestNotification() override = default;

private:
	TcpReactorConnectionPtr _pConnection;
	std::unique_ptr<HTTPReactorServerSession> _pSession;
		/// Destroyed before the connection, whose buffer it uses.
};


HTTPReactorServer::RequestNotification::RequestNotification(const TcpReactorConnectionPtr& pConnection, std::unique_ptr<HTTPReactorServerSession> pSession):
	_pConnection(pConnection),
	_pSession(std::move(pSession))
{
}


const TcpReactorConnectionPtr& HTTPReactorServer::RequestNotification::connection() const
{
	return _pConnection;
}


std::unique_ptr<HTTPReactorServerSession> HTTPReactorServer::RequestNotification::takeSession()
{
	return std::move(_pSession);
}


HTTPReactorServer::HTTPReactorServer(int port, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory)
	: HTTPReactorServer(SocketAddress(static_cast<Poco::UInt16>(port)), std::move(pParams), std::move(pFactory))
{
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
	const int handlerThreads = _pParams->getHandlerThreads();
	if (handlerThreads > 0)
	{
		_pCenter = std::make_unique<AsyncNotificationCenter>(AsyncNotificationCenter::AsyncMode::NOTIFY,
			static_cast<std::size_t>(handlerThreads), AsyncNotificationCenter::DispatchMode::PARALLEL);
		_pCenter->addNObserver(*this, &HTTPReactorServer::onRequest);
	}
	setDefaultSendTimeout();
}

HTTPReactorServer::~HTTPReactorServer()
{
	try
	{
		stop();
	}
	catch (...)
	{
		poco_unexpected();
	}
}

void HTTPReactorServer::start()
{
	_tcpReactorServer.start();
}

void HTTPReactorServer::stop()
{
	_tcpReactorServer.stop();
	if (_stopped.exchange(true) || _pCenter == nullptr) return;
	_serverStopped(this);
	// Also drops the waiting requests.
	_pCenter->removeNObserver(*this, &HTTPReactorServer::onRequest);
	_pCenter->stop();
}


int HTTPReactorServer::queuedRequests() const
{
	return _pCenter == nullptr ? 0 : _pCenter->backlog();
}


void HTTPReactorServer::onMessage(const TcpReactorConnectionPtr& conn)
{
	try
	{
		if (_pCenter != nullptr)
		{
			auto pSession = std::make_unique<HTTPReactorServerSession>(*conn, _pParams);
			if (!pSession->checkRequestComplete()) return;
			conn->holdBuffer();
			_pCenter->postNotification(Poco::makeAuto<RequestNotification>(conn, std::move(pSession)));
			return;
		}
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


void HTTPReactorServer::onRequest(const AutoPtr<RequestNotification>& pNf)
{
	AutoPtr<RequestNotification> pRequest = pNf; // takeSession() is not const
	const TcpReactorConnectionPtr& pConnection = pRequest->connection();
	try
	{
		HandlerSocket handlerSocket(_serverStopped, pConnection->socket());
		if (_stopped) return;
		{
			std::unique_ptr<HTTPReactorServerSession> pSession = pRequest->takeSession();
			if (!handleRequest(pConnection, *pSession)) return;
		}
		// This thread still holds the buffer.
		do
		{
			if (_stopped) return;
			if (!pConnection->buffer().empty())
			{
				auto pSession = std::make_unique<HTTPReactorServerSession>(*pConnection, _pParams);
				if (pSession->checkRequestComplete())
				{
					_pCenter->postNotification(Poco::makeAuto<RequestNotification>(pConnection, std::move(pSession)));
					return;
				}
			}
		}
		while (pConnection->appendReceivedOrRelease());
	}
	catch (...)
	{
		// Can be a consequence of stop().
		if (_stopped)
			pConnection->handleClose();
		else
			pConnection->handleException(std::current_exception());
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
		const bool upgradeRequested = _pCenter != nullptr && isWebSocketHandshake(request);
		const bool keepAliveAllowed = !upgradeRequested && _pParams->getKeepAlive() && request.getKeepAlive();
		response.setKeepAlive(keepAliveAllowed);
		std::string server = _pParams->getSoftwareVersion();
		if (!server.empty())
		{
			response.set("Server", server);
		}
		// The upgrade takes the socket over from the reactor thread.
		if (upgradeRequested)
		{
			pConnection->handleClose();
			StreamSocket socket(pConnection->socket());
			socket.setReceiveTimeout(_pParams->getTimeout());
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

