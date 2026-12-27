//
// LineEndingConverter.cpp
//
// This sample demonstrates the line ending conversion from unix (LF) to windows (CRLF)
// and vice-versa.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/LineEndingConverter.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include <filesystem>
#include <iostream>
#include <system_error>


using Poco::InputLineEndingConverter;
using Poco::LineEnding;
using Poco::StreamCopier;
using Poco::File;
using Poco::FileInputStream;
using Poco::FileOutputStream;
using Poco::icompare;


inline void dosToUnix(std::istream& input, std::ostream& output)
{
	InputLineEndingConverter conv(input, LineEnding::NEWLINE_LF);
	StreamCopier::copyStream(conv, output);
}


inline void unixToDos(std::istream& input, std::ostream& output)
{
	InputLineEndingConverter conv(input, LineEnding::NEWLINE_CRLF);
	StreamCopier::copyStream(conv, output);
}


inline bool isSameFile(const char* path1, const char* path2)
	/// Also finds two paths that lead to the same file, for example through a link.
{
	std::error_code ec;
	return File(path1) == File(path2) || std::filesystem::equivalent(path1, path2, ec);
}


inline int usage()
{
	std::cout << "Usage: LineEndingConverter {u2d | d2u} <input_file> <output_file>" << std::endl
			  << "       <input_file> and <output_file> must be different files" << std::endl;
	return 1;
}


int main(int argc, char** argv)
{
	if (argc != 4) return usage();

	const std::string conv(argv[1]);
	const bool toDos = 0 == icompare(conv, "u2d");
	if (!toDos && 0 != icompare(conv, "d2u")) return usage();
	if (isSameFile(argv[2], argv[3])) return usage();

	try
	{
		FileInputStream istr(argv[2]);
		FileOutputStream ostr(argv[3]);

		if (toDos) unixToDos(istr, ostr);
		else dosToUnix(istr, ostr);

		// copyStream() ends at an error without an exception; the state of the streams shows it.
		if (istr.bad()) throw Poco::ReadFileException(argv[2]);
		ostr.close();
		if (!ostr) throw Poco::WriteFileException(argv[3]);
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
