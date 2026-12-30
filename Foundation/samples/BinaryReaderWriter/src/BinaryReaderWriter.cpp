//
// BinaryReaderWriter.cpp
//
// This sample demonstrates the BinaryWriter and BinaryReader classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BinaryWriter.h"
#include "Poco/BinaryReader.h"
#include <sstream>
#include <iostream>


using Poco::BinaryWriter;
using Poco::BinaryReader;


int main(int argc, char** argv)
{
	std::stringstream str;

	// Writer and reader must use the same byte order. For data that leaves
	// the machine, use BinaryWriter::NETWORK_BYTE_ORDER.
	BinaryWriter writer(str);
	writer << true
		   << 'x'
		   << 42
		   << 3.14159265
		   << "foo bar";

	bool   b = false;
	char   c = 0;
	int    i = 0;
	double d = 0;
	std::string s;

	BinaryReader reader(str);
	reader >> b
		   >> c
		   >> i
		   >> d
		   >> s;

	if (!reader.good())
	{
		std::cerr << "error reading the values" << std::endl;
		return 1;
	}

	std::cout << b << std::endl
			  << c << std::endl
			  << i << std::endl
			  << d << std::endl
			  << s << std::endl;

	return 0;
}
