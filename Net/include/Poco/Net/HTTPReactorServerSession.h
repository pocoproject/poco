#ifndef Net_HTTPReactorServerSession_INCLUDED
#define Net_HTTPReactorServerSession_INCLUDED
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include <cstring>
#include <memory>
#include <string>
namespace Poco::Net {


class TCPReactorServerConnection;


class Net_API HTTPReactorServerSession : public HTTPSession
/// This class handles the server side of a
/// HTTP session. It is used internally by
/// HTTPReactorServer.
{
public:
	HTTPReactorServerSession(const StreamSocket& socket, std::string& buf, HTTPServerParams::Ptr pParams);
	/// Creates the HTTPReactorServerSession.

	HTTPReactorServerSession(TCPReactorServerConnection& connection, HTTPServerParams::Ptr pParams);
		/// Creates the HTTPReactorServerSession for the socket and the buffer
		/// of the connection. The addresses are taken from the connection.

	~HTTPReactorServerSession() override;
	/// Destroys the HTTPReactorServerSession.

	[[nodiscard]] SocketAddress clientAddress() override;
		/// Returns the client's address.

	[[nodiscard]] SocketAddress serverAddress() override;
		/// Returns the server's address.

	[[nodiscard]] StreamSocket detachSocket() override;
		/// Detaches the socket from the session and from the connection
		/// (TCPReactorServerConnection::detach()), and sets HTTPServerParams::getTimeout()
		/// as its receive timeout.

	[[nodiscard]] bool checkRequestComplete();

	void popCompletedRequest();

private:
	[[nodiscard]] int get() override;

	[[nodiscard]] int peek() override;

	int read(char* buffer, std::streamsize length) override;

	int write(const char* buffer, std::streamsize length) override;

	[[nodiscard]] std::streamsize sendFile(std::unique_ptr<Poco::FileInputStream> pFile, const std::string& path, std::streamsize count) override;

	void shutdownSend() override;
		/// With a connection, and while the session still has its socket, ends
		/// the connection after the response and its kept output, and no further
		/// request of the connection is handled.

	[[nodiscard]] bool parseHeaders(std::size_t pos, std::size_t& bodyStart, std::size_t& contentLength, bool& isChunked);

	[[nodiscard]] bool parseChunkSize(std::size_t& pos, std::size_t& chunkSize, int&);

	void recordFailure();
		/// Records the exception being handled as the network exception,
		/// unless one is recorded already. Call it in a catch block only.

private:
	std::string&   _buf;
	char*          _pcur{nullptr};
	char*          _pend{nullptr};
	int            _idx{0};
	int            _complete{0};
	StreamSocket   _realsocket;
	TCPReactorServerConnection* _pConnection{nullptr};
	HTTPServerParams::Ptr _pParams;
};

} // namespace Poco::Net

#endif // Net_HTTPReactorServerSession_INCLUDED

