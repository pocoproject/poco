//
// PropertyFileConfigurationTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "PropertyFileConfigurationTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Util/PropertyFileConfiguration.h"
#include "Poco/Util/MapConfiguration.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/TemporaryFile.h"
#include "Poco/FileStream.h"
#include <sstream>
#include <vector>
#include <algorithm>
#include "Poco/File.h"
#include "Poco/Path.h"


using Poco::Util::PropertyFileConfiguration;
using Poco::Util::AbstractConfiguration;
using Poco::AutoPtr;
using Poco::NotFoundException;



PropertyFileConfigurationTest::PropertyFileConfigurationTest(const std::string& name): AbstractConfigurationTest(name)
{
}


PropertyFileConfigurationTest::~PropertyFileConfigurationTest() = default;


void PropertyFileConfigurationTest::testLoad()
{
	static const std::string propFile =
		"! comment\n"
		"! comment\n"
		"prop1=value1\n"
		"prop2 = value2  \n"
		"prop3.prop31: value3\n"
		"# comment\n"
		"  prop3.prop32: value 4\n"
		"prop3.prop33: value5, value6, \\\n"
		"value7, value8, \\\r\n"
		"value9\n"
		"prop4 = escaped[\\t\\r\\n\\f]\n"
		"#prop4 = foo\n"
		"prop5:foo";

	std::istringstream istr(propFile);
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(istr);

	assertTrue (pConf->getString("prop1") == "value1");
	assertTrue (pConf->getString("prop2") == "value2");
	assertTrue (pConf->getString("prop3.prop31") == "value3");
	assertTrue (pConf->getString("prop3.prop32") == "value 4");
	assertTrue (pConf->getString("prop3.prop33") == "value5, value6, value7, value8, value9");
	assertTrue (pConf->getString("prop4") == "escaped[\t\r\n\f]");
	assertTrue (pConf->getString("prop5") == "foo");

	AbstractConfiguration::Keys keys;
	pConf->keys(keys);
	assertTrue (keys.size() == 5);
	assertTrue (std::find(keys.begin(), keys.end(), "prop1") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop2") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop3") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop4") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop5") != keys.end());

	pConf->keys("prop3", keys);
	assertTrue (keys.size() == 3);
	assertTrue (std::find(keys.begin(), keys.end(), "prop31") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop32") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop33") != keys.end());

	try
	{
		std::string s = pConf->getString("foo");
		fail("No property - must throw");
	}
	catch (NotFoundException&)
	{
	}

	std::istringstream istr_err(propFile);
	istr_err.putback(std::ios_base::failbit);
	try
	{
		AutoPtr<PropertyFileConfiguration> pConf_err = new PropertyFileConfiguration(istr_err);
	}
	catch (Poco::IOException& exc)
	{
#ifndef POCO_ENABLE_TRACE
		std::string s(exc.message());
		assertTrue (s == "Broken input stream");
#endif
	}
}


void PropertyFileConfigurationTest::testSave()
{
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration;

	pConf->setString("prop1", "value1");
	pConf->setInt("prop2", 42);
	pConf->setString("prop3", "value\\1\txxx");

	std::ostringstream ostr;
	pConf->save(ostr);
	std::string propFile = ostr.str();
	assertTrue (propFile == "prop1 = value1\n"
						"prop2 = 42\n"
						"prop3 = value\\\\1\\txxx\n");
}


