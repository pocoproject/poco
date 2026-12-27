//
// Text.cpp
//
// This sample demonstrates the generation and saving of a text PDF
// document, using external TTF font and UTF-8 encoding.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/PDF/Document.h"
#include "Poco/Exception.h"
#include "Poco/Path.h"
#include <iostream>
#include <string>


using Poco::PDF::Document;
using Poco::PDF::Font;
using Poco::PDF::Page;
using Poco::Path;


int main(int argc, char** argv)
{
	try
	{
		Document document("Text.pdf");

		// The build copies DejaVuLGCSans.ttf next to the program.
		const std::string fontPath = Path(Path::self()).setFileName("DejaVuLGCSans.ttf").toString();
		Font font = document.font(document.loadTTFont(fontPath, true), "UTF-8");
		Page page = document[0];
		page.setFont(font, 24);
		std::string hello = "Hello PDF World from C++ Portable Components";
		float tw = page.textWidth(hello);
		page.writeOnce((page.getWidth() - tw) / 2, page.getHeight() - 50, hello);
		page.setFont(font, 14);
		hello = "~ Courtesy of G\xC3\xBCnter Obiltschnig & Aleksandar Fabijani\xC4\x87 ~";
		tw = page.textWidth(hello);
		page.writeOnce((page.getWidth() - tw) / 2, page.getHeight() - 100, hello);
		document.save();
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
