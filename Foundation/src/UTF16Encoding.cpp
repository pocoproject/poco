//
// UTF16Encoding.cpp
//
// Library: Foundation
// Package: Text
// Module:  UTF16Encoding
//
// Copyright (c) 2004-2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/UTF16Encoding.h"
#include "Poco/ByteOrder.h"
#include "Poco/String.h"
#include <cstring>


namespace Poco {


namespace {
	constexpr int UNIT_LENGTH = sizeof(UInt16);
	constexpr int PAIR_LENGTH = 2*UNIT_LENGTH;

	constexpr int FIRST_HIGH_SURROGATE = 0xD800;
	constexpr int FIRST_LOW_SURROGATE = 0xDC00;
	constexpr int END_OF_LOW_SURROGATES = 0xE000;
	constexpr int FIRST_SUPPLEMENTARY = 0x10000; // the first code point that needs a surrogate pair
	constexpr int PAYLOAD_MASK = 0x3FF;
	constexpr int PAYLOAD_SHIFT = 10;


	[[nodiscard]] inline bool isHighSurrogate(int unit)
	{
		return unit >= FIRST_HIGH_SURROGATE && unit < FIRST_LOW_SURROGATE;
	}


	[[nodiscard]] inline bool isLowSurrogate(int unit)
	{
		return unit >= FIRST_LOW_SURROGATE && unit < END_OF_LOW_SURROGATES;
	}


	[[nodiscard]] inline int readUnit(const unsigned char* bytes, bool flipBytes)
	{
		UInt16 unit;
		std::memcpy(&unit, bytes, sizeof(unit));
		return flipBytes ? ByteOrder::flipBytes(unit) : unit;
	}


	inline void writeUnit(int ch, unsigned char* bytes, bool flipBytes)
	{
		UInt16 unit = static_cast<UInt16>(ch);
		if (flipBytes) unit = ByteOrder::flipBytes(unit);
		std::memcpy(bytes, &unit, sizeof(unit));
	}
} // namespace


const char* UTF16Encoding::_names[] =
{
	"UTF-16",
	"UTF16",
	nullptr
};


const TextEncoding::CharacterMap UTF16Encoding::_charMap =
{
	/* 00 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 10 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 20 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 30 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 40 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 50 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 60 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 70 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 80 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* 90 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* a0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* b0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* c0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* d0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* e0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
	/* f0 */	-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2,
};


UTF16Encoding::UTF16Encoding(ByteOrderType byteOrder)
{
	setByteOrder(byteOrder);
}


UTF16Encoding::UTF16Encoding(int byteOrderMark)
{
	setByteOrder(byteOrderMark);
}


UTF16Encoding::~UTF16Encoding() = default;


UTF16Encoding::ByteOrderType UTF16Encoding::getByteOrder() const
{
#if defined(POCO_ARCH_BIG_ENDIAN)
	return _flipBytes ? LITTLE_ENDIAN_BYTE_ORDER : BIG_ENDIAN_BYTE_ORDER;
#else
	return _flipBytes ? BIG_ENDIAN_BYTE_ORDER : LITTLE_ENDIAN_BYTE_ORDER;
#endif
}


void UTF16Encoding::setByteOrder(ByteOrderType byteOrder)
{
#if defined(POCO_ARCH_BIG_ENDIAN)
	_flipBytes = byteOrder == LITTLE_ENDIAN_BYTE_ORDER;
#else
	_flipBytes = byteOrder == BIG_ENDIAN_BYTE_ORDER;;
#endif
}


void UTF16Encoding::setByteOrder(int byteOrderMark)
{
	_flipBytes = byteOrderMark != 0xFEFF;
}


const char* UTF16Encoding::canonicalName() const
{
	return _names[0];
}


bool UTF16Encoding::isA(const std::string& encodingName) const
{
	for (const char** name = _names; *name != nullptr; ++name)
	{
		if (Poco::icompare(encodingName, *name) == 0)
			return true;
	}
	return false;
}


const TextEncoding::CharacterMap& UTF16Encoding::characterMap() const
{
	return _charMap;
}


int UTF16Encoding::convert(const unsigned char* bytes) const
{
	return UTF16Encoding::queryConvert(bytes, PAIR_LENGTH);
}


int UTF16Encoding::convert(int ch, unsigned char* bytes, int length) const
{
	if (ch < FIRST_SUPPLEMENTARY)
	{
		if (bytes != nullptr && length >= UNIT_LENGTH)
		{
			writeUnit(ch, bytes, _flipBytes);
		}
		return UNIT_LENGTH;
	}
	else
	{
		if (bytes != nullptr && length >= PAIR_LENGTH)
		{
			const int offset = ch - FIRST_SUPPLEMENTARY;
			writeUnit(FIRST_HIGH_SURROGATE + ((offset >> PAYLOAD_SHIFT) & PAYLOAD_MASK), bytes, _flipBytes);
			writeUnit(FIRST_LOW_SURROGATE + (offset & PAYLOAD_MASK), bytes + UNIT_LENGTH, _flipBytes);
		}
		return PAIR_LENGTH;
	}
}


int UTF16Encoding::queryConvert(const unsigned char* bytes, int length) const
{
	if (length < UNIT_LENGTH) return -UNIT_LENGTH;

	const int high = readUnit(bytes, _flipBytes);
	if (!isHighSurrogate(high)) return high;
	if (length < PAIR_LENGTH) return -PAIR_LENGTH;

	const int low = readUnit(bytes + UNIT_LENGTH, _flipBytes);
	if (!isLowSurrogate(low)) return MALFORMED_SEQUENCE;
	return ((high & PAYLOAD_MASK) << PAYLOAD_SHIFT) + (low & PAYLOAD_MASK) + FIRST_SUPPLEMENTARY;
}


int UTF16Encoding::sequenceLength(const unsigned char* bytes, int length) const
{
	if (length < UNIT_LENGTH) return -UNIT_LENGTH;
	if (!isHighSurrogate(readUnit(bytes, _flipBytes))) return UNIT_LENGTH;
	if (length < PAIR_LENGTH) return PAIR_LENGTH;

	// A high surrogate without a low surrogate is a sequence of its own.
	return isLowSurrogate(readUnit(bytes + UNIT_LENGTH, _flipBytes)) ? PAIR_LENGTH : UNIT_LENGTH;
}


} // namespace Poco
