//
// WebSocketImpl.cpp
//
// Library: Net
// Package: WebSocket
// Module:  WebSocketImpl
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/WebSocketImpl.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/WebSocket.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Buffer.h"
#include "Poco/BinaryWriter.h"
#include "Poco/BinaryReader.h"
#include "Poco/MemoryStream.h"
#include "Poco/Format.h"
#include "Poco/RandomStream.h"
#include <limits>
#include <cstring>


namespace Poco::Net {


WebSocketImpl::WebSocketImpl(StreamSocketImpl* pStreamSocketImpl, HTTPSession& session, bool mustMaskPayload):
	StreamSocketImpl(pStreamSocketImpl->sockfd()),
	_pStreamSocketImpl(pStreamSocketImpl),
	_maxPayloadSize(std::numeric_limits<int>::max()),
	_buffer(0),
	_bufferOffset(0),
	_mustMaskPayload(mustMaskPayload),
	_allowedRSV(0),
	_peerClosed(false)
{
	poco_check_ptr(pStreamSocketImpl);
	_pStreamSocketImpl->duplicate();
	session.drainBuffer(_buffer);
	// Enable TCP_NODELAY to prevent delays caused by Nagle's algorithm
	// for small WebSocket frames. Skip for Unix domain sockets.
	try
	{
#if defined(POCO_HAS_UNIX_SOCKET)
		if (_pStreamSocketImpl->address().family() != SocketAddress::UNIX_LOCAL)
#endif
			_pStreamSocketImpl->setNoDelay(true);
	}
	catch (NetException&)
	{
		// Ignore - socket errors (e.g., not connected or doesn't support TCP options)
	}
	catch (Poco::Exception&)
	{
		// Ignore - other configuration errors (IOException, InvalidArgumentException, etc.)
	}
}


WebSocketImpl::~WebSocketImpl()
{
	try
	{
		_pStreamSocketImpl->release();
		reset();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


int WebSocketImpl::sendBytes(const void* buffer, int length, int flags)
{
	if (_sendState.remainingPayloadLength > 0)
	{
		if (length != _sendState.length)
		{
			throw InvalidArgumentException("Pending send buffer length mismatch");
		}
		int sent = _pStreamSocketImpl->sendBytes(_sendState.payload.begin() + _sendState.remainingPayloadOffset, _sendState.remainingPayloadLength);
		if (sent >= 0)
		{
			if (sent < _sendState.remainingPayloadLength)
			{
				_sendState.remainingPayloadOffset += sent;
				_sendState.remainingPayloadLength -= sent;
				return -1;
			}
			else 
			{
				_sendState.length = 0;
				_sendState.remainingPayloadOffset = 0;
				_sendState.remainingPayloadLength = 0;
				return length;
			}
		}
		else return -1;
	}

	Poco::Buffer<char>& frame(_sendState.payload);
	frame.resize(length + MAX_HEADER_LENGTH, false);
	Poco::MemoryOutputStream ostr(frame.begin(), frame.size());
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::NETWORK_BYTE_ORDER);

	if (flags == 0) flags = WebSocket::FRAME_BINARY;
	flags &= 0xff;
	writer << static_cast<Poco::UInt8>(flags);
	Poco::UInt8 lengthByte(0);
	if (_mustMaskPayload)
	{
		lengthByte |= FRAME_FLAG_MASK;
	}
	if (length < 126)
	{
		lengthByte |= static_cast<Poco::UInt8>(length);
		writer << lengthByte;
	}
	else if (length < 65536)
	{
		lengthByte |= 126;
		writer << lengthByte << static_cast<Poco::UInt16>(length);
	}
	else
	{
		lengthByte |= 127;
		writer << lengthByte << static_cast<Poco::UInt64>(length);
	}
	if (_mustMaskPayload)
	{
		// RFC 6455, section 5.3: the masking key comes from a strong source of
		// entropy, and the key of a frame does not let the peer predict the key
		// of a later one.
		char m[MASK_LENGTH];
		Poco::RandomBuf::fillFromSystem(m, sizeof(m));
		const char* b = reinterpret_cast<const char*>(buffer);
		writer.writeRaw(m, MASK_LENGTH);
		char* p = frame.begin() + ostr.charsWritten();
		for (int i = 0; i < length; i++)
		{
			p[i] = b[i] ^ m[i % MASK_LENGTH];
		}
	}
	else
	{
		std::memcpy(frame.begin() + ostr.charsWritten(), buffer, length);
	}

	int frameLength = length + static_cast<int>(ostr.charsWritten());
	int sent = _pStreamSocketImpl->sendBytes(frame.begin(), frameLength);
	if (sent >= 0)
	{
		if (sent < frameLength)
		{
			_sendState.length = length;
			_sendState.remainingPayloadOffset = sent;
			_sendState.remainingPayloadLength = frameLength - sent;
			return -1;
		}
		else 
		{
			_sendState.length = 0;
			_sendState.remainingPayloadOffset = 0;
			_sendState.remainingPayloadLength = 0;
			return length;
		}
	}
	else
	{
		_sendState.length = length;
		_sendState.remainingPayloadOffset = 0;
		_sendState.remainingPayloadLength = frameLength;
		return -1;
	}	
}


int WebSocketImpl::incompleteHeader(ReceiveState& receiveState)
{
	// The bytes seen so far do not make a complete header. Once the peer has
	// closed the connection the rest of that header can never arrive, so the
	// close is reported instead of asking the caller to peek again, which it
	// would otherwise do forever.
	//
	// Clearing the flags is not redundant with the reset at the top of
	// peekHeader(): two of the three places that come here run after the
	// flags have been taken from the header, and a return of 0 with flags
	// left set tells the caller it received an empty frame rather than a
	// closed connection.
	receiveState.frameFlags = 0;
	return _peerClosed ? 0 : -1;
}


int WebSocketImpl::peekHeader(ReceiveState& receiveState)
{
	char header[MAX_HEADER_LENGTH];
	
	receiveState.frameFlags = 0;
	receiveState.useMask = false;
	receiveState.headerLength = 0;
	receiveState.payloadLength = 0;
	receiveState.remainingPayloadLength = 0;

	// While bytes are buffered, the socket is asked for no more bytes than the
	// header needs: a blocking receive would wait for them, although a short
	// frame may be complete in the buffer. So the two bytes that give the length
	// of the header come first. An empty buffer is filled by one receive, which
	// returns the bytes that have arrived.
	const bool buffered = _bufferOffset < static_cast<int>(_buffer.size());
	int n = peekSomeBytes(header, buffered ? 2 : MAX_HEADER_LENGTH);
	if (n == 0)
		return 0;
	else if (n < 2)
		return incompleteHeader(receiveState);

	Poco::UInt8 flags = static_cast<Poco::UInt8>(header[0]);
	receiveState.frameFlags = flags;

	if ((flags & (WebSocket::FRAME_FLAG_RSV1 | WebSocket::FRAME_FLAG_RSV2 | WebSocket::FRAME_FLAG_RSV3) & ~_allowedRSV) != 0)
	{
		throw WebSocketException("Reserved bits (RSV) must be zero", WebSocket::WS_ERR_CORRUPT_FRAME);
	}

	Poco::UInt8 opcode = (flags & WebSocket::FRAME_OP_BITMASK);
	bool isControl = (opcode >= WebSocket::FRAME_OP_CLOSE);
	if ((!isControl && opcode > WebSocket::FRAME_OP_BINARY) || (isControl && opcode > WebSocket::FRAME_OP_PONG))
	{
		throw WebSocketException("Reserved or unknown opcode", WebSocket::WS_ERR_CORRUPT_FRAME);
	}

	if (isControl && ((flags & WebSocket::FRAME_FLAG_FIN) == 0))
	{
		throw WebSocketException("Control frames must not be fragmented", WebSocket::WS_ERR_CORRUPT_FRAME);
	}

	Poco::UInt8 lengthByte = static_cast<Poco::UInt8>(header[1]);
	receiveState.useMask = ((lengthByte & FRAME_FLAG_MASK) != 0);

	if (_mustMaskPayload && receiveState.useMask)
	{
		throw WebSocketException("Client received masked frame from server", WebSocket::WS_ERR_CORRUPT_FRAME);
	}
	else if (!_mustMaskPayload && !receiveState.useMask)
	{
		throw WebSocketException("Server received unmasked frame from client", WebSocket::WS_ERR_CORRUPT_FRAME);
	}

	lengthByte &= 0x7f;
	if (isControl && lengthByte > 125)
	{
		throw WebSocketException("Control frame payload must not exceed 125 bytes", WebSocket::WS_ERR_CORRUPT_FRAME);
	}
	auto peekAtLeast = [&](int length)
	{
		if (n < length) n = peekSomeBytes(header, length);
		return n >= length;
	};
	// The length is checked before the mask bytes are required, so that a frame
	// that is too big is rejected without waiting for them.
	const int maskOffset = (lengthByte == 127) ? 10 : (lengthByte == 126) ? 4 : 2;
	if (!peekAtLeast(maskOffset))
	{
		return incompleteHeader(receiveState);
	}
	if (lengthByte == 127)
	{
		Poco::MemoryInputStream istr(header + 2, 8);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::NETWORK_BYTE_ORDER);
		Poco::UInt64 l;
		reader >> l;
		if (l > static_cast<Poco::UInt64>(_maxPayloadSize)) throw WebSocketException("Payload too big", WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
		receiveState.payloadLength = static_cast<int>(l);
	}
	else if (lengthByte == 126)
	{
		Poco::MemoryInputStream istr(header + 2, 2);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::NETWORK_BYTE_ORDER);
		Poco::UInt16 l;
		reader >> l;
		if (l > _maxPayloadSize) throw WebSocketException("Payload too big", WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
		receiveState.payloadLength = static_cast<int>(l);
	}
	else
	{
		if (lengthByte > _maxPayloadSize) throw WebSocketException("Payload too big", WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
		receiveState.payloadLength = lengthByte;
	}

	const int headerLength = receiveState.useMask ? maskOffset + MASK_LENGTH : maskOffset;
	if (!peekAtLeast(headerLength))
	{
		return incompleteHeader(receiveState);
	}
	if (receiveState.useMask)
	{
		std::memcpy(receiveState.mask, header + maskOffset, MASK_LENGTH);
	}
	receiveState.headerLength = headerLength;

	receiveState.remainingPayloadLength = receiveState.payloadLength;

	return receiveState.payloadLength;
}


void WebSocketImpl::skipHeader(int headerLength)
{
	poco_assert_dbg (headerLength <= MAX_HEADER_LENGTH);

	if (headerLength > 0)
	{
		char header[MAX_HEADER_LENGTH];
		[[maybe_unused]] int n = receiveNBytes(header, headerLength);
		poco_assert_dbg (n == headerLength);
	}
}


void WebSocketImpl::setMaxPayloadSize(int maxPayloadSize)
{
	poco_assert (maxPayloadSize > 0);

	_maxPayloadSize = maxPayloadSize;
}


void WebSocketImpl::setAllowedRSVBits(int allowedRSV)
{
	_allowedRSV = allowedRSV & (WebSocket::FRAME_FLAG_RSV1 | WebSocket::FRAME_FLAG_RSV2 | WebSocket::FRAME_FLAG_RSV3);
}


int WebSocketImpl::receivePayload(char *buffer, int payloadLength, char mask[MASK_LENGTH], bool useMask, int maskOffset)
{
	int received = receiveNBytes(reinterpret_cast<char*>(buffer), payloadLength);
	if (received > 0 && useMask)
	{
		for (int i = 0; i < received; i++)
		{
			buffer[i] ^= mask[(i + maskOffset) % MASK_LENGTH];
		}
	}
	return received;
}


int WebSocketImpl::receiveBytes(void* buffer, int length, int)
{
	// A frame that a non-blocking receive has started is finished by the
	// non-blocking path also in blocking mode, because only that path keeps
	// the payload received so far.
	if (getBlocking() && _receiveState.remainingPayloadLength == 0)
	{
		Poco::Timespan recvTimeout = getReceiveTimeout();
		if (recvTimeout.totalMicroseconds() <= 0) recvTimeout = Poco::Timespan(5, 0);
		Poco::Timestamp tsStart;
		int payloadLength = -1;
		while (payloadLength < 0)
		{
			payloadLength = peekHeader(_receiveState);
			if ((payloadLength < 0) && tsStart.isElapsed(recvTimeout.totalMicroseconds()))
				throw Poco::TimeoutException("WebSocket: no complete frame header");
		}
		// The blocking path never leaves a partly received frame, so a
		// non-blocking receive that follows starts with a frame header.
		_receiveState.remainingPayloadLength = 0;
		if (payloadLength <= 0)
		{
			skipHeader(_receiveState.headerLength);
			return payloadLength;
		}
		else if (payloadLength > length)
		{
			throw WebSocketException(Poco::format("Insufficient buffer for payload size %d", payloadLength), WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
		}

		skipHeader(_receiveState.headerLength);

		if (receivePayload(reinterpret_cast<char*>(buffer), payloadLength, _receiveState.mask, _receiveState.useMask, 0) != payloadLength)
			throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);

		return payloadLength;
	}
	else
	{
		if (_receiveState.remainingPayloadLength == 0)
		{
			int payloadLength = peekHeader(_receiveState);
			if (payloadLength <= 0)
			{
				skipHeader(_receiveState.headerLength);
				return payloadLength;
			}
			else if (payloadLength > length)
			{
				// The header is still unread, so that a retry with a larger
				// buffer receives this frame from its start.
				_receiveState.remainingPayloadLength = 0;
				throw WebSocketException(Poco::format("Insufficient buffer for payload size %d", payloadLength), WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
			}

			_receiveState.payload.resize(payloadLength, false);

			skipHeader(_receiveState.headerLength);
		}
		else if (_receiveState.payloadLength > length)
		{
			throw WebSocketException(Poco::format("Insufficient buffer for payload size %d", _receiveState.payloadLength), WebSocket::WS_ERR_PAYLOAD_TOO_BIG);
		}
		int payloadOffset = _receiveState.payloadLength - _receiveState.remainingPayloadLength;
		int n = receivePayload(_receiveState.payload.begin() + payloadOffset, _receiveState.remainingPayloadLength, _receiveState.mask, _receiveState.useMask, _receiveState.maskOffset);
		if (n > 0)
		{
			_receiveState.remainingPayloadLength -= n;
			if (_receiveState.remainingPayloadLength == 0)
			{
				_receiveState.maskOffset = 0;
				std::memcpy(buffer, _receiveState.payload.begin(), _receiveState.payloadLength);
				return _receiveState.payloadLength;
			}
			else
			{
				_receiveState.maskOffset += n;
				// In blocking mode, the rest of the payload is missing only if
				// the peer has closed the connection.
				if (getBlocking())
					throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);
				return -1;
			}
		}
		else if (n == 0)
		{
			throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);
		}
		else
		{
			return -1;
		}
	}
}


int WebSocketImpl::receiveBytes(Poco::Buffer<char>& buffer, int, const Poco::Timespan&)
{
	// A frame that a non-blocking receive has started is finished by the
	// non-blocking path also in blocking mode, because only that path keeps
	// the payload received so far.
	if (getBlocking() && _receiveState.remainingPayloadLength == 0)
	{
		Poco::Timespan recvTimeout = getReceiveTimeout();
		if (recvTimeout.totalMicroseconds() <= 0) recvTimeout = Poco::Timespan(5, 0);
		Poco::Timestamp tsStart;
		int payloadLength = -1;
		while (payloadLength < 0)
		{
			payloadLength = peekHeader(_receiveState);
			if ((payloadLength < 0) && tsStart.isElapsed(recvTimeout.totalMicroseconds()))
				throw Poco::TimeoutException("WebSocket: no complete frame header");
		}
		// The blocking path never leaves a partly received frame, so a
		// non-blocking receive that follows starts with a frame header.
		_receiveState.remainingPayloadLength = 0;
		if (payloadLength <= 0)
		{
			skipHeader(_receiveState.headerLength);
			return payloadLength;
		}

		std::size_t oldSize = buffer.size();
		buffer.resize(oldSize + payloadLength);

		skipHeader(_receiveState.headerLength);

		if (receivePayload(buffer.begin() + oldSize, payloadLength, _receiveState.mask, _receiveState.useMask, 0) != payloadLength)
			throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);

		return payloadLength;
	}
	else
	{
		if (_receiveState.remainingPayloadLength == 0)
		{
			int payloadLength = peekHeader(_receiveState);
			if (payloadLength <= 0)
			{
				skipHeader(_receiveState.headerLength);
				return payloadLength;
			}

			_receiveState.payload.resize(payloadLength, false);

			skipHeader(_receiveState.headerLength);
		}
		int payloadOffset = _receiveState.payloadLength - _receiveState.remainingPayloadLength;
		int n = receivePayload(_receiveState.payload.begin() + payloadOffset, _receiveState.remainingPayloadLength, _receiveState.mask, _receiveState.useMask, _receiveState.maskOffset);
		if (n > 0)
		{
			_receiveState.remainingPayloadLength -= n;
			if (_receiveState.remainingPayloadLength == 0)
			{
				_receiveState.maskOffset = 0;
				std::size_t oldSize = buffer.size();
				buffer.resize(oldSize + _receiveState.payloadLength);

				std::memcpy(buffer.begin() + oldSize, _receiveState.payload.begin(), _receiveState.payloadLength);
				return _receiveState.payloadLength;
			}
			else
			{
				_receiveState.maskOffset += n;
				// In blocking mode, the rest of the payload is missing only if
				// the peer has closed the connection.
				if (getBlocking())
					throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);
				return -1;
			}
		}
		else if (n == 0)
		{
			throw WebSocketException("Incomplete frame received", WebSocket::WS_ERR_INCOMPLETE_FRAME);
		}
		else
		{
			return -1;
		}
	}
}


