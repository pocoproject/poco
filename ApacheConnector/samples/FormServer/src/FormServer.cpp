//
// FormServer.cpp
//
// This sample demonstrates a request handler for the ApacheConnector
// that processes HTML forms and file uploads.
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTMLForm.h"
#include "Poco/Net/Net.h"
#include "Poco/Net/PartHandler.h"
#include "Poco/CountingStream.h"
#include "Poco/NullStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/String.h"
#include "Poco/ClassLibrary.h"
#include <ios>
#include <istream>
#include <ostream>
#include <string>


using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::MessageHeader;
using Poco::Net::HTMLForm;
using Poco::Net::NameValueCollection;
using Poco::Net::htmlize;
using Poco::CountingInputStream;
using Poco::NullOutputStream;
using Poco::StreamCopier;


class MyPartHandler: public Poco::Net::PartHandler
{
public:
	MyPartHandler() = default;
	void handlePart(const MessageHeader& header, std::istream& stream) override;
	std::streamsize length() const;
	const std::string& name() const;
	const std::string& fileName() const;
	const std::string& contentType() const;

private:
	std::streamsize _length = 0;
	std::string _type;
	std::string _name;
	std::string _fileName;
};


void MyPartHandler::handlePart(const MessageHeader& header, std::istream& stream)
{
	_type = header.get("Content-Type", "(unspecified)");
	if (header.has("Content-Disposition"))
	{
		std::string disp;
		NameValueCollection params;
		MessageHeader::splitParameters(header["Content-Disposition"], disp, params);
		_name = params.get("name", "(unnamed)");
		_fileName = params.get("filename", "(unnamed)");
	}

	CountingInputStream istr(stream);
	NullOutputStream ostr;
	StreamCopier::copyStream(istr, ostr);
	_length = istr.chars();
}


std::streamsize MyPartHandler::length() const
{
	return _length;
}


const std::string& MyPartHandler::name() const
{
	return _name;
}


const std::string& MyPartHandler::fileName() const
{
	return _fileName;
}


const std::string& MyPartHandler::contentType() const
{
	return _type;
}


class FormRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with forms and the data of the request.
	///
	/// Directives for the Apache configuration:
	///
	///     LoadModule poco_module <directory>/libmod_poco.so
	///     AddPocoRequestHandler FormRequestHandlerFactory <directory>/libFormServer.so /form
	///
	/// In a debug build, the names of the libraries end in "d.so".
{
public:
	FormRequestHandler() = default;
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void FormRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	MyPartHandler partHandler;
	HTMLForm form(request, request.stream(), partHandler);

	response.setChunkedTransferEncoding(true);
	response.setContentType("text/html; charset=utf-8");

	std::ostream& ostr = response.send();

	ostr <<
		"<html>\n"
		"<head>\n"
		"<title>POCO Form Server Sample</title>\n"
		"</head>\n"
		"<body>\n"
		"<h1>POCO Form Server Sample</h1>\n"
		"<h2>GET Form</h2>\n"
		"<form method=\"GET\" action=\"/form\">\n"
		"<input type=\"text\" name=\"text\" size=\"31\">\n"
		"<input type=\"submit\" value=\"GET\">\n"
		"</form>\n"
		"<h2>POST Form</h2>\n"
		"<form method=\"POST\" action=\"/form\">\n"
		"<input type=\"text\" name=\"text\" size=\"31\">\n"
		"<input type=\"submit\" value=\"POST\">\n"
		"</form>\n"
		"<h2>File Upload</h2>\n"
		"<form method=\"POST\" action=\"/form\" enctype=\"multipart/form-data\">\n"
		"<input type=\"file\" name=\"file\" size=\"31\"> \n"
		"<input type=\"submit\" value=\"Upload\">\n"
		"</form>\n";

	ostr << "<h2>Request</h2><p>\n";
	ostr << "Method: " << htmlize(request.getMethod()) << "<br>\n";
	ostr << "URI: " << htmlize(request.getURI()) << "<br>\n";
	for (const auto& [name, value]: request)
	{
		// The page does not show credentials.
		if (Poco::icompare(name, HTTPServerRequest::COOKIE) == 0) continue;
		if (Poco::icompare(name, HTTPServerRequest::AUTHORIZATION) == 0) continue;
		if (Poco::icompare(name, HTTPServerRequest::PROXY_AUTHORIZATION) == 0) continue;
		ostr << htmlize(name) << ": " << htmlize(value) << "<br>\n";
	}
	ostr << "</p>";

	if (!form.empty())
	{
		ostr << "<h2>Form</h2><p>\n";
		for (const auto& [name, value]: form)
		{
			ostr << htmlize(name) << ": " << htmlize(value) << "<br>\n";
		}
		ostr << "</p>";
	}

	if (!partHandler.name().empty())
	{
		ostr << "<h2>Upload</h2><p>\n";
		ostr << "Name: " << htmlize(partHandler.name()) << "<br>\n";
		ostr << "File Name: " << htmlize(partHandler.fileName()) << "<br>\n";
		ostr << "Type: " << htmlize(partHandler.contentType()) << "<br>\n";
		ostr << "Size: " << partHandler.length() << "<br>\n";
		ostr << "</p>";
	}
	ostr << "</body>\n</html>\n";
}


class FormRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	FormRequestHandlerFactory() = default;
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;
};


HTTPRequestHandler* FormRequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	return new FormRequestHandler;
}


POCO_BEGIN_MANIFEST(HTTPRequestHandlerFactory)
	POCO_EXPORT_CLASS(FormRequestHandlerFactory)
POCO_END_MANIFEST
