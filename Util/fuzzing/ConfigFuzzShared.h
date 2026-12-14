//
// ConfigFuzzShared.h
//
// Helpers shared by the Util configuration fuzz targets (properties, INI
// and XML): key enumeration and the typed getters per key.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ConfigFuzzShared_INCLUDED
#define ConfigFuzzShared_INCLUDED


#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <string>


template <typename F>
inline void attempt(F f)
	/// Runs f and passes over DataException, which covers conversion
	/// failures and circular ${} expansion; anything else is a finding.
{
	try
	{
		f();
	}
	catch (const Poco::DataException&)
	{
	}
}


inline void queryOne(Poco::Util::AbstractConfiguration* cfg, const std::string& key)
	/// Drives has() and the typed getters for key, each in its own try,
	/// so that one failing conversion does not hide the others.
{
	attempt([&] { (void) cfg->has(key); });
	attempt([&] { (void) cfg->getString(key, "dflt"); });
	attempt([&] { (void) cfg->getInt(key, 0); });
	attempt([&] { (void) cfg->getDouble(key, 0.0); });
	attempt([&] { (void) cfg->getBool(key, false); });
	attempt([&] { (void) cfg->getInt64(key, 0); });
}


template <typename QueryFn>
inline void queryWalk(Poco::Util::AbstractConfiguration* cfg, const std::string& prefix,
	std::size_t maxKeys, std::size_t maxInputSize, std::size_t& count, QueryFn queryKey)
	/// Reads the value of each key below prefix once, queries the key and
	/// a view of its parent with the last component of the key only while
	/// that value is at most maxInputSize bytes, and descends only below
	/// keys within the bound: for XML the value of an inner element is all
	/// the text below it, so the keys below a too-large key would repeat
	/// the same deep work.  A key that is empty or begins with '.' yields
	/// an empty full key at the root again; recursing into it would walk
	/// the root forever, so it is not followed.
{
	Poco::Util::AbstractConfiguration::Keys children;
	if (prefix.empty())
		cfg->keys(children);
	else
		cfg->keys(prefix, children);

	for (const auto& child : children)
	{
		if (count >= maxKeys) return;
		++count;
		const std::string full = prefix.empty() ? child : prefix + "." + child;

		std::string value;
		attempt([&] { value = cfg->getString(full, ""); });
		if (value.size() > maxInputSize)
			continue;

		queryKey(cfg, full);

		const std::size_t dot = full.rfind('.');
		if (dot != std::string::npos)
		{
			const std::string parent = full.substr(0, dot);
			const std::string last = full.substr(dot + 1);
			Poco::Util::AbstractConfiguration::Ptr view = cfg->createView(parent);
			queryKey(view, last);
		}

		if (!full.empty())
			queryWalk(cfg, full, maxKeys, maxInputSize, count, queryKey);
	}
}


template <typename QueryFn>
inline void queryConfig(Poco::Util::AbstractConfiguration* cfg, std::size_t maxKeys,
	std::size_t maxInputSize, QueryFn queryKey)
	/// Walks the configuration from the root: reads the value of each key
	/// once, skips the key and its subtree when the value is too large,
	/// and otherwise queries the key and descends; at most maxKeys keys.
{
	std::size_t count = 0;
	queryWalk(cfg, std::string(), maxKeys, maxInputSize, count, queryKey);
}


#endif // ConfigFuzzShared_INCLUDED
