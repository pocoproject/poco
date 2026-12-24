//
// Cipher.cpp
//
// Library: Crypto
// Package: Cipher
// Module:  Cipher
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/Cipher.h"
#include "Poco/Crypto/CryptoStream.h"
#include "Poco/Crypto/CryptoTransform.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Base64Decoder.h"
#include "Poco/HexBinaryEncoder.h"
#include "Poco/HexBinaryDecoder.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <sstream>
#include <memory>


namespace Poco::Crypto {


namespace
{
	void copyTransformed(std::istream& source, std::ostream& sink, const CryptoTransform::Ptr& pTransform)
	{
		CryptoOutputStream cryptoStream(sink, pTransform);
		// Otherwise the stream catches the exceptions of the transformation.
		cryptoStream.exceptions(std::ios::badbit);
		StreamCopier::copyStream(source, cryptoStream);
		if (!source.eof()) throw Poco::IOException("Input stream failure");
		cryptoStream.close();
	}
}


Cipher::Cipher() = default;


Cipher::~Cipher() = default;


std::string Cipher::encryptString(const std::string& str, Encoding encoding, bool padding)
{
	std::istringstream source(str);
	std::ostringstream sink;

	encrypt(source, sink, encoding, padding);

	return sink.str();
}


std::string Cipher::decryptString(const std::string& str, Encoding encoding, bool padding)
{
	std::istringstream source(str);
	std::ostringstream sink;

	decrypt(source, sink, encoding, padding);
	return sink.str();
}


void Cipher::encrypt(std::istream& source, std::ostream& sink, Encoding encoding, bool padding)
{
	CryptoTransform::Ptr p = createEncryptor();
	if (!padding) p->setPadding(0);

	switch (encoding)
	{
	case ENC_NONE:
		copyTransformed(source, sink, p);
		break;

	case ENC_BASE64:
	case ENC_BASE64_NO_LF:
		{
			Poco::Base64Encoder encoder(sink);
			if (encoding == ENC_BASE64_NO_LF)
			{
				encoder.rdbuf()->setLineLength(0);
			}
			copyTransformed(source, encoder, p);
			if (encoder.close() == -1) throw Poco::IOException("Output stream failure");
		}
		break;

	case ENC_BINHEX:
	case ENC_BINHEX_NO_LF:
		{
			Poco::HexBinaryEncoder encoder(sink);
			if (encoding == ENC_BINHEX_NO_LF)
			{
				encoder.rdbuf()->setLineLength(0);
			}
			copyTransformed(source, encoder, p);
			if (encoder.close() == -1) throw Poco::IOException("Output stream failure");
		}
		break;

	default:
		throw Poco::InvalidArgumentException("Invalid argument", "encoding");
	}
}


void Cipher::decrypt(std::istream& source, std::ostream& sink, Encoding encoding, bool padding)
{
	CryptoTransform::Ptr p = createDecryptor();
	if (!padding) p->setPadding(0);

	switch (encoding)
	{
	case ENC_NONE:
		copyTransformed(source, sink, p);
		break;

	case ENC_BASE64:
	case ENC_BASE64_NO_LF:
		{
			Poco::Base64Decoder decoder(source);
			decoder.exceptions(std::ios::badbit);
			copyTransformed(decoder, sink, p);
		}
		break;

	case ENC_BINHEX:
	case ENC_BINHEX_NO_LF:
		{
			Poco::HexBinaryDecoder decoder(source);
			decoder.exceptions(std::ios::badbit);
			copyTransformed(decoder, sink, p);
		}
		break;

	default:
		throw Poco::InvalidArgumentException("Invalid argument", "encoding");
	}
}


} // namespace Poco::Crypto
