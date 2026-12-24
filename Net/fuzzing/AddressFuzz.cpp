//
// AddressFuzz.cpp
//
// Feeds an address string to IPAddress::tryParse and, when the host and port
// are numeric, to the SocketAddress string constructor.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/IPAddress.h"
#include "Poco/Net/SocketAddress.h"
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <system_error>


using Poco::Net::IPAddress;
using Poco::Net::SocketAddress;


namespace
{
	constexpr std::size_t MAX_INPUT_SIZE = 256;
	constexpr unsigned MAX_PORT = 65535;


	bool splitHostPort(const std::string& hostAndPort, std::string& host, std::string& port)
		/// Splits hostAndPort as SocketAddress::init does: [host]:port, else at
		/// the first colon. Returns false when the form has no port.
	{
		if (hostAndPort.empty()) return false;

		std::string::const_iterator it = hostAndPort.begin();
		const std::string::const_iterator end = hostAndPort.end();
		host.clear();
		port.clear();
		if (*it == '[')
		{
			++it;
			while (it != end && *it != ']') host += *it++;
			if (it == end) return false;
			++it;
		}
		else
		{
			while (it != end && *it != ':') host += *it++;
		}
		if (it != end && *it == ':')
		{
			++it;
			while (it != end) port += *it++;
			return true;
		}
		return false;
	}


	void checkRoundTrip(const IPAddress& parsed)
		/// Aborts if toString() does not parse back to the same address. When
		/// the address has a scope, only the address bytes are compared.
	{
		IPAddress again;
		if (!IPAddress::tryParse(parsed.toString(), again))
		{
			std::fputs("IPAddress round-trip parse failed\n", stderr);
			std::abort();
		}
		if (parsed.scope() != 0)
		{
			if (parsed.length() != again.length()
				|| std::memcmp(parsed.addr(), again.addr(), parsed.length()) != 0)
			{
				std::fputs("IPAddress round-trip address bytes differ\n", stderr);
				std::abort();
			}
		}
		else if (again != parsed)
		{
			std::fputs("IPAddress round-trip differs\n", stderr);
			std::abort();
		}
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string input(reinterpret_cast<const char*>(data), size);

	IPAddress parsed;
	if (IPAddress::tryParse(input, parsed))
	{
		static_cast<void>(parsed.toString());
		static_cast<void>(parsed.family());
		static_cast<void>(parsed.isWildcard());
		static_cast<void>(parsed.isBroadcast());
		static_cast<void>(parsed.isLoopback());
		static_cast<void>(parsed.isMulticast());
		static_cast<void>(parsed.isUnicast());
		static_cast<void>(parsed.isLinkLocal());
		static_cast<void>(parsed.isSiteLocal());
		static_cast<void>(parsed.isGlobalMC());
		static_cast<void>(parsed.prefixLength());
		static_cast<void>(parsed.scope());
		static_cast<void>(parsed.length());
		static_cast<void>(parsed.addr());
		checkRoundTrip(parsed);
	}

	std::string host;
	std::string port;
	if (splitHostPort(input, host, port))
	{
		// A numeric port is decimal digits only, as SocketAddress parses it.
		IPAddress hostAddr;
		unsigned portNumber = 0;
		const char* const portEnd = port.data() + port.size();
		const auto [pEnd, error] = std::from_chars(port.data(), portEnd, portNumber);
		if (IPAddress::tryParse(host, hostAddr)
			&& error == std::errc() && pEnd == portEnd
			&& portNumber <= MAX_PORT)
		{
			SocketAddress sa(input);
			static_cast<void>(sa.toString());
			static_cast<void>(sa.host());
			static_cast<void>(sa.port());
			static_cast<void>(sa.family());
		}
	}

	return 0;
}
