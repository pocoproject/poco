//
// Base64Decoder.cpp
//
// Library: Foundation
// Package: Streams
// Module:  Base64
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "DecoderError.h"
#include "Base64Codec.h"
#include <algorithm>


namespace Poco {


namespace
{
        constexpr unsigned char INVALID = Base64Codec::INVALID;

        [[noreturn]] void throwIncompleteGroup()
	{
		throw DataFormatException("incomplete Base64 group at end of input");
	}

	[[noreturn]] void throwDataAfterPadding(int c, std::streamoff pos)
	{
		throw DataFormatException("Base64 data after padding: " + describeDecoderChar(c) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	[[noreturn]] void throwInvalidChar(int c, std::streamoff pos)
	{
		if (c == '=')
			throw DataFormatException("unexpected Base64 padding at position " + NumberFormatter::format(static_cast<Int64>(pos)));
		throw DataFormatException("invalid Base64 character " + describeDecoderChar(c) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	inline unsigned char decodeChar(const unsigned char* pTable, int c, std::streamoff pos)
		/// Returns the 6-bit value of c, or throws if c is padding or not in the alphabet.
	{
		const unsigned char value = pTable[static_cast<unsigned char>(c)];
		if (c == '=' || value == INVALID) throwInvalidChar(c, pos);
		return value;
	}


	constexpr int END = std::char_traits<char>::eof();
		/// Returned by a character source at the end of the input.

	constexpr std::streamsize CHUNK_SIZE = 4096;
		/// Maximum number of characters that xsgetn() reads with one sgetn() call.

	constexpr std::streamsize QUAD_SIZE = 4;
		/// Number of characters in a group.

	constexpr int MAX_RUN_LENGTH = 64;
		/// Maximum number of groups that xsgetn() decodes character by
		/// character before it asks the source with in_avail() again.


	class BufferProbe
		/// Asks a stream buffer with in_avail() how many characters it has
		/// buffered, and gives the number of groups to decode character by
		/// character after an answer of less than a group.
		///
		/// in_avail() is a virtual call, and a source without a get area
		/// answers 0 every time. The run doubles in length after each such
		/// answer, up to MAX_RUN_LENGTH groups, so that this source is asked
		/// rarely. A source that refills its buffer when a character is read
		/// has a group buffered after a run of one group, so the decoder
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
			/// Returns the number of groups to decode character by character
			/// after available() returned less than a group.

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
		if (count < QUAD_SIZE)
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
		/// white space skipped unless the URL encoding is used, or END at the
		/// end of the input. position() returns the position of the character
		/// that get() returned last: the number of characters before it in
		/// the input.
	{
	public:
		RangeSource(const char* pBegin, std::size_t size, std::streamoff offset, bool skipWhitespace);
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
		bool _skipWhitespace;
	};


	RangeSource::RangeSource(const char* pBegin, std::size_t size, std::streamoff offset, bool skipWhitespace):
		_pBegin(pBegin),
		_pNext(pBegin),
		_pEnd(pBegin + size),
		_offset(offset),
		_skipWhitespace(skipWhitespace)
	{
	}


	inline int RangeSource::get()
	{
		while (_pNext != _pEnd)
		{
			const int c = static_cast<unsigned char>(*_pNext++);
			if (!_skipWhitespace || !Base64Codec::isWhitespace(c)) return c;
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
		/// A character source over the stream buffer of a decoder, which
		/// readOne reads, skipping white space as the options require, and
		/// counts the characters it consumes in pos.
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
	[[nodiscard]] int decodeGroup(Source& source, const unsigned char* pTable, bool noPadding, unsigned char* pGroup)
		/// Reads a group of up to four characters from source and stores
		/// its bytes in pGroup. Returns the number of bytes stored: 3 for
		/// a complete group, 1 or 2 for the final group, or 0 at the end
		/// of the input. Throws a DataFormatException for invalid input.
	{
		std::array<unsigned char, 4> value{};
		int c = source.get();
		if (c == END) return 0;
		value[0] = decodeChar(pTable, c, source.position());
		if ((c = source.get()) == END) throwIncompleteGroup();
		value[1] = decodeChar(pTable, c, source.position());

		int length = 3;
		if ((c = source.get()) == END)
		{
			if (!noPadding) throwIncompleteGroup();
			length = 1;
		}
		else if (c == '=')
		{
			if ((c = source.get()) == END)
			{
				if (!noPadding) throwIncompleteGroup();
			}
			else if (c != '=')
			{
				throwDataAfterPadding(c, source.position());
			}
			length = 1;
		}
		else
		{
			value[2] = decodeChar(pTable, c, source.position());
			if ((c = source.get()) == END)
			{
				if (!noPadding) throwIncompleteGroup();
				length = 2;
			}
			else if (c == '=')
			{
				length = 2;
			}
			else
			{
				value[3] = decodeChar(pTable, c, source.position());
			}
		}

		pGroup[0] = static_cast<unsigned char>((value[0] << 2) | (value[1] >> 4));
		if (length > 1) pGroup[1] = static_cast<unsigned char>(((value[1] & 0x0F) << 4) | (value[2] >> 2));
		if (length > 2) pGroup[2] = static_cast<unsigned char>((value[2] << 6) | value[3]);
		return length;
	}


	template <typename Source>
	[[nodiscard]] int decodeRun(Source& source, std::streamsize groups, const unsigned char* pTable, bool noPadding, char*& pOut)
		/// Decodes up to groups groups from source into pOut with decodeGroup().
		/// Stops after the final group or at the end of the input, and returns
		/// the length of the last group: 3 after complete groups, 1 or 2 after
		/// the final group, or 0 at the end of the input.
	{
		for (std::streamsize i = 0; i < groups; ++i)
		{
			unsigned char group[3];
			const int length = decodeGroup(source, pTable, noPadding, group);
			for (int k = 0; k < length; ++k)
			{
				*pOut++ = static_cast<char>(group[k]);
			}
			if (length < 3) return length;
		}
		return 3;
	}


	template <typename Source>
	void expectEnd(Source& source)
		/// Throws a DataFormatException if source has a character after
		/// the final group.
	{
		const int c = source.get();
		if (c != END) throwDataAfterPadding(c, source.position());
	}


	template <typename Source>
	[[nodiscard]] int decodeRange(RangeSource& range, Source& source, const unsigned char* pTable, bool noPadding, char*& pOut)
		/// Decodes the characters of range into pOut: whole groups with
		/// decodeQuads(), and a group that decodeQuads() stops at with
		/// decodeGroup() from source, which continues where range is.
		/// Stops at the end of range, after the final group or at the end
		/// of the input, and returns the length of the last group: 3 if
		/// range ends with a complete group, 1 or 2 after the final group,
		/// or 0 at the end of the input.
	{
		while (range.remaining() > 0)
		{
			const std::size_t quads = Base64Codec::decodeQuads(range.next(), range.remaining() / 4, pTable, pOut);
			range.skip(4 * quads);
			pOut += 3 * quads;
			if (range.remaining() > 0)
			{
				unsigned char group[3];
				const int length = decodeGroup(source, pTable, noPadding, group);
				for (int i = 0; i < length; ++i)
				{
					*pOut++ = static_cast<char>(group[i]);
				}
				if (length < 3) return length;
			}
		}
		return 3;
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


Base64DecoderBuf::Base64DecoderBuf(std::istream& istr, int options):
	_options(options),
	_groupLength(0),
	_groupIndex(0),
	_pos(0),
	_buf(*istr.rdbuf()),
	_pInEncoding((options & BASE64_URL_ENCODING) ? Base64Codec::DECODING_URL.data() : Base64Codec::DECODING.data())
{
}


Base64DecoderBuf::~Base64DecoderBuf()
{
}


int Base64DecoderBuf::readFromDevice()
{
	if (_groupIndex < _groupLength)
	{
		return _group[_groupIndex++];
	}

	StreamSource source([this]() { return readOne(); }, _pos);
	if (_groupLength > 0 && _groupLength < 3)
	{
		// The previous group was the final one; only whitespace may follow.
		expectEnd(source);
		return -1;
	}

	const int length = decodeGroup(source, _pInEncoding, (_options & BASE64_NO_PADDING) != 0, _group);
	if (length == 0) return -1;
	_groupLength = length;
	_groupIndex = 1;
	return _group[0];
}


std::streamsize Base64DecoderBuf::xsgetn(char* s, std::streamsize n)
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
	while (true)
	{
		while (pOut != pEnd && _groupIndex < _groupLength)
		{
			*pOut++ = static_cast<char>(_group[_groupIndex++]);
		}
		if (pOut == pEnd) break;

		// A block holds only wanted whole groups after a complete group, and only characters that the source has
		// buffered: it consumes no more than readFromDevice() would and never waits for input it would not request.
		const bool blockWanted = pEnd - pOut >= 3 && (_groupLength == 0 || _groupLength == 3);
		// sgetc() makes the source load its get area, as the sbumpc() of readOne() would do next. Only then does
		// in_avail() count buffered characters: with an empty get area it returns the estimate of showmanyc().
		if (blockWanted && _buf.sgetc() == eof)
		{
			++_pos; // as readOne() at the end of the input
			break;
		}
		const std::streamsize available = blockWanted ? probe.available() : 0;
		if (blockWanted && available < QUAD_SIZE)
		{
			const std::streamsize groups = std::min<std::streamsize>(probe.runLength(), (pEnd - pOut) / 3);
			const int groupLength = decodeRun(stream, groups, _pInEncoding, (_options & BASE64_NO_PADDING) != 0, pOut);
			if (groupLength == 0) return pOut - s;
			// Leave the state as readFromDevice() leaves it after the group and its bytes are copied.
			_groupLength = groupLength;
			_groupIndex = groupLength;
			continue;
		}
		char chunk[CHUNK_SIZE];
		const std::streamsize count = available < QUAD_SIZE ? 0 : _buf.sgetn(chunk, std::min<std::streamsize>({CHUNK_SIZE / QUAD_SIZE, (pEnd - pOut) / 3, available / QUAD_SIZE}) * QUAD_SIZE);
		if (count <= 0)
		{
			c = readFromDevice();
			if (c == eof) break;
			*pOut++ = static_cast<char>(c);
			continue;
		}
		_pos += count;
		RangeSource range(chunk, static_cast<std::size_t>(count), _pos - count, (_options & BASE64_URL_ENCODING) == 0);
		ChunkStreamSource source(range, stream);
		try
		{
			const int groupLength = decodeRange(range, source, _pInEncoding, (_options & BASE64_NO_PADDING) != 0, pOut);
			if (groupLength == 0) return pOut - s;
			if (groupLength < 3)
			{
				// Leave the state as readFromDevice() leaves it after the final group, also when characters follow.
				_groupLength = groupLength;
				_groupIndex = groupLength;
				expectEnd(range);
			}
		}
		catch (...)
		{
			// Leave the characters after the failing one in the source, as readFromDevice() does.
			giveBack(_buf, range.remaining(), _pos);
			throw;
		}
	}
	return pOut - s;
}


int Base64DecoderBuf::readOne()
{
	int ch = _buf.sbumpc();
	++_pos;
	if (!(_options & BASE64_URL_ENCODING))
	{
		while (ch == ' ' || ch == '\r' || ch == '\t' || ch == '\n')
		{
			ch = _buf.sbumpc();
			++_pos;
		}
	}
	return ch;
}


std::string Base64Decoder::decode(std::string_view data, int options)
{
	const bool urlEncoding = (options & BASE64_URL_ENCODING) != 0;
	const unsigned char* pTable = urlEncoding ? Base64Codec::DECODING_URL.data() : Base64Codec::DECODING.data();

	std::string result(data.size() / 4 * 3 + 3, '\0');
	char* pOut = result.data();
	RangeSource range(data.data(), data.size(), 0, !urlEncoding);
	const int groupLength = decodeRange(range, range, pTable, (options & BASE64_NO_PADDING) != 0, pOut);
	if (groupLength == 1 || groupLength == 2) expectEnd(range);
	result.resize(static_cast<std::size_t>(pOut - result.data()));
	return result;
}


Base64DecoderIOS::Base64DecoderIOS(std::istream& istr, int options): _buf(istr, options)
{
	poco_ios_init(&_buf);
}


Base64DecoderIOS::~Base64DecoderIOS()
{
}


Base64DecoderBuf* Base64DecoderIOS::rdbuf()
{
	return &_buf;
}


Base64Decoder::Base64Decoder(std::istream& istr, int options): Base64DecoderIOS(istr, options), std::istream(&_buf)
{
}


Base64Decoder::~Base64Decoder()
{
}


} // namespace Poco
