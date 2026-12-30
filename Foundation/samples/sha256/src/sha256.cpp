//
// sha256.cpp
//
// This sample demonstrates the DigestEngine, DigestOutputStream and
// SHA2Engine256 classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/SHA2Engine.h"
#include "Poco/DigestStream.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::DigestEngine;
using Poco::SHA2Engine256;
using Poco::DigestOutputStream;
using Poco::FileInputStream;
using Poco::StreamCopier;


int main(int argc, char** argv)
{
	if (argc != 2)
	{
		std::cout << "usage: " << argv[0] << " <input_file>" << std::endl
				  << "       create the SHA-256 digest for <input_file>" << std::endl;
		return 1;
	}

	try
	{
		FileInputStream istr(argv[1]);

		SHA2Engine256 sha256;
		DigestOutputStream dos(sha256);

		// copyStream() ends at an error without an exception; the state of the streams shows it.
		StreamCopier::copyStream(istr, dos);
		if (istr.bad()) throw Poco::ReadFileException(argv[1]);
		dos.close();

		std::cout << DigestEngine::digestToHex(sha256.digest()) << std::endl;
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
