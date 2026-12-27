#ifndef Net_TCPReactorServer_INCLUDED
#define Net_TCPReactorServer_INCLUDED

#include "Poco/Net/Net.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPReactorAcceptor.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/ThreadPool.h"
#include <atomic>
#include <vector>

namespace Poco::Net {

class Net_API TCPReactorServer
	/// This class implements a TCP server using the Reactor pattern.
	/// It uses a SocketReactor to handle incoming connections and
	/// dispatches them to TCPReactorServerConnection objects.
	///
	/// The TCPReactorServer is designed to be used with a SocketReactor
	/// and a TCPReactorAcceptor. The SocketReactor handles the event
	/// loop, while the TCPReactorAcceptor accepts incoming connections
	/// and creates TCPReactorServerConnection objects to handle them.
{
public:
	TCPReactorServer(int port, TCPServerParams::Ptr pParams);
		/// Binds the listening sockets to the wildcard address on the
		/// given port (e.g. 0.0.0.0:port for IPv4).

	TCPReactorServer(const SocketAddress& address, TCPServerParams::Ptr pParams);
		/// Binds the listening sockets to the given address (host + port).
		/// Use this overload when the server should listen only on a
		/// specific interface — e.g. SocketAddress("127.0.0.1", 9800)
		/// for a localhost-only service.

	TCPReactorServer(const ServerSocket& socket, TCPServerParams::Ptr pParams);
		/// Serves the given socket, which must be bound and listening,
		/// with a single acceptor, whatever number of acceptors the
		/// parameters name.
		///
		/// With a SecureServerSocket the server speaks TLS. Its connections
		/// should then be non-blocking, see TCPServerParams::setNonBlocking().

	~TCPReactorServer();

	void start();
		/// Starts the TCPReactorServer.
		/// The server will listen for incoming connections
		/// on the given port.

	void stop();
		/// Stops the reactors and ends the connections. Kept output is
		/// discarded: such a connection is reset if closeAfterResponse() was
		/// called for it or a send failed, otherwise closed gracefully. A thread
		/// that holds the buffer of a connection
		/// (TCPReactorServerConnection::holdBuffer()) must have finished before
		/// the server is destroyed.

	[[nodiscard]] int port() const { return _port; }

	void setRecvMessageCallback(const RecvMessageCallback& cb);

	void setCloseCallback(const CloseCallback& cb);
		/// Sets the callback that every connection calls once when it
		/// closes (see TCPReactorServerConnection::setCloseCallback()).
		/// Must be called before start().

	void setAcceptCallback(const AcceptCallback& cb);
		/// Sets the callback that is asked, on the thread of the reactor
		/// that accepted it, whether a connection that has just been
		/// accepted is taken. A connection that it declines is closed at
		/// once and never served. The callback can set limits and callbacks
		/// of the connection, which replace those of the server; it must not
		/// call send() or sendFile() on a non-blocking connection. Must be
		/// called before start().

	void setTimeoutCallback(const TimeoutCallback& cb);
		/// Sets the callback that is called, on the thread of the reactor
		/// of a server socket, whenever a poll of that reactor has found
		/// nothing to do: every poll timeout while there is no traffic on
		/// the connections it serves. Must be called before start().

private:
	ThreadPool                                       _threadPool;
	std::vector<SocketReactor>                       _reactors;
	std::vector<std::shared_ptr<TCPReactorAcceptor>> _acceptors;
	std::vector<ServerSocket>                        _sockets;
	TCPServerParams::Ptr                             _pParams;
	int                                              _port;
	std::atomic<bool>                                _stopped;
};

} // namespace Poco::Net

#endif // Net_TCPReactorServer_INCLUDED

