//
// FaultyEncoding.h
//
// Definition of text encodings that return invalid sequence lengths, and
// of invalid texts, for the tests of the classes that decode text.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FaultyEncoding_INCLUDED
#define FaultyEncoding_INCLUDED


#include "Poco/Ascii.h"
#include "Poco/Latin1Encoding.h"
#include "Poco/UTF16Encoding.h"
#include "Poco/UTF8Encoding.h"
#include <string>
#include <vector>


class FaultyEncoding: public Poco::Latin1Encoding
	/// Always returns the given values, as a faulty encoding could.
{
public:
	explicit FaultyEncoding(int n);
		/// Uses n for queryConvert() and for sequenceLength().

	FaultyEncoding(int character, int length);

	int queryConvert(const unsigned char* bytes, int length) const override;
	int sequenceLength(const unsigned char* bytes, int length) const override;

private:
	int _character;
	int _length;
};


class GrowingEncoding: public Poco::Latin1Encoding
	/// Always asks for one byte more than it is given, as a faulty
	/// encoding could.
{
public:
	int queryConvert(const unsigned char* bytes, int length) const override;
};


class LongOutputEncoding: public Poco::Latin1Encoding
	/// Returns a sequence length larger than the given buffer, as a faulty
	/// encoding could.
{
public:
	using Poco::Latin1Encoding::convert;

	int convert(int ch, unsigned char* bytes, int length) const override;
};


class FourByteEncoding: public Poco::Latin1Encoding
	/// A byte from 0xF0 on begins a sequence of four bytes, of which the
	/// others are 0x80 or greater. Answers only at the lengths that it
	/// asks for, as an encoding of a user could.
{
public:
	int queryConvert(const unsigned char* bytes, int length) const override;
	int sequenceLength(const unsigned char* bytes, int length) const override;

private:
	static constexpr unsigned char FIRST_LEAD = 0xF0;
	static constexpr unsigned char FIRST_CONTINUATION = 0x80;
	static constexpr int FIRST_CHARACTER = 0x10000;
};


class DefaultLengthEncoding: public FourByteEncoding
	/// A FourByteEncoding that does not override the sequenceLength()
	/// function of TextEncoding.
{
public:
	int sequenceLength(const unsigned char* bytes, int length) const override;
};


class StepwiseEncoding: public Poco::Latin1Encoding
	/// A byte from 0x80 on begins a sequence of two bytes, or of four if
	/// the second one is a digit, as in GB 18030. The length of the
	/// sequence is known only from the second byte on.
{
public:
	int queryConvert(const unsigned char* bytes, int length) const override;
	int sequenceLength(const unsigned char* bytes, int length) const override;
};


struct DecodingCase
	/// A text and the result of decoding it.
{
	const Poco::TextEncoding& encoding;
	std::string text;
	std::string expected; /// in UTF-8, with '?' for each invalid sequence
	int errors;
};


//
// inlines
//
inline FaultyEncoding::FaultyEncoding(int n):
	FaultyEncoding(n, n)
{
}


inline FaultyEncoding::FaultyEncoding(int character, int length):
	_character(character),
	_length(length)
{
}


inline int FaultyEncoding::queryConvert(const unsigned char* /*bytes*/, int /*length*/) const
{
	return _character;
}


inline int FaultyEncoding::sequenceLength(const unsigned char* /*bytes*/, int /*length*/) const
{
	return _length;
}


inline int GrowingEncoding::queryConvert(const unsigned char* /*bytes*/, int length) const
{
	return -length - 1;
}


inline int LongOutputEncoding::convert(int /*ch*/, unsigned char* /*bytes*/, int /*length*/) const
{
	return Poco::TextEncoding::MAX_SEQUENCE_LENGTH + 1;
}


inline int FourByteEncoding::queryConvert(const unsigned char* bytes, int length) const
{
	if (bytes[0] < FIRST_LEAD) return bytes[0];
	if (length == 1) return -MAX_SEQUENCE_LENGTH;
	if (length != MAX_SEQUENCE_LENGTH) return MALFORMED_SEQUENCE;
	for (int i = 1; i < length; ++i)
	{
		if (bytes[i] < FIRST_CONTINUATION) return MALFORMED_SEQUENCE;
	}
	return FIRST_CHARACTER + bytes[length - 1];
}


inline int FourByteEncoding::sequenceLength(const unsigned char* bytes, int /*length*/) const
{
	return bytes[0] < FIRST_LEAD ? 1 : MAX_SEQUENCE_LENGTH;
}


inline int DefaultLengthEncoding::sequenceLength(const unsigned char* bytes, int length) const
{
	return Poco::TextEncoding::sequenceLength(bytes, length);
}


inline int StepwiseEncoding::queryConvert(const unsigned char* bytes, int length) const
{
	const int n = sequenceLength(bytes, length);
	return n == length ? bytes[length - 1] : n;
}


inline int StepwiseEncoding::sequenceLength(const unsigned char* bytes, int length) const
{
	if (Poco::Ascii::isAscii(bytes[0])) return 1;
	switch (length)
	{
	case 1:
		return -2;
	case 2:
		return Poco::Ascii::isDigit(bytes[1]) ? -MAX_SEQUENCE_LENGTH : 2;
	case MAX_SEQUENCE_LENGTH:
		return MAX_SEQUENCE_LENGTH;
	default:
		return MALFORMED_SEQUENCE;
	}
}


