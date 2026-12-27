//
// DoubleByteEncoding.cpp
//
// Library: Encodings
// Package: Encodings
// Module:  DoubleByteEncoding
//
// Copyright (c) 2018, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DoubleByteEncoding.h"
#include "Poco/Ascii.h"
#include "Poco/String.h"
#include <algorithm>


namespace Poco {


namespace {
	constexpr int PAIR_LENGTH = 2;
	constexpr int BYTE_SHIFT = 8;
	constexpr int MAX_SINGLE_BYTE = 0xFF;


	[[nodiscard]] inline Poco::UInt16 readPair(const unsigned char* bytes)
	{
		return static_cast<Poco::UInt16>((bytes[0] << BYTE_SHIFT) | bytes[1]);
	}
} // namespace


DoubleByteEncoding::DoubleByteEncoding(const char* names[], const TextEncoding::CharacterMap& charMap, const Mapping mappingTable[], std::size_t mappingTableSize, const Mapping reverseMappingTable[], std::size_t reverseMappingTableSize):
	_names(names),
	_charMap(charMap),
	_mappingTable(mappingTable),
	_mappingTableSize(mappingTableSize),
	_reverseMappingTable(reverseMappingTable),
	_reverseMappingTableSize(reverseMappingTableSize)
{
}


DoubleByteEncoding::~DoubleByteEncoding() = default;


const char* DoubleByteEncoding::canonicalName() const
{
	return _names[0];
}


bool DoubleByteEncoding::isA(const std::string& encodingName) const
{
	for (const char** name = _names; *name != nullptr; ++name)
	{
		if (Poco::icompare(encodingName, *name) == 0)
			return true;
	}
	return false;
}


const TextEncoding::CharacterMap& DoubleByteEncoding::characterMap() const
{
	return _charMap;
}


int DoubleByteEncoding::convert(const unsigned char* bytes) const
{
	return DoubleByteEncoding::queryConvert(bytes, PAIR_LENGTH);
}


int DoubleByteEncoding::convert(int ch, unsigned char* bytes, int length) const
{
	const int n = reverseMap(ch);
	if (n < 0) return 0;

	const int needed = n > MAX_SINGLE_BYTE ? PAIR_LENGTH : 1;
	if (bytes == nullptr || !length) return needed;
	if (length < needed) return 0;

	if (needed == PAIR_LENGTH) *bytes++ = static_cast<unsigned char>(n >> BYTE_SHIFT);
	*bytes = static_cast<unsigned char>(n);
	return needed;
}


int DoubleByteEncoding::queryConvert(const unsigned char* bytes, int length) const
{
	const int n = _charMap[*bytes];
	return (n == -PAIR_LENGTH && length >= PAIR_LENGTH) ? map(readPair(bytes)) : n;
}


int DoubleByteEncoding::sequenceLength(const unsigned char* bytes, int length) const
{
	if (length < 1) return -1; // one byte is needed

	const int n = _charMap[*bytes];
	if (n >= MALFORMED_SEQUENCE) return 1;

	// The second byte of a pair without a character is kept if it is ASCII.
	if (length >= PAIR_LENGTH && Ascii::isAscii(bytes[1]) && map(readPair(bytes)) == MALFORMED_SEQUENCE) return 1;
	return -n;
}


struct MappingLessThan
{
	bool operator () (const DoubleByteEncoding::Mapping& mapping, const Poco::UInt16& key) const
	{
		return mapping.from < key;
	}
};


int DoubleByteEncoding::map(Poco::UInt16 encoded) const
{
	const Mapping* begin = _mappingTable;
	const Mapping* end = begin + _mappingTableSize;
	const Mapping* it = std::lower_bound(begin, end, encoded, MappingLessThan());
	if (it != end && it->from == encoded)
		return it->to;
	else
		return MALFORMED_SEQUENCE;
}


int DoubleByteEncoding::reverseMap(int cp) const
{
	const Mapping* begin = _reverseMappingTable;
	const Mapping* end = begin + _reverseMappingTableSize;
	const Mapping* it = std::lower_bound(begin, end, static_cast<Poco::UInt16>(cp), MappingLessThan());
	if (it != end && it->from == cp)
		return it->to;
	else
		return -1;
}


} // namespace Poco
