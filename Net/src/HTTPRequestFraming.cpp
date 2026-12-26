//
// HTTPRequestFraming.cpp
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPRequestFraming
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPRequestFraming.h"
#include "HTTPChunkSize.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/NetException.h"
#include "Poco/Ascii.h"
#include "Poco/Bugcheck.h"
#include "Poco/MemoryStream.h"
#include <algorithm>
#include <ios>
#include <limits>


namespace Poco::Net {


std::optional<std::size_t> HTTPRequestFraming::findEnd(std::string_view buffer)
{
	while (_part != Part::COMPLETE)
	{
		if (_part == Part::BODY || _part == Part::CHUNK_DATA)
		{
			if (buffer.size() < _end) return std::nullopt;
			finishData(buffer);
		}
		else
		{
			const std::optional<std::string_view> line = nextLine(buffer);
			if (!line.has_value()) return std::nullopt;
			finishLine(buffer, *line);
		}
	}
	return _start;
}


void HTTPRequestFraming::reset()
{
	*this = HTTPRequestFraming();
}


std::optional<std::string_view> HTTPRequestFraming::nextLine(std::string_view buffer)
{
	const std::size_t cr = std::min(buffer.find('\r', _checked), buffer.size());
	if (buffer.substr(_checked, cr - _checked).find('\n') != std::string_view::npos)
		throw MessageException("Bare LF in HTTP request header, chunk size line or trailer");
	_checked = cr;
	if (buffer.size() - cr < CRLF.size()) return std::nullopt;
	if (buffer[cr + 1] != '\n')
		throw MessageException("Bare CR in HTTP request header, chunk size line or trailer");
	const std::string_view line = buffer.substr(_start, cr - _start);
	_start = cr + CRLF.size();
	_checked = _start;
	return line;
}


void HTTPRequestFraming::finishLine(std::string_view buffer, std::string_view line)
{
	switch (_part)
	{
	case Part::REQUEST_LINE:
		// HTTPRequest::read() skips such a line and takes the next one as the request line.
		if (std::ranges::all_of(line, [](char c) { return Poco::Ascii::isSpace(c); }))
			throw MessageException("No HTTP request header");
		_fields = _start;
		_part = Part::FIELDS;
		break;
	case Part::FIELDS:
		if (line.empty()) readFields(buffer.substr(_fields, _start - CRLF.size() - _fields));
		break;
	case Part::CHUNK_SIZE:
		if (const Poco::UInt32 size = parseChunkSize(line); size > 0)
		{
			setEnd(Poco::UInt64{size} + CRLF.size());
			_part = Part::CHUNK_DATA;
		}
		else _part = Part::TRAILER;
		break;
	case Part::TRAILER:
		if (line.empty()) _part = Part::COMPLETE;
		break;
	default:
		poco_bugcheck();
	}
}


void HTTPRequestFraming::finishData(std::string_view buffer)
{
	const bool chunk = _part == Part::CHUNK_DATA;
	if (chunk && buffer.substr(_end - CRLF.size(), CRLF.size()) != CRLF)
		throw MessageException("Missing CRLF after chunk data");
	_start = _end;
	_checked = _end;
	_part = chunk ? Part::CHUNK_SIZE : Part::COMPLETE;
}


void HTTPRequestFraming::readFields(std::string_view fields)
{
	Poco::MemoryInputStream istr(fields.data(), static_cast<std::streamsize>(fields.size()));
	HTTPRequest header;
	header.setStrictParsing(true);
	header.MessageHeader::read(istr);
	header.checkFramingHeaders();
	if (header.getChunkedTransferEncoding())
	{
		_part = Part::CHUNK_SIZE;
		return;
	}
	setEnd(header.hasContentLength() ? static_cast<Poco::UInt64>(header.getContentLength64()) : 0);
	_part = Part::BODY;
}


void HTTPRequestFraming::setEnd(Poco::UInt64 size)
{
	if (size > std::numeric_limits<std::size_t>::max() - _start)
		throw MessageException("HTTP request body too large");
	_end = _start + static_cast<std::size_t>(size);
}


} // namespace Poco::Net
