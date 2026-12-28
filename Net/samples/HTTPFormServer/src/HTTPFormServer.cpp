//
// HTTPFormServer.cpp
//
// This sample demonstrates the HTTPServer and HTMLForm classes.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTMLForm.h"
#include "Poco/Net/PartHandler.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/Net.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/CountingStream.h"
#include "Poco/NullStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/String.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <ios>
#include <iostream>


using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPServerParams;
using Poco::Net::MessageHeader;
using Poco::Net::HTMLForm;
using Poco::Net::NameValueCollection;
using Poco::Net::htmlize;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::CountingInputStream;
using Poco::NullOutputStream;
using Poco::StreamCopier;


class UploadPartHandler: public Poco::Net::PartHandler
	/// Counts the bytes of an uploaded file and discards them.
	///
	/// If a request has several files, the handler keeps
	/// the properties of the last one only.
{
public:
	UploadPartHandler() = default;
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


void UploadPartHandler::handlePart(const MessageHeader& header, std::istream& stream)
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


std::streamsize UploadPartHandler::length() const
{
	return _length;
}


const std::string& UploadPartHandler::name() const
{
	return _name;
}


const std::string& UploadPartHandler::fileName() const
{
	return _fileName;
}


const std::string& UploadPartHandler::contentType() const
{
	return _type;
}


class FormRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with forms and the data of the request.
{
public:
	FormRequestHandler() = default;
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void FormRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	Application& app = Application::instance();
	app.logger().information("Request from " + request.clientAddress().toString());

	UploadPartHandler partHandler;
	HTMLForm form(request, request.stream(), partHandler);

	response.setChunkedTransferEncoding(true);
	response.setContentType("text/html; charset=utf-8");

	std::ostream& ostr = response.send();

	ostr <<
		"<!DOCTYPE html>\n"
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


class HTTPFormServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the HTTPFormServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies HTTPFormServer.properties next to the program,
	/// which reads it at the start. In the configuration file, you
	/// can specify the port on which the server is listening (default
	/// 9980).
	///
	/// Only programs on the same computer can connect, unless HTTPFormServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the FormServer you can use any web browser (http://localhost:9980/).
{
public:
	HTTPFormServer() = default;
	~HTTPFormServer() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr const char* DEFAULT_ADDRESS = "127.0.0.1";
	static constexpr Poco::UInt16 DEFAULT_PORT = 9980;

	bool _helpRequested = false;
};


void HTTPFormServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void HTTPFormServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void HTTPFormServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void HTTPFormServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A web server that shows how to work with HTML forms.");
	helpFormatter.format(std::cout);
}


int HTTPFormServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		const std::string address = config().getString("HTTPFormServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("HTTPFormServer.port", DEFAULT_PORT);

		// set-up a server socket
		ServerSocket svs(SocketAddress(address, port));
		// set-up a HTTPServer instance
		HTTPServer srv(new FormRequestHandlerFactory, svs, new HTTPServerParams);
		// start the HTTPServer
		srv.start();
		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the HTTPServer
		srv.stop();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(HTTPFormServer)
