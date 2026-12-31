//
// EscapeHTMLStream.cpp
//
// Library: Net
// Package: Mail
// Module:  EscapeHTMLStream
//
// Copyright (c) 2019, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/EscapeHTMLStream.h"


namespace Poco::Net {


EscapeHTMLStreamBuf::EscapeHTMLStreamBuf(std::ostream& ostr):
	_pOstr(&ostr)
{
}


EscapeHTMLStreamBuf::~EscapeHTMLStreamBuf() = default;


int EscapeHTMLStreamBuf::readFromDevice()
{
	return std::char_traits<char>::eof();
}


int EscapeHTMLStreamBuf::writeToDevice(char c)
{
	switch (c)
	{
	case '<':
		*_pOstr << "&lt;";
		break;
	case '>':
		*_pOstr << "&gt;";
		break;
	case '"':
		*_pOstr << "&quot;";
		break;
	case '\'':
		*_pOstr << "&#39;";
		break;
	case '&':
		*_pOstr << "&amp;";
		break;
	default:
		_pOstr->put(c);
		break;
	}
	return charToInt(c);
}


std::streamsize EscapeHTMLStreamBuf::xsputn(const char* buffer, std::streamsize length)
{
	if (length <= 0) return 0;

	std::streamsize pos = 0;
	while (pos < length)
	{
		const std::streamsize run = findFirstOf<'<', '>', '"', '\'', '&'>(buffer + pos, length - pos);
		if (run > 0)
		{
			_pOstr->write(buffer + pos, run);
			pos += run;
		}
		if (pos < length) writeToDevice(buffer[pos++]);
	}
	return length;
}


EscapeHTMLIOS::EscapeHTMLIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


EscapeHTMLIOS::~EscapeHTMLIOS() = default;


EscapeHTMLStreamBuf* EscapeHTMLIOS::rdbuf()
{
	return &_buf;
}


EscapeHTMLOutputStream::EscapeHTMLOutputStream(std::ostream& ostr):
	EscapeHTMLIOS(ostr),
	std::ostream(&_buf)
{
}


EscapeHTMLOutputStream::~EscapeHTMLOutputStream() = default;


} // namespace Poco::Net
