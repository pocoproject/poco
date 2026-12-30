//
// CryptoStream.cpp
//
// Library: Crypto
// Package: Cipher
// Module:  CryptoStream
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/CryptoStream.h"
#include "Poco/Crypto/CryptoTransform.h"
#include "Poco/Crypto/Cipher.h"
#include "Poco/Exception.h"
#include <algorithm>


namespace Poco::Crypto {


//
// CryptoStreamBuf
//


CryptoStreamBuf::CryptoStreamBuf(std::istream& istr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	Poco::BufferedStreamBuf(bufferSize, std::ios::in),
	_pTransform(pTransform),
	_pIstr(&istr),
	_pOstr(nullptr),
	_buffer(static_cast<std::size_t>(bufferSize))
{
	poco_check_ptr (pTransform);
	poco_assert (bufferSize > static_cast<std::streamsize>(2 * pTransform->blockSize()));
}


CryptoStreamBuf::CryptoStreamBuf(std::ostream& ostr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	Poco::BufferedStreamBuf(bufferSize, std::ios::out),
	_pTransform(pTransform),
	_pIstr(nullptr),
	_pOstr(&ostr),
	_buffer(static_cast<std::size_t>(bufferSize))
{
	poco_check_ptr (pTransform);
	poco_assert (bufferSize > static_cast<std::streamsize>(2 * pTransform->blockSize()));
}


CryptoStreamBuf::~CryptoStreamBuf()
{
	try
	{
		close();
	}
	catch (...)
	{
	}
}


void CryptoStreamBuf::close()
{
	sync();

	if (_pIstr != nullptr)
	{
		_pIstr = nullptr;
	}
	else if (_pOstr != nullptr)
	{
		// Close can be called multiple times. By zeroing the pointer we make
		// sure that we call finalize() only once, even if an exception is
		// thrown.
		std::ostream* pOstr = _pOstr;
		_pOstr = nullptr;

		// Finalize transformation.
		std::streamsize n = _pTransform->finalize(_buffer.begin(), static_cast<std::streamsize>(_buffer.size()));

		if (n > 0)
		{
			pOstr->write(reinterpret_cast<char*>(_buffer.begin()), n);
			if (!pOstr->good())
				throw Poco::IOException("Output stream failure");
		}
	}
}


std::streamsize CryptoStreamBuf::readFromDevice(char* buffer, std::streamsize length)
{
	if (_pIstr == nullptr)
		return 0;

	std::streamsize count = 0;

	while (!_eof)
	{
		std::streamsize m = (length - count)/2 - static_cast<std::streamsize>(_pTransform->blockSize());

		// Make sure we can read at least one more block. Explicitely check
		// for m < 0 since blockSize() returns an unsigned int and the
		// comparison might give false results for m < 0.
		if (m <= 0)
			break;

		std::streamsize n = 0;

		if (_pIstr->good())
		{
			_pIstr->read(reinterpret_cast<char*>(_buffer.begin()), m);
			n = _pIstr->gcount();
		}

		if (n == 0)
		{
			_eof = true;

			// No more data, finalize transformation
			count += _pTransform->finalize(
				reinterpret_cast<unsigned char*>(buffer + count),
				length - count);
		}
		else
		{
			// Transform next chunk of data
			count += _pTransform->transform(
				_buffer.begin(),
				n,
				reinterpret_cast<unsigned char*>(buffer + count),
				length - count);
		}
	}

	return count;
}


std::streamsize CryptoStreamBuf::writeToDevice(const char* buffer, std::streamsize length)
{
	if (_pOstr == nullptr)
		return 0;

	std::size_t maxChunkSize = _buffer.size()/2;
	std::size_t count = 0;

	while (count < static_cast<std::size_t>(length))
	{
		// Truncate chunk size so that the maximum output fits into _buffer.
		std::size_t n = static_cast<std::size_t>(length) - count;
		if (n > maxChunkSize)
			n = maxChunkSize;

		// Transform next chunk of data
		std::streamsize k = _pTransform->transform(
			reinterpret_cast<const unsigned char*>(buffer + count),
			static_cast<std::streamsize>(n),
			_buffer.begin(),
			static_cast<std::streamsize>(_buffer.size()));

		// Attention: (n != k) might be true. In count, we have to track how
		// many bytes from buffer have been consumed, not how many bytes have
		// been written to _pOstr!
		count += n;

		if (k > 0)
		{
			_pOstr->write(reinterpret_cast<const char*>(_buffer.begin()), k);
			if (!_pOstr->good())
				throw Poco::IOException("Output stream failure");
		}
	}

	return static_cast<std::streamsize>(count);
}


//
// CryptoIOS
//


CryptoIOS::CryptoIOS(std::istream& istr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	_buf(istr, pTransform, bufferSize)
{
	poco_ios_init(&_buf);
}


CryptoIOS::CryptoIOS(std::ostream& ostr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	_buf(ostr, pTransform, bufferSize)
{
	poco_ios_init(&_buf);
}


CryptoIOS::~CryptoIOS() = default;


CryptoStreamBuf* CryptoIOS::rdbuf()
{
	return &_buf;
}


//
// CryptoInputStream
//


CryptoInputStream::CryptoInputStream(std::istream& istr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	std::istream(&_buf),
	CryptoIOS(istr, pTransform, bufferSize)
{
}


CryptoInputStream::CryptoInputStream(std::istream& istr, Cipher& cipher, std::streamsize bufferSize):
	std::istream(&_buf),
	CryptoIOS(istr, cipher.createEncryptor(), bufferSize)
{
}


CryptoInputStream::~CryptoInputStream() = default;


//
// CryptoOutputStream
//


CryptoOutputStream::CryptoOutputStream(std::ostream& ostr, CryptoTransform::Ptr pTransform, std::streamsize bufferSize):
	std::ostream(&_buf),
	CryptoIOS(ostr, pTransform, bufferSize)
{
}


CryptoOutputStream::CryptoOutputStream(std::ostream& ostr, Cipher& cipher, std::streamsize bufferSize):
	std::ostream(&_buf),
	CryptoIOS(ostr, cipher.createDecryptor(), bufferSize)
{
}


CryptoOutputStream::~CryptoOutputStream() = default;


void CryptoOutputStream::close()
{
	_buf.close();
}


//
// EncryptingInputStream
//


EncryptingInputStream::EncryptingInputStream(std::istream& istr, Cipher& cipher, std::streamsize bufferSize):
	std::istream(&_buf),
	CryptoIOS(istr, cipher.createEncryptor(), bufferSize)
{
}


EncryptingInputStream::~EncryptingInputStream() = default;


//
// EncryptingOuputStream
//


EncryptingOutputStream::EncryptingOutputStream(std::ostream& ostr, Cipher& cipher, std::streamsize bufferSize):
	std::ostream(&_buf),
	CryptoIOS(ostr, cipher.createEncryptor(), bufferSize)
{
}


EncryptingOutputStream::~EncryptingOutputStream() = default;


void EncryptingOutputStream::close()
{
	_buf.close();
}


//
// DecryptingInputStream
//


DecryptingInputStream::DecryptingInputStream(std::istream& istr, Cipher& cipher, std::streamsize bufferSize):
	std::istream(&_buf),
	CryptoIOS(istr, cipher.createDecryptor(), bufferSize)
{
}


DecryptingInputStream::~DecryptingInputStream() = default;


//
// DecryptingOuputStream
//


DecryptingOutputStream::DecryptingOutputStream(std::ostream& ostr, Cipher& cipher, std::streamsize bufferSize):
	std::ostream(&_buf),
	CryptoIOS(ostr, cipher.createDecryptor(), bufferSize)
{
}


DecryptingOutputStream::~DecryptingOutputStream() = default;


void DecryptingOutputStream::close()
{
	_buf.close();
}


} // namespace Poco::Crypto
