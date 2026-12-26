//
// StreamConverter.cpp
//
// Library: Foundation
// Package: Text
// Module:  StreamConverter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/StreamConverter.h"
#include "Poco/TextEncoding.h"


namespace Poco {


StreamConverterBuf::StreamConverterBuf(std::istream& istr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	_pIstr(&istr),
	_pOstr(nullptr),
	_inEncoding(inEncoding),
	_outEncoding(outEncoding),
	_defaultChar(defaultChar)
{
}


StreamConverterBuf::StreamConverterBuf(std::ostream& ostr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	_pIstr(nullptr),
	_pOstr(&ostr),
	_inEncoding(inEncoding),
	_outEncoding(outEncoding),
	_defaultChar(defaultChar)
{
}


StreamConverterBuf::~StreamConverterBuf() = default;


int StreamConverterBuf::readFromDevice()
{
	poco_assert_dbg (_pIstr != nullptr);

	if (_pos < _sequenceLength) return _buffer[_pos++];

	_pos = 0;
	_sequenceLength = 0;
	int c = _pIstr->get();
	if (c == -1) return -1;

	poco_assert (c < 256);
	int uc;
	_buffer [0] = static_cast<unsigned char>(c);
	int n = _inEncoding.queryConvert(_buffer, 1);
	int read = 1;

	while (-1 > n && -n > read)
	{
		poco_assert (static_cast<std::size_t>(-n) <= sizeof(_buffer));
		_pIstr->read(reinterpret_cast<char*>(_buffer) + read, -n - read);
		if (_pIstr->gcount() < -n - read) break;
		read = -n;
		n = _inEncoding.queryConvert(_buffer, read);
	}

	if (-1 >= n)
	{
		uc = _defaultChar;
		++_errors;
	}
	else
	{
		uc = n;
	}

	int length = _outEncoding.convert(uc, _buffer, sizeof(_buffer));
	if (length == 0)
		length = _outEncoding.convert(_defaultChar, _buffer, sizeof(_buffer));
	poco_assert (static_cast<std::size_t>(length) <= sizeof(_buffer));
	_sequenceLength = length;
	if (_sequenceLength == 0)
		return -1;
	else
		return _buffer[_pos++];
}


int StreamConverterBuf::writeToDevice(char c)
{
	poco_assert_dbg (_pOstr != nullptr);

	_buffer[_pos++] = static_cast<unsigned char>(c);
	if (_sequenceLength == 0 || _sequenceLength == _pos)
	{
		int n = _inEncoding.queryConvert(_buffer, _pos);
		if (-1 > n && -n > _pos && static_cast<std::size_t>(-n) <= sizeof(_buffer))
		{
			_sequenceLength = -n;
			return charToInt(c);
		}

		_sequenceLength = 0;
		_pos = 0;
		if (-1 >= n)
		{
			++_errors;
			return -1;
		}
		int written = _outEncoding.convert(n, _buffer, sizeof(_buffer));
		if (written == 0) written = _outEncoding.convert(_defaultChar, _buffer, sizeof(_buffer));
		poco_assert (static_cast<std::size_t>(written) <= sizeof(_buffer));
		_pOstr->write(reinterpret_cast<const char*>(_buffer), written);
	}

	return charToInt(c);
}


int StreamConverterBuf::errors() const
{
	return _errors;
}


StreamConverterIOS::StreamConverterIOS(std::istream& istr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	_buf(istr, inEncoding, outEncoding, defaultChar)
{
	poco_ios_init(&_buf);
}


StreamConverterIOS::StreamConverterIOS(std::ostream& ostr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	_buf(ostr, inEncoding, outEncoding, defaultChar)
{
	poco_ios_init(&_buf);
}


StreamConverterIOS::~StreamConverterIOS() = default;


StreamConverterBuf* StreamConverterIOS::rdbuf()
{
	return &_buf;
}


int StreamConverterIOS::errors() const
{
	return _buf.errors();
}


InputStreamConverter::InputStreamConverter(std::istream& istr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	StreamConverterIOS(istr, inEncoding, outEncoding, defaultChar),
	std::istream(&_buf)
{
}


InputStreamConverter::~InputStreamConverter() = default;


OutputStreamConverter::OutputStreamConverter(std::ostream& ostr, const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	StreamConverterIOS(ostr, inEncoding, outEncoding, defaultChar),
	std::ostream(&_buf)
{
}


OutputStreamConverter::~OutputStreamConverter() = default;


} // namespace Poco
