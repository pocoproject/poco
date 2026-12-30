//
// base64encode.cpp
//
// This sample demonstrates the Base64Encoder and StreamCopier classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Base64Encoder.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::Base64Encoder;
using Poco::FileInputStream;
using Poco::FileOutputStream;
using Poco::StreamCopier;


int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::cout << "usage: " << argv[0] << ": <input_file> <output_file>" << std::endl
				  << "       read <input_file>, base64-encode it and write the result to <output_file>" << std::endl;
		return 1;
	}

	try
	{
		FileInputStream istr(argv[1]);
		FileOutputStream ostr(argv[2]);

		Base64Encoder encoder(ostr);
		// copyStream() ends at an error without an exception; the state of the streams shows it.
		StreamCopier::copyStream(istr, encoder);
		if (istr.bad()) throw Poco::ReadFileException(argv[1]);
		if (encoder.bad() || encoder.close() != 0) throw Poco::WriteFileException(argv[2]);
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
