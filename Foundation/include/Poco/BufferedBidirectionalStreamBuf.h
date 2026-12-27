//
// BufferedBidirectionalStreamBuf.h
//
// Library: Foundation
// Package: Streams
// Module:  StreamBuf
//
// Definition of template BasicBufferedBidirectionalStreamBuf and class BufferedBidirectionalStreamBuf.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_BufferedBidirectionalStreamBuf_INCLUDED
#define Foundation_BufferedBidirectionalStreamBuf_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/BufferAllocator.h"
#include "Poco/StreamUtil.h"
#include <streambuf>
#include <iosfwd>
#include <ios>


namespace Poco {


template <typename ch, typename tr, typename ba = BufferAllocator<ch>>
class BasicBufferedBidirectionalStreamBuf: public std::basic_streambuf<ch, tr>
	/// This is an implementation of a buffered bidirectional
	/// streambuf that greatly simplifies the implementation of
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
	/// In contrast to BasicBufferedStreambuf, this class supports
	/// simultaneous read and write access, so in addition to
	/// istream and ostream this streambuf can also be used
	/// for implementing an iostream.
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
	BasicBufferedBidirectionalStreamBuf(std::streamsize bufferSize, openmode mode):
		_bufsize(bufferSize),
		_pReadBuffer(Allocator::allocate(_bufsize)),
		_pWriteBuffer(Allocator::allocate(_bufsize)),
		_mode(mode)
	{
		resetBuffers();
	}

	~BasicBufferedBidirectionalStreamBuf() override
	{
		Allocator::deallocate(_pReadBuffer, _bufsize);
		Allocator::deallocate(_pWriteBuffer, _bufsize);
	}

	BasicBufferedBidirectionalStreamBuf(const BasicBufferedBidirectionalStreamBuf&) = delete;
	BasicBufferedBidirectionalStreamBuf& operator = (const BasicBufferedBidirectionalStreamBuf&) = delete;

	int_type overflow(int_type c) override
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

