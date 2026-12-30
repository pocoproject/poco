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
#include "TextConversion.h"
#include <algorithm>
#include <iterator>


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


inline int StreamConverterBuf::takePending()
{
	const int c = *(std::end(_pending) - _pendingLength);
	--_pendingLength;
	return c;
}


int StreamConverterBuf::readFromDevice()
{
	poco_assert_dbg (_pIstr != nullptr);

	if (_pos < _sequenceLength) return _buffer[_pos++];

	_pos = 0;
	_sequenceLength = 0;
	const int c = (_pendingLength == 0) ? _pIstr->get() : takePending();
	if (c == -1) return -1;

	_buffer[0] = static_cast<unsigned char>(c);
	int n = _inEncoding.queryConvert(_buffer, 1);
	int read = 1;

	while (n < -read)
	{
		poco_assert (n >= -TextEncoding::MAX_SEQUENCE_LENGTH);
		while (_pendingLength > 0 && read < -n) _buffer[read++] = static_cast<unsigned char>(takePending());
		if (read < -n)
		{
			_pIstr->read(reinterpret_cast<char*>(_buffer) + read, -n - read);
			read += static_cast<int>(_pIstr->gcount());
			if (read < -n) break;
		}
		n = _inEncoding.queryConvert(_buffer, read);
	}

	if (n < 0)
	{
		// The bytes after the sequence start the next one. At least one byte
		// is skipped, so they fit in front of those that are still pending.
		const int skipped = advanceLength(_inEncoding, _buffer, {n, read});
		_pendingLength += read - skipped;
		std::copy(_buffer + skipped, _buffer + read, std::end(_pending) - _pendingLength);
		n = _defaultChar;
		++_errors;
	}

	_sequenceLength = encodeCharacter(_outEncoding, n, _defaultChar, _buffer);
	if (_sequenceLength == 0)
		return -1;
	else
		return _buffer[_pos++];
}


inline void StreamConverterBuf::writeCharacter(int ch)
{
	const int length = encodeCharacter(_outEncoding, ch, _defaultChar, _buffer);
	_pOstr->write(reinterpret_cast<const char*>(_buffer), length);
}


int StreamConverterBuf::writeToDevice(char c)
{
	poco_assert_dbg (_pOstr != nullptr);

	// _pos is stored only for an incomplete sequence, so it is always less
	// than MAX_SEQUENCE_LENGTH.
	_buffer[_pos] = static_cast<unsigned char>(c);
	const int length = _pos + 1;
	if (length < _sequenceLength)
	{
		_pos = length;
		return charToInt(c);
	}

	const int n = _inEncoding.queryConvert(_buffer, length);
	if (n < -length && n >= -TextEncoding::MAX_SEQUENCE_LENGTH)
	{
		_pos = length;
		_sequenceLength = -n;
		return charToInt(c);
	}

	_pos = 0;
	_sequenceLength = 0;
	if (n < 0)
		replaceInvalidSequence(length);
	else
		writeCharacter(n);
	return charToInt(c);
}


void StreamConverterBuf::replaceInvalidSequence(int length)
{
	++_errors;
	const int skipped = advanceLength(_inEncoding, _buffer, {TextEncoding::MALFORMED_SEQUENCE, length});
	const int restLength = length - skipped;
	unsigned char rest[TextEncoding::MAX_SEQUENCE_LENGTH - 1];
	std::copy_n(_buffer + skipped, restLength, rest);
	writeCharacter(_defaultChar);

	// The bytes after the sequence start the next one. An override in a
	// derived class has seen them already and is not called again.
	for (int i = 0; i < restLength; ++i)
	{
		StreamConverterBuf::writeToDevice(static_cast<char>(rest[i]));
	}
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
