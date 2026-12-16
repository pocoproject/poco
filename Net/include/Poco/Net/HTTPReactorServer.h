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
	/// In this mode a request is handled only while the socket of its connection
	/// can take more output. Otherwise the connection keeps reading, and its
	/// requests are handled in order once the socket is writable again.
	/// What a client sends meanwhile is buffered up to the maximum pending
	/// request size (TCPServerParams::setMaxPendingRequestSize()). A client
	/// that closes or resets the connection meanwhile gets no responses to
	/// the requests not yet handled.
	///
	/// Each send waits at most for the send timeout of the parameters
	/// (TCPServerParams::setSendTimeout()) or, if that is 0, for
	/// HTTPServerParams::getTimeout(); a send that times out closes the
	/// connection. A connection taken over by a protocol upgrade keeps this
	/// send timeout, as with HTTPServer.
	///
	/// A response larger than the free space of the send buffer still holds
	/// the reactor thread until the client has read enough of it. The send
	/// timeout ends only a send that makes no progress: a client that reads
	/// a little within every timeout holds the reactor thread for as long as
	/// the response lasts, as can a chunked or streamed response. Where
	/// POCO_BROKEN_TIMEOUTS is defined, the send timeout does not end a
	/// blocking send.
	///
	/// With handler threads (HTTPServerParams::setHandlerThreads()) the request
	/// handlers run in a pool of threads instead. The requests of a connection
	/// are handled one after the other, in order. Then:
	///   - The request handler factory is called from several threads.
	///   - One pool serves all connections: a handler that runs long, such as
	///     one that serves a WebSocket, holds its thread, and when every thread
	///     is held, the other requests wait. Their number has no limit, see
	///     queuedRequests(), and a waiting request keeps its socket open, also
	///     after the client has left.
	///   - A client that does not read a response, or reads it slowly, holds a
	///     handler thread. stop() ends that.
	///   - What a client sends while its request is handled is buffered up to
	///     the maximum pending request size.
	///   - A handler can take over the socket only through a WebSocket upgrade. A
	///     refused upgrade ends the connection.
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
		/// Must not be called from a request handler.

	int port() const { return _tcpReactorServer.port(); }

	[[nodiscard]] int queuedRequests() const;
		/// Returns the number of requests that wait for a handler thread.

	void onMessage(const TcpReactorConnectionPtr& conn);
		/// The receive callback of every connection. Handles every complete
		/// request in the buffer of the connection, in order, up to a protocol
		/// upgrade. It stops at a request when the socket cannot take more
		/// output now; that request is handled once the socket is writable.
		/// With handler threads, it passes the first request and the buffer
		/// to one of them instead.
		///
		/// After a response that ends the connection, because the request,
		/// the response or the server parameters do not keep it alive, no
		/// further request is handled: the connection ends through
		/// TCPReactorServerConnection::closeAfterResponse(). An exception
		/// of the handler factory or the handler closes the connection at
		/// once, after the error response if one is sent.

	[[noreturn]] void onError(const Poco::Exception& ex);
		/// Rethrows ex preserving its dynamic type, so callers up the stack can
		/// classify the failure. Called in the receive callback, so this
		/// propagates into TCPReactorServerConnection::onRead() or onWritable().

	void sendErrorResponse(HTTPSession& session, HTTPResponse::HTTPStatus status);

private:
	void setDefaultSendTimeout();
		/// Sets the accept callback, which gives an accepted connection
		/// HTTPServerParams::getTimeout() as send timeout if the parameters
		/// set no send timeout.

	[[nodiscard]] bool handleRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session);
		/// Creates the handler for the complete request of session, calls it and
		/// sends the response. Returns true if the connection can take a further
		/// request; false if it was closed, ends after the response, or was
		/// taken over by a protocol upgrade.
		///
		/// Exceptions go to the caller. For a Poco::Exception of the handler
		/// factory or the handler, an error response is sent first if nothing
		/// was sent yet.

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
