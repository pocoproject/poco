//
// trace.cpp
//
// This sample shows printing of stack trace captured by Poco::Exception.
// The stack trace needs the CMake option ENABLE_TRACE.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Exception.h"
#include <iostream>


void functionC(int& i)
{
	if (i>0)
		functionC(--i);
	throw Poco::Exception("thrown from functionC()");
}


void functionB()
{
	int i = 5;
	functionC(i);
}


void functionA()
{
	functionB();
}


int main()
{
	try
	{
		functionA();
	}
	catch (const Poco::Exception& e)
	{
		std::cerr << e.displayText() << std::endl;
#ifndef POCO_ENABLE_TRACE
		std::cerr << "No stack trace: POCO was built without the CMake option ENABLE_TRACE." << std::endl;
#endif
	}

	return 0;
}