int WebSocketImpl::sendBytes(const SocketBufVec& buffers, int flags)
{
	throw Poco::InvalidAccessException("Cannot sendBytes() a SocketBufVec on a WebSocket");
}


int WebSocketImpl::receiveBytes(SocketBufVec& buffers, int flags)
{
	throw Poco::InvalidAccessException("Cannot receiveBytes() into a SocketBufVec on a WebSocket");
}


int WebSocketImpl::receiveNBytes(void* buffer, int length)
{
	int received = receiveSomeBytes(reinterpret_cast<char*>(buffer), length);
	if (received > 0)
	{
		while (received < length)
		{
			int n = receiveSomeBytes(reinterpret_cast<char*>(buffer) + received, length - received);
			if (n > 0)
				received += n;
			else
				break;
		}
	}
	return received;
}


int WebSocketImpl::receiveSomeBytes(char* buffer, int length)
{
	int n = static_cast<int>(_buffer.size()) - _bufferOffset;
	if (n > 0)
	{
		if (length < n) n = length;
		std::memcpy(buffer, _buffer.begin() + _bufferOffset, n);
		_bufferOffset += n;
		return n;
	}
	else
	{
		int rc = _pStreamSocketImpl->receiveBytes(buffer, length);
		if (rc == 0)
		{
			_peerClosed = true;
		}
		return rc;
	}
}


