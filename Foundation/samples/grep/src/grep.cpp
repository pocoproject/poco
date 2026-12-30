//
// grep.cpp
//
// This sample demonstrates the RegularExpression class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RegularExpression.h"
#include "Poco/Exception.h"
#include <iostream>
#include <optional>
#include <string>


using Poco::RegularExpression;


int main(int argc, char** argv)
{
	std::optional<std::string> pattern;
	int options = 0;
	bool valid = true;
	for (int i = 1; i < argc; ++i)
	{
		std::string arg(argv[i]);
		if (arg == "-i")
			options |= RegularExpression::RE_CASELESS;
		else if (arg == "-x")
			options |= RegularExpression::RE_EXTENDED;
		else if (!pattern.has_value() && !arg.starts_with('-'))
			pattern = arg;
		else
			valid = false;
	}

	if (!valid || !pattern.has_value())
	{
		std::cout << "usage: " << argv[0] << ": [-i] [-x] pattern" << std::endl;
		return 1;
	}

	try
	{
		RegularExpression re(*pattern, options);

		std::string line;
		while (std::getline(std::cin, line))
		{
			RegularExpression::Match mtch;
			if (re.match(line, mtch))
				std::cout << line << std::endl;
		}
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
