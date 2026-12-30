//
// pocossh.cpp
//
// A simple standalone SSH client for connecting to an OSP shell
// or any SSH server.
//
// Usage: pocossh [-H host] [-P port] [-u user] [-k keyfile]
//
// The password is read from the environment or the terminal, because every user of the
// computer can see the command line arguments of a program in the process list.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "Poco/SSH/SSHClient.h"
#include "Poco/SSH/SSHChannelStream.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/NumberParser.h"
#include <array>
#include <cstddef>
#include <iostream>
#include <cstring>
#include <limits>
#include <string>
#include <libssh/libssh.h>

#if !defined(POCO_OS_FAMILY_WINDOWS)
#include <fcntl.h>
#include <signal.h>
#include <termios.h>
#include <unistd.h>
#include <poll.h>
#include <sys/types.h>
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)


int main()
{
	std::cerr << "This sample needs a POSIX terminal and does not support Windows." << std::endl;
	return 1;
}


#else


namespace
{
	constexpr Poco::UInt16 DEFAULT_PORT = 22023;
	constexpr const char* PASSWORD_VARIABLE = "POCOSSH_PASSWORD";
	constexpr std::size_t BUFFER_SIZE = 4096;
	constexpr int POLL_INTERVAL = 50; // milliseconds


	class TerminalGuard
		/// Changes the mode of the terminal and restores it at the end of the
		/// scope and when a signal ends the program.
	{
	public:
		enum class Mode
		{
			NO_ECHO,
			RAW
		};

		TerminalGuard() = delete;
		explicit TerminalGuard(Mode mode);
		TerminalGuard(const TerminalGuard&) = delete;
		TerminalGuard(TerminalGuard&&) = delete;
		~TerminalGuard();
		TerminalGuard& operator = (const TerminalGuard&) = delete;
		TerminalGuard& operator = (TerminalGuard&&) = delete;

	private:
		static constexpr std::array<int, 4> SIGNALS{SIGHUP, SIGINT, SIGQUIT, SIGTERM};

		static void handleSignal(int sig);

		static struct termios _saved;
		std::array<struct sigaction, SIGNALS.size()> _oldActions{};
		bool _active = false;
	};


	struct termios TerminalGuard::_saved{};


	TerminalGuard::TerminalGuard(Mode mode)
	{
		if (::tcgetattr(STDIN_FILENO, &_saved) != 0) return; // not a terminal

		// The handler runs once: the signal that it raises again ends the program.
		struct sigaction action{};
		action.sa_handler = handleSignal;
		action.sa_flags = SA_RESETHAND;
		sigemptyset(&action.sa_mask); // a macro on macOS
		for (std::size_t i = 0; i < SIGNALS.size(); ++i)
		{
			::sigaction(SIGNALS[i], &action, &_oldActions[i]);
		}

		struct termios changed = _saved;
		if (mode == Mode::RAW)
		{
			changed.c_lflag &= ~(ECHO | ICANON | ISIG);
			changed.c_cc[VMIN] = 0;
			changed.c_cc[VTIME] = 1; // 100ms timeout
		}
		else
		{
			changed.c_lflag &= ~ECHO;
		}
		::tcsetattr(STDIN_FILENO, TCSANOW, &changed);
		_active = true;
	}


	TerminalGuard::~TerminalGuard()
	{
		if (!_active) return;

		::tcsetattr(STDIN_FILENO, TCSANOW, &_saved);
		for (std::size_t i = 0; i < SIGNALS.size(); ++i)
		{
			::sigaction(SIGNALS[i], &_oldActions[i], nullptr);
		}
	}


	void TerminalGuard::handleSignal(int sig)
	{
		::tcsetattr(STDIN_FILENO, TCSANOW, &_saved);
		::raise(sig);
	}


	void printUsage(const char* progName)
	{
		std::cerr << "Usage: " << progName << " [-H host] [-P port] [-u user] [-k keyfile]\n"
		          << "  -H host      SSH server hostname (default: localhost)\n"
		          << "  -P port      SSH server port (default: " << DEFAULT_PORT << ")\n"
		          << "  -u user      Username (default: admin)\n"
		          << "  -k keyfile   Path to private key file (default: auto from ~/.ssh/)\n"
		          << "The password is read from the environment variable " << PASSWORD_VARIABLE << ".\n"
		          << "If it is not set and there is no key, the program asks for the password.\n"
		          << std::endl;
	}
}


