#ifndef Net_HTTPReactorServerSession_INCLUDED
#define Net_HTTPReactorServerSession_INCLUDED
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include <cstddef>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
namespace Poco::Net {


class HTTPRequestFraming;
class TCPReactorServerConnection;


class Net_API HTTPReactorServerSession : public HTTPSession
/// This class handles the server side of a
/// HTTP session. It is used internally by
/// HTTPReactorServer.
{
public:
	HTTPReactorServerSession(const StreamSocket& socket, std::string& buf, HTTPServerParams::Ptr pParams);
	/// Creates the HTTPReactorServerSession.

	HTTPReactorServerSession(TCPReactorServerConnection& connection, std::shared_ptr<HTTPRequestFraming> pFraming, HTTPServerParams::Ptr pParams);
		/// Creates the HTTPReactorServerSession for the socket and the buffer
		/// of the connection. The addresses are taken from the connection.
		///
		/// pFraming must not be null. It keeps the position in the buffer of
		/// the connection between the sessions of an incomplete request.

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
		/// Returns true if the buffer holds a complete request, or one with
		/// malformed framing, see checkFraming(). Can be called again after data
		/// was appended to the buffer, but not after a malformed request. The
		/// data that was checked must not change until popCompletedRequest().

	void checkFraming() const;
		/// Throws the MessageException of a malformed request that
		/// checkRequestComplete() has found.

	void popCompletedRequest();
		/// Removes the complete request from the buffer. The next check starts
		/// with the request behind it.

private:
	HTTPReactorServerSession(const StreamSocket& socket, std::string& buf, std::shared_ptr<HTTPRequestFraming> pFraming, HTTPServerParams::Ptr pParams);

	[[nodiscard]] int get() override;

	[[nodiscard]] int peek() override;

	int read(char* buffer, std::streamsize length) override;

	int write(const char* buffer, std::streamsize length) override;

	[[nodiscard]] std::streamsize sendFile(std::unique_ptr<Poco::FileInputStream> pFile, const std::string& path, std::streamsize count) override;

	void shutdownSend() override;
		/// With a connection, and while the session still has its socket, ends
		/// the connection after the response and its kept output, and no further
		/// request of the connection is handled.

	void recordFailure();
		/// Records the exception being handled as the network exception,
		/// unless one is recorded already. Call it in a catch block only.

private:
	std::string&   _buf;
	std::shared_ptr<HTTPRequestFraming> _pFraming;
	std::size_t    _idx{0};
	std::size_t    _complete{0};
	std::exception_ptr _pMalformed;
	StreamSocket   _realsocket;
	TCPReactorServerConnection* _pConnection{nullptr};
	HTTPServerParams::Ptr _pParams;
};

} // namespace Poco::Net

#endif // Net_HTTPReactorServerSession_INCLUDED

