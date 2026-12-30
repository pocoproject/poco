//
// WebSocketServer.cpp
//
// This sample demonstrates the WebSocket class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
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
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/WebSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Buffer.h"
#include "Poco/Format.h"
#include "Poco/String.h"
#include <iostream>


using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::WebSocket;
using Poco::Net::WebSocketException;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPServerParams;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


class PageRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with some JavaScript creating
	/// a WebSocket connection.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void PageRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	response.setChunkedTransferEncoding(true);
	response.setContentType("text/html");
	std::ostream& ostr = response.send();
	ostr << "<html>";
	ostr << "<head>";
	ostr << "<title>WebSocketServer</title>";
	ostr << "<script type=\"text/javascript\">";
	ostr << "function WebSocketTest()";
	ostr << "{";
	ostr << "  if (\"WebSocket\" in window)";
	ostr << "  {";
	ostr << "    var ws = new WebSocket(\"ws://\" + window.location.host + \"/ws\");";
	ostr << "    ws.onopen = function()";
	ostr << "      {";
	ostr << "        ws.send(\"Hello, world!\");";
	ostr << "      };";
	ostr << "    ws.onmessage = function(evt)";
	ostr << "      { ";
	ostr << "        var msg = evt.data;";
	ostr << "        alert(\"Message received: \" + msg);";
	ostr << "        ws.close();";
	ostr << "      };";
	ostr << "    ws.onclose = function()";
	ostr << "      { ";
	ostr << "        alert(\"WebSocket closed.\");";
	ostr << "      };";
	ostr << "  }";
	ostr << "  else";
	ostr << "  {";
	ostr << "     alert(\"This browser does not support WebSockets.\");";
	ostr << "  }";
	ostr << "}";
	ostr << "</script>";
	ostr << "</head>";
	ostr << "<body>";
	ostr << "  <h1>WebSocket Server</h1>";
	ostr << "  <p><a href=\"javascript:WebSocketTest()\">Run WebSocket Script</a></p>";
	ostr << "</body>";
	ostr << "</html>";
}


class WebSocketRequestHandler: public HTTPRequestHandler
	/// Handle a WebSocket connection.
	///
	/// Sends every message back, and answers a ping with a pong.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void WebSocketRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	Application& app = Application::instance();
	try
	{
		WebSocket ws(request, response);
		app.logger().information("WebSocket connection established.");

		constexpr int MAX_PAYLOAD_SIZE = 65536;
		constexpr int PONG_FLAGS = static_cast<int>(WebSocket::FRAME_FLAG_FIN) |
			static_cast<int>(WebSocket::FRAME_OP_PONG);
		ws.setMaxPayloadSize(MAX_PAYLOAD_SIZE);
		try
		{
			Poco::Buffer<char> buffer(MAX_PAYLOAD_SIZE);
			int opcode = 0;
			do
			{
				// receiveFrame() appends to the buffer
				buffer.resize(0);
				int flags = 0;
				const int n = ws.receiveFrame(buffer, flags);
				// an empty message has flags, the end of the connection has none
				if (n == 0 && flags == 0) break;

				app.logger().information(Poco::format("Frame received (length=%d, flags=0x%x).", n,
					static_cast<unsigned>(flags)));
				opcode = flags & WebSocket::FRAME_OP_BITMASK;
				if (opcode == WebSocket::FRAME_OP_PING)
					ws.sendFrame(buffer.begin(), n, PONG_FLAGS);
				else if (opcode != WebSocket::FRAME_OP_PONG)
					ws.sendFrame(buffer.begin(), n, flags);
			}
			while (opcode != WebSocket::FRAME_OP_CLOSE);
		}
		catch (const WebSocketException& exc)
		{
			if (exc.code() == WebSocket::WS_ERR_PAYLOAD_TOO_BIG) ws.shutdown(WebSocket::WS_PAYLOAD_TOO_BIG);
			throw;
		}
		app.logger().information("WebSocket connection closed.");
	}
	catch (WebSocketException& exc)
	{
		app.logger().log(exc);
		switch (exc.code())
		{
		case WebSocket::WS_ERR_HANDSHAKE_UNSUPPORTED_VERSION:
			response.set("Sec-WebSocket-Version", WebSocket::WEBSOCKET_VERSION);
			[[fallthrough]];
		case WebSocket::WS_ERR_NO_HANDSHAKE:
		case WebSocket::WS_ERR_HANDSHAKE_NO_VERSION:
		case WebSocket::WS_ERR_HANDSHAKE_NO_KEY:
			response.setStatusAndReason(HTTPResponse::HTTP_BAD_REQUEST);
			response.setContentLength(0);
			response.send();
			break;
		case WebSocket::WS_ERR_ORIGIN_NOT_ALLOWED:
			response.setStatusAndReason(HTTPResponse::HTTP_FORBIDDEN);
			response.setContentLength(0);
			response.send();
			break;
		}
	}
}


class RequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;
};


HTTPRequestHandler* RequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	Application& app = Application::instance();
	app.logger().information("Request from "
		+ request.clientAddress().toString()
		+ ": "
		+ request.getMethod()
		+ " "
		+ request.getURI()
		+ " "
		+ request.getVersion());

	for (const auto& [name, value]: request)
	{
		// The log does not contain credentials.
		if (Poco::icompare(name, HTTPServerRequest::COOKIE) == 0) continue;
		if (Poco::icompare(name, HTTPServerRequest::AUTHORIZATION) == 0) continue;
		if (Poco::icompare(name, HTTPServerRequest::PROXY_AUTHORIZATION) == 0) continue;
		app.logger().information(name + ": " + value);
	}

	if(request.find("Upgrade") != request.end() && Poco::icompare(request["Upgrade"], "websocket") == 0)
		return new WebSocketRequestHandler;
	else
		return new PageRequestHandler;
}


class WebSocketServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the WebSocketServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The server is listening on port 9980. A different port can be specified as
	/// WebSocketServer.port in the file WebSocketServer.properties next to the program.
	///
	/// Only programs on the same computer can connect, unless WebSocketServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the WebSocketServer you can use any web browser (http://localhost:9980/).
{
public:
	WebSocketServer() = default;
	~WebSocketServer() override = default;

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


void WebSocketServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void WebSocketServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void WebSocketServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void WebSocketServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A sample HTTP server supporting the WebSocket protocol.");
	helpFormatter.format(std::cout);
}


int WebSocketServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		// get parameters from configuration file
		const std::string address = config().getString("WebSocketServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("WebSocketServer.port", DEFAULT_PORT);

		// set-up a server socket
		ServerSocket svs(SocketAddress(address, port));
		// set-up a HTTPServer instance
		HTTPServer srv(new RequestHandlerFactory, svs, new HTTPServerParams);
		// start the HTTPServer
		srv.start();
		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the HTTPServer
		srv.stop();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(WebSocketServer)
