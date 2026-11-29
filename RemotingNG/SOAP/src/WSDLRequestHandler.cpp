//
// WSDLRequestHandler.cpp
//
// Library: RemotingNG/SOAP
// Package: SOAP
// Module:  WSDLRequestHandler
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/SOAP/WSDLRequestHandler.h"
#include "Poco/URI.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/Net.h"
#include "Poco/TextIterator.h"
#include "Poco/UTF8Encoding.h"
#include <algorithm>
#include <string>
#include <string_view>


namespace Poco::RemotingNG::SOAP {


namespace
{
	// The file name comes from the request URI, so a character that a file name cannot contain is
	// refused before a Poco::Path or a Poco::File is built from it: a control character, which no
	// file name on Windows contains and of which the NUL makes Poco::Path throw, a path separator,
	// and the characters that are not allowed in a file name on Windows. With a WSDL directory
	// given, a colon names an alternate data stream of a file in that directory; it names another
	// directory only when the WSDL path is empty. A name that is not valid UTF-8 is refused as
	// well: on Windows the name is converted to UTF-16, where an incomplete sequence at the end of
	// the name takes the characters that follow it with it, the dot of the extension among them.
	[[nodiscard]] bool isValidFileName(const std::string& name)
	{
		static constexpr std::string_view INVALID_CHARS("\\/:*?\"<>|");
		static constexpr unsigned char FIRST_PRINTABLE_CHAR = 0x20;

		if (name.empty()) return false;

		const auto isInvalidChar = [](const char c)
		{
			return static_cast<unsigned char>(c) < FIRST_PRINTABLE_CHAR ||
				INVALID_CHARS.find(c) != std::string_view::npos;
		};
		if (std::ranges::any_of(name, isInvalidChar)) return false;

		// Poco::TextIterator is no std::input_iterator, so the sequences are read in a loop.
		const Poco::UTF8Encoding utf8;
		const Poco::TextIterator end(name);
		for (Poco::TextIterator it(name, utf8); it != end; ++it)
		{
			if (*it < 0) return false;
		}
		return true;
	}


	void sendNotFound(Poco::Net::HTTPServerResponse& response, const std::string& fileName)
	{
		response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_NOT_FOUND);
		response.setContentType("text/html");
		std::string message(
			"<html><head><title>WSDL Document Not Found</title></head>"
			"<body><h1>WSDL Document Not Found</h1>"
			"<p>No such file");
		if (!fileName.empty())
		{
			message += ": ";
			message += Poco::Net::htmlize(fileName);
		}
		message += "</p></body></html>";
		response.setContentLength(static_cast<int>(message.length()));
		response.setChunkedTransferEncoding(false);
		response.send() << message;
	}
}


WSDLRequestHandler::WSDLRequestHandler(const std::string& wsdlPath):
	_wsdlPath(wsdlPath)
{
}


WSDLRequestHandler::~WSDLRequestHandler() = default;


void WSDLRequestHandler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
{
	Poco::URI uri(request.getURI());
	const std::string& requestPath = uri.getPath();
	const std::string::size_type lastSlash = requestPath.rfind('/');
	const std::string requestedName(lastSlash == std::string::npos ? requestPath : requestPath.substr(lastSlash + 1));
	if (!isValidFileName(requestedName))
	{
		sendNotFound(response, std::string());
		return;
	}

	// The requested name is one file name, so it is not parsed: Poco::Path would read a name that
	// is exactly a tilde as the home directory and leave the file name empty.
	Poco::Path path;
	path.setFileName(requestedName);
	path.setExtension("wsdl");
	const std::string fileName(path.getFileName());

	std::string filePath;
	if (_wsdlPath.empty())
	{
		filePath = fileName;
	}
	else
	{
		Poco::Path p(_wsdlPath);
		p.makeDirectory();
		p.setFileName(fileName);
		filePath = p.toString();
	}

	Poco::File file(filePath);
	if (file.exists() && file.isFile())
	{
		response.sendFile(filePath, "text/xml");
	}
	else
	{
		sendNotFound(response, fileName);
	}
}


} // namespace Poco::RemotingNG::SOAP
