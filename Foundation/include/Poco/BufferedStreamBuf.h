//
// BufferedStreamBuf.h
//
// Library: Foundation
// Package: Streams
// Module:  StreamBuf
//
// Definition of template BasicBufferedStreamBuf and class BufferedStreamBuf.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_BufferedStreamBuf_INCLUDED
#define Foundation_BufferedStreamBuf_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/BufferAllocator.h"
#include "Poco/StreamUtil.h"
#include <streambuf>
#include <iosfwd>
#include <ios>


namespace Poco {


template <typename ch, typename tr, typename ba = BufferAllocator<ch>>
class BasicBufferedStreamBuf: public std::basic_streambuf<ch, tr>
	/// This is an implementation of a buffered streambuf
	/// that greatly simplifies the implementation of
	/// custom streambufs of various kinds.
	/// Derived classes only have to override the methods
	/// readFromDevice() or writeToDevice().
	///
	/// writeToDevice() may write fewer bytes than requested and
	/// returns the number of bytes written; it is called again for
	/// the rest. A return value of 0 or less is a failure.
	/// After a failure, only the bytes that writeToDevice() has not
	/// accepted stay in the buffer.
	///
	/// This streambuf only supports unidirectional streams.
	/// In other words, the BasicBufferedStreamBuf can be
	/// used for the implementation of an istream or an
	/// ostream, but not for an iostream.
{
protected:
	using Base = std::basic_streambuf<ch, tr>;
	using IOS = std::basic_ios<ch, tr>;
	using char_type = ch;
	using char_traits = tr;
	using Allocator = ba;
	using int_type = typename Base::int_type;
	using pos_type = typename Base::pos_type;
	using off_type = typename Base::off_type;
	using openmode = typename IOS::openmode;

public:
	BasicBufferedStreamBuf(std::streamsize bufferSize, openmode mode):
		_bufsize(bufferSize),
		_pBuffer(Allocator::allocate(_bufsize)),
		_mode(mode)
	{
		this->setg(_pBuffer + 4, _pBuffer + 4, _pBuffer + 4);
		this->setp(_pBuffer, _pBuffer + _bufsize);
	}

	~BasicBufferedStreamBuf() override
	{
		try
		{
			Allocator::deallocate(_pBuffer, _bufsize);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	BasicBufferedStreamBuf(const BasicBufferedStreamBuf&) = delete;
	BasicBufferedStreamBuf& operator=(const BasicBufferedStreamBuf&) = delete;

	[[nodiscard]] int_type overflow(int_type c) override
	{
		if (!(_mode & IOS::out)) return char_traits::eof();

		if (flushBuffer() == static_cast<std::streamsize>(-1)) return char_traits::eof();
		if (c != char_traits::eof())
		{
			*this->pptr() = char_traits::to_char_type(c);
			this->pbump(1);
		}

		return c;
	}

	[[nodiscard]] int_type underflow() override
	{
		if (!(_mode & IOS::in)) return char_traits::eof();

		if (this->gptr() != nullptr && (this->gptr() < this->egptr()))
			return char_traits::to_int_type(*this->gptr());

		int putback = static_cast<int>(this->gptr() - this->eback());
		if (putback > 4) putback = 4;

		char_traits::move(_pBuffer + (4 - putback), this->gptr() - putback, putback);
		// Only the putback characters stay readable if the device fails or throws.
		this->setg(_pBuffer + (4 - putback), _pBuffer + 4, _pBuffer + 4);

		std::streamsize n = readFromDevice(_pBuffer + 4, _bufsize - 4);
		if (n <= 0) return char_traits::eof();

		this->setg(_pBuffer + (4 - putback), _pBuffer + 4, _pBuffer + 4 + n);

		// return next character
		return char_traits::to_int_type(*this->gptr());
	}

	int sync() override
	{
		if (this->pptr() != nullptr && this->pptr() > this->pbase())
		{
			if (flushBuffer() == -1) return -1;
		}
		return 0;
	}

	std::streamsize xsgetn(char_type* buffer, std::streamsize length) override
		/// Bulk read override. The default streambuf::xsgetn calls
		/// sbumpc() per byte; this override copies directly from the
		/// internal buffer and refills via readFromDevice() as needed.
	{
		if (!(_mode & IOS::in)) return 0;

		std::streamsize total = 0;
		while (length > 0)
		{
			// First try to use data already in the buffer
			std::streamsize avail = this->egptr() - this->gptr();
			if (avail > 0)
			{
				std::streamsize toCopy = (avail < length) ? avail : length;
				char_traits::copy(buffer, this->gptr(), toCopy);
				this->setg(this->eback(), this->gptr() + toCopy, this->egptr());
				buffer += toCopy;
				length -= toCopy;
				total += toCopy;
				continue;
			}
			// Buffer empty -- trigger underflow to refill
			if (char_traits::eq_int_type(underflow(), char_traits::eof()))
				break;
			// underflow filled the buffer; loop back to copy from it
		}
		return total;
	}

protected:
	void setMode(openmode mode)
	{
		_mode = mode;
	}

	[[nodiscard]] openmode getMode() const
	{
		return _mode;
	}

private:
	virtual std::streamsize readFromDevice(char_type* /*buffer*/, std::streamsize /*length*/)
	{
		return 0;
	}

	virtual std::streamsize writeToDevice(const char_type* /*buffer*/, std::streamsize /*length*/)
	{
		return 0;
	}

	std::streamsize flushBuffer()
	{
		const std::streamsize n = this->pptr() - this->pbase();
		std::streamsize written = 0;
		try
		{
			while (written < n)
			{
				const std::streamsize r = writeToDevice(this->pbase() + written, n - written);
				if (r <= 0)
				{
					discardWritten(written, n);
					return -1;
				}
				written += r;
			}
		}
		catch (...)
		{
			discardWritten(written, n);
			throw;
		}
		this->pbump(static_cast<int>(-n));
		return n;
	}

	void discardWritten(std::streamsize written, std::streamsize n)
		/// Keeps only the buffered bytes the device has not accepted, so that
		/// a retried flush does not write the accepted ones again.
	{
		if (written == 0) return;
		char_traits::move(this->pbase(), this->pbase() + written, static_cast<std::size_t>(n - written));
		this->pbump(static_cast<int>(-written));
	}

	std::streamsize _bufsize;
	char_type*      _pBuffer;
	openmode        _mode;
};

//
// We provide an instantiation for char.
//

// With MinGW, a DLL does not export the inline members of an explicit instantiation,
// so code that uses the template instantiates it itself.
#if !defined(POCO_COMPILER_MINGW)
#if defined(POCO_OS_FAMILY_WINDOWS) && defined(Foundation_EXPORTS)
extern template class BasicBufferedStreamBuf<char, std::char_traits<char>>;
#else
extern template class Foundation_API BasicBufferedStreamBuf<char, std::char_traits<char>>;
#endif
#endif

using BufferedStreamBuf = BasicBufferedStreamBuf<char, std::char_traits<char>>;


} // namespace Poco


#endif // Foundation_BufferedStreamBuf_INCLUDED
