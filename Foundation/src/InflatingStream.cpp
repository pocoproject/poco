//
// InflatingStream.cpp
//
// Library: Foundation
// Package: Streams
// Module:  ZLibStream
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/InflatingStream.h"
#include "Poco/Exception.h"
#include <cstring>
#include <memory>
#include <zlib.h>


namespace
{
	bool isTrailerError(const z_stream* pZstr)
		/// Returns true if inflate() failed because the checksum or length in the
		/// stream trailer did not match, i.e. after the compressed data was decoded.
		/// zlib reports these two errors only after reading the mismatching field.
	{
		return pZstr->msg != nullptr &&
			(std::strcmp(pZstr->msg, "incorrect data check") == 0 ||
			 std::strcmp(pZstr->msg, "incorrect length check") == 0);
	}

	void watchHeader(z_stream* pZstr, gz_header* pHeader)
		/// Lets zlib record in pHeader->done whether the current stream
		/// has a gzip header (1) or not (-1).
	{
		pHeader->done = -1;
		inflateGetHeader(pZstr, pHeader); // fails, leaving done at -1, if gzip is not accepted
	}
}


namespace Poco {


InflatingStreamBuf::InflatingStreamBuf(std::istream& istr, StreamType type):
	BufferedStreamBuf(STREAM_BUFFER_SIZE, std::ios::in),
	_pIstr(&istr),
	_pOstr(nullptr),
	_check(type != STREAM_ZIP)
{
	std::unique_ptr<char[]> buffer = std::make_unique_for_overwrite<char[]>(INFLATE_BUFFER_SIZE);
	std::unique_ptr<gz_header> pHeader = std::make_unique<gz_header>(gz_header{});

	std::unique_ptr<z_stream> pZstr = std::make_unique<z_stream>(z_stream{});
	int rc = inflateInit2(pZstr.get(), 15 + (type == STREAM_GZIP ? 16 : 0));
	if (rc != Z_OK)
	{
		throw IOException(zError(rc));
	}

	_pZstr = pZstr.release();
	_pHeader = pHeader.release();
	_buffer = buffer.release();
	watchHeader(_pZstr, _pHeader);
}


InflatingStreamBuf::InflatingStreamBuf(std::istream& istr, int windowBits):
	BufferedStreamBuf(STREAM_BUFFER_SIZE, std::ios::in),
	_pIstr(&istr),
	_pOstr(nullptr),
	_check(false)
{
	std::unique_ptr<char[]> buffer = std::make_unique_for_overwrite<char[]>(INFLATE_BUFFER_SIZE);
	std::unique_ptr<gz_header> pHeader = std::make_unique<gz_header>(gz_header{});

	std::unique_ptr<z_stream> pZstr = std::make_unique<z_stream>(z_stream{});
	int rc = inflateInit2(pZstr.get(), windowBits);
	if (rc != Z_OK)
	{
		throw IOException(zError(rc));
	}

	_pZstr = pZstr.release();
	_pHeader = pHeader.release();
	_buffer = buffer.release();
	watchHeader(_pZstr, _pHeader);
}


InflatingStreamBuf::InflatingStreamBuf(std::ostream& ostr, StreamType type):
	BufferedStreamBuf(STREAM_BUFFER_SIZE, std::ios::out),
	_pIstr(nullptr),
	_pOstr(&ostr),
	_check(type != STREAM_ZIP)
{
	std::unique_ptr<char[]> buffer = std::make_unique_for_overwrite<char[]>(INFLATE_BUFFER_SIZE);

	std::unique_ptr<z_stream> pZstr = std::make_unique<z_stream>(z_stream{});
	int rc = inflateInit2(pZstr.get(), 15 + (type == STREAM_GZIP ? 16 : 0));
	if (rc != Z_OK)
	{
		throw IOException(zError(rc));
	}

	_pZstr = pZstr.release();
	_buffer = buffer.release();
}


InflatingStreamBuf::InflatingStreamBuf(std::ostream& ostr, int windowBits):
	BufferedStreamBuf(STREAM_BUFFER_SIZE, std::ios::out),
	_pIstr(nullptr),
	_pOstr(&ostr),
	_check(false)
{
	std::unique_ptr<char[]> buffer = std::make_unique_for_overwrite<char[]>(INFLATE_BUFFER_SIZE);

	std::unique_ptr<z_stream> pZstr = std::make_unique<z_stream>(z_stream{});
	int rc = inflateInit2(pZstr.get(), windowBits);
	if (rc != Z_OK)
	{
		throw IOException(zError(rc));
	}

	_pZstr = pZstr.release();
	_buffer = buffer.release();
}


InflatingStreamBuf::~InflatingStreamBuf()
{
	try
	{
		if (_pOstr != nullptr) close();
	}
	catch (...)
	{
	}
	delete [] _buffer;
	inflateEnd(_pZstr);
	delete _pZstr;
	delete _pHeader;
}


int InflatingStreamBuf::close()
{
	if (_pOstr != nullptr)
	{
		try
		{
			finishOutput();
		}
		catch (...)
		{
			_pOstr = nullptr; // the caller may destroy the output stream after close() failed
			throw;
		}
	}
	if (_pIstr != nullptr)
	{
		if (_multipleMembers && (_eof || _pZstr->total_in == 0)) rewindUnusedInput();
		setg(eback(), eback(), eback());
	}
	_pIstr = nullptr;
	_pOstr = nullptr;
	return 0;
}


void InflatingStreamBuf::rewindUnusedInput()
{
	if (_pZstr->avail_in == 0 || _pIstr->bad()) return;

	// A non-seekable source may reject the seek or throw.
	// A separate stream keeps either failure out of the source's state.
	std::istream source(_pIstr->rdbuf());
	if (source.seekg(-static_cast<off_type>(_pZstr->avail_in), std::ios::cur))
	{
		_pZstr->avail_in = 0;
		if (_pIstr->eof()) _pIstr->clear(); // undo the short read's eofbit and failbit
	}
}


void InflatingStreamBuf::finishOutput()
{
	try
	{
		if (sync() != 0) throw IOException("Failed writing inflated data to output stream");
		if (_pZstr->total_in > 0 && !_eof) throw IOException("The compressed stream is incomplete");
	}
	catch (...)
	{
		_failed = true; // writes fail, and the next reset() discards the pending data
		throw;
	}
}


void InflatingStreamBuf::reset()
{
	// Nothing of the previous stream may reach the next one.
	setg(egptr(), egptr(), egptr());
	// Buffered input is kept for the next stream rather than rewound to the source.
	_multipleMembers = true;
	if (_pIstr != nullptr && !_eof && !_failed && !_inputEnded && _pZstr->total_in > 0)
	{
		// Skip the rest of the unfinished stream. An early end of the input
		// is reported by the read that follows a read returning 0.
		try
		{
			char skipped[STREAM_BUFFER_SIZE];
			while (!_eof) readFromDevice(skipped, STREAM_BUFFER_SIZE);
		}
		catch (...)
		{
			_failed = true; // reads fail, and the next reset() does not skip again
			throw;
		}
	}
	else if (_pOstr != nullptr && !_failed)
	{
		// Written data that has not been inflated yet belongs to the previous stream.
		finishOutput();
	}
	setp(pbase(), epptr());
	int rc = inflateReset(_pZstr);
	if (rc == Z_OK)
	{
		_eof = false;
		_failed = false;
		_inputEnded = false;
		if (_pHeader != nullptr) watchHeader(_pZstr, _pHeader);
	}
	else
		throw IOException(zError(rc));
}


std::streamsize InflatingStreamBuf::readFromDevice(char* buffer, std::streamsize length)
{
	if (_eof || _pIstr == nullptr) return 0;
	if (_failed) throw IOException("Cannot read after a decompression error, reset() must be called first");

	if (_pZstr->avail_in == 0)
	{
		int n = 0;
		if (_pIstr->good())
		{
			_pIstr->read(_buffer, INFLATE_BUFFER_SIZE);
			n = static_cast<int>(_pIstr->gcount());
		}
		_pZstr->next_in   = reinterpret_cast<unsigned char*>(_buffer);
		_pZstr->avail_in  = n;
		_inputEnded = (n == 0);
	}
	_pZstr->next_out  = reinterpret_cast<unsigned char*>(buffer);
	_pZstr->avail_out = static_cast<unsigned>(length);
	while (true)
	{
		int rc = inflate(_pZstr, Z_NO_FLUSH);
		if (rc == Z_DATA_ERROR && !_check)
		{
			if (_pZstr->avail_in == 0)
			{
				if (_pIstr->good())
					rc = Z_OK;
				else
					rc = Z_STREAM_END;
			}
		}
		if (rc == Z_STREAM_END)
		{
			_eof = true;
			if (!_multipleMembers) rewindUnusedInput();
			return length - _pZstr->avail_out;
		}
		if (rc != Z_OK)
		{
			// Z_BUF_ERROR means that the input ended early, which is not a decompression error.
			if (rc != Z_BUF_ERROR)
			{
				_failed = true;
				if (rc == Z_DATA_ERROR && isTrailerError(_pZstr))
				{
					// The failed stream ends at its trailer, so the buffered input that follows
					// belongs to the next stream and is kept. After a gzip CRC-32 mismatch, the
					// 4-byte length field of the trailer has not been read yet; skip it.
					if (_pHeader != nullptr && _pHeader->done == 1 &&
						std::strcmp(_pZstr->msg, "incorrect data check") == 0)
					{
						unsigned n = _pZstr->avail_in < 4 ? _pZstr->avail_in : 4;
						_pZstr->next_in  += n;
						_pZstr->avail_in -= n;
						if (n < 4 && _pIstr->good()) _pIstr->ignore(4 - n);
					}
				}
				else
				{
					// The decoder cannot tell where the failed stream ends. Drop the buffered input,
					// so that reset() continues from the current position of the underlying stream.
					_pZstr->avail_in = 0;
				}
			}
			throw IOException(rc == Z_BUF_ERROR ? "The compressed stream is incomplete" : zError(rc));
		}
		if (_pZstr->avail_out == 0)
			return length;
		if (_pZstr->avail_in == 0)
		{
			int n = 0;
			if (_pIstr->good())
			{
				_pIstr->read(_buffer, INFLATE_BUFFER_SIZE);
				n = static_cast<int>(_pIstr->gcount());
			}
			if (n > 0)
			{
				_pZstr->next_in  = reinterpret_cast<unsigned char*>(_buffer);
				_pZstr->avail_in = n;
			}
			else
			{
				_inputEnded = true;
				return length - _pZstr->avail_out;
			}
		}
	}
}


std::streamsize InflatingStreamBuf::writeToDevice(const char* buffer, std::streamsize length)
{
	if (length == 0 || _pOstr == nullptr) return 0;
	if (_failed) throw IOException("Cannot write after an error, reset() must be called first");

	_failed = true; // until the write has succeeded
	_pZstr->next_in   = const_cast<unsigned char*>(reinterpret_cast<const unsigned char*>(buffer));
	_pZstr->avail_in  = static_cast<unsigned>(length);
	_pZstr->next_out  = reinterpret_cast<unsigned char*>(_buffer);
	_pZstr->avail_out = INFLATE_BUFFER_SIZE;
	while (true)
	{
		int rc = inflate(_pZstr, Z_NO_FLUSH);
		if (rc == Z_STREAM_END)
		{
			_eof = true;
			_pOstr->write(_buffer, INFLATE_BUFFER_SIZE - _pZstr->avail_out);
			if (!_pOstr->good()) throw IOException("Failed writing inflated data to output stream");
			break;
		}
		if (rc == Z_BUF_ERROR && _pZstr->avail_in == 0) break; // all input is used, and no output is pending
		if (rc != Z_OK) throw IOException(zError(rc));
		if (_pZstr->avail_out == 0)
		{
			// inflate() may hold more output, also when all input is used
			_pOstr->write(_buffer, INFLATE_BUFFER_SIZE);
			if (!_pOstr->good()) throw IOException("Failed writing inflated data to output stream");
			_pZstr->next_out  = reinterpret_cast<unsigned char*>(_buffer);
			_pZstr->avail_out = INFLATE_BUFFER_SIZE;
		}
		else if (_pZstr->avail_in == 0)
		{
			_pOstr->write(_buffer, INFLATE_BUFFER_SIZE - _pZstr->avail_out);
			if (!_pOstr->good()) throw IOException("Failed writing inflated data to output stream");
			_pZstr->next_out  = reinterpret_cast<unsigned char*>(_buffer);
			_pZstr->avail_out = INFLATE_BUFFER_SIZE;
			break;
		}
	}
	_failed = false;
	return length;
}


int InflatingStreamBuf::sync()
{
	int n = BufferedStreamBuf::sync();
	if (n == 0 && _pOstr != nullptr && !_pOstr->flush()) n = -1;
	return n;
}


InflatingIOS::InflatingIOS(std::ostream& ostr, InflatingStreamBuf::StreamType type):
	_buf(ostr, type)
{
	poco_ios_init(&_buf);
}


InflatingIOS::InflatingIOS(std::ostream& ostr, int windowBits):
	_buf(ostr, windowBits)
{
	poco_ios_init(&_buf);
}


InflatingIOS::InflatingIOS(std::istream& istr, InflatingStreamBuf::StreamType type):
	_buf(istr, type)
{
	poco_ios_init(&_buf);
}


InflatingIOS::InflatingIOS(std::istream& istr, int windowBits):
	_buf(istr, windowBits)
{
	poco_ios_init(&_buf);
}


InflatingIOS::~InflatingIOS() = default;


InflatingStreamBuf* InflatingIOS::rdbuf()
{
	return &_buf;
}


InflatingOutputStream::InflatingOutputStream(std::ostream& ostr, InflatingStreamBuf::StreamType type):
	std::ostream(&_buf),
	InflatingIOS(ostr, type)
{
}


InflatingOutputStream::InflatingOutputStream(std::ostream& ostr, int windowBits):
	std::ostream(&_buf),
	InflatingIOS(ostr, windowBits)
{
}


InflatingOutputStream::~InflatingOutputStream() = default;


int InflatingOutputStream::close()
{
	return _buf.close();
}


InflatingInputStream::InflatingInputStream(std::istream& istr, InflatingStreamBuf::StreamType type):
	std::istream(&_buf),
	InflatingIOS(istr, type)
{
}


InflatingInputStream::InflatingInputStream(std::istream& istr, int windowBits):
	std::istream(&_buf),
	InflatingIOS(istr, windowBits)
{
}


InflatingInputStream::~InflatingInputStream() = default;


int InflatingInputStream::close()
{
	return _buf.close();
}


void InflatingInputStream::reset()
{
	_buf.reset();
	clear();
}


} // namespace Poco