[[nodiscard]] inline const std::vector<DecodingCase>& invalidTexts()
	/// Texts with invalid sequences. Each lead byte is followed by as
	/// many bytes as it announces.
{
	using namespace std::string_literals;
	static const Poco::UTF8Encoding utf8;
	static const Poco::UTF16Encoding utf16LE(Poco::UTF16Encoding::LITTLE_ENDIAN_BYTE_ORDER);
	static const Poco::UTF16Encoding utf16BE(Poco::UTF16Encoding::BIG_ENDIAN_BYTE_ORDER);
	static const std::vector<DecodingCase> cases =
	{
		// interrupted by ASCII and by another multi-byte character
		{utf8, "\xC3" "ab", "?ab", 1},
		{utf8, "\xE2" "abc", "?abc", 1},
		{utf8, "\xE2\x82" "ab", "?ab", 1},
		{utf8, "\xF0\x9F\x98" "ab", "?ab", 1},
		{utf8, "\xE2\x82\xC3\xA4" "a", "?\xC3\xA4" "a", 1},
		{utf8, "\xF0\x9F\xE2\x82\xAC", "?\xE2\x82\xAC", 1},
		// overlong, surrogate, above U+10FFFF
		{utf8, "\xC0\x80" "a", "??a", 2},
		{utf8, "\xE0\x80\x80" "a", "???a", 3},
		{utf8, "\xF0\x80\x80\x80" "a", "????a", 4},
		{utf8, "\xED\xA0\x80" "a", "???a", 3},
		{utf8, "\xF4\x90\x80\x80" "a", "????a", 4},
		{utf8, "\xF5\x80\x80\x80" "a", "????a", 4},
		// Tables 3-8 to 3-11 of the Unicode Standard
		{utf8, "\xC0\xAF\xE0\x80\xBF\xF0\x81\x82\x41", "????????A", 8},
		{utf8, "\xED\xA0\x80\xED\xBF\xBF\xED\xAF\x41", "????????A", 8},
		{utf8, "\xF4\x91\x92\x93\xFF\x41\x80\xBF\x42", "?????A??B", 7},
		{utf8, "\xE1\x80\xE2\xF0\x91\x92\xF1\xBF\x41" "BC", "????ABC", 4},
		// unpaired high surrogate before a character and before a surrogate pair
		{utf16LE, "\x00\xD8" "a\0b\0"s, "?ab", 1},
		{utf16LE, "\x00\xD8\x3D\xD8\x00\xDE" "a\0"s, "?\xF0\x9F\x98\x80" "a", 1},
		{utf16BE, "\xD8\x00" "\0a\0b"s, "?ab", 1},
		{utf16BE, "\xD8\x00\xD8\x3D\xDE\x00" "\0a"s, "?\xF0\x9F\x98\x80" "a", 1}
	};
	return cases;
}


[[nodiscard]] inline const std::vector<DecodingCase>& truncatedTexts()
	/// Texts with a lead byte that announces more bytes than the text
	/// has left.
{
	using namespace std::string_literals;
	static const Poco::UTF8Encoding utf8;
	static const Poco::UTF16Encoding utf16LE(Poco::UTF16Encoding::LITTLE_ENDIAN_BYTE_ORDER);
	static const std::vector<DecodingCase> cases =
	{
		{utf8, "a\xF0\x9F\x98", "a?", 1},
		{utf8, "\xE2" "a", "?a", 1},
		{utf8, "\xF0" "ab", "?ab", 1},
		{utf8, "\xE2\x82\xC3", "??", 2},
		{utf16LE, "a\0\x00\xD8"s, "a?", 1},
		{utf16LE, "\x00\xD8" "a"s, "?", 1},
		{utf16LE, "a\0" "b"s, "a?", 1}
	};
	return cases;
}


[[nodiscard]] inline const std::vector<DecodingCase>& userEncodingTexts()
	/// Texts in encodings that a user could write. In a
	/// DefaultLengthEncoding, a decoder skips a single byte for an
	/// invalid sequence.
{
	static const FourByteEncoding fourByteEncoding;
	static const DefaultLengthEncoding defaultLengthEncoding;
	static const StepwiseEncoding stepwiseEncoding;
	static const std::vector<DecodingCase> cases =
	{
		{fourByteEncoding, "a\xF0\x81\x82\x83" "b", "a\xF0\x90\x82\x83" "b", 0},
		{fourByteEncoding, "a\xF0" "bcde", "a?e", 1},
		{defaultLengthEncoding, "a\xF0\x81\x82\x83" "b", "a\xF0\x90\x82\x83" "b", 0},
		{defaultLengthEncoding, "a\xF0" "bcde", "a?bcde", 1},
		{stepwiseEncoding, "a\x81" "bcdef", "abcdef", 0},
		{stepwiseEncoding, "a\x81" "0\x81" "bcd", "abcd", 0}
	};
	return cases;
}


template <typename Iterator>
[[nodiscard]] std::string decodeText(Iterator it, const Iterator& end)
	/// Returns the characters from it to end in UTF-8, with '?' for each
	/// invalid sequence.
{
	const Poco::UTF8Encoding utf8;
	std::string result;
	for (; it != end; ++it)
	{
		const int ch = *it;
		unsigned char bytes[Poco::TextEncoding::MAX_SEQUENCE_LENGTH];
		const int length = utf8.convert(ch < 0 ? '?' : ch, bytes, sizeof(bytes));
		result.append(reinterpret_cast<const char*>(bytes), length);
	}
	return result;
}


#endif // FaultyEncoding_INCLUDED
