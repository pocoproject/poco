//
// Bugcheck.cpp
//
// Library: Foundation
// Package: Core
// Module:  Bugcheck
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Bugcheck.h"
#include "Poco/Debugger.h"
#include "Poco/Exception.h"
#include <sstream>


namespace Poco {


void Bugcheck::assertion(const char* cond, const char* file, LineNumber line, const char* text)
{
	std::string message("Assertion violation: ");
	message += cond;
	if (text != nullptr)
	{
		message += " (";
		message += text;
		message += ")";
	}
	Debugger::enter(message, file, line);
	throw AssertionViolationException(what(cond, file, line, text));
}


void Bugcheck::nullPointer(const char* ptr, const char* file, LineNumber line)
{
	Debugger::enter(std::string("nullptr pointer: ") + ptr, file, line);
	throw NullPointerException(what(ptr, file, line));
}


void Bugcheck::bugcheck(const char* file, LineNumber line)
{
	Debugger::enter("Bugcheck", file, line);
	throw BugcheckException(what(nullptr, file, line));
}


void Bugcheck::bugcheck(const char* msg, const char* file, LineNumber line)
{
	std::string m("Bugcheck");
	if (msg != nullptr)
	{
		m.append(": ");
		m.append(msg);
	}
	Debugger::enter(m, file, line);
	throw BugcheckException(what(msg, file, line));
}


void Bugcheck::unexpected(const char* file, LineNumber line)
{
#ifdef _DEBUG
	try
	{
		std::string msg("Unexpected exception in noexcept function or destructor: ");
		try
		{
			throw;
		}
		catch (Poco::Exception& exc)
		{
			msg += exc.displayText();
		}
		catch (std::exception& exc)
		{
			msg += exc.what();
		}
		catch (...)
		{
			msg += "unknown exception";
		}
		Debugger::enter(msg, file, line);
	}
	catch (...)
	{
	}
#endif
}


void Bugcheck::debugger(const char* file, LineNumber line)
{
	Debugger::enter(file, line);
}


void Bugcheck::debugger(const char* msg, const char* file, LineNumber line)
{
	Debugger::enter(msg, file, line);
}


std::string Bugcheck::what(const char* msg, const char* file, LineNumber line, const char* text)
{
	std::ostringstream str;
	if (msg != nullptr) str << msg << " ";
   if (text != nullptr) str << "(" << text << ") ";
	str << "in file \"" << file << "\", line " << line;
	return str.str();
}


} // namespace Poco
