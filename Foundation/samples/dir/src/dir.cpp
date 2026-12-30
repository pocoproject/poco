//
// dir.cpp
//
// This sample demonstrates the DirectoryIterator, File and Path classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DirectoryIterator.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Exception.h"
#include <iostream>
#include <sstream>


using Poco::DirectoryIterator;
using Poco::File;
using Poco::Path;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;


int main(int argc, char** argv)
{
	std::string dir;
	if (argc > 1)
		dir = argv[1];
	else
		dir = Path::current();

	int rc = 0;
	try
	{
		DirectoryIterator it(dir);
		DirectoryIterator end;
		while (it != end)
		{
			try
			{
				std::ostringstream entry;
				entry << (it->isDirectory() ? 'd' : '-')
					  << (it->canRead() ? 'r' : '-')
					  << (it->canWrite() ? 'w' : '-')
					  << ' '
					  << DateTimeFormatter::format(it->getLastModified(), DateTimeFormat::SORTABLE_FORMAT)
					  << ' '
					  << it.name();
				std::cout << entry.str() << std::endl;
			}
			catch (const Poco::Exception& exc)
			{
				// for example a symbolic link without a target
				std::cout << "??? " << it.name() << " (" << exc.name() << ')' << std::endl;
				rc = 1;
			}
			++it;
		}
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return rc;
}
