//
// ManifestTest.h
//
// Definition of the ManifestTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ManifestTest_INCLUDED
#define ManifestTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ManifestTest: public CppUnit::TestCase
{
public:
	explicit ManifestTest(const std::string& name);
	~ManifestTest() override;

	void testMetaObjectInClass();
	void testManifest();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ManifestTest_INCLUDED
