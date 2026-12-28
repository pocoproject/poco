//
// base64decode.cpp
//
// This sample demonstrates the Base64Decoder and StreamCopier classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Base64Decoder.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::Base64Decoder;
using Poco::FileInputStream;
using Poco::FileOutputStream;
using Poco::StreamCopier;


int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::cout << "usage: " << argv[0] << ": <input_file> <output_file>" << std::endl
				  << "       read base64-encoded <input_file>, decode it and write the result to <output_file>" << std::endl;
		return 1;
	}

	try
	{
		FileInputStream istr(argv[1]);
		FileOutputStream ostr(argv[2]);

		Base64Decoder decoder(istr);
		// copyStream() ends at an error without an exception; the state of the streams shows it.
		StreamCopier::copyStream(decoder, ostr);
		if (decoder.bad()) throw Poco::IOException("cannot read or decode", argv[1]);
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
