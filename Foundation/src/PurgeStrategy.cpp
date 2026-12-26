//
// PurgeStrategy.cpp
//
// Library: Foundation
// Package: Logging
// Module:  FileChannel
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/PurgeStrategy.h"
#include "Poco/Path.h"
#include "Poco/DirectoryIterator.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include "Poco/Ascii.h"
#include "ArchivedFiles.h"
#include <algorithm>
#include <string_view>
#include <utility>


namespace Poco {


namespace
{
	[[nodiscard]] bool isNumber(std::string_view text)
	{
		return !text.empty() && std::ranges::all_of(text, [](char ch) { return Ascii::isDigit(ch); });
	}


	[[nodiscard]] bool isArchiveSuffix(std::string_view suffix)
		/// Returns true if the archive strategies append suffix, without its
		/// leading dot, to the name of a log file.
	{
		static constexpr std::string_view GZ(".gz");

		if (suffix.ends_with(GZ)) suffix.remove_suffix(GZ.size());
		const std::size_t dotPos = suffix.find('.');
		if (dotPos == std::string_view::npos) return isNumber(suffix);
		return isNumber(suffix.substr(0, dotPos)) && isNumber(suffix.substr(dotPos + 1));
	}
}


//
// PurgeStrategy
//


PurgeStrategy::PurgeStrategy()
{
}


PurgeStrategy::~PurgeStrategy()
{
}


void listArchivedFiles(const std::string& path, std::vector<File>& files)
{
	Path p(path);
	p.makeAbsolute();
	Path parent = p.parent();
	std::string baseName = p.getFileName();
	baseName.append(".");

	DirectoryIterator it(parent);
	DirectoryIterator end;
	while (it != end)
	{
		const std::string_view name(it.name());
		if (name.starts_with(baseName) && isArchiveSuffix(name.substr(baseName.size())))
		{
			files.push_back(*it);
		}
		++it;
	}
}


void PurgeStrategy::list(const std::string& path, std::vector<File>& files)
{
	listArchivedFiles(path, files);
}


//
// NullPurgeStrategy
// 


NullPurgeStrategy::NullPurgeStrategy()
{
}


NullPurgeStrategy::~NullPurgeStrategy()
{
}


void NullPurgeStrategy::purge(const std::string& path)
{
}


//
// PurgeByAgeStrategy
//


PurgeByAgeStrategy::PurgeByAgeStrategy(const Timespan& age): _age(age)
{
}


PurgeByAgeStrategy::~PurgeByAgeStrategy()
{
}


void PurgeByAgeStrategy::purge(const std::string& path)
{
	std::vector<File> files;
	list(path, files);
	const Timestamp now;
	for (auto& f: files)
	{
		const Timestamp modified = f.getLastModified();
		if (_age <= now - modified)
		{
			f.remove();
		}
		else if (now < modified && !f.isLink())
		{
			try
			{
				f.setLastModified(now);
			}
			catch (const Exception&)
			{
				// Kept until the clock passes its time.
			}
		}
	}
}


//
// PurgeByCountStrategy
//


PurgeByCountStrategy::PurgeByCountStrategy(std::size_t count): _count(count)
{
	poco_assert(count > 0);
}


PurgeByCountStrategy::~PurgeByCountStrategy()
{
}


void PurgeByCountStrategy::purge(const std::string& path)
{
	std::vector<File> files;
	list(path, files);

	// Numeric order of archive numbers; of equal times, the last is deleted.
	std::ranges::sort(files, {}, [](const File& f) { return std::pair(f.path().size(), std::string_view(f.path())); });

	while (files.size() > _count)
	{
		std::vector<File>::iterator it = files.begin();
		std::vector<File>::iterator purgeIt = it;
		Timestamp purgeTS = purgeIt->getLastModified();
		++it;
		while (it != files.end())
		{
			Timestamp md(it->getLastModified());
			if (md <= purgeTS)
			{
				purgeTS = md;
				purgeIt = it;
			}
			++it;
		}
		purgeIt->remove();
		files.erase(purgeIt);
	}
}


} // namespace Poco