void PropertyFileConfigurationTest::testInclude()
{
	// Write an included properties file
	Poco::TemporaryFile includedFile;
	{
		Poco::FileOutputStream ostr(includedFile.path());
		ostr << "included.prop1 = includedValue1\n";
		ostr << "included.prop2 = includedValue2\n";
	}

	// Write a main properties file that includes the other using an absolute path
	Poco::TemporaryFile mainFile;
	{
		Poco::FileOutputStream ostr(mainFile.path());
		ostr << "main.prop = mainValue\n";
		ostr << "!include " << includedFile.path() << "\n";
		ostr << "main.prop2 = mainValue2\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(mainFile.path());

	assertTrue (pConf->getString("main.prop") == "mainValue");
	assertTrue (pConf->getString("main.prop2") == "mainValue2");
	assertTrue (pConf->getString("included.prop1") == "includedValue1");
	assertTrue (pConf->getString("included.prop2") == "includedValue2");

	// Relative include path (same directory, include by filename only)
	Poco::TemporaryFile includedFileRel;
	{
		Poco::FileOutputStream ostr(includedFileRel.path());
		ostr << "includedRel.prop1 = includedRelValue1\n";
		ostr << "includedRel.prop2 = includedRelValue2\n";
	}

	Poco::TemporaryFile mainFileRel;
	{
		Poco::FileOutputStream ostr(mainFileRel.path());
		ostr << "mainRel.prop = mainRelValue\n";
		// include by filename only; should be resolved relative to mainFileRel
		ostr << "!include " << Poco::Path(includedFileRel.path()).getFileName() << "\n";
		ostr << "mainRel.prop2 = mainRelValue2\n";
	}

	AutoPtr<PropertyFileConfiguration> pConfRel = new PropertyFileConfiguration(mainFileRel.path());

	assertTrue (pConfRel->getString("mainRel.prop") == "mainRelValue");
	assertTrue (pConfRel->getString("mainRel.prop2") == "mainRelValue2");
	assertTrue (pConfRel->getString("includedRel.prop1") == "includedRelValue1");
	assertTrue (pConfRel->getString("includedRel.prop2") == "includedRelValue2");

	// Nested includes: main includes A, A includes B (relative paths)
	Poco::TemporaryFile fileB;
	{
		Poco::FileOutputStream ostr(fileB.path());
		ostr << "nestedB.prop = nestedBValue\n";
	}

	Poco::TemporaryFile fileA;
	{
		Poco::FileOutputStream ostr(fileA.path());
		// A includes B by filename
		ostr << "!include " << Poco::Path(fileB.path()).getFileName() << "\n";
		ostr << "nestedA.prop = nestedAValue\n";
	}

	Poco::TemporaryFile mainFileNested;
	{
		Poco::FileOutputStream ostr(mainFileNested.path());
		ostr << "mainNested.prop = mainNestedValue\n";
		// main includes A by filename; A then includes B
		ostr << "!include " << Poco::Path(fileA.path()).getFileName() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConfNested = new PropertyFileConfiguration(mainFileNested.path());

	assertTrue (pConfNested->getString("mainNested.prop") == "mainNestedValue");
	assertTrue (pConfNested->getString("nestedA.prop") == "nestedAValue");
	assertTrue (pConfNested->getString("nestedB.prop") == "nestedBValue");

	// Non-existent include should throw
	Poco::TemporaryFile mainFile2;
	{
		Poco::FileOutputStream ostr(mainFile2.path());
		ostr << "prop = value\n";

		// Construct a guaranteed-nonexistent include path in the same directory
		Poco::Path includePath(mainFile2.path());
		includePath.setFileName("nonexistent_include.properties");
		Poco::File includeFile(includePath);
		int counter = 0;
		while (includeFile.exists())
		{
			includePath.setFileName("nonexistent_include_" + std::to_string(++counter) + ".properties");
			includeFile = Poco::File(includePath);
		}

		ostr << "!include " << includePath.toString() << "\n";
	}
	try
	{
		AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(mainFile2.path());
		fail("must throw");
	}
	catch (Poco::FileException&)
	{
	}

	// !include with no path should throw SyntaxException
	Poco::TemporaryFile mainFile3;
	{
		Poco::FileOutputStream ostr(mainFile3.path());
		ostr << "prop = value\n";
		ostr << "!include \n";
	}
	try
	{
		AutoPtr<PropertyFileConfiguration> pConf3 = new PropertyFileConfiguration(mainFile3.path());
		fail("must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	// !include with tab separator should work
	Poco::TemporaryFile includedFileTab;
	{
		Poco::FileOutputStream ostr(includedFileTab.path());
		ostr << "tab.prop = tabValue\n";
	}

	Poco::TemporaryFile mainFileTab;
	{
		Poco::FileOutputStream ostr(mainFileTab.path());
		ostr << "!include\t" << includedFileTab.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConfTab = new PropertyFileConfiguration(mainFileTab.path());
	assertTrue (pConfTab->getString("tab.prop") == "tabValue");

	// !includeSomething should be treated as a regular comment
	Poco::TemporaryFile mainFile4;
	{
		Poco::FileOutputStream ostr(mainFile4.path());
		ostr << "!includeSomething\n";
		ostr << "prop = value\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf4 = new PropertyFileConfiguration(mainFile4.path());
	assertTrue (pConf4->getString("prop") == "value");
	assertTrue (!pConf4->hasProperty("includeSomething"));

	// Self-include should throw (cyclic include detection)
	Poco::TemporaryFile selfFile;
	{
		Poco::FileOutputStream ostr(selfFile.path());
		ostr << "prop = value\n";
		ostr << "!include " << selfFile.path() << "\n";
	}
	try
	{
		AutoPtr<PropertyFileConfiguration> pConf5 = new PropertyFileConfiguration(selfFile.path());
		fail("must throw");
	}
	catch (Poco::FileException&)
	{
	}

	// Variable expansion in !include path
	// Use forward slashes in paths written to .properties files
	// to avoid backslash escape and line-continuation issues on Windows.
	Poco::TemporaryFile includedFileExp;
	{
		Poco::FileOutputStream ostr(includedFileExp.path());
		ostr << "expanded.prop = expandedValue\n";
	}

	Poco::Path includedExpPath(includedFileExp.path());
	std::string includedExpDir = includedExpPath.parent().toString();
	std::replace(includedExpDir.begin(), includedExpDir.end(), '\\', '/');
	std::string includedExpName = includedExpPath.getFileName();

	Poco::TemporaryFile mainFileExp;
	{
		Poco::FileOutputStream ostr(mainFileExp.path());
		ostr << "myDir = " << includedExpDir << "\n";
		ostr << "!include ${myDir}" << includedExpName << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConfExp = new PropertyFileConfiguration(mainFileExp.path());
	assertTrue (pConfExp->getString("myDir") == includedExpDir);
	assertTrue (pConfExp->getString("expanded.prop") == "expandedValue");

	// Variable expansion in !include path using parent configuration
	Poco::TemporaryFile includedFileParent;
	{
		Poco::FileOutputStream ostr(includedFileParent.path());
		ostr << "parent.prop = parentValue\n";
	}

	Poco::Path includedParentPath(includedFileParent.path());
	std::string includedParentDir = includedParentPath.parent().toString();
	std::replace(includedParentDir.begin(), includedParentDir.end(), '\\', '/');
	std::string includedParentName = includedParentPath.getFileName();

	Poco::AutoPtr<Poco::Util::MapConfiguration> pParent = new Poco::Util::MapConfiguration;
	pParent->setString("extDir", includedParentDir);

	Poco::TemporaryFile mainFileParent;
	{
		Poco::FileOutputStream ostr(mainFileParent.path());
		ostr << "main.prop = mainValue\n";
		ostr << "!include ${extDir}" << includedParentName << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConfParent = new PropertyFileConfiguration(mainFileParent.path(), pParent.get());
	assertTrue (pConfParent->getString("main.prop") == "mainValue");
	assertTrue (pConfParent->getString("parent.prop") == "parentValue");
}


void PropertyFileConfigurationTest::testOptionalInclude()
{
	// Existing overlay: loaded exactly like !include; the overlay's keys
	// override earlier assignments (last one wins).
	Poco::TemporaryFile overlayFile;
	{
		Poco::FileOutputStream ostr(overlayFile.path());
		ostr << "shared.prop = overlayValue\n";
		ostr << "overlay.prop = overlayOnly\n";
	}
	Poco::TemporaryFile mainFile;
	{
		Poco::FileOutputStream ostr(mainFile.path());
		ostr << "shared.prop = baseValue\n";
		ostr << "base.prop = base\n";
		ostr << "?include " << overlayFile.path() << "\n";
	}
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(mainFile.path());
	assertTrue (pConf->getString("base.prop") == "base");
	assertTrue (pConf->getString("shared.prop") == "overlayValue");
	assertTrue (pConf->getString("overlay.prop") == "overlayOnly");

	// Missing overlay (absolute path): silently skipped, the rest loads.
	Poco::TemporaryFile mainFile2;
	{
		Poco::FileOutputStream ostr(mainFile2.path());
		ostr << "before.prop = beforeValue\n";
		Poco::Path missing(mainFile2.path());
		missing.setFileName("nonexistent_overlay.properties");
		ostr << "?include " << missing.toString() << "\n";
		ostr << "after.prop = afterValue\n";
	}
	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(mainFile2.path());
	assertTrue (pConf2->getString("before.prop") == "beforeValue");
	assertTrue (pConf2->getString("after.prop") == "afterValue");

	// Missing overlay by relative filename - the prod-base + dev-overlay
	// deployment shape: the same file works with and without the overlay.
	Poco::TemporaryFile mainFile3;
	{
		Poco::FileOutputStream ostr(mainFile3.path());
		ostr << "prod.prop = prodValue\n";
		ostr << "?include no_such_overlay.dev.properties\n";
	}
	AutoPtr<PropertyFileConfiguration> pConf3 = new PropertyFileConfiguration(mainFile3.path());
	assertTrue (pConf3->getString("prod.prop") == "prodValue");

	// The mandatory form must still throw for the same missing file.
	Poco::TemporaryFile mainFile4;
	{
		Poco::FileOutputStream ostr(mainFile4.path());
		ostr << "prod.prop = prodValue\n";
		ostr << "!include no_such_overlay.dev.properties\n";
	}
	try
	{
		AutoPtr<PropertyFileConfiguration> pBad = new PropertyFileConfiguration(mainFile4.path());
		fail("missing !include - must throw");
	}
	catch (Poco::FileException&)
	{
	}

	// A cyclic ?include of an EXISTING file is still detected.
	Poco::TemporaryFile cycleFile;
	{
		Poco::FileOutputStream ostr(cycleFile.path());
		ostr << "cycle.prop = v\n";
		ostr << "?include " << Poco::Path(cycleFile.path()).getFileName() << "\n";
	}
	try
	{
		AutoPtr<PropertyFileConfiguration> pBad = new PropertyFileConfiguration(cycleFile.path());
		fail("cyclic ?include - must throw");
	}
	catch (Poco::FileException&)
	{
	}

	// getIncludeFiles reports ?include directives too (even when missing).
	assertTrue (pConf3->getIncludeFiles().size() == 1);
}


void PropertyFileConfigurationTest::testOptionalIncludeCompat()
{
	// '?' is not a comment character: every '?' line that is not exactly
	// "?include <path>" keeps its legacy key=value meaning.
	std::istringstream istr(
		"?includeX = notADirective\n"
		"?inc = alsoAKey\n"
		"? include = spacedKey\n"
		"?include\n"
		"?multi = one \\\n two\n"
		"normal.prop = normalValue\n");
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(istr);
	assertTrue (pConf->getString("?includeX") == "notADirective");
	assertTrue (pConf->getString("?inc") == "alsoAKey");
	assertTrue (pConf->getString("? include") == "spacedKey");
	assertTrue (pConf->hasProperty("?include"));
	assertTrue (pConf->getString("?include") == "");
	assertTrue (pConf->getString("?multi") == "one  two");
	assertTrue (pConf->getString("normal.prop") == "normalValue");
}


void PropertyFileConfigurationTest::testOptionalIncludeSavePreserving()
{
	// save() must preserve a ?include directive line verbatim - including a
	// path containing ':' (a drive letter), which the key=value scan would
	// otherwise mistake for a separator and mangle.
	Poco::TemporaryFile overlayFile;
	{
		Poco::FileOutputStream ostr(overlayFile.path());
		ostr << "overlay.prop = overlayValue\n";
	}
	Poco::TemporaryFile mainFile;
	{
		Poco::FileOutputStream ostr(mainFile.path());
		ostr << "base.prop = base\n";
		ostr << "?include " << overlayFile.path() << "\n";
	}
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(mainFile.path());
	pConf->setString("base.prop", "changed");
	pConf->save(mainFile.path());

	std::string contents;
	{
		Poco::FileInputStream istr(mainFile.path());
		std::string line;
		while (std::getline(istr, line)) { contents += line; contents += '\n'; }
	}
	assertTrue (contents.find("?include " + overlayFile.path()) != std::string::npos);
	assertTrue (contents.find("base.prop = changed") != std::string::npos);

	// Reload round-trip still resolves the overlay.
	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(mainFile.path());
	assertTrue (pConf2->getString("base.prop") == "changed");
	assertTrue (pConf2->getString("overlay.prop") == "overlayValue");
}


void PropertyFileConfigurationTest::testSavePreserving()
{
	// Create an included properties file
	Poco::TemporaryFile extraFile;
	{
		Poco::FileOutputStream ostr(extraFile.path());
		ostr << "extra.key1 = extraValue1\n";
		ostr << "extra.key2 = extraValue2\n";
	}

	// Create a root properties file with comments, blank lines, and !include
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "# This is a comment\n";
		ostr << "\n";
		ostr << "root.key1 = rootValue1\n";
		ostr << "!include " << extraFile.path() << "\n";
		ostr << "root.key2 = rootValue2\n";
	}

	// Load, modify, and save
	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());

	// Verify initial load
	assertTrue (pConf->getString("root.key1") == "rootValue1");
	assertTrue (pConf->getString("root.key2") == "rootValue2");
	assertTrue (pConf->getString("extra.key1") == "extraValue1");
	assertTrue (pConf->getString("extra.key2") == "extraValue2");

	// Verify provenance
	assertTrue (pConf->getSourceFile("root.key1") == Poco::Path(rootFile.path()).makeAbsolute().toString());
	assertTrue (pConf->getSourceFile("extra.key1") == Poco::Path(extraFile.path()).makeAbsolute().toString());

	// 1. Modify a root key and save
	pConf->setString("root.key1", "modifiedRoot");
	pConf->save(rootFile.path());

	// Verify root file preserves structure
	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("# This is a comment") != std::string::npos);
		assertTrue (content.find("!include") != std::string::npos);
		assertTrue (content.find("modifiedRoot") != std::string::npos);
	}

	// 2. Modify a key from included file and save
	pConf->setString("extra.key1", "modifiedExtra");
	pConf->save(rootFile.path());

	// Verify the change went to the extra file
	{
		Poco::FileInputStream istr(extraFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("modifiedExtra") != std::string::npos);
	}

	// 3. Add a new key and save — should go to root file
	pConf->setString("new.key", "newValue");
	pConf->save(rootFile.path());

	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("new.key") != std::string::npos);
		assertTrue (content.find("newValue") != std::string::npos);
	}

	// 4. Remove a key from included file and save
	pConf->remove("extra.key2");
	pConf->save(rootFile.path());

	{
		Poco::FileInputStream istr(extraFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("extra.key2") == std::string::npos);
	}

	// 5. Fallback: no provenance, flat save
	Poco::TemporaryFile flatFile;
	{
		AutoPtr<PropertyFileConfiguration> pFlat = new PropertyFileConfiguration;
		pFlat->setString("flat.key", "flatValue");
		pFlat->save(flatFile.path());
	}

	{
		Poco::FileInputStream istr(flatFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("flat.key") != std::string::npos);
		assertTrue (content.find("flatValue") != std::string::npos);
	}

	// 6. setSourceFile directs new keys to a specific file
	Poco::TemporaryFile extraFile2;
	{
		Poco::FileOutputStream ostr(extraFile2.path());
		ostr << "extra2.existing = existingValue\n";
	}

	Poco::TemporaryFile rootFile2;
	{
		Poco::FileOutputStream ostr(rootFile2.path());
		ostr << "root2.key = rootValue\n";
		ostr << "!include " << extraFile2.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(rootFile2.path());
	pConf2->setString("extra2.newKey", "newExtraValue");
	pConf2->setSourceFile("extra2.newKey", extraFile2.path());
	pConf2->save(rootFile2.path());

	// Verify new key went to extra file, not root
	{
		Poco::FileInputStream istr(extraFile2.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("extra2.newKey") != std::string::npos);
		assertTrue (content.find("newExtraValue") != std::string::npos);
	}
	{
		Poco::FileInputStream istr(rootFile2.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("extra2.newKey") == std::string::npos);
	}

	// 7. Save to a different path falls back to flat save (no multi-file write)
	Poco::TemporaryFile differentFile;
	pConf2->save(differentFile.path());

	{
		Poco::FileInputStream istr(differentFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		// All keys should be in this single file
		assertTrue (content.find("root2.key") != std::string::npos);
		assertTrue (content.find("extra2.existing") != std::string::npos);
		assertTrue (content.find("extra2.newKey") != std::string::npos);
		// No !include — it's a flat dump
		assertTrue (content.find("!include") == std::string::npos);
	}
}


void PropertyFileConfigurationTest::testSaveRemovesLastIncludedKey()
{
	Poco::TemporaryFile extraFile;
	{
		Poco::FileOutputStream ostr(extraFile.path());
		ostr << "extra.prop1 = true\n";
	}

	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "root.key = rootValue\n";
		ostr << "!include " << extraFile.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	assertTrue (pConf->getString("extra.prop1") == "true");

	pConf->remove("extra.prop1");
	pConf->save(rootFile.path());

	{
		Poco::FileInputStream istr(extraFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find("extra.prop1") == std::string::npos);
	}

	AutoPtr<PropertyFileConfiguration> pReloaded = new PropertyFileConfiguration(rootFile.path());
	try
	{
		(void) pReloaded->getString("extra.prop1");
		fail("Expected NotFoundException");
	}
	catch (Poco::NotFoundException&) {}

	Poco::TemporaryFile groupFile;
	{
		Poco::FileOutputStream ostr(groupFile.path());
		ostr << "group.item.name = item1\n";
		ostr << "group.item.channel = channel1\n";
	}

	Poco::TemporaryFile groupRootFile;
	{
		Poco::FileOutputStream ostr(groupRootFile.path());
		ostr << "root.key = rootValue\n";
		ostr << "!include " << groupFile.path() << "\n";
	}

	pConf = new PropertyFileConfiguration(groupRootFile.path());
	pConf->remove("group");
	pConf->save(groupRootFile.path());

	{
		Poco::FileInputStream istr(groupFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find("group.item.name") == std::string::npos);
		assertTrue (content.find("group.item.channel") == std::string::npos);
	}
}


void PropertyFileConfigurationTest::testSaveRemovesRootKey()
{
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "root.keep = keepValue\n";
		ostr << "root.drop = dropValue\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	pConf->remove("root.drop");
	pConf->save(rootFile.path());

	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find("root.drop") == std::string::npos);
		assertTrue (content.find("root.keep") != std::string::npos);
	}

	AutoPtr<PropertyFileConfiguration> pReloaded = new PropertyFileConfiguration(rootFile.path());
	assertTrue (pReloaded->getString("root.keep") == "keepValue");
	try
	{
		(void) pReloaded->getString("root.drop");
		fail("Expected NotFoundException");
	}
	catch (Poco::NotFoundException&) {}
}


void PropertyFileConfigurationTest::testSaveRemovedFilesRetryAfterFailure()
{
	Poco::TemporaryFile extraFile;
	{
		Poco::FileOutputStream ostr(extraFile.path());
		ostr << "extra.prop = extraValue\n";
	}

	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "root.key = rootValue\n";
		ostr << "!include " << extraFile.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	pConf->remove("extra.prop");

	Poco::File extra(extraFile.path());
	extra.setWriteable(false);

	bool threw = false;
	try
	{
		pConf->save(rootFile.path());
	}
	catch (Poco::Exception&)
	{
		threw = true;
	}
	extra.setWriteable(true);

	// If the I/O layer didn't enforce read-only (e.g. running as root),
	// skip the retry portion — the failure path can't be exercised.
	if (!threw) return;

	// Removed-file provenance must survive a failed save so the retry
	// rewrites the included file and strips the removed key.
	pConf->save(rootFile.path());

	{
		Poco::FileInputStream istr(extraFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find("extra.prop") == std::string::npos);
	}
}


void PropertyFileConfigurationTest::testSavePreservingMultiLine()
{
	// Create a properties file with multi-line continuation values
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "simple.key = simpleValue\n";
		ostr << "multi.key = value part1 \\\n";
		ostr << "value part2 \\\n";
		ostr << "value part3\n";
		ostr << "after.key = afterValue\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());

	// Verify the multi-line value was joined correctly on load
	assertTrue (pConf->getString("multi.key") == "value part1 value part2 value part3");
	assertTrue (pConf->getString("simple.key") == "simpleValue");
	assertTrue (pConf->getString("after.key") == "afterValue");

	// Modify the multi-line key and save
	pConf->setString("multi.key", "newSingleLineValue");
	pConf->save(rootFile.path());

	// Reload and verify no stale continuation lines
	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(rootFile.path());
	assertTrue (pConf2->getString("multi.key") == "newSingleLineValue");
	assertTrue (pConf2->getString("simple.key") == "simpleValue");
	assertTrue (pConf2->getString("after.key") == "afterValue");

	// Verify the saved file does not contain continuation leftovers
	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("value part2") == std::string::npos);
		assertTrue (content.find("value part3") == std::string::npos);
		assertTrue (content.find("newSingleLineValue") != std::string::npos);
	}
}


