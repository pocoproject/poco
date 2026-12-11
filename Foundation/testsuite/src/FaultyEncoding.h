//
// FaultyEncoding.h
//
// Definition of text encodings that return invalid sequence lengths,
// for the tests of the classes that decode text.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FaultyEncoding_INCLUDED
#define FaultyEncoding_INCLUDED


#include "Poco/Latin1Encoding.h"


class FaultyEncoding: public Poco::Latin1Encoding
	/// Always returns the given negative length, as a faulty
	/// encoding could.
{
public:
	explicit FaultyEncoding(int n);

	int queryConvert(const unsigned char* bytes, int length) const override;
	int sequenceLength(const unsigned char* bytes, int length) const override;

private:
	int _n;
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


//
// inlines
//
inline FaultyEncoding::FaultyEncoding(int n):
	_n(n)
{
}


inline int FaultyEncoding::queryConvert(const unsigned char* /*bytes*/, int /*length*/) const
{
	return _n;
}


inline int FaultyEncoding::sequenceLength(const unsigned char* /*bytes*/, int /*length*/) const
{
	return _n;
}


inline int GrowingEncoding::queryConvert(const unsigned char* /*bytes*/, int length) const
{
	return -length - 1;
}


inline int LongOutputEncoding::convert(int /*ch*/, unsigned char* /*bytes*/, int /*length*/) const
{
	return Poco::TextEncoding::MAX_SEQUENCE_LENGTH + 1;
}


#endif // FaultyEncoding_INCLUDED
