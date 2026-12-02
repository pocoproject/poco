//
// TestLibrary.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TestPlugin.h"
#include "Poco/ClassLibrary.h"
#include "Poco/Any.h"
#include "Poco/UUID.h"
#include "Poco/Dynamic/Pair.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"
#include <iostream>
#include <string>
#include <utility>
#include <vector>


extern "C" int POCO_LIBRARY_API gimmeFive();
extern "C" void POCO_LIBRARY_API makeDynamicValues(std::vector<Poco::Dynamic::Var>& vars, std::vector<Poco::Any>& anys);


class PluginA: public TestPlugin
{
public:
	PluginA() = default;

	~PluginA() override = default;

	std::string name() const override
	{
		return "PluginA";
	}
};


class PluginB: public TestPlugin
{
public:
	PluginB() = default;

	~PluginB() override = default;

	std::string name() const override
	{
		return "PluginB";
	}
};


class PluginC: public TestPlugin
{
public:
	PluginC() = default;

	~PluginC() override = default;

	std::string name() const override
	{
		return "PluginC";
	}
};


POCO_BEGIN_MANIFEST(TestPlugin)
	POCO_EXPORT_CLASS(PluginA)
	POCO_EXPORT_CLASS(PluginB)
	POCO_EXPORT_SINGLETON(PluginC)
POCO_END_MANIFEST


void pocoInitializeLibrary()
{
	std::cout << "TestLibrary initializing" << std::endl;
}


void pocoUninitializeLibrary()
{
	std::cout << "TestLibrary uninitializing" << std::endl;
}


int gimmeFive()
{
	return 5;
}


void makeDynamicValues(std::vector<Poco::Dynamic::Var>& vars, std::vector<Poco::Any>& anys)
{
	vars.emplace_back(42);
	vars.emplace_back(std::string("text"));
	vars.emplace_back(Poco::UUID("6ba7b810-9dad-11d1-80b4-00c04fd430c8"));
	vars.emplace_back(Poco::Dynamic::Vector{1, "two"});
	Poco::DynamicStruct ds;
	ds["name"] = "value";
	vars.emplace_back(std::move(ds));
	vars.emplace_back(Poco::Dynamic::Pair<std::string>("key", 1));

	anys.emplace_back(42);
	anys.emplace_back(std::string("text"));
}