void PropertyFileConfigurationTest::testSavePreservingEscapedBackslash()
{
	// A value ending in an escaped backslash (\\) is not continued, so
	// the lines after it are kept; a value ending in an escaped backslash
	// followed by a continuation backslash (\\\) is continued. The same
	// holds for a continuation line: one ending in an escaped backslash
	// ends the value, and the line after it is kept.
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "path.key = C:\\\\temp\\\\\n";
		ostr << "# comment after an escaped backslash\n";
		ostr << "dir.key = x\\\\\n";
		ostr << "next.key = nextValue\n";
		ostr << "multi.key = part1 \\\\\\\n";
		ostr << "part2\n";
		ostr << "cont.key = a \\\n";
		ostr << "b\\\\\n";
		ostr << "# comment after a continuation ending in an escaped backslash\n";
		ostr << "last.key = lastValue\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	assertEqual ("C:\\temp\\", pConf->getString("path.key"));
	assertEqual ("x\\", pConf->getString("dir.key"));
	assertEqual ("nextValue", pConf->getString("next.key"));
	assertEqual ("part1 \\part2", pConf->getString("multi.key"));
	assertEqual ("a b\\", pConf->getString("cont.key"));
	assertEqual ("lastValue", pConf->getString("last.key"));

	pConf->setString("new.key", "newValue");
	pConf->save(rootFile.path());

	std::vector<std::string> lines;
	{
		Poco::FileInputStream istr(rootFile.path());
		std::string line;
		while (std::getline(istr, line))
		{
			if (!line.empty() && line.back() == '\r') line.pop_back();
			lines.push_back(line);
		}
	}
	const std::vector<std::string> expected = {
		"path.key = C:\\\\temp\\\\",
		"# comment after an escaped backslash",
		"dir.key = x\\\\",
		"next.key = nextValue",
		"multi.key = part1 \\\\part2",
		"cont.key = a b\\\\",
		"# comment after a continuation ending in an escaped backslash",
		"last.key = lastValue",
		"new.key = newValue"
	};
	assertEqual (expected.size(), lines.size());
	for (std::size_t i = 0; i < expected.size(); ++i)
		assertEqual (expected[i], lines[i]);

	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(rootFile.path());
	assertEqual ("C:\\temp\\", pConf2->getString("path.key"));
	assertEqual ("x\\", pConf2->getString("dir.key"));
	assertEqual ("nextValue", pConf2->getString("next.key"));
	assertEqual ("part1 \\part2", pConf2->getString("multi.key"));
	assertEqual ("a b\\", pConf2->getString("cont.key"));
	assertEqual ("lastValue", pConf2->getString("last.key"));
	assertEqual ("newValue", pConf2->getString("new.key"));
}


