//
// ZipCommon.cpp
//
// Library: Zip
// Package: Zip
// Module:  ZipCommon
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Zip/ZipCommon.h"
#include "Poco/Path.h"


namespace Poco::Zip {


bool ZipCommon::isValidPath(const std::string& path)
{
	if (path.find('\0') != std::string::npos)
		return false;

	try
	{
		if (Path(path, Path::PATH_UNIX).isAbsolute() || Path(path, Path::PATH_WINDOWS).isAbsolute())
			return false;
	}
	catch (...)
	{
		return false;
	}

	if (path == "..")
		return false;
	if (path.starts_with("../"))
		return false;
	if (path.starts_with("..\\"))
		return false;
	if (path.find("/../") != std::string::npos)
		return false;
	if (path.find("\\..\\") != std::string::npos)
		return false;
	if (path.find("/..\\") != std::string::npos)
		return false;
	if (path.find("\\../") != std::string::npos)
		return false;
	if (path.starts_with("~/"))
		return false;

	return true;
}


} // namespace Poco::Zip
