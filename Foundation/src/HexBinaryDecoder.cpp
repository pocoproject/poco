//
// HexBinaryDecoder.cpp
//
// Library: Foundation
// Package: Streams
// Module:  HexBinary
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/HexBinaryDecoder.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "DecoderError.h"
#include "HexBinaryCodec.h"
#include <algorithm>


namespace Poco {


namespace
{
	[[noreturn]] void throwInvalidDigit(int n, std::streamoff pos)
	{
		throw DataFormatException("invalid hex digit " + describeDecoderChar(n) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	inline int decodeDigit(int n, std::streamoff pos)
                /// Returns the value of the hex digit n, or throws if n is not a hex digit.
        {
                const unsigned char value =
                        HexBinaryCodec::decodeDigit(static_cast<unsigned char>(n));

                if (value == HexBinaryCodec::INVALID)
                        throwInvalidDigit(n, pos);

                return value;
        }


	constexpr int END = std::char_traits<char>::eof();
		/// Returned by a character source at the end of the input.

	constexpr std::streamsize CHUNK_SIZE = 4096;
		/// Maximum number of characters that xsgetn() reads with one sgetn() call.

	constexpr std::streamsize PAIR_SIZE = 2;
		/// Number of digits of a byte.

	constexpr int MAX_RUN_LENGTH = 64;
		/// Maximum number of bytes that xsgetn() decodes character by
		/// character before it asks the source with in_avail() again.


	class BufferProbe
		/// Asks a stream buffer with in_avail() how many characters it has
		/// buffered, and gives the number of bytes to decode character by
		/// character after an answer of less than a pair of digits.
		///
		/// in_avail() is a virtual call, and a source without a get area
		/// answers 0 every time. The run doubles in length after each such
		/// answer, up to MAX_RUN_LENGTH bytes, so that this source is asked
		/// rarely. A source that refills its buffer when a character is read
		/// has a pair buffered after a run of one byte, so the decoder
		/// returns to blocks at once.
	{
	public:
		explicit BufferProbe(std::streambuf& buf);
		BufferProbe() = delete;
		BufferProbe(const BufferProbe&) = delete;
		BufferProbe& operator = (const BufferProbe&) = delete;
		~BufferProbe() = default;

		[[nodiscard]] std::streamsize available();
			/// Returns in_avail() of the stream buffer.

		[[nodiscard]] int runLength() const;
			/// Returns the number of bytes to decode character by character
			/// after available() returned less than a pair.

	private:
		std::streambuf& _buf;
		int _runLength = 0;
	};


	BufferProbe::BufferProbe(std::streambuf& buf):
		_buf(buf)
	{
	}


	inline std::streamsize BufferProbe::available()
	{
		const std::streamsize count = _buf.in_avail();
		if (count < PAIR_SIZE)
		{
			_runLength = _runLength == 0 ? 1 : std::min(2 * _runLength, MAX_RUN_LENGTH);
		}
		else
		{
			_runLength = 0;
		}
		return count;
	}


	inline int BufferProbe::runLength() const
	{
		return _runLength;
	}


	class RangeSource
		/// A character source over characters in memory.
		///
		/// A character source returns the next character with get(), with
		/// white space skipped, or END at the end of the input. position()
		/// returns the position of the character that get() returned last:
		/// the number of characters before it in the input.
	{
	public:
		RangeSource(const char* pBegin, std::size_t size, std::streamoff offset);
			/// Creates a source over size characters at pBegin. offset is the
			/// position of the first character.

		RangeSource() = delete;
		RangeSource(const RangeSource&) = delete;
		RangeSource& operator = (const RangeSource&) = delete;
		~RangeSource() = default;

		[[nodiscard]] int get();
		[[nodiscard]] std::streamoff position() const;

		[[nodiscard]] const char* next() const;
			/// Returns the characters that get() has not returned yet.

		[[nodiscard]] std::size_t remaining() const;
			/// Returns the number of characters that get() has not returned yet.

		void skip(std::size_t count);
			/// Skips count characters that were decoded without get().

	private:
		const char* _pBegin;
		const char* _pNext;
		const char* _pEnd;
		std::streamoff _offset;
	};


	RangeSource::RangeSource(const char* pBegin, std::size_t size, std::streamoff offset):
		_pBegin(pBegin),
		_pNext(pBegin),
		_pEnd(pBegin + size),
		_offset(offset)
	{
	}


	inline int RangeSource::get()
	{
		while (_pNext != _pEnd)
		{
			const int c = static_cast<unsigned char>(*_pNext++);
			if (!HexBinaryCodec::isWhitespace(c)) return c;
		}
		return END;
	}


	inline std::streamoff RangeSource::position() const
	{
		return _offset + (_pNext - _pBegin) - 1;
	}


	inline const char* RangeSource::next() const
	{
		return _pNext;
	}


	inline std::size_t RangeSource::remaining() const
	{
		return static_cast<std::size_t>(_pEnd - _pNext);
	}


	inline void RangeSource::skip(std::size_t count)
	{
		_pNext += count;
	}


	template <typename ReadOne>
	class StreamSource
		/// A character source over the stream buffer of the decoder, which
		/// readOne reads, skipping white space, and counts the characters it
		/// consumes in pos.
	{
	public:
		StreamSource(ReadOne readOne, const std::streamoff& pos): _readOne(readOne), _pos(pos) {}
		StreamSource() = delete;
		~StreamSource() = default;

		[[nodiscard]] int get() { return _readOne(); }
		[[nodiscard]] std::streamoff position() const { return _pos - 1; }

	private:
		ReadOne _readOne;
		const std::streamoff& _pos;
	};


	template <typename Stream>
	class ChunkStreamSource
		/// A character source that returns the rest of a chunk read from
		/// the stream buffer, and then the characters of the stream.
	{
	public:
		ChunkStreamSource(RangeSource& chunk, Stream& stream): _chunk(chunk), _stream(stream) {}
		ChunkStreamSource() = delete;
		~ChunkStreamSource() = default;

		[[nodiscard]] int get();
		[[nodiscard]] std::streamoff position() const { return _inStream ? _stream.position() : _chunk.position(); }

	private:
		RangeSource& _chunk;
		Stream& _stream;
		bool _inStream = false;
	};


	template <typename Stream>
	int ChunkStreamSource<Stream>::get()
	{
		int c = _chunk.get();
		_inStream = (c == END);
		if (_inStream) c = _stream.get();
		return c;
	}


	template <typename Source>
	[[nodiscard]] int decodeByte(Source& source)
		/// Reads two digits from source and returns the byte they encode,
		/// or END at the end of the input. Throws a DataFormatException for
		/// an invalid digit or an odd number of digits.
	{
		int n = source.get();
		if (n == END) return END;
		int c = decodeDigit(n, source.position()) << 4;
		if ((n = source.get()) == END) throw DataFormatException("odd number of hex digits");
		c |= decodeDigit(n, source.position());
		return c;
	}


	template <typename Source>
	[[nodiscard]] bool decodeRange(RangeSource& range, Source& source, char*& pOut)
		/// Decodes the characters of range into pOut: whole pairs with
		/// decodePairs(), and a byte that decodePairs() stops at with
		/// decodeByte() from source, which continues where range is.
		/// Returns false if the input ends where decodeByte() expects a byte.
	{
		while (range.remaining() > 0)
		{
			const std::size_t pairs = HexBinaryCodec::decodePairs(range.next(), range.remaining() / 2, pOut);
			range.skip(2 * pairs);
			pOut += pairs;
			if (range.remaining() > 0)
			{
				const int c = decodeByte(source);
				if (c == END) return false;
				*pOut++ = static_cast<char>(c);
			}
		}
		return true;
	}


	template <typename Source>
	[[nodiscard]] bool decodeRun(Source& source, std::streamsize count, char*& pOut)
		/// Decodes up to count bytes from source into pOut with decodeByte().
		/// Returns false at the end of the input.
	{
		for (std::streamsize i = 0; i < count; ++i)
		{
			const int c = decodeByte(source);
			if (c == END) return false;
			*pOut++ = static_cast<char>(c);
		}
		return true;
	}


	void giveBack(std::streambuf& buf, std::size_t count, std::streamoff& pos)
		/// Gives up to count characters back to buf with sungetc(), and reduces
		/// pos by the number given back. Stops when buf cannot take one back.
	{
		while (count > 0 && buf.sungetc() != END)
		{
			--count;
			--pos;
		}
	}
}


HexBinaryDecoderBuf::HexBinaryDecoderBuf(std::istream& istr):
	_pos(0),
	_buf(*istr.rdbuf())
{
}


HexBinaryDecoderBuf::~HexBinaryDecoderBuf()
{
}


int HexBinaryDecoderBuf::readFromDevice()
{
	StreamSource source([this]() { return readOne(); }, _pos);
	return decodeByte(source);
}


std::streamsize HexBinaryDecoderBuf::xsgetn(char* s, std::streamsize n)
{
	if (n <= 0) return 0;

	static constexpr int eof = std::char_traits<char>::eof();

	// Consume a pending peek or putback character first.
	int c = uflow();
	if (c == eof) return 0;

	char* pOut = s;
	char* const pEnd = s + n;
	*pOut++ = static_cast<char>(c);

	StreamSource stream([this]() { return readOne(); }, _pos);
	BufferProbe probe(_buf);
	while (pOut != pEnd)
	{
		// Read a block only of the digits of the bytes that are wanted, and
		// only of characters that the source has buffered: a block then neither
		// consumes more characters than readFromDevice() would nor waits for
		// input that readFromDevice() would not request yet.
		//
		// sgetc() makes the source load its get area, as the sbumpc() of
		// readOne() would do next. Only then does in_avail() count buffered
		// characters: with an empty get area it returns the estimate of
		// showmanyc(), which can be the whole rest of a file.
		if (_buf.sgetc() == eof)
		{
			++_pos; // as readOne() at the end of the input
			break;
		}
		const std::streamsize available = probe.available();
		if (available < PAIR_SIZE)
		{
			if (!decodeRun(stream, std::min<std::streamsize>(probe.runLength(), pEnd - pOut), pOut)) break;
			continue;
		}
		char chunk[CHUNK_SIZE];
		const std::streamsize count = _buf.sgetn(chunk, std::min<std::streamsize>({CHUNK_SIZE / PAIR_SIZE, pEnd - pOut, available / PAIR_SIZE}) * PAIR_SIZE);
		if (count <= 0)
		{
			c = readFromDevice();
			if (c == eof) break;
			*pOut++ = static_cast<char>(c);
			continue;
		}

		_pos += count;
		RangeSource range(chunk, static_cast<std::size_t>(count), _pos - count);
		ChunkStreamSource source(range, stream);
		try
		{
			if (!decodeRange(range, source, pOut)) return pOut - s;
		}
		catch (...)
		{
			// Leave the characters after the failing one in the source, as
			// readFromDevice() does.
			giveBack(_buf, range.remaining(), _pos);
			throw;
		}
	}
	return pOut - s;
}


int HexBinaryDecoderBuf::readOne()
{
	int ch = _buf.sbumpc();
	++_pos;
	while (ch == ' ' || ch == '\r' || ch == '\t' || ch == '\n')
	{
		ch = _buf.sbumpc();
		++_pos;
	}
	return ch;
}


std::string HexBinaryDecoder::decode(std::string_view hex)
{
	std::string result(hex.size() / 2, '\0');
	char* pOut = result.data();
	RangeSource range(hex.data(), hex.size(), 0);
	// The range is its own source, so false only means that the input ends with white space.
	[[maybe_unused]] const bool complete = decodeRange(range, range, pOut);
	poco_assert_dbg (complete || range.remaining() == 0);
	result.resize(static_cast<std::size_t>(pOut - result.data()));
	return result;
}


HexBinaryDecoderIOS::HexBinaryDecoderIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


HexBinaryDecoderIOS::~HexBinaryDecoderIOS()
{
}


HexBinaryDecoderBuf* HexBinaryDecoderIOS::rdbuf()
{
	return &_buf;
}


HexBinaryDecoder::HexBinaryDecoder(std::istream& istr): HexBinaryDecoderIOS(istr), std::istream(&_buf)
{
}


HexBinaryDecoder::~HexBinaryDecoder()
{
}


} // namespace Poco