int WebSocketImpl::peekSomeBytes(char* buffer, int length)
{
	int n = static_cast<int>(_buffer.size()) - _bufferOffset;
	if (n > 0)
	{
		if (length < n) n = length;
		std::memcpy(buffer, _buffer.begin() + _bufferOffset, n);
		if (length > n)
		{
			int rc = _pStreamSocketImpl->receiveBytes(buffer + n, length - n);
			if (rc > 0) 
			{
				std::size_t currentSize = _buffer.size();
				_buffer.resize(currentSize + rc);
				std::memcpy(_buffer.begin() + currentSize, buffer + n, rc);
				n += rc;
			}
			else if (rc == 0)
			{
				_peerClosed = true;
			}
		}
		return n;
	}
	else
	{
		int rc = _pStreamSocketImpl->receiveBytes(buffer, length);
		if (rc > 0)
		{
			_buffer.resize(rc);
			std::memcpy(_buffer.begin(), buffer, rc);
			_bufferOffset = 0;
		}
		else if (rc == 0)
		{
			_peerClosed = true;
		}
		return rc;
	}
}


SocketImpl* WebSocketImpl::acceptConnection(SocketAddress& clientAddr)
{
	throw Poco::InvalidAccessException("Cannot acceptConnection() on a WebSocketImpl");
}


