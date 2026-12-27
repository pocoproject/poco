//
// TeeStream.cpp
//
// Library: Foundation
// Package: Streams
// Module:  TeeStream
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/TeeStream.h"


namespace Poco {


TeeStreamBuf::TeeStreamBuf():
	_pIstr(nullptr)
{
}


TeeStreamBuf::TeeStreamBuf(std::istream& istr):
	_pIstr(&istr)
{
}


TeeStreamBuf::TeeStreamBuf(std::ostream& ostr):
	_pIstr(nullptr)
{
	_streams.push_back(&ostr);
}


TeeStreamBuf::~TeeStreamBuf() = default;


void TeeStreamBuf::addStream(std::ostream& ostr)
{
	_streams.push_back(&ostr);
}


int TeeStreamBuf::readFromDevice()
{
	if (_pIstr != nullptr)
	{
		int c = readCharacter(*_pIstr);
		if (c != -1) writeToDevice(static_cast<char>(c));
		return c;
	}
	return -1;
}


std::streamsize TeeStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
{
	if (_pIstr == nullptr) return 0;

	std::streamsize n = 0;
	while (n < length)
	{
		const std::streamsize k = readAvailable(*_pIstr, buffer + n, length - n);
		if (k > 0)
		{
			// Teed at once, so that an exception from the source later in the
			// block leaves the output streams as the per-character path does.
			n += xsputn(buffer + n, k);
		}
		else
		{
			const int c = readFromDevice();
			if (c == char_traits::eof()) break;
			buffer[n++] = char_traits::to_char_type(c);
		}
	}
	return n;
}


int TeeStreamBuf::writeToDevice(char c)
{
	for (auto& pStream: _streams)
	{
		pStream->put(c);
	}
	return charToInt(c);
}


std::streamsize TeeStreamBuf::xsputn(const char* buffer, std::streamsize length)
{
	if (length <= 0) return 0;

	for (auto& pStream: _streams)
	{
		pStream->write(buffer, length);
	}
	return length;
}


TeeIOS::TeeIOS()
{
	poco_ios_init(&_buf);
}


TeeIOS::TeeIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


TeeIOS::TeeIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


TeeIOS::~TeeIOS() = default;


void TeeIOS::addStream(std::ostream& ostr)
{
	_buf.addStream(ostr);
}


TeeStreamBuf* TeeIOS::rdbuf()
{
	return &_buf;
}


TeeInputStream::TeeInputStream(std::istream& istr): TeeIOS(istr), std::istream(&_buf)
{
}


TeeInputStream::~TeeInputStream() = default;


TeeOutputStream::TeeOutputStream(): std::ostream(&_buf)
{
}


TeeOutputStream::TeeOutputStream(std::ostream& ostr): TeeIOS(ostr), std::ostream(&_buf)
{
}


TeeOutputStream::~TeeOutputStream() = default;


} // namespace Poco
