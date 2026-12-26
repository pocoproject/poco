//
// NetworkInterfaceTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "NetworkInterfaceTest.h"


#ifdef POCO_NET_HAS_INTERFACE


#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/NetworkInterface.h"
#include "Poco/Net/IPAddress.h"
#include <iostream>
#include <iomanip>
#if POCO_OS == POCO_OS_LINUX
#include <dlfcn.h>
#include <ifaddrs.h>
#endif


using Poco::Net::NetworkInterface;
using Poco::Net::IPAddress;
using Poco::NotFoundException;


#if POCO_OS == POCO_OS_LINUX


namespace
{
	bool withoutNetmask = false;
		/// True while getifaddrs() leaves out the netmasks.

	int addressesWithoutNetmask = 0;
		/// The number of IP addresses in the last list without netmasks.
}


// The Net library calls this function in place of the one of the C library, as the executable exports it first.
extern "C" POCO_API_EXPORT int getifaddrs(struct ifaddrs** ppInterfaces)
{
	using Function = int (*)(struct ifaddrs**);
	static const Function systemFunction = reinterpret_cast<Function>(::dlsym(RTLD_NEXT, "getifaddrs"));
	if (systemFunction == nullptr) return -1;
	const int rc = systemFunction(ppInterfaces);
	if (rc != 0 || !withoutNetmask) return rc;

	addressesWithoutNetmask = 0;
	for (struct ifaddrs* pInterface = *ppInterfaces; pInterface != nullptr; pInterface = pInterface->ifa_next)
	{
		pInterface->ifa_netmask = nullptr;
		if (pInterface->ifa_addr == nullptr) continue;
		const int family = pInterface->ifa_addr->sa_family;
		if (family == AF_INET || family == AF_INET6) ++addressesWithoutNetmask;
	}
	return rc;
}


#endif // POCO_OS == POCO_OS_LINUX


NetworkInterfaceTest::NetworkInterfaceTest(const std::string& name): CppUnit::TestCase(name)
{
}


NetworkInterfaceTest::~NetworkInterfaceTest() = default;


