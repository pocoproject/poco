//
// ExpatPosition.h
//
// Library: XML
// Package: XML
// Module:  ExpatPosition
//
// Functions returning the current parse position (line and column) of an Expat parser.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef XML_ExpatPosition_INCLUDED
#define XML_ExpatPosition_INCLUDED


#include "Poco/Types.h"
#include <expat.h>


namespace Poco::XML {


// Expat 2.9 deprecates the XML_Size position functions in favour of the 64-bit ones.
#if XML_MAJOR_VERSION > 2 || (XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION >= 9)
#define POCO_XML_EXPAT_HAS_POSITION64
#endif


[[nodiscard]] inline Poco::UInt64 currentLineNumber(XML_Parser parser)
{
#ifdef POCO_XML_EXPAT_HAS_POSITION64
	return XML_GetCurrentLineNumber64(parser);
#else
	return XML_GetCurrentLineNumber(parser);
#endif
}


[[nodiscard]] inline Poco::UInt64 currentColumnNumber(XML_Parser parser)
{
#ifdef POCO_XML_EXPAT_HAS_POSITION64
	return XML_GetCurrentColumnNumber64(parser);
#else
	return XML_GetCurrentColumnNumber(parser);
#endif
}


} // namespace Poco::XML


#endif // XML_ExpatPosition_INCLUDED
