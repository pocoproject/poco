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


inline bool queryOne(Poco::Util::AbstractConfiguration* cfg, const std::string& key,
	std::size_t maxValueSize)
	/// Drives has() and the getters for key.  Each typed getter has its own
	/// try, so that one failing conversion does not hide the others.  They
	/// read and expand the value again, so they run only if the raw and the
	/// expanded value could be read and have at most maxValueSize bytes.
	/// Returns false if they did not run.
{
	attempt([&] { static_cast<void>(cfg->has(key)); });

	bool bounded = false;
	attempt([&]
	{
		bounded = cfg->getRawString(key, "").size() <= maxValueSize
			&& cfg->getString(key, "dflt").size() <= maxValueSize;
	});
	if (!bounded) return false;

	attempt([&] { static_cast<void>(cfg->getInt(key, 0)); });
	attempt([&] { static_cast<void>(cfg->getDouble(key, 0.0)); });
	attempt([&] { static_cast<void>(cfg->getBool(key, false)); });
	attempt([&] { static_cast<void>(cfg->getInt64(key, 0)); });
	return true;
}


template <typename QueryFn>
inline void queryWalk(Poco::Util::AbstractConfiguration* cfg, const std::string& prefix,
	std::size_t maxKeys, std::size_t maxValueSize, std::size_t& count, QueryFn queryKey)
	/// Queries each key below prefix.  Where queryKey returns true, also
	/// queries a view of the parent with the last component of the key, and
	/// descends: for XML the value of an inner element is all the text below
	/// it, so the keys below a too-large key would repeat the same deep
	/// work.  A key that is empty or begins with '.' yields an empty full
	/// key at the root again; recursing into it would fill the budget with
	/// repetitions, so it is not followed.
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

		if (!queryKey(cfg, full, maxValueSize)) continue;

		const std::size_t dot = full.rfind('.');
		if (dot != std::string::npos)
		{
			const std::string parent = full.substr(0, dot);
			const std::string last = full.substr(dot + 1);
			Poco::Util::AbstractConfiguration::Ptr view = cfg->createView(parent);
			queryKey(view, last, maxValueSize);
		}

		if (!full.empty())
			queryWalk(cfg, full, maxKeys, maxValueSize, count, queryKey);
	}
}


template <typename QueryFn>
inline void queryConfig(Poco::Util::AbstractConfiguration* cfg, std::size_t maxKeys,
	std::size_t maxValueSize, QueryFn queryKey)
	/// Walks the configuration from the root and queries at most maxKeys
	/// keys; skips the subtree of a key whose value cannot be read or has
	/// more than maxValueSize bytes.
{
	std::size_t count = 0;
	queryWalk(cfg, std::string(), maxKeys, maxValueSize, count, queryKey);
}


#endif // ConfigFuzzShared_INCLUDED