void WebSocketImpl::connect(const SocketAddress& address)
{
	throw Poco::InvalidAccessException("Cannot connect() a WebSocketImpl");
}


void WebSocketImpl::connect(const SocketAddress& address, const Poco::Timespan& timeout)
{
	throw Poco::InvalidAccessException("Cannot connect() a WebSocketImpl");
}


void WebSocketImpl::connectNB(const SocketAddress& address)
{
	throw Poco::InvalidAccessException("Cannot connectNB() a WebSocketImpl");
}


void WebSocketImpl::bind(const SocketAddress& address, bool reuseAddress)
{
	throw Poco::InvalidAccessException("Cannot bind() a WebSocketImpl");
}


void WebSocketImpl::bind(const SocketAddress& address, bool reuseAddress, bool reusePort)
{
	throw Poco::InvalidAccessException("Cannot bind() a WebSocketImpl");
}


void WebSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool ipV6Only)
{
	throw Poco::InvalidAccessException("Cannot bind6() a WebSocketImpl");
}


void WebSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool reusePort, bool ipV6Only)
{
	throw Poco::InvalidAccessException("Cannot bind6() a WebSocketImpl");
}


void WebSocketImpl::listen(int backlog)
{
	throw Poco::InvalidAccessException("Cannot listen() on a WebSocketImpl");
}


