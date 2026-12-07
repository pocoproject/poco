//
// UnbufferedStreamBuf.h
//
// Library: Foundation
// Package: Streams
// Module:  StreamBuf
//
// Definition of template BasicUnbufferedStreamBuf and class UnbufferedStreamBuf.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_UnbufferedStreamBuf_INCLUDED
#define Foundation_UnbufferedStreamBuf_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/StreamUtil.h"
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <streambuf>
#include <istream>
#include <iosfwd>
#include <ios>


namespace Poco {


template <typename ch, typename tr>
class BasicUnbufferedStreamBuf: public std::basic_streambuf<ch, tr>
	/// This is an implementation of an unbuffered streambuf
	/// that greatly simplifies the implementation of
	/// custom streambufs of various kinds.
	/// Derived classes only have to override the methods
	/// readFromDevice() or writeToDevice().
	///
	/// sgetn(), which istream::read() and StreamCopier use, calls
	/// readBlockFromDevice(), which uses readFromDevice() unless a
	/// derived class overrides it for speed. xsgetn() is final, so
	/// that unget() works after read(). For writing, a derived class
	/// overrides xsputn() for speed. An override must give the same
	/// characters and stream states as the per-character methods.
	///
	/// A class derived from a class that overrides
	/// readBlockFromDevice() or xsputn() must override them as well
	/// if it changes the per-character methods; otherwise read() and
	/// write() do not use its per-character methods.
{
protected:
	using Base = std::basic_streambuf<ch, tr>;
	using IOS = std::basic_ios<ch, tr>;
	using char_type = ch;
	using char_traits = tr;
	using int_type = typename Base::int_type;
	using pos_type = typename Base::pos_type;
	using off_type = typename Base::off_type;
	using openmode = typename IOS::openmode;

public:
	BasicUnbufferedStreamBuf():
		_pb(char_traits::eof()),
		_ispb(false)
	{
		this->setg(nullptr, nullptr, nullptr);
		this->setp(nullptr, nullptr);
	}

	~BasicUnbufferedStreamBuf() override = default;

	BasicUnbufferedStreamBuf(const BasicUnbufferedStreamBuf&) = delete;
	BasicUnbufferedStreamBuf& operator=(const BasicUnbufferedStreamBuf&) = delete;

	[[nodiscard]] int_type overflow(int_type c) override
	{
		if (c != char_traits::eof())
			return writeToDevice(char_traits::to_char_type(c));
		else
			return c;
	}

	[[nodiscard]] int_type underflow() override
	{
		if (_ispb)
		{
			return _pb;
		}
		else
		{
			const int_type c = readFromDevice();
			if (c != char_traits::eof())
			{
				_ispb = true;
				_pb   = c;
			}
			return c;
		}
	}

	[[nodiscard]] int_type uflow() override
	{
		if (_ispb)
		{
			_ispb = false;
			return _pb;
		}
		else
		{
			const int_type c = readFromDevice();
			if (c != char_traits::eof())
			{
				_pb = c;
			}
			return c;
		}
	}

	[[nodiscard]] int_type pbackfail(int_type c) override;
		/// Makes c the next character to read. Without a character
		/// (c is eof, as from unget()), makes the character read
		/// last the next one again.
		///
		/// Fails if a character is pending already, or without a
		/// character if none has been read yet.

	[[nodiscard]] std::streamsize xsgetn(char_type* p, std::streamsize count) override final;
		/// Delivers a pending character first and reads the others
		/// with readBlockFromDevice().

	// xsputn() is left to std::basic_streambuf: writing keeps no state here, and
	// an override that loops over overflow() runs slower than the loop in libc++.

protected:
	[[nodiscard]] static int_type charToInt(char_type c)
	{
		return char_traits::to_int_type(c);
	}

	template <ch... characters>
	[[nodiscard]] static std::streamsize findFirstOf(const char_type* buffer, std::streamsize length);
		/// Returns the index of the first of the characters in buffer,
		/// or length if there is none. The time grows with the index
		/// returned, not with length, so searching the rest of a buffer
		/// after each hit takes linear time in total.

	[[nodiscard]] static std::streamsize readAvailable(std::basic_istream<ch, tr>& istr, char_type* buffer, std::streamsize length)
		/// Extracts up to length characters from istr into buffer, as
		/// get() would one by one, and returns their number. Takes only
		/// the characters that the stream buffer of istr reports as
		/// available, so it does not wait for input; 0 leaves the next
		/// character and the end of the input to get().
	{
		return extractAvailable(istr, buffer, length, false);
	}

	[[nodiscard]] static std::streamsize readToLineBreak(std::basic_istream<ch, tr>& istr, char_type* buffer, std::streamsize length)
		/// As readAvailable(), but stops before a CR or an LF.
	{
		return extractAvailable(istr, buffer, length, true);
	}

	[[nodiscard]] static int_type readCharacter(std::basic_istream<ch, tr>& istr)
		/// Extracts one character from istr with get() and returns it, or
		/// eof if get() extracted none: after an exception from the stream
		/// buffer, get() of MSVC returns 0, or a character it did not
		/// extract, instead of eof.
	{
#if defined(_MSC_VER)
		const int_type c = istr.get();
		return (istr.gcount() == 1) ? c : char_traits::eof();
#else
		// The other standard libraries return eof whenever get() extracts
		// nothing; the check would cost several instructions per character.
		return istr.get();
#endif
	}

private:
	virtual int_type readFromDevice()
	{
		return char_traits::eof();
	}

	virtual int_type writeToDevice(char_type)
	{
		return char_traits::eof();
	}

	[[nodiscard]] virtual std::streamsize readBlockFromDevice(char_type* buffer, std::streamsize length);
		/// Reads up to length characters into buffer and returns their
		/// number, which is less than length only at the end of the
		/// input or after an error. length is positive.
		///
		/// xsgetn() calls it after delivering a pending character. An
		/// override reads with readFromDevice() or from its source, not
		/// with underflow() or sgetc(), which leave a character pending.
		///
		/// The default implementation calls uflow() for each character.

	[[nodiscard]] static std::streamsize extractAvailable(std::basic_istream<ch, tr>& istr, char_type* buffer, std::streamsize length, bool toLineBreak);

	int_type _pb;
	bool     _ispb;
};


//
// inlines
//


template <typename ch, typename tr>
typename BasicUnbufferedStreamBuf<ch, tr>::int_type BasicUnbufferedStreamBuf<ch, tr>::pbackfail(int_type c)
{
	if (_ispb) return char_traits::eof();

	if (char_traits::eq_int_type(c, char_traits::eof()))
	{
		if (char_traits::eq_int_type(_pb, char_traits::eof())) return char_traits::eof();
		c = _pb;
	}
	_ispb = true;
	_pb   = c;
	return c;
}


template <typename ch, typename tr>
std::streamsize BasicUnbufferedStreamBuf<ch, tr>::xsgetn(char_type* p, std::streamsize count)
{
	if (count <= 0) return 0;

	std::streamsize copied = 0;
	if (_ispb)
	{
		p[copied++] = char_traits::to_char_type(_pb);
		_ispb = false;
	}
	if (copied < count)
	{
		const std::streamsize n = readBlockFromDevice(p + copied, count - copied);
		if (n > 0)
		{
			copied += n;
			_pb = charToInt(p[copied - 1]);
		}
	}
	return copied;
}


template <typename ch, typename tr>
std::streamsize BasicUnbufferedStreamBuf<ch, tr>::readBlockFromDevice(char_type* buffer, std::streamsize length)
{
	std::streamsize n = 0;
	while (n < length)
	{
		const int_type c = uflow();
		if (char_traits::eq_int_type(c, char_traits::eof())) break;
		buffer[n++] = char_traits::to_char_type(c);
	}
	return n;
}


template <typename ch, typename tr>
template <ch... characters>
std::streamsize BasicUnbufferedStreamBuf<ch, tr>::findFirstOf(const char_type* buffer, std::streamsize length)
{
	// A loop finds a character near the start without the cost of a call. After it,
	// char_traits::find(), which is memchr() for char, searches for each character
	// in windows that double in length, each search bounded by the earliest hit so far.
	constexpr std::streamsize LOOP_LENGTH = 16;
	constexpr std::streamsize FIRST_WINDOW = 64;

	const std::streamsize loopEnd = std::min(length, LOOP_LENGTH);
	for (std::streamsize i = 0; i < loopEnd; ++i)
	{
		if ((char_traits::eq(buffer[i], characters) || ...)) return i;
	}
	std::streamsize start = loopEnd;
	std::streamsize window = FIRST_WINDOW;
	while (start < length)
	{
		const std::streamsize windowLength = std::min(window, length - start);
		std::streamsize limit = windowLength;
		for (const char_type c: {characters...})
		{
			const char_type* hit = char_traits::find(buffer + start, static_cast<std::size_t>(limit), c);
			if (hit != nullptr) limit = static_cast<std::streamsize>(hit - (buffer + start));
		}
		if (limit < windowLength) return start + limit;
		start += windowLength;
		window *= 2;
	}
	return length;
}


template <typename ch, typename tr>
std::streamsize BasicUnbufferedStreamBuf<ch, tr>::extractAvailable(std::basic_istream<ch, tr>& istr, char_type* buffer, std::streamsize length, bool toLineBreak)
{
	Base* pBuf = istr.rdbuf();
	if (pBuf == nullptr || length <= 0 || !istr.good()) return 0;

	// Checked before the sentry, which costs more than in_avail() on a source
	// that has nothing buffered. get() does not call showmanyc(), so an exception
	// from it counts as nothing available, and the next get() meets the failure
	// as the per-character path does.
	std::streamsize available = 0;
	try
	{
		available = pBuf->in_avail();
	}
	catch (...)
	{
		return 0;
	}
	if (available <= 0) return 0;

	// Outside the try block, as in get(): the sentry handles an exception from
	// flushing the tied stream as it does for get().
	const typename std::basic_istream<ch, tr>::sentry ok(istr, true);
	if (!ok) return 0;

	// Takes the characters that in_avail() reports. A stream buffer that reports
	// more than it can deliver, such as a file buffer of libstdc++ on a read error,
	// returns fewer or throws. An exception is handled as get() handles it, but
	// sgetn() then reports none of the characters it took before.
	const std::streamsize limit = std::min(available, length);
	std::streamsize n = 0;
	try
	{
		if (toLineBreak)
		{
			while (n < limit)
			{
				const int_type c = pBuf->sgetc();
				if (char_traits::eq_int_type(c, char_traits::eof())) break;
				const char_type character = char_traits::to_char_type(c);
				if (char_traits::eq(character, '\r') || char_traits::eq(character, '\n')) break;
				pBuf->sbumpc();
				buffer[n++] = character;
			}
		}
		else
		{
			n = pBuf->sgetn(buffer, limit);
		}
	}
	catch (...)
	{
		// As in get(): badbit, and the exception only if istr asks for it.
		try
		{
			istr.setstate(std::ios_base::badbit);
		}
		catch (const std::ios_base::failure&)
		{
			// istr asks for the exception: the original one is rethrown below.
		}
		if ((istr.exceptions() & std::ios_base::badbit) != 0) throw;
	}
	return n;
}


//
// We provide an instantiation for char.
//

// With MinGW, a DLL does not export the inline members of an explicit instantiation,
// so code that uses the template instantiates it itself.
#if !defined(POCO_COMPILER_MINGW)
#if defined(POCO_OS_FAMILY_WINDOWS) && defined(Foundation_EXPORTS)
extern template class BasicUnbufferedStreamBuf<char, std::char_traits<char>>;
#else
extern template class Foundation_API BasicUnbufferedStreamBuf<char, std::char_traits<char>>;
#endif
#endif

using UnbufferedStreamBuf = BasicUnbufferedStreamBuf<char, std::char_traits<char>>;

} // namespace Poco


#endif // Foundation_UnbufferedStreamBuf_INCLUDED
