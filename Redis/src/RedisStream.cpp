//
// RedisStream.cpp
//
// Library: Redis
// Package: Redis
// Module:  RedisStream
//
// Implementation of the RedisStream class.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Redis/RedisStream.h"
#include "Poco/Exception.h"
#include <iostream>


namespace Poco::Redis {


//
// RedisStreamBuf
//


RedisStreamBuf::RedisStreamBuf(Net::StreamSocket& redis):
	BufferedStreamBuf(STREAM_BUFFER_SIZE, std::ios::in | std::ios::out),
	_redis(redis)
{
}


RedisStreamBuf::~RedisStreamBuf() = default;


std::streamsize RedisStreamBuf::readFromDevice(char* buffer, std::streamsize len)
{
	try
	{
		return _redis.receiveBytes(buffer, static_cast<int>(len));
	}
	catch (...)
	{
		return -1;
	}
}


std::streamsize RedisStreamBuf::writeToDevice(const char* buffer, std::streamsize length)
{
	try
	{
		return _redis.sendBytes(buffer, static_cast<int>(length));
	}
	catch (...)
	{
		return -1;
	}
}


//
// RedisIOS
//


RedisIOS::RedisIOS(Net::StreamSocket& redis):
	_buf(redis)
{
	poco_ios_init(&_buf);
}


RedisIOS::~RedisIOS()
{
	try
	{
		_buf.sync();
	}
	catch (...)
	{
	}
}


RedisStreamBuf* RedisIOS::rdbuf()
{
	return &_buf;
}


void RedisIOS::close()
{
	if (_buf.sync() == -1)
		throw Poco::IOException("Failed to flush Redis stream buffer");
}


//
// RedisOutputStream
//


RedisOutputStream::RedisOutputStream(Net::StreamSocket& redis):
	RedisIOS(redis),
	std::ostream(&_buf)
{
}


RedisOutputStream::~RedisOutputStream() = default;


RedisInputStream::RedisInputStream(Net::StreamSocket& redis):
	RedisIOS(redis),
	std::istream(&_buf)
{
}


//
// RedisInputStream
//


RedisInputStream::~RedisInputStream() = default;


std::string RedisInputStream::getline()
{
	std::string line;
	std::getline(*this, line);
	// A line cut short would be returned as a complete value; see the reply checks of the class.
	if (!good()) throw RedisException("Incomplete reply from Redis server");
	if (!line.empty() && line.back() == '\r') line.pop_back();
	return line;
}


} // namespace Poco::Redis
