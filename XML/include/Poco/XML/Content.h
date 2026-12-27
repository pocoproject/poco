//
// Content.h
//
// Library: XML
// Package: XML
// Module:  Content
//
// Definition of the Content enum.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// Based on libstudxml (http://www.codesynthesis.com/projects/libstudxml/).
// Copyright (c) 2009-2013 Code Synthesis Tools CC.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef XML_Content_INCLUDED
#define XML_Content_INCLUDED


namespace Poco::XML {


enum class Content
	/// XML content model.
	///
	///               element   characters  whitespaces  notes
	///     Empty     no          no        ignored
	///     Simple    no          yes       preserved    content accumulated
	///     Complex   yes         no        ignored
	///     Mixed     yes         yes       preserved
{
	Empty,
	Simple,
	Complex,
	Mixed
};


} // namespace Poco::XML


#endif // XML_Content_INCLUDED
