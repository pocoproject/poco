//
// DialogSocket.cpp
//
// Library: Net
// Package: Sockets
// Module:  DialogSocket
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/DialogSocket.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Exception.h"
#include "Poco/Ascii.h"
#include <cstring>
#include <utility>


namespace Poco::Net {


namespace {


void checkLineContent(const std::string& s)
{
	if (s.find_first_of("\r\n") != std::string::npos)
		throw Poco::InvalidArgumentException("CR or LF in protocol command");
}


} // namespace


DialogSocket::DialogSocket():
	_pBuffer(nullptr),
	_pNext(nullptr),
	_pEnd(nullptr)
{
	allocBuffer();
}


DialogSocket::DialogSocket(const SocketAddress& address):
	StreamSocket(address),
	_pBuffer(nullptr),
	_pNext(nullptr),
	_pEnd(nullptr)
{
	allocBuffer();
}


DialogSocket::DialogSocket(const Socket& socket):
	StreamSocket(socket),
	_pBuffer(nullptr),
	_pNext(nullptr),
	_pEnd(nullptr)
{
	allocBuffer();
}


DialogSocket::DialogSocket(Socket&& socket):
	StreamSocket(std::move(socket)),
	_pBuffer(nullptr),
	_pNext(nullptr),
	_pEnd(nullptr)
{
}


DialogSocket::DialogSocket(const DialogSocket& socket):
	StreamSocket(socket),
	_pBuffer(nullptr),
	_pNext(nullptr),
	_pEnd(nullptr)
{
	allocBuffer();
}


DialogSocket::DialogSocket(DialogSocket&& socket) noexcept:
	StreamSocket(std::move(static_cast<StreamSocket&>(socket))),
	_pBuffer(std::exchange(socket._pBuffer, nullptr)),
	_pNext(std::exchange(socket._pNext, nullptr)),
	_pEnd(std::exchange(socket._pEnd, nullptr))
{
}


DialogSocket::~DialogSocket()
{
	delete [] _pBuffer;
}


DialogSocket& DialogSocket::operator = (const Socket& socket)
{
	if (&socket != this) assign(StreamSocket(socket));
	return *this;
}


DialogSocket& DialogSocket::operator = (Socket&& socket)
{
	if (&socket != this)
	{
		StreamSocket::operator = (std::move(socket));
		_pNext = _pBuffer;
		_pEnd  = _pBuffer;
	}
	return *this;
}


DialogSocket& DialogSocket::operator = (const DialogSocket& socket) noexcept
{
	if (&socket != this) assign(socket);
	return *this;
}


DialogSocket& DialogSocket::operator = (DialogSocket&& socket) noexcept
{
	DialogSocket tmp(std::move(socket));
	swap(*this, tmp);
	return *this;
}


void DialogSocket::sendByte(unsigned char ch)
{
	sendBytes(&ch, 1);
}


void DialogSocket::sendString(const char* str)
{
	sendBytes(str, (int) std::strlen(str));
}


void DialogSocket::sendString(const std::string& str)
{
	sendBytes(str.data(), (int) str.length());
}


void DialogSocket::sendMessage(const std::string& message)
{
	checkLineContent(message);
	std::string line;
	line.reserve(message.length() + 2);
	line.append(message);
	line.append("\r\n");
	sendString(line);
}


void DialogSocket::sendMessage(const std::string& message, const std::string& arg)
{
	checkLineContent(message);
	checkLineContent(arg);
	std::string line;
	line.reserve(message.length() + arg.length() + 3);
	line.append(message);
	if (!arg.empty())
	{
		line.append(" ");
		line.append(arg);
	}
	line.append("\r\n");
	sendString(line);
}


void DialogSocket::sendMessage(const std::string& message, const std::string& arg1, const std::string& arg2)
{
	checkLineContent(message);
	checkLineContent(arg1);
	checkLineContent(arg2);
	std::string line;
	line.reserve(message.length() + arg1.length() +arg2.length() + 4);
	line.append(message);
	line.append(" ");
	line.append(arg1);
	if (!arg2.empty())
	{
		line.append(" ");
		line.append(arg2);
	}
	line.append("\r\n");
	sendString(line);
}


bool DialogSocket::receiveMessage(std::string& message)
{
	message.clear();
	return receiveLine(message, MAX_LINE_LENGTH);
}


int DialogSocket::receiveStatusMessage(std::string& message)
{
	message.clear();
	int status = receiveStatusLine(message, MAX_LINE_LENGTH);
	if (status < 0)
	{
		while (status <= 0)
		{
			message += '\n';
			const std::size_t length = message.length();
			status = receiveStatusLine(message, length + MAX_LINE_LENGTH);
			// receiveStatusLine() appends the first character it reads unless the
			// connection has ended, so nothing appended means that the peer closed
			// the connection.
			if (message.length() == length)
			{
				message.pop_back();
				return 0;
			}
		}
	}
	return status;
}


int DialogSocket::get()
{
	refill();
	if (_pNext != _pEnd)
		return std::char_traits<char>::to_int_type(*_pNext++);
	else
		return EOF_CHAR;
}


int DialogSocket::peek()
{
	refill();
	if (_pNext != _pEnd)
		return std::char_traits<char>::to_int_type(*_pNext);
	else
		return EOF_CHAR;
}


void DialogSocket::synch()
{
	sendUrgent(TELNET_DM);
}


void DialogSocket::sendTelnetCommand(unsigned char command)
{
	unsigned char buffer[2];
	buffer[0] = TELNET_IAC;
	buffer[1] = command;
	sendBytes(buffer, 2);
}


void DialogSocket::sendTelnetCommand(unsigned char command, unsigned char arg)
{
	unsigned char buffer[3];
	buffer[0] = TELNET_IAC;
	buffer[1] = command;
	buffer[2] = arg;
	sendBytes(buffer, 3);
}


void DialogSocket::refill()
{
	// Called before the buffer test, so that every read from a socket without a SocketImpl throws.
	SocketImpl* pImpl = impl();
	if (_pNext == _pEnd)
	{
		if (_pBuffer == nullptr) allocBuffer();
		int n = pImpl->receiveBytes(_pBuffer, RECEIVE_BUFFER_SIZE);
		if (n > 0)
		{
			_pNext = _pBuffer;
			_pEnd  = _pBuffer + n;
		}
	}
}


void DialogSocket::allocBuffer()
{
	_pBuffer = new char [RECEIVE_BUFFER_SIZE];
	_pNext   = _pBuffer;
	_pEnd    = _pBuffer;
}


bool DialogSocket::receiveLine(std::string& line, std::size_t lineLengthLimit)
{
	// An old wisdom goes: be strict in what you emit
	// and generous in what you accept.
	int ch = get();
	while (ch != EOF_CHAR && ch != '\r' && ch != '\n')
	{
		if (lineLengthLimit == 0 || line.size() < lineLengthLimit)
			line += (char) ch;
		else
			throw Poco::IOException("Line too long");
		// get() has checked the SocketImpl, which cannot change during the call.
		ch = (_pNext != _pEnd) ? std::char_traits<char>::to_int_type(*_pNext++) : get();
	}
	if (ch == '\r' && peek() == '\n')
		(void) get();
	else if (ch == EOF_CHAR)
		return false;
	return true;
}


int DialogSocket::receiveStatusLine(std::string& line, std::size_t lineLengthLimit)
{
	int status = 0;
	int ch = get();
	if (ch != EOF_CHAR) line += (char) ch;
	int n = 0;
	while (Poco::Ascii::isDigit(ch) && n < 3)
	{
		status *= 10;
		status += ch - '0';
		++n;
		ch = get();
		if (ch != EOF_CHAR) line += (char) ch;
	}
	if (n == 3)
	{
		if (ch == '-')
			status = -status;
	}
	else status = 0;
	if (ch != EOF_CHAR) receiveLine(line, lineLengthLimit);
	return status;
}


void DialogSocket::assign(const StreamSocket& socket) noexcept
{
	StreamSocket::operator = (socket);
	_pNext = _pBuffer;
	_pEnd  = _pBuffer;
}


int DialogSocket::receiveRawBytes(void* buffer, int length)
{
	refill();
	int n = static_cast<int>(_pEnd - _pNext);
	if (n > length) n = length;
	std::memcpy(buffer, _pNext, n);
	_pNext += n;
	return n;
}


} // namespace Poco::Net
