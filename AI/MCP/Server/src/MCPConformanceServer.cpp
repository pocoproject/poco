//
// MCPConformanceServer.cpp
//
// An MCP server for the MCP conformance test suite
// (https://github.com/modelcontextprotocol/conformance): it offers the
// fixtures the suite asks of a server under test, over the Streamable HTTP
// transport, which the suite speaks, with or without TLS, or over stdio.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Fixtures.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/RequestStateSigner.h"
#include "Poco/AI/MCP/HTTP/ServerRequestHandler.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/OptionException.h"
#include "Poco/Util/HelpFormatter.h"
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/NetSSL.h"
#endif
#include "Poco/NumberParser.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include <iostream>
#include <string>
#include <vector>


using Poco::Util::Application;
using Poco::Util::ServerApplication;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


namespace
{
	const std::string ENDPOINT_PATH("/mcp");
	constexpr Poco::UInt16 DEFAULT_PORT = 3000;

	// A subscription holds a thread of the HTTP server for as long as it
	// lasts: threads for the subscriptions the transport allows, and for the
	// other requests besides.
	constexpr int REQUEST_THREADS = 16;

	// How long the requests that run have to end when the server stops,
	// and how long those that are cut off then.
	constexpr long STOP_GRACE_MILLISECONDS = 1000;
	constexpr long STOP_ABORT_MILLISECONDS = 5000;
	constexpr long STOP_POLL_MILLISECONDS = 10;
}


class MCPConformanceServer: public ServerApplication
{
public:
	MCPConformanceServer() = default;

protected:
	void initialize(Application& self) override
	{
		// The program reads no configuration file: its options are all
		// there is to it.
		ServerApplication::initialize(self);
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
		Poco::Net::initializeSSL();
#endif
	}

	void uninitialize() override
	{
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
		Poco::Net::uninitializeSSL();
#endif
		ServerApplication::uninitialize();
	}

	void defineOptions(OptionSet& options) override
	{
		using Callback = Poco::Util::OptionCallback<MCPConformanceServer>;

		ServerApplication::defineOptions(options);

		options.addOption(Option("help", "h", "Display help and exit.")
			.required(false).repeatable(false)
			.callback(Callback(this, &MCPConformanceServer::handleHelp)));
		options.addOption(Option("host", "", "The address to listen on; 127.0.0.1 by default.")
			.required(false).repeatable(false).argument("address")
			.callback(Callback(this, &MCPConformanceServer::handleHost)));
		options.addOption(Option("port", "p", "The port to listen on; " + std::to_string(DEFAULT_PORT) + " by default.")
			.required(false).repeatable(false).argument("port")
			.callback(Callback(this, &MCPConformanceServer::handlePort)));
		options.addOption(Option("origin", "", "An origin whose pages may call the server, besides its own; repeatable.")
			.required(false).repeatable(true).argument("origin")
			.callback(Callback(this, &MCPConformanceServer::handleOrigin)));
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
		options.addOption(Option("certificate", "", "The certificate of the server, with its chain, in PEM format: the server then speaks https.")
			.required(false).repeatable(false).argument("file")
			.callback(Callback(this, &MCPConformanceServer::handleCertificate)));
		options.addOption(Option("private-key", "", "The private key of the certificate, in PEM format, without a passphrase; the certificate file when not given.")
			.required(false).repeatable(false).argument("file")
			.callback(Callback(this, &MCPConformanceServer::handlePrivateKey)));
#endif
		options.addOption(Option("stdio", "", "Serve standard input and output instead of HTTP.")
			.required(false).repeatable(false)
			.callback(Callback(this, &MCPConformanceServer::handleStdIO)));
	}

	void handleHelp(const std::string&, const std::string&)
	{
		_helpRequested = true;
		HelpFormatter formatter(options());
		formatter.setCommand(commandName());
		formatter.setUsage("OPTIONS");
		formatter.setHeader("An MCP server with the fixtures of the MCP conformance test suite.");
		formatter.format(std::cout);
		std::cout << "\n"
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
			"The MCP endpoint is http://<host>:<port>" << ENDPOINT_PATH << ", or https:// with a certificate\n"
			"(protocol revision 2026-07-28).\n"
#else
			"The MCP endpoint is http://<host>:<port>" << ENDPOINT_PATH << " (protocol revision 2026-07-28).\n"
			"The program speaks https where POCO is built with NetSSL.\n"
#endif
			"See the README next to this program for how to run the suite against it.\n";
		stopOptionsProcessing();
	}

	void handleHost(const std::string&, const std::string& value)
	{
		_host = value;
	}

	void handlePort(const std::string&, const std::string& value)
	{
		unsigned port = 0;
		if (!Poco::NumberParser::tryParseUnsigned(value, port) || port > 65535)
		{
			throw Poco::Util::InvalidArgumentException("Not a port number", value);
		}
		_port = static_cast<Poco::UInt16>(port);
	}

	void handleOrigin(const std::string&, const std::string& value)
	{
		_origins.push_back(value);
	}

#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	void handleCertificate(const std::string&, const std::string& value)
	{
		_certificate = value;
	}

