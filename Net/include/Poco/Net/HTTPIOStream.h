//
// HTTPIOStream.h
//
// Library: Net
// Package: HTTP
// Module:  HTTPIOStream
//
// Definition of the HTTPIOStream class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPIOStream_INCLUDED
#define Net_HTTPIOStream_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/UnbufferedStreamBuf.h"


namespace Poco::Net {


class HTTPClientSession;


class Net_API HTTPResponseStreamBuf: public Poco::UnbufferedStreamBuf
{
public:
	explicit HTTPResponseStreamBuf(std::istream& istr);

	~HTTPResponseStreamBuf() override;

private:
	int readFromDevice() override final;
	[[nodiscard]] std::streamsize readBlockFromDevice(char* buffer, std::streamsize length) override final;

	std::istream& _istr;
};


inline int HTTPResponseStreamBuf::readFromDevice()
{
	return _istr.get();
}


inline std::streamsize HTTPResponseStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
{
	// The constructor sets exceptions(badbit) on _istr, so an exception propagates as from get().
	return _istr.read(buffer, length).gcount();
}


class Net_API HTTPResponseIOS: public virtual std::ios
{
public:
	explicit HTTPResponseIOS(std::istream& istr);

	~HTTPResponseIOS() override;

	[[nodiscard]] HTTPResponseStreamBuf* rdbuf();

protected:
	HTTPResponseStreamBuf _buf;
};


inline HTTPResponseStreamBuf* HTTPResponseIOS::rdbuf()
{
	return &_buf;
}


class Net_API HTTPResponseStream: public HTTPResponseIOS, public std::istream
{
public:
	HTTPResponseStream(std::istream& istr, HTTPClientSession* pSession);

	~HTTPResponseStream() override;

private:
	HTTPClientSession* _pSession;
};


} // namespace Poco::Net


#endif // Net_HTTPIOStream_INCLUDED