void WebSocketImpl::close()
{
	_pStreamSocketImpl->close();
	reset();
}


poco_socket_t WebSocketImpl::releaseSocket()
{
	throw Poco::InvalidAccessException("Cannot releaseSocket() of a WebSocketImpl");
}


void WebSocketImpl::shutdownReceive()
{
	_pStreamSocketImpl->shutdownReceive();
}


int WebSocketImpl::shutdownSend()
{
	return _pStreamSocketImpl->shutdownSend();
}


int WebSocketImpl::shutdown()
{
	return _pStreamSocketImpl->shutdown();
}


void WebSocketImpl::abortConnection()
{
	_pStreamSocketImpl->abortConnection();
}


int WebSocketImpl::sendTo(const void* buffer, int length, const SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot sendTo() on a WebSocketImpl");
}


int WebSocketImpl::receiveFrom(void* buffer, int length, SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot receiveFrom() on a WebSocketImpl");
}


void WebSocketImpl::sendUrgent(unsigned char data)
{
	throw Poco::InvalidAccessException("Cannot sendUrgent() on a WebSocketImpl");
}


bool WebSocketImpl::secure() const
{
	return _pStreamSocketImpl->secure();
}


void WebSocketImpl::setSendBufferSize(int size)
{
	_pStreamSocketImpl->setSendBufferSize(size);
}