void PropertyFileConfigurationTest::testClearResetsProvenance()
{
	// Load from file to establish provenance
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "key1 = value1\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	assertTrue (!pConf->getSourceFile("key1").empty());

	// clear() should reset provenance
	pConf->clear();
	assertTrue (pConf->getSourceFile("key1").empty());

	// After clear + manual add + save to a new file, should do flat save
	pConf->setString("new.key", "newValue");
	Poco::TemporaryFile outFile;
	pConf->save(outFile.path());

	{
		Poco::FileInputStream istr(outFile.path());
		std::string content;
		std::string line;
		while (std::getline(istr, line)) { content += line; content += "\n"; }
		assertTrue (content.find("new.key") != std::string::npos);
		assertTrue (content.find("newValue") != std::string::npos);
	}
}


void PropertyFileConfigurationTest::testGetSourceFilesCoversAllKeys()
{
	// Create two included files
	Poco::TemporaryFile includeA;
	{
		Poco::FileOutputStream ostr(includeA.path());
		ostr << "a.key1 = aValue1\n";
		ostr << "a.key2 = aValue2\n";
	}

	Poco::TemporaryFile includeB;
	{
		Poco::FileOutputStream ostr(includeB.path());
		ostr << "b.key1 = bValue1\n";
	}

	// Create root file that includes both
	Poco::TemporaryFile rootFile;
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "root.key1 = rootValue1\n";
		ostr << "!include " << includeA.path() << "\n";
		ostr << "root.key2 = rootValue2\n";
		ostr << "!include " << includeB.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());

	std::string rootAbs = Poco::Path(rootFile.path()).makeAbsolute().toString();
	std::string includeAAbs = Poco::Path(includeA.path()).makeAbsolute().toString();
	std::string includeBAbs = Poco::Path(includeB.path()).makeAbsolute().toString();

	// getSourceFiles() must have an entry for every loaded key
	const auto& sourceFiles = pConf->getSourceFiles();
	assertTrue (sourceFiles.size() == 5);

	assertTrue (sourceFiles.at("root.key1") == rootAbs);
	assertTrue (sourceFiles.at("root.key2") == rootAbs);
	assertTrue (sourceFiles.at("a.key1") == includeAAbs);
	assertTrue (sourceFiles.at("a.key2") == includeAAbs);
	assertTrue (sourceFiles.at("b.key1") == includeBAbs);

	// Every key in the configuration must appear in the source map
	AbstractConfiguration::Keys keys;
	pConf->keys(keys);
	for (const auto& key : keys)
	{
		AbstractConfiguration::Keys subKeys;
		pConf->keys(key, subKeys);
		if (subKeys.empty())
		{
			assertTrue (sourceFiles.find(key) != sourceFiles.end());
		}
		else
		{
			for (const auto& sub : subKeys)
			{
				std::string fullKey = key + "." + sub;
				assertTrue (sourceFiles.find(fullKey) != sourceFiles.end());
			}
		}
	}
}


