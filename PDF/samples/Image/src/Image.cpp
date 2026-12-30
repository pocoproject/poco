//
// Image.cpp
//
// This sample demonstrates the generation and saving of a PDF
// document that contains an embedded image loaded from external file.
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
using Poco::PDF::Image;
using Poco::Path;


int main(int argc, char** argv)
{
	try
	{
		Document document("Image.pdf");

		Page page = document[0];
		Font helv = document.font("Helvetica");
		page.setFont(helv, 24);

		std::string hello = "Hello PDF World from ";
		float textWidth = page.textWidth(hello);
		float textBegin = (page.getWidth() - textWidth) / 2;
		page.writeOnce(textBegin, page.getHeight() - 50, hello);

		// The build copies logo.png next to the program.
		Image image = document.loadPNGImage(Path(Path::self()).setFileName("logo.png").toString());
		page.drawImage(image, textBegin + textWidth / 2 - image.width() / 2,
			page.getHeight() - 100 - image.height(),
			image.width(),
			image.height());

		document.save();
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
