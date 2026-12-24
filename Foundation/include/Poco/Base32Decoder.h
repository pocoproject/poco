//
// Base32Decoder.h
//
// Library: Foundation
// Package: Streams
// Module:  Base32
//
// Definition of class Base32Decoder.
//
// Copyright (c) 2004-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Base32Decoder_INCLUDED
#define Foundation_Base32Decoder_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/UnbufferedStreamBuf.h"
#include <istream>


namespace Poco {


class Foundation_API Base32DecoderBuf: public UnbufferedStreamBuf
	/// This streambuf base32-decodes all data read
	/// from the istream connected to it.
	///
	/// Note: For performance reasons, the characters
	/// are read directly from the given istream's
	/// underlying streambuf, so the state
	/// of the istream will not reflect that of
	/// its streambuf.
{
public:
	explicit Base32DecoderBuf(std::istream& istr, int options = 0);
	Base32DecoderBuf(const Base32DecoderBuf&) = delete;
	Base32DecoderBuf& operator = (const Base32DecoderBuf&) = delete;
	~Base32DecoderBuf() override;

private:
	int readFromDevice() override;
	int readOne();

	static const unsigned char* encoding(int options);

	unsigned char   _group[8];
	int             _groupLength = 0;
	int             _groupIndex = 0;
	std::streamoff  _pos = 0;
	std::streambuf& _buf;
	const unsigned char* _encoding;

	static const unsigned char REVERSE_DEFAULT_ENCODING[256];
	static const unsigned char REVERSE_HEX_ENCODING[256];
	static const unsigned char REVERSE_CROCKFORD_ENCODING[256];
};


class Foundation_API Base32DecoderIOS: public virtual std::ios
	/// The base class for Base32Decoder.
	///
	/// This class is needed to ensure the correct initialization
	/// order of the stream buffer and base classes.
{
public:
	explicit Base32DecoderIOS(std::istream& istr, int options = 0);
	Base32DecoderIOS(const Base32DecoderIOS&) = delete;
	Base32DecoderIOS& operator = (const Base32DecoderIOS&) = delete;
	~Base32DecoderIOS() override;
	[[nodiscard]] Base32DecoderBuf* rdbuf();

protected:
	Base32DecoderBuf _buf;
};


class Foundation_API Base32Decoder: public Base32DecoderIOS, public std::istream
	/// This istream base32-decodes all data
	/// read from the istream connected to it.
	///
	/// The class implements RFC 4648 - https://tools.ietf.org/html/rfc4648
	/// and additionally supports decoding of Crockford Base 32 encoded
	/// data.
	///
	/// Note: For performance reasons, the characters
	/// are read directly from the given istream's
	/// underlying streambuf, so the state
	/// of the istream will not reflect that of
	/// its streambuf.
{
public:
	explicit Base32Decoder(std::istream& istr, int options = 0);
		/// Creates the Base32Decoder with the given options.
		/// See Base32EncodingOptions for valid options.

	Base32Decoder(const Base32Decoder&) = delete;
	Base32Decoder& operator = (const Base32Decoder&) = delete;

	~Base32Decoder() override;
};


} // namespace Poco


#endif // Foundation_Base32Decoder_INCLUDED
