//
// Benchmark.cpp
//
// This sample shows a benchmark of the JSON parser. Its optional argument
// names a JSON file; without it, input.big.json next to the program is used.
// Only a Release build gives useful results.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Object.h"
#include "Poco/Path.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Stopwatch.h"
#include "Poco/Exception.h"
#include <iostream>
#include <sstream>


int main(int argc, char** argv)
{
	try
	{
		Poco::Path filePath(argc > 1 ? argv[1] : Poco::Path::self());
		if (argc < 2) filePath.setFileName("input.big.json");

		Poco::Stopwatch sw;
		std::ostringstream ostr;
		sw.start();
		Poco::FileInputStream fis(filePath.toString());
		Poco::StreamCopier::copyStream(fis, ostr);
		sw.stop();

		std::cout << "JSON Benchmark" << std::endl;
		std::cout << "==============" << std::endl;

		std::string jsonStr = ostr.str();
		std::cout << "Total of " << jsonStr.size() << " bytes," << std::endl
				  << "loaded in " << sw.elapsed() << " [us]," << std::endl;

		std::cout << std::endl << "POCO JSON barebone parse" << std::endl;
		Poco::JSON::Parser bareParser(nullptr);
		sw.restart();
		bareParser.parse(jsonStr);
		sw.stop();
		std::cout << "---------------------------------" << std::endl;
		std::cout << "[std::string] parsed in " << sw.elapsed() << " [us]" << std::endl;
		std::cout << "---------------------------------" << std::endl;

		Poco::JSON::Parser bareStreamParser(nullptr);
		std::istringstream bareStream(jsonStr);
		sw.restart();
		bareStreamParser.parse(bareStream);
		sw.stop();
		std::cout << "----------------------------------------" << std::endl;
		std::cout << "[std::istringstream] parsed in " << sw.elapsed() << " [us]" << std::endl;
		std::cout << "----------------------------------------" << std::endl;

		std::cout << std::endl << "POCO JSON Handle/Stringify" << std::endl;

		Poco::JSON::Parser sparser;
		sw.restart();
		sparser.parse(jsonStr);
		Poco::Dynamic::Var result = sparser.result();
		sw.stop();
		std::cout << "-----------------------------------------" << std::endl;
		std::cout << "[std::string] parsed/handled in " << sw.elapsed() << " [us]" << std::endl;
		std::cout << "-----------------------------------------" << std::endl;

		Poco::JSON::Parser isparser;
		std::istringstream istr(jsonStr);
		sw.restart();
		isparser.parse(istr);
		result = isparser.result();
		sw.stop();
		std::cout << "------------------------------------------------" << std::endl;
		std::cout << "[std::istringstream] parsed/handled in " << sw.elapsed() << " [us]" << std::endl;
		std::cout << "------------------------------------------------" << std::endl;

		//Serialize to string
		Poco::JSON::Object::Ptr obj = result.extract<Poco::JSON::Object::Ptr>();

		std::ostringstream out;
		sw.restart();
		obj->stringify(out);
		sw.stop();
		std::cout << "-----------------------------------" << std::endl;
		std::cout << "stringified in " << sw.elapsed() << " [us]" << std::endl;
		std::cout << "-----------------------------------" << std::endl;
		std::cout << std::endl;
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