	void handlePrivateKey(const std::string&, const std::string& value)
	{
		_privateKey = value;
	}
#endif

	void handleStdIO(const std::string&, const std::string&)
	{
		_stdio = true;
	}

	int main(const std::vector<std::string>&) override
	{
		if (_helpRequested)
		{
			return Application::EXIT_OK;
		}
		if (_certificate.empty() && !_privateKey.empty())
		{
			logger().error("A private key needs its certificate: --certificate");
			return Application::EXIT_USAGE;
		}

		// The key of the request states lives with the process: servers
		// that share their clients behind a load balancer share one key.
		const Poco::AI::MCP::RequestStateSigner signer(Poco::AI::MCP::RequestStateSigner::generateKey());
		Poco::AI::MCP::Server server;
		Poco::AI::MCP::Implementation info;
		info.name = "poco-mcp-conformance-server";
		info.version = "1.0.0";
		server.setServerInfo(info);
		server.setInstructions("An MCP server with the fixtures of the MCP conformance test suite.");
		ConformanceFixtures::registerAll(server, signer);

		if (_stdio)
		{
			return serveStdIO(server);
		}
		return serveHTTP(server);
	}

private:
	Poco::Net::ServerSocket listeningSocket() const
		/// The socket the server listens on: one that speaks TLS if the
		/// server has a certificate.
	{
		const Poco::Net::SocketAddress address(_host, _port);
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
		if (!_certificate.empty())
		{
			const std::string& privateKey = _privateKey.empty() ? _certificate : _privateKey;
			Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_SERVER_USE, privateKey, _certificate, "", Poco::Net::Context::VERIFY_NONE);
			pContext->requireMinimumProtocol(Poco::Net::Context::PROTO_TLSV1_2);
			return Poco::Net::SecureServerSocket(address, 64, pContext);
		}
#endif
		return Poco::Net::ServerSocket(address);
	}

	int serveStdIO(Poco::AI::MCP::Server& server)
	{
		// Standard output carries the protocol alone; the logger of the
		// application writes to standard error.
		try
		{
			server.serve(std::cin, std::cout);
		}
		catch (const Poco::Exception& exc)
		{
			// The client has gone away.
			logger().information(exc.displayText());
		}
		return Application::EXIT_OK;
	}

	int serveHTTP(Poco::AI::MCP::Server& server)
	{
		const Poco::Net::ServerSocket socket = listeningSocket();
		const std::string scheme(_certificate.empty() ? "http://" : "https://");
		Poco::AI::MCP::HTTP::ServerTransport::Params params;
		params.allowedOrigins = _origins;
		if (socket.address().host().isLoopback())
		{
			// The suite expects a request from the server's own origin to
			// pass, which no page of another site has.
			params.allowedOrigins.push_back(scheme + socket.address().toString());
			params.allowedOrigins.push_back(scheme + "localhost:" + std::to_string(socket.address().port()));
		}

		// The transport checks the MCP headers as they were sent.
		Poco::Net::HTTPServerParams::Ptr pServerParams = new Poco::Net::HTTPServerParams;
		pServerParams->setAutoDecodeHeaders(false);
		pServerParams->setMaxThreads(REQUEST_THREADS);
		Poco::Net::HTTPServer httpServer(new Poco::AI::MCP::HTTP::ServerRequestHandlerFactory(server, ENDPOINT_PATH, params), socket, pServerParams);
		httpServer.start();
		logger().information("MCP endpoint: " + scheme + socket.address().toString() + ENDPOINT_PATH);
		waitForTerminationRequest();

		// No more connections. The clients that listen learn that their
		// subscriptions end in good order, and have a moment to read it;
		// the connections that are left then are cut off. The MCP server
		// outlives the threads that serve its requests.
		httpServer.stop();
		server.closeSubscriptions();
		if (!requestsEnded(httpServer, STOP_GRACE_MILLISECONDS))
		{
			httpServer.stopAll(true);
			if (!requestsEnded(httpServer, STOP_ABORT_MILLISECONDS))
			{
				logger().warning("Requests still run as the server ends");
			}
		}
		return Application::EXIT_OK;
	}

	static bool requestsEnded(const Poco::Net::HTTPServer& httpServer, long milliseconds)
		/// Waits for the threads that serve the requests to end. Returns
		/// false if they have not ended within the time.
	{
		const Poco::Timestamp start;
		while (httpServer.currentThreads() > 0)
		{
			if (start.isElapsed(milliseconds*Poco::Timestamp::resolution()/1000)) return false;
			Poco::Thread::sleep(STOP_POLL_MILLISECONDS);
		}
		return true;
	}

	std::string _host = "127.0.0.1";
	Poco::UInt16 _port = DEFAULT_PORT;
	std::vector<std::string> _origins;
	std::string _certificate;
	std::string _privateKey;
	bool _stdio = false;
	bool _helpRequested = false;
};


POCO_SERVER_MAIN(MCPConformanceServer)
