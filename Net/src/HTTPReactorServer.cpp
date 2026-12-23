#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPReactorServerSession.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/AsyncNotificationCenter.h"
#include "Poco/BasicEvent.h"
#include "Poco/Bugcheck.h"
#include "Poco/Clock.h"
#include "Poco/Delegate.h"
#include "Poco/Exception.h"
#include "Poco/Notification.h"
#include "Poco/Timespan.h"
#include "Poco/Types.h"
#include "HTTPRequestFraming.h"
#include "SocketWait.h"
#include "WebSocketHandshake.h"
#include <algorithm>
#include <cstring>
#include <exception>
#include <memory>
#include <optional>
#include <utility>

namespace Poco::Net {

namespace {

HTTPServerParams::Ptr checkedParams(const HTTPServerParams::Ptr& pParams)
{
	if (pParams == nullptr) throw InvalidArgumentException("HTTPReactorServer requires server parameters");
	// The server chooses the mode of its connections.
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


struct HTTPReactorServer::ConnectionState
{
	HTTPRequestFraming framing;
	Poco::UInt64 requests = 0;
		/// The number of requests handled.
	std::optional<Poco::Clock> requestStart;
		/// Set when the header of a request is incomplete, until the request is handled.
};


class HTTPReactorServer::RequestNotification: public Poco::Notification
{
public:
	RequestNotification() = delete;

	RequestNotification(const TcpReactorConnectionPtr& pConnection,
		const std::shared_ptr<ConnectionState>& pState,
		std::unique_ptr<HTTPReactorServerSession> pSession);

	[[nodiscard]] const TcpReactorConnectionPtr& connection() const;

	[[nodiscard]] const std::shared_ptr<ConnectionState>& state() const;

	[[nodiscard]] std::unique_ptr<HTTPReactorServerSession> takeSession();
		/// Called once.

protected:
	~RequestNotification() override = default;

private:
	TcpReactorConnectionPtr _pConnection;
	std::shared_ptr<ConnectionState> _pState;
	std::unique_ptr<HTTPReactorServerSession> _pSession;
		/// Destroyed before the connection, whose buffer it uses.
};


HTTPReactorServer::RequestNotification::RequestNotification(const TcpReactorConnectionPtr& pConnection,
	const std::shared_ptr<ConnectionState>& pState,
	std::unique_ptr<HTTPReactorServerSession> pSession):
	_pConnection(pConnection),
	_pState(pState),
	_pSession(std::move(pSession))
{
}


const TcpReactorConnectionPtr& HTTPReactorServer::RequestNotification::connection() const
{
	return _pConnection;
}


const std::shared_ptr<HTTPReactorServer::ConnectionState>& HTTPReactorServer::RequestNotification::state() const
{
	return _pState;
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
	const int handlerThreads = _pParams->getHandlerThreads();
	if (handlerThreads > 0)
	{
		_pCenter = std::make_unique<AsyncNotificationCenter>(AsyncNotificationCenter::AsyncMode::NOTIFY,
			static_cast<std::size_t>(handlerThreads), AsyncNotificationCenter::DispatchMode::PARALLEL);
		_pCenter->addNObserver(*this, &HTTPReactorServer::onRequest);
	}
	setUpAcceptedConnections();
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


void HTTPReactorServer::onMessage(const TcpReactorConnectionPtr& conn, const std::shared_ptr<ConnectionState>& pState)
{
	try
	{
		const std::shared_ptr<HTTPRequestFraming> pFraming(pState, &pState->framing);
		if (_pCenter != nullptr)
		{
			auto pSession = std::make_unique<HTTPReactorServerSession>(*conn, pFraming, _pParams);
			if (!pSession->checkRequestComplete())
			{
				setRequestTimeout(*conn, *pState);
				return;
			}
			const int maxQueued = _pParams->getMaxQueuedRequests();
			if (maxQueued > 0 && queuedRequests() >= maxQueued)
			{
				refuseRequest(conn, *pSession);
				return;
			}
			conn->holdBuffer();
			_pCenter->postNotification(Poco::makeAuto<RequestNotification>(conn, pState, std::move(pSession)));
			return;
		}
		// Every complete request in the buffer: the socket is not reported
		// as readable again for data that was already read.
		while (!conn->buffer().empty())
		{
			// One response at a time keeps the order and bounds the kept output;
			// nothing of the next request is parsed meanwhile.
			if (conn->hasPendingOutput())
			{
				conn->suspendUntilWritable();
				return;
			}
			HTTPReactorServerSession session(*conn, pFraming, _pParams);
			if (!session.checkRequestComplete()) break;
			if (!handleRequest(conn, session, *pState)) return;
		}
		setRequestTimeout(*conn, *pState);
	}
	catch (...)
	{
		conn->closeAfterException(std::current_exception());
	}
}


void HTTPReactorServer::refuseRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session)
{
	// The send must not hold the reactor thread.
	if (!pConnection->socket().poll(Poco::Timespan(0), Socket::SELECT_WRITE))
	{
		pConnection->handleClose();
		return;
	}
	sendErrorResponse(session, HTTPResponse::HTTP_SERVICE_UNAVAILABLE);
	if (session.networkException() != nullptr) session.networkException()->rethrow();
	pConnection->closeAfterResponse();
}


void HTTPReactorServer::onRequest(const AutoPtr<RequestNotification>& pNf)
{
	AutoPtr<RequestNotification> pRequest = pNf; // takeSession() is not const
	const TcpReactorConnectionPtr& pConnection = pRequest->connection();
	const std::shared_ptr<ConnectionState>& pState = pRequest->state();
	try
	{
		HandlerSocket handlerSocket(_serverStopped, pConnection->socket());
		if (_stopped) return;
		std::unique_ptr<HTTPReactorServerSession> pSession = pRequest->takeSession();
		if (!handleRequest(pConnection, *pSession, *pState)) return;
		// This thread still holds the buffer.
		do
		{
			if (_stopped) return;
			if (pSession->checkRequestComplete())
			{
				_pCenter->postNotification(Poco::makeAuto<RequestNotification>(pConnection, pState, std::move(pSession)));
				return;
			}
			setRequestTimeout(*pConnection, *pState);
		}
		while (pConnection->appendReceivedOrRelease());
	}
	catch (...)
	{
		// Can be a consequence of stop().
		if (_stopped)
			pConnection->handleClose();
		else
			pConnection->closeAfterException(std::current_exception());
	}
}


void HTTPReactorServer::setRequestTimeout(TCPReactorServerConnection& connection, ConnectionState& state) const
{
	const bool idle = connection.buffer().empty();
	if (idle && state.requests > 0)
	{
		connection.setInputTimeout(_pParams->getKeepAliveTimeout());
		return;
	}
	Poco::Timespan limit = _pParams->getTimeout();
	if (limit == 0) limit = Poco::Timespan(-1);
	const Poco::Timespan headerTimeout = _pParams->getRequestHeaderTimeout();
	if (!idle && headerTimeout > 0 && !state.framing.headerComplete())
	{
		if (!state.requestStart.has_value()) state.requestStart.emplace();
		const Poco::Timespan left = std::max(headerTimeout - state.requestStart->elapsed(), Poco::Timespan(0));
		if (limit < 0 || left < limit) limit = left;
	}
	connection.setInputTimeout(limit);
}


bool HTTPReactorServer::handleRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session, ConnectionState& state)
{
	++state.requests;
	state.requestStart.reset();
	bool requestRead = false;
	try
	{
		session.checkFraming();
		HTTPServerResponseImpl response(session);
		HTTPServerRequestImpl request(response, session, _pParams);
		requestRead = true;

		Poco::Timestamp now;
		response.setDate(now);
		response.setVersion(request.getVersion());
		const bool upgradeRequested = _pCenter != nullptr && isWebSocketHandshake(request);
		const int maxRequests = _pParams->getMaxKeepAliveRequests();
		const bool keepAliveAllowed = !upgradeRequested && _pParams->getKeepAlive() && request.getKeepAlive() &&
			(maxRequests <= 0 || std::cmp_less(state.requests, maxRequests));
		response.setKeepAlive(keepAliveAllowed);
		std::string server = _pParams->getSoftwareVersion();
		if (!server.empty())
		{
			response.set("Server", server);
		}
		// With handler threads, the reactor thread could take the first frames of the WebSocket.
		if (upgradeRequested) pConnection->handleClose();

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
				// After a 101 the client no longer sends HTTP requests.
				session.setKeepAlive(keepAliveAllowed && response.getKeepAlive() &&
					response.getStatus() != HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
				session.popCompletedRequest();
			}
			else
			{
				sendErrorResponse(session, HTTPResponse::HTTP_NOT_IMPLEMENTED);
				session.popCompletedRequest();
			}
		}
		catch (...)
		{
			// The first failed send or read is the cause, not what a later call reported.
			const bool networkFailed = (session.networkException() != nullptr);
			if (!response.sent() && session.connected())
			{
				try
				{
					sendErrorResponse(session, HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
					session.popCompletedRequest();
				}
				catch (...)
				{
				}
			}
			if (networkFailed) session.networkException()->rethrow();
			throw;
		}
	}
	catch (const MessageException&)
	{
		// The inner catch responds to a request that was read.
		if (requestRead) throw;
		sendErrorResponse(session, HTTPResponse::HTTP_BAD_REQUEST);
	}
	// The block above ends before this check: the response stream writes the
	// rest of the body in its destructor, and that write can fail too. As for
	// an exception of the handler, kept output is sent before the connection
	// ends, unless a send failed.
	if (session.networkException() != nullptr) session.networkException()->rethrow();
	// The handler has taken the socket, as a WebSocket does.
	if (!session.connected())
	{
		pConnection->handleClose();
		return false;
	}
	if (!session.getKeepAlive())
	{
		pConnection->closeAfterResponse();
		return false;
	}
	return true;
}


void HTTPReactorServer::setUpAcceptedConnections()
{
	_tcpReactorServer.setAcceptCallback(
		[this](const TcpReactorConnectionPtr& conn)
		{
			// A request can arrive in several reads: the state lives as long as the buffer.
			const auto pState = std::make_shared<ConnectionState>();
			conn->setRecvMessageCallback(
				[this, pState](const TcpReactorConnectionPtr& pConnection)
				{
					onMessage(pConnection, pState);
				});
			setRequestTimeout(*conn, *pState);
			StreamSocket socket = conn->socket();
			if (_pParams->getSendTimeout().totalMicroseconds() == 0 && _pParams->getTimeout().totalMicroseconds() > 0)
			{
				socket.setSendTimeout(_pParams->getTimeout());
			}
			if (_pCenter == nullptr)
			{
				socket.setBlocking(false);
				// one read per event, as for a blocking socket
				conn->setMaxReadsPerEvent(1);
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

} // namespace Poco::Net

