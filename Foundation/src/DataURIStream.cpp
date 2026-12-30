//
// DataURIStream.cpp
//
// Library: Foundation
// Package: Streams
// Module:  DataURIStreamFactory
//
// Copyright (c) 2019, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DataURIStream.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/Path.h"
#include "Poco/StreamUtil.h"
#include "Poco/URI.h"
#include <cstring>


namespace Poco {


DataURIStreamIOS::DataURIStreamIOS(const URI& uri)
{
	poco_assert (uri.getScheme() == "data");

	const std::string& path = uri.getPath();
	size_t comma = path.find(',');
	if (comma == std::string::npos)
		throw DataFormatException();
	_data = path.substr(comma + 1);
	_memoryStream = std::make_unique<MemoryInputStream>(_data.data(), _data.length());
	constexpr char base64[] = ";base64";
	const size_t base64Len = std::strlen(base64);
	if ((comma >= base64Len) && !path.compare(comma - base64Len, base64Len, base64, base64Len))
	{
		_base64Decoder = std::make_unique<Base64Decoder>(*_memoryStream, 0);
		_buf = _base64Decoder->rdbuf();
	}
	else
		_buf = _memoryStream->rdbuf();
	poco_ios_init(_buf);
}


DataURIStreamIOS::~DataURIStreamIOS() = default;


std::streambuf* DataURIStreamIOS::rdbuf()
{
	return _buf;
}


DataURIStream::DataURIStream(const URI& uri): std::istream(nullptr), DataURIStreamIOS(uri)
{
	// the stream buffer exists only after DataURIStreamIOS has parsed the URI
	std::istream::rdbuf(_buf);
}


DataURIStream::~DataURIStream() = default;


} // namespace Poco
