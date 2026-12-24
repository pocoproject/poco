//
// BinaryReader.cpp
//
// Library: Foundation
// Package: Streams
// Module:  BinaryReaderWriter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BinaryReader.h"
#include "Poco/ByteOrder.h"
#include "Poco/TextEncoding.h"
#include "Poco/TextConverter.h"
#include <algorithm>


namespace Poco {


BinaryReader::BinaryReader(std::istream& istr, StreamByteOrder byteOrder):
	_istr(istr),
	_pTextConverter(nullptr)
{
#if defined(POCO_ARCH_BIG_ENDIAN)
	_flipBytes = (byteOrder == LITTLE_ENDIAN_BYTE_ORDER);
#else
	_flipBytes = (byteOrder == BIG_ENDIAN_BYTE_ORDER);
#endif
}


BinaryReader::BinaryReader(std::istream& istr, TextEncoding& encoding, StreamByteOrder byteOrder):
	_istr(istr),
	_pTextConverter(std::make_shared<TextConverter>(encoding, Poco::TextEncoding::global()))
{
#if defined(POCO_ARCH_BIG_ENDIAN)
	_flipBytes = (byteOrder == LITTLE_ENDIAN_BYTE_ORDER);
#else
	_flipBytes = (byteOrder == BIG_ENDIAN_BYTE_ORDER);
#endif
}


BinaryReader::~BinaryReader() = default;


BinaryReader& BinaryReader::operator >> (bool& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	return *this;
}


BinaryReader& BinaryReader::operator >> (char& value)
{
	_istr.read(&value, sizeof(value));
	return *this;
}


BinaryReader& BinaryReader::operator >> (unsigned char& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	return *this;
}


BinaryReader& BinaryReader::operator >> (signed char& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	return *this;
}


BinaryReader& BinaryReader::operator >> (short& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(value);
	return *this;
}


BinaryReader& BinaryReader::operator >> (unsigned short& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(value);
	return *this;
}


BinaryReader& BinaryReader::operator >> (int& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(value);
	return *this;
}


BinaryReader& BinaryReader::operator >> (unsigned int& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(value);
	return *this;
}


BinaryReader& BinaryReader::operator >> (long& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
#if defined(POCO_LONG_IS_64_BIT)
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<Int64>(value));
#else
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<Int32>(value));
#endif
	return *this;
}


BinaryReader& BinaryReader::operator >> (unsigned long& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
#if defined(POCO_LONG_IS_64_BIT)
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<UInt64>(value));
#else
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<UInt32>(value));
#endif
	return *this;
}


BinaryReader& BinaryReader::operator >> (float& value)
{
	if (_flipBytes)
	{
		char* ptr = reinterpret_cast<char*>(&value);
		ptr += sizeof(value);
		for (unsigned i = 0; i < sizeof(value); ++i)
			_istr.read(--ptr, 1);
	}
	else
	{
		_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	}
	return *this;
}


BinaryReader& BinaryReader::operator >> (double& value)
{
	if (_flipBytes)
	{
		char* ptr = reinterpret_cast<char*>(&value);
		ptr += sizeof(value);
		for (unsigned i = 0; i < sizeof(value); ++i)
			_istr.read(--ptr, 1);
	}
	else
	{
		_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	}
	return *this;
}


#if defined(POCO_HAVE_INT64)


BinaryReader& BinaryReader::operator >> (long long& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<Poco::Int64>(value));
	return *this;
}


BinaryReader& BinaryReader::operator >> (unsigned long long& value)
{
	_istr.read(reinterpret_cast<char*>(&value), sizeof(value));
	if (_flipBytes) value = ByteOrder::flipBytes(static_cast<Poco::UInt64>(value));
	return *this;
}


#endif


BinaryReader& BinaryReader::operator >> (std::string& value)
{
	UInt32 size = 0;
	read7BitEncoded(size);
	value.clear();
	if (!_istr.good()) return *this;
	value.reserve(size);
	while (size--)
	{
		char c;
		if (!_istr.read(&c, 1).good()) break;
		value += c;
	}
	if (_pTextConverter != nullptr)
	{
		std::string converted;
		_pTextConverter->convert(value, converted);
		std::swap(value, converted);
	}
	return *this;
}


void BinaryReader::read7BitEncoded(UInt32& value)
{
	char c;
	value = 0;
	int s = 0;
	do
	{
		c = 0;
		_istr.read(&c, 1);
		UInt32 x = (c & 0x7F);
		x <<= s;
		value += x;
		s += 7;
	}
	while (c & 0x80);
}


#if defined(POCO_HAVE_INT64)


void BinaryReader::read7BitEncoded(UInt64& value)
{
	char c;
	value = 0;
	int s = 0;
	do
	{
		c = 0;
		_istr.read(&c, 1);
		UInt64 x = (c & 0x7F);
		x <<= s;
		value += x;
		s += 7;
	}
	while (c & 0x80);
}


#endif


void BinaryReader::readRaw(std::streamsize length, std::string& value)
{
	// Grown chunk by chunk (reserve does not commit memory), so that a declared
	// length that never arrives does not fill memory.
	static constexpr std::streamsize CHUNK_SIZE = 64*1024;

	value.clear();
	value.reserve(static_cast<std::string::size_type>(length));
	while (length > 0)
	{
		const std::streamsize n = std::min(length, CHUNK_SIZE);
		const std::string::size_type offset = value.size();
		value.resize(offset + static_cast<std::string::size_type>(n));
		try
		{
			_istr.read(&value[offset], n);
		}
		catch (...)
		{
			// With exceptions enabled on the stream, keep only the bytes that arrived.
			value.resize(offset + static_cast<std::string::size_type>(_istr.gcount()));
			throw;
		}
		const std::streamsize count = _istr.gcount();
		if (count < n)
		{
			value.resize(offset + static_cast<std::string::size_type>(count));
			break;
		}
		length -= n;
	}
}


void BinaryReader::readRaw(char* buffer, std::streamsize length)
{
	_istr.read(buffer, length);
}


void BinaryReader::readCString(std::string& value, std::streamsize maxLength)
{
	value.clear();
	if (!_istr.good())
	{
		return;
	}
	value.reserve(256);
	while (true)
	{
		char c;
		_istr.get(c);
		if (!_istr.good())
		{
			break;
		}
		if (c == '\0')
		{
			break;
		}
		if (static_cast<std::streamsize>(value.size()) >= maxLength)
		{
			_istr.setstate(std::ios::failbit);
			break;
		}
		value += c;
	}
}


void BinaryReader::readBOM()
{
	UInt16 bom;
	_istr.read(reinterpret_cast<char*>(&bom), sizeof(bom));
	_flipBytes = bom != 0xFEFF;
}


} // namespace Poco
