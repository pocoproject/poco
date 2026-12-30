#ifndef Net_HTTPReactorServer_INCLUDED
#define Net_HTTPReactorServer_INCLUDED

#include "Poco/AutoPtr.h"
#include "Poco/BasicEvent.h"
#include "Poco/Logger.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPReactorServer.h"
#include <atomic>
#include <memory>


namespace Poco {

class AsyncNotificationCenter;

} // namespace Poco


namespace Poco::Net {


class HTTPReactorServerSession;


class Net_API HTTPReactorServer
	/// An HTTP server built on TCPReactorServer. The request handlers run
	/// in the thread of the reactor that serves the connection, and every
	/// connection of that reactor waits while a handler runs.
	///
	/// In this mode the sockets of the connections are non-blocking: what a
	/// socket does not take of a response is kept and sent when the socket is
	/// writable. The next request of a connection is handled once that output
	/// is sent; the connection keeps reading meanwhile. What a client sends
	/// meanwhile is buffered up to the maximum pending request size
	/// (TCPServerParams::setMaxPendingRequestSize()). A client that resets the
	/// connection meanwhile gets no responses to the requests not yet handled;
	/// after a client has closed its sending side, they are answered.
	///
	/// A response holds the reactor thread only while it would keep more than
	/// the maximum pending output size (TCPServerParams::setMaxPendingOutputSize());
	/// handlers that generate larger responses belong on handler threads. So do
	/// handlers that stream output over time: while output is kept, what they
	/// write may be sent only after 64 KB more or when the handler returns.
	/// Files are read on the reactor thread, which waits when a read misses the
	/// page cache. HTTPServerResponse::sendFile() can return before the file is
	/// sent: the file stays open until then, must not be changed, and cannot be
	/// removed on Windows. request.socket() is non-blocking: a direct write can
	/// send less than it was given and overtakes kept output.
	///
	/// A handler must not close request.socket(): what is not yet sent of the
	/// response is lost. HTTPServerResponse::setKeepAlive(false) closes it after the
	/// response.
	///
	/// A WebSocket, or HTTPServerRequestImpl::detachSocket(), takes the socket out
	/// of the reactor: kept output is sent first, and the socket becomes blocking,
	/// keeps the send timeout and gets HTTPServerParams::getTimeout() as its receive
	/// timeout, as with HTTPServer. A WebSocket holds the reactor thread while its
	/// handler runs.
	///
	/// A connection is closed when a send, or its kept output, makes no progress
	/// for the send timeout (TCPServerParams::setSendTimeout() or, if that is 0,
	/// HTTPServerParams::getTimeout()). A client that reads a little within every
	/// timeout holds a waiting send for as long as the response lasts, as can a
	/// chunked or streamed response. The send timeout does not end a blocking send
	/// where POCO_BROKEN_TIMEOUTS is defined.
	///
	/// A connection is closed after HTTPServerParams::getTimeout() without data
	/// before its first request or within a request, and after the keep-alive
	/// timeout between two requests. The request header timeout limits the time
	/// from the first data of a request to the end of its header. 0 sets no limit,
	/// but a keep-alive timeout of 0 closes the connection unless the next request
	/// is there. A connection ends after the maximum number of keep-alive requests.
	///
	/// A handler is called when the whole request is received: a client that waits
	/// for 100 Continue before it sends the body gets none.
	///
	/// The maximum number of queued connections, the thread idle time and the
	/// thread priority of the parameters have no effect.
	///
	/// With handler threads (HTTPServerParams::setHandlerThreads()) the request
	/// handlers run in a pool of threads instead. The requests of a connection
	/// are handled one after the other, in order. Then:
	///   - The request handler factory is called from several threads.
	///   - One pool serves all connections: a handler that runs long, such as
	///     one that serves a WebSocket, holds its thread, and when every thread
	///     is held, the other requests wait, see queuedRequests(), and a waiting
	///     request keeps its socket open, also after the client has left.
	///     HTTPServerParams::setMaxQueuedRequests() limits their number. A refused
	///     client that does not read may get no answer. Whether a request received
	///     while the previous one of its connection is handled can be refused is
	///     not specified.
	///   - A client that does not read a response, or reads it slowly, holds a
	///     handler thread. stop() ends that.
	///   - What a client sends while its request is handled is buffered up to
	///     the maximum pending request size.
	///   - A handler can take over the socket only through a WebSocket upgrade. A
	///     refused upgrade ends the connection; a client that has sent more behind
	///     its request can lose the end of a large response.
	///   - Whether request.socket() is blocking is not specified: write through
	///     the response.
	///   - Whether the file is sent when HTTPServerResponse::sendFile() returns, and
	///     which thread reads it, is not specified: treat the file as without
	///     handler threads.
{
public:
	HTTPReactorServer(int port, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory);
		/// Listens on the wildcard address on the given port.
		///
		/// Throws an InvalidArgumentException if pParams is null or enables
		/// non-blocking connections (see TCPServerParams::setNonBlocking()), and a
		/// NotImplementedException for handler threads where PollSet uses select().

	HTTPReactorServer(const SocketAddress& address, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory);
		/// Listens on a specific (host, port) so deployments can bind to a
		/// single interface (e.g. SocketAddress("127.0.0.1", 9800) for a
		/// localhost-only service).
		///
		/// Throws an InvalidArgumentException if pParams is null or enables
		/// non-blocking connections (see TCPServerParams::setNonBlocking()), and a
		/// NotImplementedException for handler threads where PollSet uses select().

	~HTTPReactorServer();
		/// Calls stop().

	void start();
	void stop();
		/// Ends the connections and waits for the request handlers. The requests in
		/// handler threads lose their connection, and the waiting ones are dropped.
		/// Without handler threads, kept output is discarded, as
		/// TCPReactorServer::stop() describes, and a handler that waits in a send
		/// is waited for.
		/// Must not be called from a request handler.

	[[nodiscard]] int port() const { return _tcpReactorServer.port(); }

	[[nodiscard]] int queuedRequests() const;
		/// Returns the number of requests that wait for a handler thread, see
		/// HTTPServerParams::setMaxQueuedRequests(). Refused requests are not logged.

	void sendErrorResponse(HTTPSession& session, HTTPResponse::HTTPStatus status);

private:
	struct ConnectionState;
		/// What the server keeps for a connection between its requests. Used by the
		/// thread that uses the buffer of the connection.

	void setUpAcceptedConnections();
		/// Sets the accept callback, which gives an accepted connection its
		/// receive callback and the time limit for its first request. If the
		/// parameters set no send timeout, it also sets HTTPServerParams::getTimeout()
		/// as send timeout. Without handler threads, it makes the socket
		/// non-blocking, with one read per readable event.

	void onMessage(const TcpReactorConnectionPtr& conn, const std::shared_ptr<ConnectionState>& pState);
		/// The receive callback of every connection. Handles every complete
		/// request in the buffer of the connection, in order, up to a WebSocket
		/// upgrade. While output of a response is kept, the next request
		/// waits until that output is sent. With handler threads, it passes
		/// the first request and the buffer to one of them instead, or refuses
		/// the request if too many wait.
		///
		/// After a response that ends the connection, because the request,
		/// the response or the server parameters do not keep it alive, no
		/// further request is handled: the connection ends through
		/// TCPReactorServerConnection::closeAfterResponse(). An exception
		/// of the handler factory or the handler ends the connection through
		/// TCPReactorServerConnection::closeAfterException(), after the error
		/// response if one is sent.

	void refuseRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session);
		/// Answers a request with 503 and ends the connection. Closes it without
		/// an answer if the client does not read.

