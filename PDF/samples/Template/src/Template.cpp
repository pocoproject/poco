//
// Template.cpp
//
// This sample demonstrates the generation of a PDF document from
// an XML template.
//
// Copyright (c) 2018, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/PDF/XMLTemplate.h"
#include "Poco/Path.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::Path;


int main(int argc, char** argv)
{
	try
	{
		// The build copies Template.xml and its picture next to the program.
		Poco::PDF::XMLTemplate xmlTemplate(Path(Path::self()).setFileName("Template.xml").toString());
		xmlTemplate.create("Report.pdf");
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
