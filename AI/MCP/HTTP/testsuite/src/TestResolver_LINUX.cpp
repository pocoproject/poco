//
// TestResolver_LINUX.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  TestResolver
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SocketAddress.h"
#include <dlfcn.h>
#include <netdb.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>


namespace
{
	class TestResolver
		/// Answers the lookups of the names that a test gives it, as long as
		/// it exists; the system answers all others. It works by the
		/// getaddrinfo() of this file: the libraries, too, are linked to a
		/// function that the executable exports before one of the C library.
	{
	public:
		using Answers = std::vector<std::vector<std::string>>;
			/// The addresses that one lookup after the other gives; the last
			/// ones are those of all that follow. A name without addresses
			/// does not resolve.

		POCO_NODISCARD_CTOR TestResolver();
		~TestResolver();
			/// Waits for the lookups that it is answering.

		TestResolver(const TestResolver&) = delete;
		TestResolver(TestResolver&&) = delete;
		TestResolver& operator = (const TestResolver&) = delete;
		TestResolver& operator = (TestResolver&&) = delete;

		void set(const std::string& name, const Answers& answers);
			/// Sets the answers to the lookups of a name.

		void setDuration(std::chrono::milliseconds duration);
			/// Sets how long a lookup of these names takes from its beginning,
			/// also for those under way.

		[[nodiscard]] int lookups(const std::string& name) const;
			/// Returns how many lookups of a name have begun.

		[[nodiscard]] static bool answer(const std::string& name, std::vector<std::string>& addresses);
			/// Returns true if a test has given the name, with the addresses
			/// of this lookup.

	private:
		struct Name
		{
			Answers answers;
			int lookups = 0;
		};

		static std::mutex _mutex;
		static std::condition_variable _changed;
		static TestResolver* _pInstance;
		std::map<std::string, Name> _names;
		std::chrono::milliseconds _duration{0};
		int _answering = 0;
	};


	std::mutex TestResolver::_mutex;
	std::condition_variable TestResolver::_changed;
	TestResolver* TestResolver::_pInstance = nullptr;


	TestResolver::TestResolver()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_pInstance = this;
	}


	TestResolver::~TestResolver()
	{
		setDuration(std::chrono::milliseconds(0));
		std::unique_lock<std::mutex> lock(_mutex);
		_pInstance = nullptr;
		_changed.wait(lock, [this]() { return _answering == 0; });
	}


	void TestResolver::set(const std::string& name, const Answers& answers)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_names[name].answers = answers;
	}


	void TestResolver::setDuration(std::chrono::milliseconds duration)
	{
		{
			std::lock_guard<std::mutex> lock(_mutex);
			_duration = duration;
		}
		_changed.notify_all();
	}


	int TestResolver::lookups(const std::string& name) const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _names.at(name).lookups;
	}


	bool TestResolver::answer(const std::string& name, std::vector<std::string>& addresses)
	{
		const auto start = std::chrono::steady_clock::now();
		std::unique_lock<std::mutex> lock(_mutex);
		TestResolver* pInstance = _pInstance;
		if (pInstance == nullptr || !pInstance->_names.contains(name)) return false;
		Name& asked = pInstance->_names.at(name);
		const std::size_t index = std::min(static_cast<std::size_t>(asked.lookups), asked.answers.size() - 1);
		addresses = asked.answers[index];
		++asked.lookups;
		++pInstance->_answering;
		while (std::chrono::steady_clock::now() < start + pInstance->_duration)
		{
			(void) _changed.wait_until(lock, start + pInstance->_duration);
		}
		--pInstance->_answering;
		// With the lock held: the instance may be gone after it.
		_changed.notify_all();
		return true;
	}
}


extern "C" POCO_API_EXPORT int getaddrinfo(const char* pName, const char* pService, const struct addrinfo* pHints, struct addrinfo** ppResult)
{
	using Function = int (*)(const char*, const char*, const struct addrinfo*, struct addrinfo**);
	static const Function systemFunction = reinterpret_cast<Function>(::dlsym(RTLD_NEXT, "getaddrinfo"));
	if (systemFunction == nullptr) return EAI_FAIL;
	std::vector<std::string> addresses;
	if (pName == nullptr || !TestResolver::answer(pName, addresses)) return systemFunction(pName, pService, pHints, ppResult);
	if (addresses.empty()) return EAI_NONAME;

	// The C library makes the list, as its freeaddrinfo() frees it. It has
	// an entry for each type of socket, and room for an IPv6 address in each.
	struct addrinfo hints{};
	hints.ai_family = AF_INET6;
	hints.ai_flags = AI_NUMERICHOST;
	const int rc = systemFunction("::", nullptr, &hints, ppResult);
	if (rc != 0) return rc;
	std::size_t index = 0;
	for (struct addrinfo* pInfo = *ppResult; pInfo != nullptr; pInfo = pInfo->ai_next)
	{
		const Poco::Net::SocketAddress address(addresses[index], 0);
		std::memcpy(pInfo->ai_addr, address.addr(), address.length());
		pInfo->ai_addrlen = address.length();
		pInfo->ai_family = address.af();
		if (index + 1 < addresses.size()) ++index;
	}
	return 0;
}