void PropertyFileConfigurationTest::testIncludeManagement()
{
	// Set up: root file with one include and some keys
	Poco::TemporaryFile rootFile;
	rootFile.keepUntilExit();
	Poco::TemporaryFile extraFile;
	extraFile.keepUntilExit();

	{
		Poco::FileOutputStream ostr(extraFile.path());
		ostr << "extra.key1 = extraValue1\n";
		ostr << "extra.key2 = extraValue2\n";
	}
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "# Comment\n";
		ostr << "root.key1 = rootValue1\n";
		ostr << "!include " << extraFile.path() << "\n";
		ostr << "root.key2 = rootValue2\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());

	// getIncludeFiles returns the include
	auto includes = pConf->getIncludeFiles();
	assertTrue (includes.size() == 1);
	Poco::Path expectedPath(extraFile.path());
	expectedPath.makeAbsolute();
	assertTrue (includes[0] == expectedPath.toString());

	// addIncludeFile — add a new include
	Poco::TemporaryFile newFile;
	newFile.keepUntilExit();
	std::string newRelPath = Poco::Path(newFile.path()).getFileName();

	// The new file doesn't exist yet — addIncludeFile should create it
	assertFalse (Poco::File(newFile.path()).exists());

	// Need to use absolute path since temp files may be in different directory than root
	pConf->addIncludeFile(newFile.path());

	assertTrue (Poco::File(newFile.path()).exists());

	includes = pConf->getIncludeFiles();
	assertTrue (includes.size() == 2);

	// Verify root file text contains the new !include
	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find("!include " + newFile.path()) != std::string::npos);
		// Original include still present
		assertTrue (content.find("!include " + extraFile.path()) != std::string::npos);
	}

	// Duplicate add should throw FileExistsException
	try
	{
		pConf->addIncludeFile(newFile.path());
		fail("Expected FileExistsException");
	}
	catch (Poco::FileExistsException&) {}

	// Reload and verify includes survive
	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(rootFile.path());
	includes = pConf2->getIncludeFiles();
	assertTrue (includes.size() == 2);

	// No root file — should throw IllegalStateException
	{
		std::istringstream iss("key = value\n");
		AutoPtr<PropertyFileConfiguration> pStream = new PropertyFileConfiguration(iss);
		try
		{
			pStream->addIncludeFile("some.properties");
			fail("Expected IllegalStateException");
		}
		catch (Poco::IllegalStateException&) {}

		try
		{
			pStream->removeIncludeFile("some.properties");
			fail("Expected IllegalStateException");
		}
		catch (Poco::IllegalStateException&) {}

		auto empty = pStream->getIncludeFiles();
		assertTrue (empty.empty());
	}

	// removeIncludeFile with removeKeys=false — keys remain, provenance cleared
	pConf->removeIncludeFile(extraFile.path(), false);

	includes = pConf->getIncludeFiles();
	assertTrue (includes.size() == 1); // only newFile remains

	// Keys from extraFile still accessible (unprovenanced)
	assertTrue (pConf->getString("extra.key1") == "extraValue1");
	assertTrue (pConf->getSourceFile("extra.key1").empty());

	// Verify root file text no longer has the removed !include
	{
		Poco::FileInputStream istr(rootFile.path());
		std::string content((std::istreambuf_iterator<char>(istr)), std::istreambuf_iterator<char>());
		assertTrue (content.find(extraFile.path()) == std::string::npos);
		// Other content preserved
		assertTrue (content.find("# Comment") != std::string::npos);
		assertTrue (content.find("root.key1") != std::string::npos);
		assertTrue (content.find("root.key2") != std::string::npos);
		assertTrue (content.find(newFile.path()) != std::string::npos);
	}

	// Remove non-existent should throw NotFoundException
	try
	{
		pConf->removeIncludeFile("nonexistent.properties");
		fail("Expected NotFoundException");
	}
	catch (Poco::NotFoundException&) {}

	// Add extraFile back, add some keys, then remove with removeKeys=true
	{
		Poco::FileOutputStream ostr(extraFile.path());
		ostr << "extra.key3 = extraValue3\n";
	}
	// Reload to pick up fresh state
	pConf = new PropertyFileConfiguration(rootFile.path());
	pConf->addIncludeFile(extraFile.path());
	// Reload again so keys from extraFile get proper provenance
	pConf = new PropertyFileConfiguration(rootFile.path());

	assertTrue (pConf->getString("extra.key3") == "extraValue3");
	pConf->removeIncludeFile(extraFile.path(), true);

	// Keys should be removed
	try
	{
		(void) pConf->getString("extra.key3");
		fail("Expected NotFoundException");
	}
	catch (Poco::NotFoundException&) {}

	// addIncludeFile loads keys into memory immediately (no reload needed)
	{
		Poco::TemporaryFile liveFile;
		liveFile.keepUntilExit();
		{
			Poco::FileOutputStream ostr(liveFile.path());
			ostr << "live.key1 = liveValue1\n";
			ostr << "live.key2 = liveValue2\n";
		}
		pConf->addIncludeFile(liveFile.path());
		// Keys should be visible without reloading
		assertTrue (pConf->getString("live.key1") == "liveValue1");
		assertTrue (pConf->getString("live.key2") == "liveValue2");
		assertTrue (pConf->getSourceFile("live.key1") == Poco::Path(liveFile.path()).makeAbsolute().toString());
	}

	// Save round-trip after modifications
	pConf->setString("new.key", "newValue");
	pConf->save(rootFile.path());
	AutoPtr<PropertyFileConfiguration> pConf3 = new PropertyFileConfiguration(rootFile.path());
	assertTrue (pConf3->getString("root.key1") == "rootValue1");
	assertTrue (pConf3->getString("root.key2") == "rootValue2");
	assertTrue (pConf3->getString("new.key") == "newValue");
}


