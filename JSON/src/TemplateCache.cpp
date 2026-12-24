//
// TemplateCache.cpp
//
// Library: JSON
// Package: JSON
// Module:  TemplateCache
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/File.h"
#include "Poco/JSON/TemplateCache.h"


namespace Poco::JSON {


TemplateCache* TemplateCache::_pInstance = nullptr;


TemplateCache::TemplateCache()
{
	setup();
}


TemplateCache::~TemplateCache()
{
	_pInstance = nullptr;
}


void TemplateCache::setup()
{
	poco_assert (_pInstance == nullptr);
	_pInstance = this;
}


Template::Ptr TemplateCache::getTemplate(const Path& path)
{
	if (_pLogger != nullptr)
	{
		poco_trace_f(*_pLogger, "Trying to load %s", path.toString());
	}

	Path templatePath = resolvePath(path);
	std::string templatePathname = templatePath.toString();

	if (_pLogger != nullptr)
	{
		poco_trace_f(*_pLogger, "Path resolved to %s", templatePathname);
	}

	File templateFile(templatePathname);

	Template::Ptr tpl;

	auto it = _cache.find(templatePathname);
	if (it == _cache.end())
	{
		if (templateFile.exists())
		{
			if (_pLogger != nullptr)
			{
				poco_information_f(*_pLogger, "Loading template %s", templatePath.toString());
			}

			tpl = new Template(templatePath);

			try
			{
				tpl->parse();
				_cache[templatePathname] = tpl;
			}
			catch (JSONTemplateException& jte)
			{
				if (_pLogger != nullptr)
				{
					poco_error_f(*_pLogger, "Template %s contains an error: %s", templatePath.toString(), jte.message());
				}
			}
		}
		else
		{
			if (_pLogger != nullptr)
			{
				poco_error_f(*_pLogger, "Template file %s doesn't exist", templatePath.toString());
			}
			throw FileNotFoundException(templatePathname);
		}
	}
	else
	{
		tpl = it->second;
		if (tpl->parseTime() < templateFile.getLastModified())
		{
			if (_pLogger != nullptr)
			{
				poco_information_f(*_pLogger, "Reloading template %s", templatePath.toString());
			}

			tpl = new Template(templatePath);

			try
			{
				tpl->parse();
				_cache[templatePathname] = tpl;
			}
			catch (JSONTemplateException& jte)
			{
				if (_pLogger != nullptr)
				{
					poco_error_f(*_pLogger, "Template %s contains an error: %s", templatePath.toString(), jte.message());
				}
			}
		}
	}

	return tpl;
}


Path TemplateCache::resolvePath(const Path& path) const
{
	if (path.isAbsolute())
		return path;

	for (const auto& p: _includePaths)
	{
		Path templatePath(p, path);

		File templateFile(templatePath);
		if (templateFile.exists())
		{
			if (_pLogger != nullptr)
			{
				poco_trace_f(*_pLogger, "%s template file resolved to %s", path.toString(), templatePath.toString());
			}
			return templatePath;
		}
		if (_pLogger != nullptr)
		{
			poco_trace_f(*_pLogger, "%s doesn't exist", templatePath.toString());
		}
	}

	throw FileNotFoundException(path.toString());
}


} // namespace Poco::JSON