int main(int argc, char* argv[])
{
	std::string host = "localhost";
	Poco::UInt16 port = DEFAULT_PORT;
	std::string user = "admin";
	std::string password = Poco::Environment::get(PASSWORD_VARIABLE, "");
	std::string keyFile;
	const bool hasPassword = !password.empty();

	// Parse arguments
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "-H") == 0 && i + 1 < argc)
			host = argv[++i];
		else if (std::strcmp(argv[i], "-P") == 0 && i + 1 < argc)
		{
			unsigned value = 0;
			if (!Poco::NumberParser::tryParseUnsigned(argv[++i], value) ||
				value == 0 || value > std::numeric_limits<Poco::UInt16>::max())
			{
				std::cerr << "Invalid port: " << argv[i] << std::endl;
				printUsage(argv[0]);
				return 1;
			}
			port = static_cast<Poco::UInt16>(value);
		}
		else if (std::strcmp(argv[i], "-u") == 0 && i + 1 < argc)
			user = argv[++i];
		else if (std::strcmp(argv[i], "-k") == 0 && i + 1 < argc)
			keyFile = argv[++i];
		else if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0)
		{
			printUsage(argv[0]);
			return 0;
		}
		else
		{
			std::cerr << "Unknown option: " << argv[i] << std::endl;
			printUsage(argv[0]);
			return 1;
		}
	}

	// If stdin is closed, the socket would get its descriptor
	if (::fcntl(STDIN_FILENO, F_GETFD) < 0 && ::open("/dev/null", O_RDONLY) != STDIN_FILENO)
	{
		std::cerr << "Cannot open /dev/null." << std::endl;
		return 1;
	}

	try
	{
		Poco::SSH::SSHClient client;
		client.setHostKeyVerifier([&client](const Poco::SSH::SSHClient::HostKey& hostKey)
		{
			if (hostKey.status == Poco::SSH::SSHClient::HostKeyStatus::CHANGED)
			{
				std::cerr << "The " << hostKey.type << " host key " << hostKey.fingerprint
				          << " differs from the one in the known hosts file." << std::endl;
				return false;
			}
			std::cerr << "The authenticity of the host cannot be established.\n"
			          << hostKey.type << " key fingerprint is " << hostKey.fingerprint << ".\n"
			          << "Continue connecting (yes/no)? " << std::flush;
			std::string answer;
			std::getline(std::cin, answer);
			if (answer != "yes")
				return false;
			// Record the key, so that the next run does not ask again
			try
			{
				client.addToKnownHosts();
				std::cerr << "Permanently added the " << hostKey.type << " host key to the known hosts file."
				          << std::endl;
			}
			catch (Poco::Exception& exc)
			{
				std::cerr << "Cannot record the host key: " << exc.displayText() << std::endl;
			}
			return true;
		});
		client.connect(host, port);

		// Try key auth first, then password
		bool authenticated = false;
		if (!keyFile.empty())
		{
			authenticated = client.authenticatePublicKey(user, keyFile);
		}
		else if (!hasPassword)
		{
			// Try auto key auth
			authenticated = client.authenticatePublicKey(user);
		}

		if (!authenticated)
		{
			if (!hasPassword)
			{
				std::cerr << "Password: " << std::flush;
				{
					TerminalGuard terminal(TerminalGuard::Mode::NO_ECHO);
					std::getline(std::cin, password);
				}
				std::cerr << std::endl;
			}

			authenticated = client.authenticatePassword(user, password);
		}

		if (!authenticated)
		{
			std::cerr << "Authentication failed." << std::endl;
			return 1;
		}

		ssh_channel channel = client.openShellChannel();
		if (channel == nullptr)
		{
			std::cerr << "Failed to open shell channel." << std::endl;
			return 1;
		}

		// Interactive loop: stdin -> channel, channel -> stdout
		int rc = 0;
		{
			TerminalGuard terminal(TerminalGuard::Mode::RAW);
			Poco::SSH::SSHChannelStream channelStream(channel);

			std::array<struct pollfd, 2> fds{};
			fds[0].fd = STDIN_FILENO;
			fds[0].events = POLLIN;
			fds[1].fd = ssh_get_fd(client.session());
			fds[1].events = POLLIN;

			while (true)
			{
				// Read from channel (non-blocking)
				char buf[BUFFER_SIZE];
				const int nbytes = ssh_channel_read_nonblocking(channel, buf, sizeof(buf), 0);
				if (nbytes > 0)
				{
					std::cout.write(buf, nbytes).flush();
					if (!std::cout.good())
					{
						std::cerr << "Error: cannot write the output of the server." << std::endl;
						rc = 1;
						break;
					}
				}
				else if (nbytes < 0 || ssh_channel_is_eof(channel) != 0 || ssh_channel_is_closed(channel) != 0)
				{
					break;
				}

				// Read from stdin; wait for input or output only when the server has sent nothing
				if (::poll(fds.data(), fds.size(), nbytes > 0 ? 0 : POLL_INTERVAL) > 0 && fds[0].revents != 0)
				{
					// A closed pipe can be reported without POLLIN; read() then returns 0
					const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
					if (n > 0)
					{
						channelStream.write(buf, n).flush();
						if (!channelStream.good())
						{
							std::cerr << "Error: cannot send the input to the server." << std::endl;
							rc = 1;
							break;
						}
					}
					else
					{
						// The server can still send output after the end of the input
						ssh_channel_send_eof(channel);
						fds[0].fd = -1; // ignored by poll()
					}
				}
			}
		}

		ssh_channel_send_eof(channel);
		ssh_channel_close(channel);
		ssh_channel_free(channel);

		return rc;
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << "Error: " << exc.displayText() << std::endl;
		return 1;
	}
	catch (std::exception& exc)
	{
		std::cerr << "Error: " << exc.what() << std::endl;
		return 1;
	}
}


#endif
