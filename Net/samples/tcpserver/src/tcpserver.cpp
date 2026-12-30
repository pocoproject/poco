//
// tcpserver.cpp
//
// This sample demonstrates a TCP server.
//
// Usage: tcpserver [<port> [<address>]]
//
// Only programs on the same computer can connect to the default address
// 127.0.0.1; 0.0.0.0 stands for all network interfaces.
//
// Copyright (c) 2005-2018, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/TCPServer.h"
#include "Poco/Net/TCPServerConnection.h"
#include "Poco/Net/TCPServerConnectionFactory.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/NumberParser.h"
#include "Poco/Logger.h"
#include "Poco/Process.h"
#include "Poco/NamedEvent.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include <iostream>
#include <limits>


using Poco::Net::TCPServer;
using Poco::Net::TCPServerConnectionFilter;
using Poco::Net::TCPServerConnection;
using Poco::Net::TCPServerConnectionFactory;
using Poco::Net::TCPServerConnectionFactoryImpl;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::UInt16;
using Poco::NumberParser;
using Poco::Logger;
using Poco::Event;
using Poco::NamedEvent;
using Poco::Process;
using Poco::ProcessImpl;
using Poco::Exception;


namespace
{
	class ClientConnection: public TCPServerConnection
	{
	public:
		explicit ClientConnection(const StreamSocket& s);
		void run() override;
	};


	ClientConnection::ClientConnection(const StreamSocket& s): TCPServerConnection(s)
	{
	}


	void ClientConnection::run()
	{
		StreamSocket& ss = socket();
		try
		{
			char buffer[256];
			int n = ss.receiveBytes(buffer, sizeof(buffer));
			while (n > 0)
			{
				std::cout << "Received " << n << " bytes:" << std::endl;
				std::string msg;
				Logger::formatDump(msg, buffer, n);
				std::cout << msg << std::endl;
				n = ss.receiveBytes(buffer, sizeof(buffer));
			}
		}
		catch (Exception& exc)
		{
			std::cerr << "ClientConnection: " << exc.displayText() << std::endl;
		}
	}

	using TCPFactory = TCPServerConnectionFactoryImpl<ClientConnection>;
#if defined(POCO_OS_FAMILY_WINDOWS)
	NamedEvent terminator(ProcessImpl::terminationEventName(Process::id()));
#else
	Event terminator;
#endif
}


int main(int argc, char** argv)
{
	try
	{
		const unsigned port = NumberParser::parseUnsigned((argc > 1) ? argv[1] : "2001");
		if (port > std::numeric_limits<UInt16>::max()) throw Poco::RangeException("port number", argv[1]);

		const SocketAddress address((argc > 2) ? argv[2] : "127.0.0.1", static_cast<UInt16>(port));
		TCPServer srv(new TCPFactory(), ServerSocket(address));
		srv.start();

		std::cout << "TCP server listening on " << address.toString() << '.'
			 << std::endl << "Press Ctrl-C to quit." << std::endl;

		terminator.wait();
	}
	catch (Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
