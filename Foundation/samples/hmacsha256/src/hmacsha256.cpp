//
// hmacsha256.cpp
//
// This sample demonstrates the HMACEngine class with SHA-256.
//
// The key is read from the environment, because every user of the computer
// can see the command line arguments of a program in the process list.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/HMACEngine.h"
#include "Poco/SHA2Engine.h"
#include "Poco/DigestStream.h"
#include "Poco/Environment.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include <iostream>
#include <string>


using Poco::DigestEngine;
using Poco::HMACEngine;
using Poco::SHA2Engine256;
using Poco::DigestOutputStream;
using Poco::FileInputStream;
using Poco::StreamCopier;


constexpr const char* KEY_VARIABLE = "HMAC_KEY";


int main(int argc, char** argv)
{
	if (argc != 2 || !Poco::Environment::has(KEY_VARIABLE))
	{
		std::cout << "usage: " << argv[0] << " <input_file>" << std::endl
				  << "       create the HMAC-SHA-256 for <input_file>, using the key" << std::endl
				  << "       in the environment variable " << KEY_VARIABLE << std::endl;
		return 1;
	}

	try
	{
		FileInputStream istr(argv[1]);

		HMACEngine<SHA2Engine256> hmac(Poco::Environment::get(KEY_VARIABLE));
		DigestOutputStream dos(hmac);

		// copyStream() ends at an error without an exception; the state of the streams shows it.
		StreamCopier::copyStream(istr, dos);
		if (istr.bad()) throw Poco::ReadFileException(argv[1]);
		dos.close();

		std::cout << DigestEngine::digestToHex(hmac.digest()) << std::endl;
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
