#include "Poco/Net/HTTPReactorServerSession.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Bugcheck.h"
#include "Poco/FileStream.h"
#include "HTTPRequestFraming.h"
#include <algorithm>
#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace Poco::Net {


HTTPReactorServerSession::HTTPReactorServerSession(
	const StreamSocket& socket, std::string& buf, HTTPServerParams::Ptr pParams)
	: HTTPReactorServerSession(socket, buf, std::make_shared<HTTPRequestFraming>(), std::move(pParams))
{
}
/// Creates the HTTPReactorServerSession.

HTTPReactorServerSession::HTTPReactorServerSession(
	const StreamSocket& socket, std::string& buf, std::shared_ptr<HTTPRequestFraming> pFraming, HTTPServerParams::Ptr pParams)
	: HTTPSession(socket), _buf(buf), _pFraming(std::move(pFraming)), _realsocket(socket), _pParams(std::move(pParams))
	// Deliver the socket to HTTPSession's base too, so callers that
	// reach for HTTPSession::socket() / detachSocket() (notably the
	// WebSocket(req, rsp) upgrade constructor, which extracts the
	// underlying StreamSocket from the request) get a real socket
	// rather than the default-constructed empty one. The reactor
	// session still overrides read/write/get/peek to drive I/O
	// through _realsocket + the parsed-message buffer.
{
	poco_check_ptr (_pFraming);
}

HTTPReactorServerSession::HTTPReactorServerSession(
	TCPReactorServerConnection& connection, std::shared_ptr<HTTPRequestFraming> pFraming, HTTPServerParams::Ptr pParams)
	: HTTPReactorServerSession(connection.socket(), connection.buffer(), std::move(pFraming), std::move(pParams))
{
	_pConnection = &connection;
}

HTTPReactorServerSession::~HTTPReactorServerSession()
{
	if (_complete > 0)
	{
		popCompletedRequest();
	}
	// Clear HTTPSession::_socket before the base destructor's close()
	// would otherwise tear down the per-keep-alive-connection fd. The
	// fd stays alive because _realsocket still holds a ref to the impl.
	static_cast<void>(HTTPSession::detachSocket());
};
/// Destroys the HTTPReactorServerSession.

SocketAddress HTTPReactorServerSession::clientAddress()
{
	if (_pConnection != nullptr) return _pConnection->peerAddress();
	return _realsocket.peerAddress();
}

SocketAddress HTTPReactorServerSession::serverAddress()
{
	if (_pConnection != nullptr) return _pConnection->address();
	return _realsocket.address();
}

StreamSocket HTTPReactorServerSession::detachSocket()
{
	// After an earlier call the socket belongs to that caller.
	if (_pConnection != nullptr && connected())
	{
		_pConnection->detach();
		_realsocket.setReceiveTimeout(_pParams->getTimeout());
	}
	return HTTPSession::detachSocket();
}

bool HTTPReactorServerSession::checkRequestComplete()
{
	try
	{
		const std::optional<std::size_t> end = _pFraming->findEnd(_buf);
		if (!end.has_value()) return false;
		_complete = *end;
	}
	catch (const MessageException&)
	{
		_pMalformed = std::current_exception();
	}
	return true;
}


void HTTPReactorServerSession::checkFraming() const
{
	if (_pMalformed != nullptr) std::rethrow_exception(_pMalformed);
}


void HTTPReactorServerSession::popCompletedRequest()
{
	_buf.erase(0, _complete);
	_pFraming->reset();
	_complete = 0;
	_idx = 0;
}

int HTTPReactorServerSession::get()
{
	if (_idx < _complete)
	{
		return static_cast<unsigned char>(_buf[_idx++]);
	} else
	{
		return std::char_traits<char>::eof();
	}
}

int HTTPReactorServerSession::peek()
{
	if (_idx < _complete)
	{

		return static_cast<unsigned char>(_buf[_idx]);
	} else
	{

		return std::char_traits<char>::eof();
	}
}

int HTTPReactorServerSession::read(char* buffer, std::streamsize length)
{
	if (_idx < _complete)
	{
		const std::size_t n = std::min(static_cast<std::size_t>(length), _complete - _idx);
		std::memcpy(buffer, _buf.data() + _idx, n);
		_idx += n;
		return static_cast<int>(n);
	}
	return 0;
}

int HTTPReactorServerSession::write(const char* buffer, std::streamsize length)
{
	try
	{
		if (_pConnection == nullptr) return _realsocket.sendBytes(buffer, static_cast<int>(length));
		const std::string_view data(buffer, static_cast<std::size_t>(length));
		_pConnection->waitForOutputSpace(data.size());
		_pConnection->send(data);
		return static_cast<int>(length);
	}
	catch (...)
	{
		recordFailure();
		throw;
	}
}


std::streamsize HTTPReactorServerSession::sendFile(std::unique_ptr<Poco::FileInputStream> pFile, const std::string& path, std::streamsize count)
{
	if (_pConnection == nullptr) return HTTPSession::sendFile(std::move(pFile), path, count);
	try
	{
		return _pConnection->sendFile(std::move(pFile), path, count);
	}
	catch (...)
	{
		recordFailure();
		throw;
	}
}


void HTTPReactorServerSession::recordFailure()
{
	// A failure already recorded is the cause; a later send only reports that one failed.
	if (networkException() != nullptr) return;
	try
	{
		throw;
	}
	catch (const Poco::Exception& exc)
	{
		setException(exc);
	}
	catch (...)
	{
		// for example std::bad_alloc while output is kept
		setException(NetException("send failed"));
	}
}


void HTTPReactorServerSession::shutdownSend()
{
	// Not connected: an upgrade has taken the socket from the connection, or the handler has closed it.
	if (_pConnection != nullptr && connected())
	{
		// read by the server after the response, also if a handler set keep-alive again
		setKeepAlive(false);
		_pConnection->closeAfterResponse();
	}
	else
	{
		HTTPSession::shutdownSend();
	}
}

} // namespace Poco::Net