	int_type underflow() override
	{
		if (!(_mode & IOS::in)) return char_traits::eof();

		if (this->gptr() != nullptr && (this->gptr() < this->egptr()))
			return char_traits::to_int_type(*this->gptr());

		int putback = static_cast<int>(this->gptr() - this->eback());
		if (putback > PUTBACK_SIZE) putback = static_cast<int>(PUTBACK_SIZE);

		char_traits::move(_pReadBuffer + (PUTBACK_SIZE - putback), this->gptr() - putback, putback);
		// Only the putback characters stay readable if the device fails or throws.
		this->setg(_pReadBuffer + (PUTBACK_SIZE - putback), _pReadBuffer + PUTBACK_SIZE, _pReadBuffer + PUTBACK_SIZE);

		std::streamsize n = readFromDevice(_pReadBuffer + PUTBACK_SIZE, _bufsize - PUTBACK_SIZE);
		if (n <= 0) return char_traits::eof();

		this->setg(_pReadBuffer + (PUTBACK_SIZE - putback), _pReadBuffer + PUTBACK_SIZE, _pReadBuffer + PUTBACK_SIZE + n);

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

protected:
	std::streamsize xsputn(const char_type* buffer, std::streamsize length) override;
		/// Writes a block of at least the buffer size directly to the device
		/// if direct writes are allowed; otherwise through the buffer.

	std::streamsize xsgetn(char_type* buffer, std::streamsize length) override;
		/// After the characters in the buffer, reads directly from the device
		/// while at least the buffer size is still wanted, if direct reads are
		/// allowed; the rest through the buffer. After a direct read, the last
		/// four characters can be put back.

	void setMode(openmode mode)
	{
		_mode = mode;
	}

	[[nodiscard]] openmode getMode() const
	{
		return _mode;
	}

	void setDirectTransfer(openmode which)
		/// Lets blocks of at least the buffer size bypass the buffer: reads if
		/// which contains std::ios::in, writes if it contains std::ios::out.
		/// Off by default. Allow it only if readBlockFromDevice() and
		/// writeToDevice() accept up to 65536 characters, or the buffer size
		/// if larger, and a failed write need not be repeated with the same
		/// arguments.
	{
		_directTransfer = which;
	}

	[[nodiscard]] openmode getDirectTransfer() const
		/// Returns the directions set with setDirectTransfer().
	{
		return _directTransfer;
	}

	void resetBuffers()
	{
		this->setg(_pReadBuffer + PUTBACK_SIZE, _pReadBuffer + PUTBACK_SIZE, _pReadBuffer + PUTBACK_SIZE);
		this->setp(_pWriteBuffer, _pWriteBuffer + _bufsize);
	}

	virtual bool resizeBuffer(std::streamsize bufferSize)
	{
		if (_bufsize != bufferSize)
		{
			Allocator::deallocate(_pReadBuffer, _bufsize);
			Allocator::deallocate(_pWriteBuffer, _bufsize);

			_bufsize = bufferSize;
			_pReadBuffer = Allocator::allocate(_bufsize);
			_pWriteBuffer = Allocator::allocate(_bufsize);
		}
		resetBuffers();

		return true;
	}

private:
	static constexpr std::streamsize MAX_DIRECT_TRANSFER = 65536;
		/// Per-call limit of a direct transfer, unless the buffer is larger.

	static constexpr std::streamsize PUTBACK_SIZE = 4;
		/// Characters kept before the get area for putback.

	virtual std::streamsize readFromDevice(char_type* /*buffer*/, std::streamsize /*length*/)
	{
		return 0;
	}

	virtual std::streamsize readBlockFromDevice(char_type* buffer, std::streamsize length)
		/// Reads for a direct transfer; returns as readFromDevice(), which the
		/// default calls.
	{
		return readFromDevice(buffer, length);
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

	[[nodiscard]] std::streamsize directTransferLimit() const
	{
		return (_bufsize > MAX_DIRECT_TRANSFER) ? _bufsize : MAX_DIRECT_TRANSFER;
	}

	[[nodiscard]] std::streamsize writeDirect(const char_type* buffer, std::streamsize length);
		/// Writes the block directly; the put area must be empty. Returns
		/// length, or after a failure the characters written plus those kept by
		/// keepUnwritten(). On an exception, keeps the same ones and rethrows.

	std::streamsize keepUnwritten(const char_type* buffer, std::streamsize written, std::streamsize length);
		/// Keeps in the put area the unwritten rest of the buffer-sized chunk in
		/// which the write failed, as a flush through the buffer would, and
		/// returns the number kept.

	[[nodiscard]] std::streamsize readDirect(char_type* buffer, std::streamsize delivered, std::streamsize length);
		/// Reads directly into buffer after the delivered characters while at
		/// least the buffer size is still wanted, until the end of the input;
		/// returns the number of characters in buffer. If it read any, the last
		/// ones become the putback area, also on an exception.

	void keepPutback(const char_type* buffer, std::streamsize delivered);
		/// Makes the last delivered characters, at most PUTBACK_SIZE, the
		/// putback area and empties the get area.

	std::streamsize _bufsize {0};
	char_type*      _pReadBuffer {nullptr};
	char_type*      _pWriteBuffer {nullptr};
	openmode        _mode {0};
	openmode        _directTransfer {};
};


template <typename ch, typename tr, typename ba>
std::streamsize BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::xsputn(const char_type* buffer, std::streamsize length)
{
	if (length > 0 && (_mode & IOS::out) && length <= this->epptr() - this->pptr())
	{
		char_traits::copy(this->pptr(), buffer, static_cast<std::size_t>(length));
		this->pbump(static_cast<int>(length));
		return length;
	}
	if (!(_directTransfer & IOS::out) || !(_mode & IOS::out) || length < _bufsize)
		return Base::xsputn(buffer, length);

	std::streamsize copied = 0;
	if (this->pptr() > this->pbase())
	{
		copied = this->epptr() - this->pptr();
		char_traits::copy(this->pptr(), buffer, static_cast<std::size_t>(copied));
		this->pbump(static_cast<int>(copied));
		if (flushBuffer() == -1) return copied;
		if (length - copied < _bufsize) return copied + Base::xsputn(buffer + copied, length - copied);
	}
	return copied + writeDirect(buffer + copied, length - copied);
}


template <typename ch, typename tr, typename ba>
std::streamsize BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::xsgetn(char_type* buffer, std::streamsize length)
{
	if (length <= 0 || !(_mode & IOS::in)) return Base::xsgetn(buffer, length);

	const std::streamsize available = this->egptr() - this->gptr();
	std::streamsize delivered = (available < length) ? available : length;
	char_traits::copy(buffer, this->gptr(), static_cast<std::size_t>(delivered));
	this->gbump(static_cast<int>(delivered));
	if (!(_directTransfer & IOS::in) || length - delivered < _bufsize)
		return delivered + Base::xsgetn(buffer + delivered, length - delivered);

	delivered = readDirect(buffer, delivered, length);
	if (length - delivered >= _bufsize) return delivered; // end of the input
	return delivered + Base::xsgetn(buffer + delivered, length - delivered);
}


template <typename ch, typename tr, typename ba>
std::streamsize BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::writeDirect(const char_type* buffer, std::streamsize length)
{
	const std::streamsize limit = directTransferLimit();
	std::streamsize written = 0;
	try
	{
		while (written < length)
		{
			const std::streamsize rest = length - written;
			const std::streamsize n = writeToDevice(buffer + written, (rest < limit) ? rest : limit);
			if (n <= 0) return written + keepUnwritten(buffer, written, length);
			written += n;
		}
	}
	catch (...)
	{
		keepUnwritten(buffer, written, length);
		throw;
	}
	return length;
}


template <typename ch, typename tr, typename ba>
std::streamsize BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::keepUnwritten(const char_type* buffer, std::streamsize written, std::streamsize length)
{
	const std::streamsize rest = length - written;
	const std::streamsize chunkRest = _bufsize - written % _bufsize;
	const std::streamsize kept = (rest < chunkRest) ? rest : chunkRest;
	char_traits::copy(this->pbase(), buffer + written, static_cast<std::size_t>(kept));
	this->pbump(static_cast<int>(kept));
	return kept;
}


template <typename ch, typename tr, typename ba>
std::streamsize BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::readDirect(char_type* buffer, std::streamsize delivered, std::streamsize length)
{
	const std::streamsize limit = directTransferLimit();
	const std::streamsize start = delivered;
	try
	{
		while (length - delivered >= _bufsize)
		{
			const std::streamsize wanted = length - delivered;
			const std::streamsize n = readBlockFromDevice(buffer + delivered, (wanted < limit) ? wanted : limit);
			if (n <= 0) break;
			delivered += n;
		}
	}
	catch (...)
	{
		if (delivered > start) keepPutback(buffer, delivered);
		throw;
	}
	if (delivered > start) keepPutback(buffer, delivered);
	return delivered;
}


template <typename ch, typename tr, typename ba>
void BasicBufferedBidirectionalStreamBuf<ch, tr, ba>::keepPutback(const char_type* buffer, std::streamsize delivered)
{
	const std::streamsize putback = (delivered < PUTBACK_SIZE) ? delivered : PUTBACK_SIZE;
	char_traits::copy(_pReadBuffer + (PUTBACK_SIZE - putback), buffer + (delivered - putback), static_cast<std::size_t>(putback));
	this->setg(_pReadBuffer + (PUTBACK_SIZE - putback), _pReadBuffer + PUTBACK_SIZE, _pReadBuffer + PUTBACK_SIZE);
}


//
// We provide an instantiation for char.
//

// With MinGW, a DLL does not export the inline members of an explicit instantiation,
// so code that uses the template instantiates it itself.
#if !defined(POCO_COMPILER_MINGW)
#if defined(POCO_OS_FAMILY_WINDOWS) && defined(Foundation_EXPORTS)
extern template class BasicBufferedBidirectionalStreamBuf<char, std::char_traits<char>>;
#else
extern template class Foundation_API BasicBufferedBidirectionalStreamBuf<char, std::char_traits<char>>;
#endif
#endif

using BufferedBidirectionalStreamBuf = BasicBufferedBidirectionalStreamBuf<char, std::char_traits<char>>;

} // namespace Poco


#endif // Foundation_BufferedBidirectionalStreamBuf_INCLUDED