	void setRequestTimeout(TCPReactorServerConnection& connection, ConnectionState& state) const;
		/// Sets the time that the connection waits for the next request, or for the
		/// rest of the one in its buffer.

	[[nodiscard]] bool handleRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session, ConnectionState& state);
		/// Creates the handler for the complete request of session, calls it and
		/// sends the response. Returns true if the connection can take a further
		/// request; false if it was closed, ends after the response, or the
		/// handler has taken the socket, as a WebSocket upgrade does. A request
		/// that cannot be read is answered with 400. That response and one with
		/// status 101 end the connection.
		///
		/// Exceptions go to the caller. For an exception of the handler
		/// factory or the handler, a 500 is sent first if nothing
		/// was sent yet. An error that the session recorded while the request
		/// was read or the response written is thrown in its place, and also
		/// after a response without an exception.

	class RequestNotification;
		/// A request that waits for a handler thread.

	void onRequest(const AutoPtr<RequestNotification>& pNf);
		/// Handles a request in a handler thread.

	TCPReactorServer               _tcpReactorServer;
	HTTPServerParams::Ptr          _pParams;
	HTTPRequestHandlerFactory::Ptr _pFactory;
	std::atomic<bool>              _stopped {false};
	Poco::BasicEvent<void>         _serverStopped;
		/// Ends the waits of the request handlers on their sockets.
	std::unique_ptr<Poco::AsyncNotificationCenter> _pCenter;
		/// Null without handler threads.
};

} // namespace Poco::Net

#endif // Net_HTTPReactorServer_INCLUDED
