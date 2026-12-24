//
// LineEndingConverter.cpp
//
// Library: Foundation
// Package: Streams
// Module:  LineEndingConverter
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/LineEndingConverter.h"


namespace Poco {


const std::string LineEnding::NEWLINE_DEFAULT(POCO_DEFAULT_NEWLINE_CHARS);
const std::string LineEnding::NEWLINE_CR("\r");
const std::string LineEnding::NEWLINE_CRLF("\r\n");
const std::string LineEnding::NEWLINE_LF("\n");


LineEndingConverterStreamBuf::LineEndingConverterStreamBuf(std::istream& istr):
	_pIstr(&istr),
	_pOstr(nullptr),
	_newLine(LineEnding::NEWLINE_DEFAULT)
{
	_it = _newLine.end();
}


LineEndingConverterStreamBuf::LineEndingConverterStreamBuf(std::ostream& ostr):
	_pIstr(nullptr),
	_pOstr(&ostr),
	_newLine(LineEnding::NEWLINE_DEFAULT)
{
	_it = _newLine.end();
}


LineEndingConverterStreamBuf::~LineEndingConverterStreamBuf() = default;


void LineEndingConverterStreamBuf::setNewLine(const std::string& newLineCharacters)
{
	_newLine = newLineCharacters;
	_it      = _newLine.end();
}


const std::string& LineEndingConverterStreamBuf::getNewLine() const
{
	return _newLine;
}


int LineEndingConverterStreamBuf::readFromDevice()
{
	poco_assert_dbg (_pIstr != nullptr);

	while (_it == _newLine.end())
	{
		int c = readCharacter(*_pIstr);
		if (c == '\r')
		{
			if (_pIstr->peek() == '\n') _pIstr->get();
			_it = _newLine.begin();
		}
		else if (c == '\n')
		{
			_it = _newLine.begin();
		}
		else return c;
	}
	return charToInt(*_it++);
}


std::streamsize LineEndingConverterStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
{
	poco_assert_dbg (_pIstr != nullptr);

	std::streamsize n = 0;
	while (n < length)
	{
		if (_it == _newLine.end())
		{
			n += readToLineBreak(*_pIstr, buffer + n, length - n);
			if (n == length) break;
		}
		// readFromDevice() handles pending newline characters, CR, LF and the end of the input.
		const int c = readFromDevice();
		if (c == char_traits::eof()) break;
		buffer[n++] = char_traits::to_char_type(c);
	}
	return n;
}


int LineEndingConverterStreamBuf::writeToDevice(char c)
{
	poco_assert_dbg (_pOstr != nullptr);

	if (c == '\r' || (c == '\n' && _lastChar != '\r'))
		_pOstr->write(_newLine.data(), static_cast<std::streamsize>(_newLine.length()));
	if (c != '\n' && c != '\r')
		_pOstr->put(c);
	_lastChar = c;
	return charToInt(c);
}


std::streamsize LineEndingConverterStreamBuf::xsputn(const char* buffer, std::streamsize length)
{
	if (length <= 0) return 0;

	poco_assert_dbg (_pOstr != nullptr);

	std::streamsize pos = 0;
	while (pos < length)
	{
		const std::streamsize run = findFirstOf<'\n', '\r'>(buffer + pos, length - pos);
		if (run > 0)
		{
			_pOstr->write(buffer + pos, run);
			pos += run;
			_lastChar = buffer[pos - 1];
		}
		if (pos < length) writeToDevice(buffer[pos++]);
	}
	return length;
}


LineEndingConverterIOS::LineEndingConverterIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


LineEndingConverterIOS::LineEndingConverterIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


LineEndingConverterIOS::~LineEndingConverterIOS() = default;


void LineEndingConverterIOS::setNewLine(const std::string& newLineCharacters)
{
	_buf.setNewLine(newLineCharacters);
}


const std::string& LineEndingConverterIOS::getNewLine() const
{
	return _buf.getNewLine();
}


LineEndingConverterStreamBuf* LineEndingConverterIOS::rdbuf()
{
	return &_buf;
}


InputLineEndingConverter::InputLineEndingConverter(std::istream& istr):
	LineEndingConverterIOS(istr),
	std::istream(&_buf)
{
}


InputLineEndingConverter::InputLineEndingConverter(std::istream& istr, const std::string& newLineCharacters):
	LineEndingConverterIOS(istr),
	std::istream(&_buf)
{
	setNewLine(newLineCharacters);
}


InputLineEndingConverter::~InputLineEndingConverter() = default;


OutputLineEndingConverter::OutputLineEndingConverter(std::ostream& ostr):
	LineEndingConverterIOS(ostr),
	std::ostream(&_buf)
{
}


OutputLineEndingConverter::OutputLineEndingConverter(std::ostream& ostr, const std::string& newLineCharacters):
	LineEndingConverterIOS(ostr),
	std::ostream(&_buf)
{
	setNewLine(newLineCharacters);
}


OutputLineEndingConverter::~OutputLineEndingConverter() = default;


} // namespace Poco
