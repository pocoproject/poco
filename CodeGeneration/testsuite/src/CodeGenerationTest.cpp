//
// CodeGenerationTest.cpp
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "CodeGenerationTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/CppParser/Function.h"
#include "Poco/CppParser/NameSpace.h"
#include "Poco/CppParser/Parameter.h"
#include "Poco/CppParser/Struct.h"
#include "Poco/CppParser/Symbol.h"
#include "Poco/CppParser/Variable.h"
#include "Poco/CodeGeneration/CppGenerator.h"
#include "Poco/CodeGeneration/GeneratorEngine.h"
#include "Poco/CodeGeneration/Utility.h"
#include <sstream>


using namespace Poco::CodeGeneration;
using namespace Poco::CppParser;


CodeGenerationTest::CodeGenerationTest(const std::string& name): CppUnit::TestCase(name)
{
}


CodeGenerationTest::~CodeGenerationTest() = default;


void CodeGenerationTest::testGenerateClass()
{
	// Every symbol registers itself with the namespace it is constructed in and is
	// owned by it, so the whole model is released with the root namespace.
	NameSpace* pNameSpace = new NameSpace("MyLib", NameSpace::root());
	Struct* pStruct = new Struct("class Foo", true, pNameSpace);
	pStruct->setLibrary("MyLib");
	pStruct->setPackage("MyPackage");
	pStruct->setFile("include/MyLib/Foo.h");

	Function* pFunc = new Function("void bar", pStruct);
	pFunc->setAccess(Symbol::ACC_PUBLIC);
	pFunc->addParameter(new Parameter("int x", pFunc));

	Variable* pVar = new Variable("int _x", pStruct);
	pVar->setAccess(Symbol::ACC_PRIVATE);

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("MyLib", "MyLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string includeGuard = Poco::CodeGeneration::Utility::createIncludeGuard("MyLib", "Foo");
	const std::string header = hOut.str();
	assertTrue (header.find("#ifndef " + includeGuard) != std::string::npos);
	assertTrue (header.find("#define " + includeGuard) != std::string::npos);
	assertTrue (header.find("#endif // " + includeGuard) != std::string::npos);
	assertTrue (header.find("// Copyright (c) 2026, Test") != std::string::npos);
	assertTrue (header.find("namespace MyLib {") != std::string::npos);
	assertTrue (header.find("} // namespace MyLib") != std::string::npos);
	assertTrue (header.find("class MyLib_API Foo") != std::string::npos);
	assertTrue (header.find("public:") != std::string::npos);
	assertTrue (header.find("void bar(int x);") != std::string::npos);
	assertTrue (header.find("private:") != std::string::npos);
	assertTrue (header.find("int _x;") != std::string::npos);
	// Timestamps are disabled, so the generated-on line must carry no date.
	assertTrue (header.find("// This file has been generated.") != std::string::npos);

	const std::string source = cppOut.str();
	assertTrue (source.find("// Copyright (c) 2026, Test") != std::string::npos);
	assertTrue (source.find("#include \"MyLib/Foo.h\"") != std::string::npos);
	assertTrue (source.find("namespace MyLib {") != std::string::npos);
	assertTrue (source.find("} // namespace MyLib") != std::string::npos);
	assertTrue (source.find("void Foo::bar(int x)") != std::string::npos);
}


void CodeGenerationTest::testPointerMemberInitializer()
{
	NameSpace* pNameSpace = new NameSpace("PtrLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("PtrLib");
	pStruct->setPackage("PtrPackage");
	pStruct->setFile("include/PtrLib/Bar.h");

	Function* pConstr = new Function("Bar", pStruct);
	pConstr->setAccess(Symbol::ACC_PUBLIC);

	Variable* pVar = new Variable("int* _pValue", pStruct);
	pVar->setAccess(Symbol::ACC_PRIVATE);

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("PtrLib", "PtrLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string source = cppOut.str();
	assertTrue (source.find("Bar::Bar()") != std::string::npos);
	assertTrue (source.find("_pValue(nullptr)") != std::string::npos);
	assertTrue (source.find("_pValue(0)") == std::string::npos);
}


void CodeGenerationTest::testOverrideMember()
{
	NameSpace* pNameSpace = new NameSpace("OverrideLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("OverrideLib");
	pStruct->setPackage("OverridePackage");
	pStruct->setFile("include/OverrideLib/Bar.h");

	Function* pRun = new Function("void run", pStruct);
	pRun->setAccess(Symbol::ACC_PUBLIC);
	pRun->makeOverride();

	Function* pValue = new Function("int value", pStruct);
	pValue->setAccess(Symbol::ACC_PUBLIC);
	pValue->makeConst();
	pValue->makeOverride();

	Function* pReset = new Function("void reset", pStruct);
	pReset->setAccess(Symbol::ACC_PUBLIC);
	pReset->makePureVirtual();
	pReset->makeOverride();

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("OverrideLib", "OverrideLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string header = hOut.str();
	assertTrue (header.find("\tvoid run() override;") != std::string::npos);
	assertTrue (header.find("\tint value() const override;") != std::string::npos);
	assertTrue (header.find("\tvoid reset() override = 0;") != std::string::npos);
	assertTrue (header.find("virtual") == std::string::npos);

	const std::string source = cppOut.str();
	assertTrue (source.find("void Bar::run()\n") != std::string::npos);
	assertTrue (source.find("int Bar::value() const\n") != std::string::npos);
	assertTrue (source.find("override") == std::string::npos);
}


void CodeGenerationTest::testDefaultedDestructor()
{
	NameSpace* pNameSpace = new NameSpace("DefaultLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("DefaultLib");
	pStruct->setPackage("DefaultPackage");
	pStruct->setFile("include/DefaultLib/Bar.h");

	Function* pDestr = new Function("~Bar", pStruct);
	pDestr->setAccess(Symbol::ACC_PUBLIC);
	pDestr->makeDefault();

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("DefaultLib", "DefaultLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	assertTrue (hOut.str().find("\t~Bar() = default;") != std::string::npos);
	assertTrue (cppOut.str().find("Bar::~Bar") == std::string::npos);
}


void CodeGenerationTest::testFinalClass()
{
	NameSpace* pNameSpace = new NameSpace("FinalLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("FinalLib");
	pStruct->setPackage("FinalPackage");
	pStruct->setFile("include/FinalLib/Bar.h");
	pStruct->makeFinal();

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("FinalLib", "FinalLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	assertTrue (hOut.str().find("class FinalLib_API Bar final\n") != std::string::npos);
}


void CodeGenerationTest::testExplicitConstructor()
{
	NameSpace* pNameSpace = new NameSpace("ExplicitLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("ExplicitLib");
	pStruct->setPackage("ExplicitPackage");
	pStruct->setFile("include/ExplicitLib/Bar.h");

	Function* pConstr = new Function("explicit Bar", pStruct);
	pConstr->setAccess(Symbol::ACC_PUBLIC);
	pConstr->addParameter(new Parameter("int x", pConstr));

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("ExplicitLib", "ExplicitLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	assertTrue (hOut.str().find("\texplicit Bar(int x);") != std::string::npos);

	const std::string source = cppOut.str();
	assertTrue (source.find("Bar::Bar(int x)") != std::string::npos);
	assertTrue (source.find("explicit") == std::string::npos);
}


void CodeGenerationTest::testNestedNameSpace()
{
	NameSpace* pOuter = new NameSpace("NestedLib", NameSpace::root());
	NameSpace* pInner = new NameSpace("Impl", pOuter);
	Struct* pStruct = new Struct("class Bar", true, pInner);
	pStruct->setLibrary("NestedLib");
	pStruct->setPackage("NestedPackage");
	pStruct->setFile("include/NestedLib/Impl/Bar.h");

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("NestedLib::Impl", "NestedLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string header = hOut.str();
	assertTrue (header.find("namespace NestedLib::Impl {\n") != std::string::npos);
	assertTrue (header.find("} // namespace NestedLib::Impl\n") != std::string::npos);
	assertTrue (header.find("namespace NestedLib {") == std::string::npos);

	const std::string source = cppOut.str();
	assertTrue (source.find("namespace NestedLib::Impl {\n") != std::string::npos);
	assertTrue (source.find("} // namespace NestedLib::Impl\n") != std::string::npos);
	assertTrue (source.find("namespace NestedLib {") == std::string::npos);
}


void CodeGenerationTest::testAttributeList()
{
	NameSpace* pNameSpace = new NameSpace("AttributeLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("AttributeLib");
	pStruct->setPackage("AttributePackage");
	pStruct->setFile("include/AttributeLib/Bar.h");

	Function* pValue = new Function("int value", pStruct);
	pValue->setAccess(Symbol::ACC_PUBLIC);
	pValue->makeConst();
	pValue->setAttributeList("[[nodiscard]]");

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("AttributeLib", "AttributeLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	assertTrue (hOut.str().find("\t[[nodiscard]] int value() const;") != std::string::npos);

	const std::string source = cppOut.str();
	assertTrue (source.find("int Bar::value() const\n") != std::string::npos);
	assertTrue (source.find("[[nodiscard]]") == std::string::npos);
}


void CodeGenerationTest::testUnnamedParameter()
{
	NameSpace* pNameSpace = new NameSpace("UnnamedLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("UnnamedLib");
	pStruct->setPackage("UnnamedPackage");
	pStruct->setFile("include/UnnamedLib/Bar.h");

	Function* pRun = new Function("void run", pStruct);
	pRun->setAccess(Symbol::ACC_PUBLIC);
	Parameter* pCount = new Parameter("int count", pRun);
	pRun->addParameter(pCount);
	Parameter* pValues = new Parameter("int values[4]", pRun);
	pRun->addParameter(pValues);

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("UnnamedLib", "UnnamedLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	gen.omitParameterName(pCount);
	gen.omitParameterName(pValues);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	assertTrue (hOut.str().find("\tvoid run(int, int[4]);") != std::string::npos);
	assertTrue (cppOut.str().find("void Bar::run(int, int[4])\n") != std::string::npos);
}


void CodeGenerationTest::testPlainDefaultValue()
{
	NameSpace* pNameSpace = new NameSpace("DefaultValueLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("DefaultValueLib");
	pStruct->setPackage("DefaultValuePackage");
	pStruct->setFile("include/DefaultValueLib/Bar.h");

	Function* pEnable = new Function("void enable", pStruct);
	pEnable->setAccess(Symbol::ACC_PUBLIC);
	pEnable->addParameter(new Parameter("bool enable = true", pEnable));
	pEnable->addParameter(new Parameter("const std::string& name = std::string(\"default\")", pEnable));

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("DefaultValueLib", "DefaultValueLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string header = hOut.str();
	assertTrue (header.find("\tvoid enable(bool enable = true, const std::string& name = std::string(\"default\"));") != std::string::npos);
	assertTrue (header.find("bool(true)") == std::string::npos);
	assertTrue (cppOut.str().find("void Bar::enable(bool enable, const std::string& name)\n") != std::string::npos);
}


void CodeGenerationTest::testInlineConstructorInitializer()
{
	NameSpace* pNameSpace = new NameSpace("InlineLib", NameSpace::root());
	Struct* pStruct = new Struct("class Bar", true, pNameSpace);
	pStruct->setLibrary("InlineLib");
	pStruct->setPackage("InlinePackage");
	pStruct->setFile("include/InlineLib/Bar.h");
	pStruct->makeInline();

	Function* pConstr = new Function("explicit Bar", pStruct);
	pConstr->setAccess(Symbol::ACC_PUBLIC);
	pConstr->addParameter(new Parameter("int* pValue", pConstr));

	Variable* pVar = new Variable("int* _pValue", pStruct);
	pVar->setAccess(Symbol::ACC_PRIVATE);

	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("InlineLib", "InlineLib", true, "Copyright (c) 2026, Test", hOut, cppOut);
	gen.enableTimestamps(false);
	gen.registerConstructorHint(pVar, "pValue");
	GeneratorEngine engine;
	engine.generate(pStruct, gen);

	const std::string source = cppOut.str();
	assertTrue (source.find("\texplicit Bar(int* pValue):\n\t\t_pValue(pValue)\n\t{\n") != std::string::npos);
	assertTrue (source.find("_pValue = pValue;") == std::string::npos);
}


void CodeGenerationTest::testStdHeader()
{
	std::ostringstream ostr;
	Poco::CodeGeneration::Utility::writeStdHeader(ostr, "Foo.h", "MyLib", "MyPackage", "Foo", "Copyright (c) 2026, Test", false);

	const std::string stdHeader = ostr.str();
	assertTrue (stdHeader.find("// Foo.h") != std::string::npos);
	assertTrue (stdHeader.find("// Library: MyLib") != std::string::npos);
	assertTrue (stdHeader.find("// Package: MyPackage") != std::string::npos);
	assertTrue (stdHeader.find("// Module:  Foo") != std::string::npos);
	assertTrue (stdHeader.find("// This file has been generated.") != std::string::npos);
	assertTrue (stdHeader.find("// Copyright (c) 2026, Test") != std::string::npos);
}


void CodeGenerationTest::testCreateInclude()
{
	assertTrue (Poco::CodeGeneration::Utility::createInclude("include/MyLib/Foo.h", false) == "MyLib/Foo.h");
	assertTrue (Poco::CodeGeneration::Utility::createInclude("include/MyLib/Foo.h", true) == "Foo.h");
	assertTrue (Poco::CodeGeneration::Utility::createInclude("Foo.h", false) == "Foo.h");
}


void CodeGenerationTest::testIncludeOfUnknownParentClass()
{
	std::ostringstream hOut;
	std::ostringstream cppOut;
	CppGenerator gen("", "", false, "Copyright (c) 2026, Test", hOut, cppOut);
	GeneratorEngine::handleIncludeFile(nullptr, "IBase", "", gen);
	GeneratorEngine::handleIncludeFile(nullptr, "IBase", "Lib", gen);

	assertTrue (gen.includes().contains("IBase.h"));
	assertTrue (gen.includes().contains("Lib/IBase.h"));
	assertTrue (gen.includes().size() == 2);
}


void CodeGenerationTest::setUp()
{
}


void CodeGenerationTest::tearDown()
{
}


CppUnit::Test* CodeGenerationTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("CodeGenerationTest");

	CppUnit_addTest(pSuite, CodeGenerationTest, testGenerateClass);
	CppUnit_addTest(pSuite, CodeGenerationTest, testPointerMemberInitializer);
	CppUnit_addTest(pSuite, CodeGenerationTest, testOverrideMember);
	CppUnit_addTest(pSuite, CodeGenerationTest, testDefaultedDestructor);
	CppUnit_addTest(pSuite, CodeGenerationTest, testFinalClass);
	CppUnit_addTest(pSuite, CodeGenerationTest, testExplicitConstructor);
	CppUnit_addTest(pSuite, CodeGenerationTest, testNestedNameSpace);
	CppUnit_addTest(pSuite, CodeGenerationTest, testAttributeList);
	CppUnit_addTest(pSuite, CodeGenerationTest, testUnnamedParameter);
	CppUnit_addTest(pSuite, CodeGenerationTest, testPlainDefaultValue);
	CppUnit_addTest(pSuite, CodeGenerationTest, testInlineConstructorInitializer);
	CppUnit_addTest(pSuite, CodeGenerationTest, testStdHeader);
	CppUnit_addTest(pSuite, CodeGenerationTest, testCreateInclude);
	CppUnit_addTest(pSuite, CodeGenerationTest, testIncludeOfUnknownParentClass);

	return pSuite;
}
