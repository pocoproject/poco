//
// MailStream.cpp
//
// Library: Net
// Package: Mail
// Module:  MailStream
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/MailStream.h"


namespace Poco::Net {


MailStreamBuf::MailStreamBuf(std::istream& istr):
	_pIstr(&istr),
	_pOstr(nullptr)
{
}


MailStreamBuf::MailStreamBuf(std::ostream& ostr):
	_pIstr(nullptr),
	_pOstr(&ostr)
{
}


MailStreamBuf::~MailStreamBuf() = default;


void MailStreamBuf::close()
{
	if (_pOstr != nullptr && _state != ST_CR_LF_DOT_CR_LF)
	{
		if (!_buffer.empty())
			_pOstr->write(_buffer.data(), static_cast<std::streamsize>(_buffer.length()));
		if (_state != ST_CR_LF)
			_pOstr->write("\r\n", 2);
		_pOstr->write(".\r\n", 3);
		_state = ST_CR_LF_DOT_CR_LF;
	}
}


int MailStreamBuf::readFromDevice()
{
	int c = std::char_traits<char>::eof();
	if (!_buffer.empty())
	{
		c = charToInt(_buffer[0]);
		_buffer.erase(0, 1);
	}
	else
	{
		c = readOne();
		while (c != std::char_traits<char>::eof() && _state != ST_DATA && _state != ST_CR_LF_DOT_CR_LF)
			c = readOne();
		if (!_buffer.empty())
		{
			c = charToInt(_buffer[0]);
			_buffer.erase(0, 1);
		}
	}
	return c;
}


std::streamsize MailStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
{
	std::streamsize n = 0;
	while (n < length)
	{
		// In ST_DATA with nothing buffered, every character except CR keeps ST_DATA and is
		// delivered unchanged. readToLineBreak() also stops before an LF, which readFromDevice()
		// then delivers unchanged.
		if (_state == ST_DATA && _buffer.empty())
		{
			n += readToLineBreak(*_pIstr, buffer + n, length - n);
			if (n == length) break;
		}
		const int c = readFromDevice();
		if (c == std::char_traits<char>::eof()) break;
		buffer[n++] = std::char_traits<char>::to_char_type(c);
	}
	return n;
}


int MailStreamBuf::readOne()
{
	int c = std::char_traits<char>::eof();
	if (_state != ST_CR_LF_DOT_CR_LF)
	{
		c = readCharacter(*_pIstr);
		switch (c)
		{
		case '\r':
			if (_state == ST_CR_LF_DOT)
				_state = ST_CR_LF_DOT_CR;
			else
				_state = ST_CR;
			break;
		case '\n':
			if (_state == ST_CR)
				_state = ST_CR_LF;
			else if (_state == ST_CR_LF_DOT_CR)
				_state = ST_CR_LF_DOT_CR_LF;
			else
				_state = ST_DATA;
			break;
		case '.':
			if (_state == ST_CR_LF)
				_state = ST_CR_LF_DOT;
			else if (_state == ST_CR_LF_DOT)
				_state = ST_CR_LF_DOT_DOT;
			else
				_state = ST_DATA;
			break;
		default:
			_state = ST_DATA;
		}
		if (_state == ST_CR_LF_DOT_DOT)
			_state = ST_DATA;
		else if (_state == ST_CR_LF_DOT_CR_LF)
			_buffer.resize(_buffer.size() - 2);
		else if (c != std::char_traits<char>::eof())
			_buffer += static_cast<char>(c);
	}
	return c;
}


int MailStreamBuf::writeToDevice(char c)
{
	switch (c)
	{
	case '\r':
		_state = ST_CR;
		break;
	case '\n':
		if (_state == ST_CR)
			_state = ST_CR_LF;
		else
			_state = ST_LF;
		break;
	case '.':
		if (_state == ST_CR_LF)
			_state = ST_CR_LF_DOT;
		else
			_state = ST_DATA;
		break;
	default:
		_state = ST_DATA;
	}
	if (_state == ST_DATA)
	{
		if (!_buffer.empty())
		{
			_pOstr->write(_buffer.data(), static_cast<std::streamsize>(_buffer.length()));
			_buffer.clear();
		}
		_pOstr->put(c);
	}
	else if (_state == ST_LF)
	{
		_buffer += "\r\n";
		_state = ST_CR_LF;
	}
	else if (_state == ST_CR_LF_DOT)
	{
		// buffer contains one or more CR-LF pairs
		_pOstr->write(_buffer.data(), static_cast<std::streamsize>(_buffer.length()));
		_pOstr->write("..", 2);
		_state = ST_DATA;
		_buffer.clear();
	}
	else _buffer += c;
	return charToInt(c);
}


std::streamsize MailStreamBuf::xsputn(const char* buffer, std::streamsize length)
{
	if (length <= 0) return 0;

	std::streamsize pos = 0;
	while (pos < length)
	{
		// In ST_DATA with nothing buffered (the buffer keeps its characters if writing
		// them threw), a character other than CR and LF keeps ST_DATA and is written as it is.
		const std::streamsize run = (_state == ST_DATA && _buffer.empty()) ? findFirstOf<'\n', '\r'>(buffer + pos, length - pos) : 0;
		if (run > 0)
		{
			_pOstr->write(buffer + pos, run);
			pos += run;
		}
		if (pos < length) writeToDevice(buffer[pos++]);
	}
	return length;
}


MailIOS::MailIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


MailIOS::MailIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


MailIOS::~MailIOS() = default;


void MailIOS::close()
{
	_buf.close();
}


MailStreamBuf* MailIOS::rdbuf()
{
	return &_buf;
}


MailInputStream::MailInputStream(std::istream& istr):
	MailIOS(istr),
	std::istream(&_buf)
{
}


MailInputStream::~MailInputStream() = default;


MailOutputStream::MailOutputStream(std::ostream& ostr):
	MailIOS(ostr),
	std::ostream(&_buf)
{
}


MailOutputStream::~MailOutputStream() = default;


} // namespace Poco::Net
