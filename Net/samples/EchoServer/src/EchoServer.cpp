//
// EchoServer.cpp
//
// This sample demonstrates the SocketReactor and SocketAcceptor classes.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketAcceptor.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/NObserver.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/FIFOBuffer.h"
#include "Poco/Delegate.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <iostream>


using Poco::Net::SocketReactor;
using Poco::Net::SocketAcceptor;
using Poco::Net::ReadableNotification;
using Poco::Net::WritableNotification;
using Poco::Net::ShutdownNotification;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::NObserver;
using Poco::AutoPtr;
using Poco::Thread;
using Poco::FIFOBuffer;
using Poco::delegate;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


class EchoServiceHandler
	/// I/O handler class. The socket is non-blocking. The data received is stored
	/// in a FIFO buffer and sent back from there.
	///
	/// The FIFOBuffer sends notifications when it becomes empty or full, and when
	/// it is no longer empty or full. Based on these notifications, the handler
	/// (un)registers its handlers for I/O: it waits for a readable socket only
	/// while the buffer has space, and for a writable socket only while the buffer
	/// has data.
	///
	/// At the end of the input, the handler stops reading, sends the rest of the
	/// buffer and deletes itself.
{
public:
	EchoServiceHandler(StreamSocket& socket, SocketReactor& reactor);
	~EchoServiceHandler();
	void onBufferReadable(bool& b);
	void onBufferWritable(bool& b);
	void onSocketReadable(const AutoPtr<ReadableNotification>& pNf);
	void onSocketWritable(const AutoPtr<WritableNotification>& pNf);
	void onSocketShutdown(const AutoPtr<ShutdownNotification>& pNf);

private:
	static constexpr int BUFFER_SIZE = 1024;

	StreamSocket   _socket;
	SocketReactor& _reactor;
	FIFOBuffer     _fifo;
};


EchoServiceHandler::EchoServiceHandler(StreamSocket& socket, SocketReactor& reactor):
	_socket(socket),
	_reactor(reactor),
	_fifo(BUFFER_SIZE, true)
{
	Application& app = Application::instance();
	app.logger().information("Connection from " + socket.peerAddress().toString());

	_socket.setBlocking(false);

	_reactor.addEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onSocketReadable));
	_reactor.addEventHandler(_socket, NObserver<EchoServiceHandler, ShutdownNotification>(*this, &EchoServiceHandler::onSocketShutdown));

	_fifo.readable += delegate(this, &EchoServiceHandler::onBufferReadable);
	_fifo.writable += delegate(this, &EchoServiceHandler::onBufferWritable);
}


EchoServiceHandler::~EchoServiceHandler()
{
	Application& app = Application::instance();
	try
	{
		app.logger().information("Disconnecting " + _socket.peerAddress().toString());
	}
	catch (...)
	{
	}
	_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onSocketReadable));
	_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, WritableNotification>(*this, &EchoServiceHandler::onSocketWritable));
	_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, ShutdownNotification>(*this, &EchoServiceHandler::onSocketShutdown));

	_fifo.readable -= delegate(this, &EchoServiceHandler::onBufferReadable);
	_fifo.writable -= delegate(this, &EchoServiceHandler::onBufferWritable);
}


void EchoServiceHandler::onBufferReadable(bool& b)
{
	if (b)
		_reactor.addEventHandler(_socket, NObserver<EchoServiceHandler, WritableNotification>(*this, &EchoServiceHandler::onSocketWritable));
	else
		_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, WritableNotification>(*this, &EchoServiceHandler::onSocketWritable));
}


void EchoServiceHandler::onBufferWritable(bool& b)
{
	if (b)
		_reactor.addEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onSocketReadable));
	else
		_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onSocketReadable));
}


void EchoServiceHandler::onSocketReadable(const AutoPtr<ReadableNotification>& pNf)
{
	try
	{
		// A value below 0 means that there is nothing to receive yet.
		if (_socket.receiveBytes(_fifo) == 0)
		{
			// The buffer is no longer writable, which removes the handler for readable events.
			_fifo.setEOF();
			if (_fifo.isEOF()) delete this;
		}
	}
	catch (Poco::Exception& exc)
	{
		Application& app = Application::instance();
		app.logger().log(exc);
		delete this;
	}
}


void EchoServiceHandler::onSocketWritable(const AutoPtr<WritableNotification>& pNf)
{
	try
	{
		_socket.sendBytes(_fifo);
		if (_fifo.isEOF()) delete this;
	}
	catch (Poco::Exception& exc)
	{
		Application& app = Application::instance();
		app.logger().log(exc);
		delete this;
	}
}


void EchoServiceHandler::onSocketShutdown(const AutoPtr<ShutdownNotification>& pNf)
{
	delete this;
}


class EchoServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the EchoServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies EchoServer.properties next to the program,
	/// which reads it at the start. In the configuration file, you
	/// can specify the port on which the server is listening (default
	/// 9977).
	///
	/// Only programs on the same computer can connect, unless EchoServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the EchoServer you can use any telnet client (telnet localhost 9977).
{
public:
	EchoServer() = default;
	~EchoServer() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr const char* DEFAULT_ADDRESS = "127.0.0.1";
	static constexpr Poco::UInt16 DEFAULT_PORT = 9977;

	bool _helpRequested = false;
};


void EchoServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void EchoServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void EchoServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void EchoServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("An echo server implemented using the Reactor and Acceptor patterns.");
	helpFormatter.format(std::cout);
}


int EchoServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		// get parameters from configuration file
		const std::string address = config().getString("EchoServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("EchoServer.port", DEFAULT_PORT);

		// set-up a server socket
		ServerSocket svs(SocketAddress(address, port));
		// set-up a SocketReactor...
		SocketReactor reactor;
		// ... and a SocketAcceptor
		SocketAcceptor<EchoServiceHandler> acceptor(svs, reactor);
		// run the reactor in its own thread so that we can wait for
		// a termination request
		Thread thread;
		thread.start(reactor);
		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the SocketReactor
		reactor.stop();
		thread.join();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(EchoServer)