int WebSocketImpl::getSendBufferSize()
{
	return _pStreamSocketImpl->getSendBufferSize();
}


void WebSocketImpl::setReceiveBufferSize(int size)
{
	_pStreamSocketImpl->setReceiveBufferSize(size);
}


int WebSocketImpl::getReceiveBufferSize()
{
	return _pStreamSocketImpl->getReceiveBufferSize();
}


void WebSocketImpl::setSendTimeout(const Poco::Timespan& timeout)
{
	_pStreamSocketImpl->setSendTimeout(timeout);
}


Poco::Timespan WebSocketImpl::getSendTimeout()
{
	return _pStreamSocketImpl->getSendTimeout();
}


void WebSocketImpl::setReceiveTimeout(const Poco::Timespan& timeout)
{
	_pStreamSocketImpl->setReceiveTimeout(timeout);
}


Poco::Timespan WebSocketImpl::getReceiveTimeout()
{
	return _pStreamSocketImpl->getReceiveTimeout();
}


void WebSocketImpl::setBlocking(bool flag)
{
	_pStreamSocketImpl->setBlocking(flag);
}


bool WebSocketImpl::getBlocking() const
{
	return _pStreamSocketImpl->getBlocking();
}


int WebSocketImpl::available()
{
	int n = static_cast<int>(_buffer.size()) - _bufferOffset;
	if (n > 0)
		return n + _pStreamSocketImpl->available();
	else
		return _pStreamSocketImpl->available();
}


} // namespace Poco::Net