void PropertyFileConfigurationTest::testIncludeManagementContinuationLines()
{
	// A continuation line of a value that starts with "!include " is part of
	// the value, not an include directive, also after more than one
	// continuation line and when it has no path. A line that ends in an
	// escaped backslash, a comment line and a line without a separator are
	// not continued, so the directive after them is an include.
	const Poco::TemporaryFile rootFile;
	const Poco::TemporaryFile otherFile;
	const Poco::TemporaryFile realFile;
	{
		Poco::FileOutputStream ostr(otherFile.path());
		ostr << "other.key = otherValue\n";
	}
	{
		Poco::FileOutputStream ostr(realFile.path());
		ostr << "real.key = realValue\n";
	}
	{
		Poco::FileOutputStream ostr(rootFile.path());
		ostr << "key = first part \\\n";
		ostr << "  !include " << otherFile.path() << "\n";
		ostr << "next = 1\n";
		ostr << "multi = a \\\n";
		ostr << "  b \\\n";
		ostr << "  !include " << otherFile.path() << "\n";
		ostr << "nopath = a \\\n";
		ostr << "!include \n";
		ostr << "even = x\\\\\n";
		ostr << "# comment: ends in a backslash \\\n";
		ostr << "! comment: ends in a backslash \\\n";
		ostr << "word \\\n";
		ostr << "!include " << realFile.path() << "\n";
	}

	AutoPtr<PropertyFileConfiguration> pConf = new PropertyFileConfiguration(rootFile.path());
	const std::string value = pConf->getString("key");
	const std::string multiValue = pConf->getString("multi");
	const std::string noPathValue = pConf->getString("nopath");
	assertTrue (value.find("!include") != std::string::npos);
	assertTrue (multiValue.find("!include") != std::string::npos);
	assertTrue (noPathValue.find("!include") != std::string::npos);
	assertEqual ("1", pConf->getString("next"));
	assertEqual ("realValue", pConf->getString("real.key"));
	assertTrue (!pConf->has("other.key"));

	const std::string otherAbs = Poco::Path(otherFile.path()).makeAbsolute().toString();
	const std::string realAbs = Poco::Path(realFile.path()).makeAbsolute().toString();

	std::vector<std::string> includes = pConf->getIncludeFiles();
	assertTrue (includes.size() == 1);
	assertEqual (realAbs, includes[0]);

	// The file is not included: it cannot be removed, and it can be added.
	try
	{
		pConf->removeIncludeFile(otherFile.path());
		fail("Expected NotFoundException");
	}
	catch (Poco::NotFoundException&) {}

	pConf->addIncludeFile(otherFile.path());
	includes = pConf->getIncludeFiles();
	assertTrue (includes.size() == 2);
	assertEqual (otherAbs, includes[1]);
	assertEqual ("otherValue", pConf->getString("other.key"));

	// Removing the include keeps the continuation lines, so the values and
	// the keys after them are unchanged on the next load.
	pConf->removeIncludeFile(otherFile.path(), true);
	AutoPtr<PropertyFileConfiguration> pConf2 = new PropertyFileConfiguration(rootFile.path());
	assertEqual (value, pConf2->getString("key"));
	assertEqual (multiValue, pConf2->getString("multi"));
	assertEqual (noPathValue, pConf2->getString("nopath"));
	assertEqual ("1", pConf2->getString("next"));
	assertEqual ("x\\", pConf2->getString("even"));
	assertTrue (!pConf2->has("other.key"));
	includes = pConf2->getIncludeFiles();
	assertTrue (includes.size() == 1);
	assertEqual (realAbs, includes[0]);
}