void NetworkInterfaceTest::testMap()
{
	try
	{
		NetworkInterface::Map m = NetworkInterface::map(false, false);
		assertTrue (!m.empty());
		for (const auto& entry: m)
		{
			std::cout << std::endl << "=============" << std::endl;

			std::cout << "Index:       " << entry.second.index() << std::endl;
			std::cout << "Name:        " << entry.second.name() << std::endl;
			std::cout << "DisplayName: " << entry.second.displayName() << std::endl;
			std::cout << "Status:      " << (entry.second.isUp() ? "Up" : "Down") << std::endl;

			NetworkInterface::MACAddress mac(entry.second.macAddress());
			if (!mac.empty() && (entry.second.type() != NetworkInterface::NI_TYPE_SOFTWARE_LOOPBACK))
				std::cout << "MAC Address: (" << static_cast<int>(entry.second.type()) << ") " << mac << std::endl;

			using List = NetworkInterface::AddressList;
			const List& ipList = entry.second.addressList();
			List::const_iterator ipIt = ipList.begin();
			List::const_iterator ipEnd = ipList.end();
			for (int counter = 0; ipIt != ipEnd; ++ipIt, ++counter)
			{
				std::cout << std::endl << "----------" << std::endl;
				std::cout << "Address " << counter << std::endl;
				std::cout << "----------" << std::endl;
				std::cout << "Address:     " << ipIt->get<NetworkInterface::IP_ADDRESS>() << std::endl;
				IPAddress addr = ipIt->get<NetworkInterface::SUBNET_MASK>();
				if (!addr.isWildcard()) std::cout << "Subnet:      " << addr << " (/" << addr.prefixLength() << ")" << std::endl;
				addr = ipIt->get<NetworkInterface::BROADCAST_ADDRESS>();
				if (!addr.isWildcard()) std::cout << "Broadcast:   " << addr << std::endl;
			}

			std::cout << "=============" << std::endl << std::endl;
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testList()
{
	try
	{
		NetworkInterface::List list = NetworkInterface::list(false, false);
		assertTrue (!list.empty());
		for (const auto& intf: list)
		{
			std::cout << std::endl << "==============" << std::endl;

			std::cout << "Index:       " << intf.index() << std::endl;
			std::cout << "Name:        " << intf.name() << std::endl;
			std::cout << "DisplayName: " << intf.displayName() << std::endl;
			std::cout << "Status:      " << (intf.isUp() ? "Up" : "Down") << std::endl;

			NetworkInterface::MACAddress mac(intf.macAddress());
			if (!mac.empty() && (intf.type() != NetworkInterface::NI_TYPE_SOFTWARE_LOOPBACK))
				std::cout << "MAC Address: (" << static_cast<int>(intf.type()) << ") " << mac << std::endl;

			using AddrList = NetworkInterface::AddressList;
			const AddrList& ipList = intf.addressList();
			AddrList::const_iterator ipIt = ipList.begin();
			AddrList::const_iterator ipEnd = ipList.end();
			for (int counter = 0; ipIt != ipEnd; ++ipIt, ++counter)
			{
				std::cout << "IP Address:  " << ipIt->get<NetworkInterface::IP_ADDRESS>() << std::endl;
				IPAddress addr = ipIt->get<NetworkInterface::SUBNET_MASK>();
				if (!addr.isWildcard()) std::cout << "Subnet:      " << ipIt->get<NetworkInterface::SUBNET_MASK>() << " (/" << ipIt->get<NetworkInterface::SUBNET_MASK>().prefixLength() << ")" << std::endl;
				addr = ipIt->get<NetworkInterface::BROADCAST_ADDRESS>();
				if (!addr.isWildcard()) std::cout << "Broadcast:   " << ipIt->get<NetworkInterface::BROADCAST_ADDRESS>() << std::endl;
			}

			std::cout << "==============" << std::endl << std::endl;
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testForName()
{
	try
	{
		NetworkInterface::Map map = NetworkInterface::map();
		for (const auto& entry: map)
		{
			NetworkInterface ifc = NetworkInterface::forName(entry.second.name());
			assertTrue (ifc.name() == entry.second.name());
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testForAddress()
{
	try
	{
		NetworkInterface::Map map = NetworkInterface::map();
		for (const auto& entry: map)
		{
			// not all interfaces have IP configured
			if (entry.second.addressList().empty()) continue;

			if (entry.second.supportsIPv4())
			{
				NetworkInterface ifc = NetworkInterface::forAddress(entry.second.firstAddress(IPAddress::IPv4));
				assertTrue (ifc.firstAddress(IPAddress::IPv4) == entry.second.firstAddress(IPAddress::IPv4));

				IPAddress addr(IPAddress::IPv4);
				assertTrue (addr.isWildcard());
				entry.second.firstAddress(addr, IPAddress::IPv4);
				assertTrue (!addr.isWildcard());
			}
			else
			{
				try
				{
					static_cast<void>(entry.second.firstAddress(IPAddress::IPv4));
					fail ("must throw");
				}
				catch (NotFoundException&) { }

				IPAddress addr(IPAddress::IPv4);
				assertTrue (addr.isWildcard());
				entry.second.firstAddress(addr, IPAddress::IPv4);
				assertTrue (addr.isWildcard());
			}
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testForIndex()
{
	try
	{
		NetworkInterface::Map map = NetworkInterface::map();
		for (const auto& entry: map)
		{
			NetworkInterface ifc = NetworkInterface::forIndex(entry.second.index());
			assertTrue (ifc.index() == entry.second.index());
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testMapIpOnly()
{
	try
	{
		NetworkInterface::Map m = NetworkInterface::map(true, false);
		assertTrue (!m.empty());

		std::cout << std::endl;
		for (const auto& entry: m)
		{
			assertTrue (entry.second.supportsIPv4() || entry.second.supportsIPv6());
			std::cout << "Interface: (" << entry.second.index() << ")" << std::endl;
			std::cout << "Address:    " << entry.second.address() << std::endl;
			NetworkInterface::MACAddress mac(entry.second.macAddress());
			if (!mac.empty() && (entry.second.type() != NetworkInterface::NI_TYPE_SOFTWARE_LOOPBACK))
				std::cout << "MAC Address:" << mac << std::endl;
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testMapUpOnly()
{
	try
	{
		NetworkInterface::Map m = NetworkInterface::map(false, true);
		assertTrue (!m.empty());
		for (const auto& entry: m)
		{
			assertTrue (entry.second.isUp());
		}
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testListMapConformance()
{
	try
	{
		NetworkInterface::Map m = NetworkInterface::map(false, false);
		assertTrue (!m.empty());
		NetworkInterface::List l = NetworkInterface::list(false, false);
		assertTrue (!l.empty());

		int counter = 0;
		NetworkInterface::List::const_iterator listIt = l.begin();
		for (const auto& entry: m)
		{
			NetworkInterface::MACAddress mac(entry.second.macAddress());

			using List = NetworkInterface::AddressList;
			const List& ipList = entry.second.addressList();
			if (ipList.size() > 0)
			{
				List::const_iterator ipIt = ipList.begin();
				List::const_iterator ipEnd = ipList.end();
				for(; ipIt != ipEnd; ++ipIt, ++counter, ++listIt)
				{
					if(listIt == l.end()) fail("wrong number of list items");
					NetworkInterface::MACAddress lmac = listIt->macAddress();
					assertTrue (lmac == mac);
				}
			}
			else
			{
				++listIt;
				++counter;
			}
		}

		assertTrue (counter == l.size());
	}
	catch (Poco::NotImplementedException&)
	{
	#if POCO_OS != POCO_OS_ANDROID
		throw;
	#endif
	}
}


void NetworkInterfaceTest::testMapWithoutNetmask()
{
#if POCO_OS == POCO_OS_LINUX
	withoutNetmask = true;
	const NetworkInterface::Map map = NetworkInterface::map(false, false);
	withoutNetmask = false;

	int addresses = 0;
	for (const auto& entry: map)
	{
		for (const auto& address: entry.second.addressList())
		{
			assertTrue (!address.get<NetworkInterface::IP_ADDRESS>().isWildcard());
			assertTrue (address.get<NetworkInterface::SUBNET_MASK>().isWildcard());
			++addresses;
		}
	}
	assertTrue (addresses > 0);
	assertEqual (addressesWithoutNetmask, addresses);
#endif
}


void NetworkInterfaceTest::setUp()
{
}


void NetworkInterfaceTest::tearDown()
{
}


CppUnit::Test* NetworkInterfaceTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("NetworkInterfaceTest");

	CppUnit_addTest(pSuite, NetworkInterfaceTest, testList);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testMap);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testForName);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testForAddress);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testForIndex);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testMapIpOnly);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testMapUpOnly);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testListMapConformance);
	CppUnit_addTest(pSuite, NetworkInterfaceTest, testMapWithoutNetmask);

	return pSuite;
}


#endif // POCO_NET_HAS_INTERFACE
