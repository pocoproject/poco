#ifndef Net_HTTPReactorServer_INCLUDED
#define Net_HTTPReactorServer_INCLUDED

#include "Poco/Logger.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPReactorServer.h"
namespace Poco::Net {


class HTTPReactorServerSession;


class Net_API HTTPReactorServer
{
public:
	HTTPReactorServer(int port, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory);
		/// Listens on the wildcard address on the given port.
		///
		/// Throws an InvalidArgumentException if pParams is null or enables
		/// non-blocking connections (see TCPServerParams::setNonBlocking()).

	HTTPReactorServer(const SocketAddress& address, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory);
		/// Listens on a specific (host, port) so deployments can bind to a
		/// single interface (e.g. SocketAddress("127.0.0.1", 9800) for a
		/// localhost-only service).
		///
		/// Throws an InvalidArgumentException if pParams is null or enables
		/// non-blocking connections (see TCPServerParams::setNonBlocking()).

	~HTTPReactorServer();
	void start();
	void stop();
	int port() const { return _tcpReactorServer.port(); }
	void onMessage(const TcpReactorConnectionPtr& conn);
		/// The receive callback of every connection. Handles every complete
		/// request in the buffer of the connection, in order, up to a protocol
		/// upgrade.
		///
		/// After a response that ends the connection, because the request,
		/// the response or the server parameters do not keep it alive, no
		/// further request is handled: the connection ends through
		/// TCPReactorServerConnection::closeAfterResponse(). An exception
		/// of the handler factory or the handler closes the connection at
		/// once, after the error response if one is sent.

	[[noreturn]] void onError(const Poco::Exception& ex);
		/// Rethrows ex preserving its dynamic type, so callers up the stack can
		/// classify the failure. Handlers run inline on the reactor worker
		/// thread, so this propagates into TCPReactorServerConnection::onRead.

	void sendErrorResponse(HTTPSession& session, HTTPResponse::HTTPStatus status);

private:
	[[nodiscard]] bool handleRequest(const TcpReactorConnectionPtr& pConnection, HTTPReactorServerSession& session);
		/// Creates the handler for the complete request of session, calls it and
		/// sends the response. Returns true if the connection can take a further
		/// request; false if it was closed, ends after the response, or was
		/// taken over by a protocol upgrade.
		///
		/// Exceptions go to the caller. For a Poco::Exception of the handler
		/// factory or the handler, an error response is sent first if nothing
		/// was sent yet.

	TCPReactorServer               _tcpReactorServer;
	HTTPServerParams::Ptr          _pParams;
	HTTPRequestHandlerFactory::Ptr _pFactory;
};

} // namespace Poco::Net

#endif // Net_HTTPReactorServer_INCLUDED