void PropertyFileConfigurationTest::testNoCircularReference()
{
	using Poco::Util::MapConfiguration;

	AutoPtr<MapConfiguration> pParent = new MapConfiguration;
	pParent->setString("base.dir", "/tmp/poco-test");
	assertTrue (pParent->referenceCount() == 1);

	{
		AutoPtr<PropertyFileConfiguration> pChild = new PropertyFileConfiguration(pParent.get());
		assertTrue (pParent->referenceCount() == 1);
		(void) pChild;
	}
	assertTrue (pParent->referenceCount() == 1);
}


AbstractConfiguration::Ptr PropertyFileConfigurationTest::allocConfiguration() const
{
	return new PropertyFileConfiguration;
}


void PropertyFileConfigurationTest::setUp()
{
}


void PropertyFileConfigurationTest::tearDown()
{
}


CppUnit::Test* PropertyFileConfigurationTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("PropertyFileConfigurationTest");

	AbstractConfigurationTest_addTests(pSuite, PropertyFileConfigurationTest);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testLoad);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSave);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testInclude);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testOptionalInclude);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testOptionalIncludeCompat);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testOptionalIncludeSavePreserving);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSavePreserving);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSaveRemovesLastIncludedKey);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSaveRemovesRootKey);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSaveRemovedFilesRetryAfterFailure);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSavePreservingMultiLine);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testSavePreservingEscapedBackslash);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testClearResetsProvenance);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testGetSourceFilesCoversAllKeys);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testIncludeManagement);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testIncludeManagementContinuationLines);
	CppUnit_addTest(pSuite, PropertyFileConfigurationTest, testNoCircularReference);

	return pSuite;
}
