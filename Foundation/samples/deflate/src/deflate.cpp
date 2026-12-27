//
// deflate.cpp
//
// This sample demonstrates the DeflatingOutputStream and StreamCopier classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DeflatingStream.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::DeflatingOutputStream;
using Poco::FileInputStream;
using Poco::FileOutputStream;
using Poco::StreamCopier;


int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::cout << "usage: " << argv[0] << ": <input_file> <output_file>" << std::endl
				  << "       read <input_file>, deflate (compress) it and write the result to <output_file>" << std::endl;
		return 1;
	}

	try
	{
		FileInputStream istr(argv[1]);
		FileOutputStream ostr(argv[2]);

		DeflatingOutputStream deflater(ostr);
		// copyStream() ends at an error without an exception; the state of the streams shows it.
		StreamCopier::copyStream(istr, deflater);
		if (istr.bad()) throw Poco::ReadFileException(argv[1]);
		if (deflater.bad() || deflater.close() != 0) throw Poco::WriteFileException(argv[2]);
		ostr.close();
		if (!ostr) throw Poco::WriteFileException(argv[2]);
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
