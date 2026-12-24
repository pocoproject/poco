//
// CppParserTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "CppParserTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/CppParser/Utility.h"
#include "Poco/CppParser/Symbol.h"
#include "Poco/CppParser/Decl.h"
#include "Poco/CppParser/CppToken.h"
#include "Poco/CppParser/Parser.h"
#include "Poco/CppParser/Struct.h"
#include "Poco/CppParser/Function.h"
#include "Poco/CppParser/Parameter.h"
#include "Poco/CppParser/Variable.h"
#include "Poco/CppParser/TypeDef.h"
#include "Poco/CppParser/Enum.h"
#include "Poco/CppParser/EnumValue.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <iterator>
#include <sstream>
#include <iostream>
#include <vector>


using namespace Poco::CppParser;


std::string linker("cl");
std::string options(R"(/I "C:\Program Files\Microsoft Visual Studio 8\VC\INCLUDE", )"
	R"(/I "C:\Program Files\Microsoft Visual Studio 8\VC\PlatformSDK\include", )"
	R"(/I "p:\poco\Foundation\include", )"
	R"(/I "p:\poco\XML\include", )"
	R"(/I "p:\poco\Util\include", )"
	R"(/I "p:\poco\Net\include", )"
	R"(/D "WIN32", )"
	R"(/D "_DEBUG", )"
	R"(/D "_WINDOWS", )"
	R"(/D "_MBCS", )"
	"/C, /P, /TP");
std::string path(R"(C:\Program Files\Microsoft Visual Studio 8\Common7\IDE;)"
	R"(C:\Program Files\Microsoft Visual Studio 8\VC\BIN;)"
	R"(C:\Program Files\Microsoft Visual Studio 8\Common7\Tools;)"
	R"(C:\Program Files\Microsoft Visual Studio 8\Common7\Tools\bin)");


CppParserTest::CppParserTest(const std::string& name): CppUnit::TestCase(name)
{
}


CppParserTest::~CppParserTest() = default;


void CppParserTest::testParseDir()
{
	//FIXME: implement some proper tests
	return;
	NameSpace::SymbolTable st;
	std::vector<std::string> inc;
	inc.push_back("./*.h");
	std::vector<std::string> exc;
	Utility::parseDir(inc, exc, st, linker, options, path);

	NameSpace::SymbolTable::const_iterator it = st.begin();
	NameSpace::SymbolTable::const_iterator itEnd = st.end();
	for (; it != itEnd; ++it)
	{
		std::cout << it->first << ": ";
		Symbol* pSym = it->second;
		std::cout << pSym->name() << ", " << pSym->getDocumentation() << "\n";

	}
}


void CppParserTest::testExtractName()
{
	std::string decl("int _var");
	std::string name = Symbol::extractName(decl);
	assertTrue (name == "_var");

	decl = "void func(int arg1, int arg2)";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<bool> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<void(bool)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<std::vector<int>(std::vector<bool>)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<void*(std::function<const int*(void)>)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<bool> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<void(bool)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<std::vector<int>(std::vector<bool>)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "std::function<void*(std::function<const int*(void)>)> func";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "const std::vector<NS::MyType>* var";
	name = Symbol::extractName(decl);
	assertTrue (name == "var");

	decl = "const std::vector<NS::MyType>* func(int arg) = 0";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "int (*func)(int, const std::string&)";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "int ( * func )(int, const std::string&)";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "template <typename A, typename B> B func(A a, B b)";
	name = Symbol::extractName(decl);
	assertTrue (name == "func");

	decl = "template <typename A, typename B> class Class";
	name = Symbol::extractName(decl);
	assertTrue (name == "Class");

	decl = "template <> class Class<int, std::string>";
	name = Symbol::extractName(decl);
	assertTrue (name == "Class");

	decl = "template <> class Class <int, std::string>";
	name = Symbol::extractName(decl);
	assertTrue (name == "Class");

	decl = "template <> class Class<int, MyTemplate<int> >";
	name = Symbol::extractName(decl);
	assertTrue (name == "Class");

	decl = "static decltype (auto) keyOf";
	name = Symbol::extractName(decl);
	assertTrue (name == "keyOf");

	decl = "decltype(std::declval<T>().f()) call(T t)";
	name = Symbol::extractName(decl);
	assertTrue (name == "call");

	decl = "decltype (0) value";
	name = Symbol::extractName(decl);
	assertTrue (name == "value");

	decl = "decltype (a != b) differs";
	name = Symbol::extractName(decl);
	assertTrue (name == "differs");

	decl = "decltype (x = y) assigned = x";
	name = Symbol::extractName(decl);
	assertTrue (name == "assigned");

	decl = "mydecltype (int a) func";
	name = Symbol::extractName(decl);
	assertTrue (name == "mydecltype");

	decl = "template < typename T > inline void Holder < T >::set";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder::set");

	decl = "template < typename T > const int Holder < T >::VALUE = 1";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder::VALUE");

	decl = "inline void NS::Outer < A < B > >::Inner < C >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "NS::Outer < A < B > >::Inner < C >::f");

	decl = "template < > void Holder < int >::clear";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder < int >::clear");

	decl = "template < typename T > void Box < T * >::put";
	name = Symbol::extractName(decl);
	assertTrue (name == "Box < T * >::put");

	decl = "template < typename K > void Map < K , Foo >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Map < K , Foo >::f");

	decl = "template < typename T > template < typename U > void Outer < T >::Inner < U >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Outer::Inner::f");

	decl = "template < typename ... Ts > void Tuple < Ts ... >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Tuple::f");

	decl = "template < typename T > void Pair < T , T >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Pair < T , T >::f");

	decl = "template < typename T , typename U > void Pair < U , T >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Pair < U , T >::f");

	decl = "template < > void Holder < >::clear";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder < >::clear");

	decl = "template < template < class = int > class C , int N = 1 > void Holder < C , N >::f";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder::f");

	decl = "inline int Hash::operator ()";
	name = Symbol::extractName(decl);
	assertTrue (name == "Hash::operator ()");

	decl = "int Vec::operator[]";
	name = Symbol::extractName(decl);
	assertTrue (name == "Vec::operator []");

	decl = "template < typename T > int Box < T >::operator ()";
	name = Symbol::extractName(decl);
	assertTrue (name == "Box::operator ()");

	decl = "int operator ()";
	name = Symbol::extractName(decl);
	assertTrue (name == "operator ()");

	decl = "template < typename T > decltype (& T::operator ()) callOp";
	name = Symbol::extractName(decl);
	assertTrue (name == "callOp");
}


void CppParserTest::testExtractNameTemplateHead()
{
	std::string decl("template <std::size_t S = (64 * 1024), class M = Mutex> class Handler");
	std::string name = Symbol::extractName(decl);
	assertTrue (name == "Handler");

	decl = "template <typename T> requires (sizeof(T) > 4) && Integral<T> T wide";
	name = Symbol::extractName(decl);
	assertTrue (name == "wide");

	decl = "template <typename T> requires requires (T t) { t.x = 1; } class Point";
	name = Symbol::extractName(decl);
	assertTrue (name == "Point");

	decl = "template <typename T> concept Big = sizeof(T) > 4";
	name = Symbol::extractName(decl);
	assertTrue (name == "Big");

	decl = "template <typename T> requires (Integral<T>) && true T flag";
	name = Symbol::extractName(decl);
	assertTrue (name == "flag");

	decl = "template <typename T> requires Outer < int >::Inner < T >::value && (sizeof(T) > 4) T deep";
	name = Symbol::extractName(decl);
	assertTrue (name == "deep");

	decl = "template <typename F> requires requires { & F::operator (); } void callIt";
	name = Symbol::extractName(decl);
	assertTrue (name == "callIt");

	decl = "template <typename F> concept Indexable = requires (F f) { f.operator[](0); }";
	name = Symbol::extractName(decl);
	assertTrue (name == "Indexable");

	decl = "template <typename T> requires std::bool_constant < (sizeof(T) > sizeof(int)) >::value void large";
	name = Symbol::extractName(decl);
	assertTrue (name == "large");

	decl = "template <typename T> requires Integral < T > and (sizeof(T) > 1) void both";
	name = Symbol::extractName(decl);
	assertTrue (name == "both");

	decl = "template <typename T> requires T::template Pred < int >::value && (sizeof(T) > 1) void head";
	name = Symbol::extractName(decl);
	assertTrue (name == "head");

	decl = "template <typename T> requires (sizeof(\"\\\")\") > 1 && ')' != '(') void escaped";
	name = Symbol::extractName(decl);
	assertTrue (name == "escaped");

	decl = R"decl(template <typename T> requires (sizeof(R"tag(()tag") > 1) int value = 0)decl";
	name = Symbol::extractName(decl);
	assertTrue (name == "value");

	decl = "template <class T> requires T :: template Pred < int >::value && (true) int answer";
	name = Symbol::extractName(decl);
	assertTrue (name == "answer");

	decl = "template < typename T > template < typename U > requires (sizeof (U)> 1)inline Holder < T >::Holder";
	name = Symbol::extractName(decl);
	assertTrue (name == "Holder::Holder");
}


void CppParserTest::testNumberLiterals()
{
	testNumberLiteral("123");
	testNumberLiteral("0123");
	testNumberLiteral("0x123");
	testNumberLiteral("0XABC");
	testNumberLiteral("0b010101");
	testNumberLiteral("0B101010");

	testNumberLiteral("123L");
	testNumberLiteral("0123L");
	testNumberLiteral("0x123L");
	testNumberLiteral("0XABCL");
	testNumberLiteral("0b010101L");
	testNumberLiteral("0B101010L");

	testNumberLiteral("123LL");
	testNumberLiteral("0123LL");
	testNumberLiteral("0x123LL");
	testNumberLiteral("0XABCLL");
	testNumberLiteral("0b010101LL");
	testNumberLiteral("0B101010LL");

	testNumberLiteral("123U");
	testNumberLiteral("0123U");
	testNumberLiteral("0x123U");
	testNumberLiteral("0XABCU");
	testNumberLiteral("0b010101U");
	testNumberLiteral("0B101010U");

	testNumberLiteral("123UL");
	testNumberLiteral("0123UL");
	testNumberLiteral("0x123UL");
	testNumberLiteral("0XABCUL");
	testNumberLiteral("0b010101UL");
	testNumberLiteral("0B101010UL");

	testNumberLiteral("1.23");
	testNumberLiteral(".123");
	testNumberLiteral("1.23e+3");
	testNumberLiteral("1.23E-3");

	testNumberLiteral("0x1fp1");
	testNumberLiteral("0x1f.e3p+12");
	testNumberLiteral("0x1f.e3p-12");

	testNumberLiteral("123'456");
	testNumberLiteral("1'234'567");
	testNumberLiteral("0x1234'5678");
	testNumberLiteral("0xFFFF'FFFFULL");
}


void CppParserTest::testNumberLiteral(const std::string& literal)
{
	NumberLiteralToken tok;

	std::istringstream istr(literal);
	assertTrue (tok.start(istr.get(), istr));
	tok.finish(istr);
	assertEquals (tok.tokenString(), literal);
}


void CppParserTest::testRawStringLiteral(const std::string& prefix, const std::string& rawLiteral)
{
	// Raw string literals are consumed by IdentifierToken::finish() when the
	// identifier matches a raw string prefix (R, u8R, uR, UR, LR) and is
	// immediately followed by '"'.
	std::string full = prefix + rawLiteral;
	IdentifierToken tok;

	std::istringstream istr(full);
	assertTrue (tok.start(istr.get(), istr));
	tok.finish(istr);
	assertEquals (tok.tokenString(), full);
}


void CppParserTest::testStringSuffix(const std::string& literal, const std::string& expected)
{
	StringLiteralToken tok;

	std::istringstream istr(literal);
	assertTrue (tok.start(istr.get(), istr));
	tok.finish(istr);
	assertEquals (tok.tokenString(), expected);
}


void CppParserTest::parseString(const std::string& code, NameSpace::SymbolTable& st)
{
	// The parser expects preprocessed input with #line directives that
	// indicate which file the code belongs to.  Without a matching
	// directive the parser considers itself "not in file" and skips
	// all tokens.  We prepend a #line directive matching the filename
	// given to the Parser constructor.
	std::string input = "#line 1 \"test.h\"\n" + code;
	std::istringstream istr(input);
	Parser parser(st, "test.h", istr);
	parser.parse();
}


void CppParserTest::parseFollowedByPlainDeclarations(const std::string& code, NameSpace::SymbolTable& st)
{
	// A construct that the parser does not understand ends parsing or makes
	// it skip the declarations after it, so the code is followed by a plain
	// class and a plain function that must be found.
	parseString(code + "\nclass After\n{\npublic:\n\tint value() const;\n};\n\nint afterFunc(int x);\n", st);
	assertTrue (st.find("After") != st.end());
	assertTrue (st.find("value") != st.end());
	assertTrue (st.find("afterFunc") != st.end());
}


void CppParserTest::parseExpectingSyntaxError(const std::string& code)
{
	NameSpace::SymbolTable st;
	try
	{
		parseString(code, st);
		fail("invalid code must throw: " + code);
	}
	catch (Poco::SyntaxException&)
	{
	}
}


void CppParserTest::testTokenizerRawStrings()
{
	// Simplest raw string — the pattern that broke ObjectId.h
	testRawStringLiteral("R", R"---("(")")---");

	// Raw string with content
	testRawStringLiteral("R", R"---("(hello world)")---");

	// Custom delimiter
	testRawStringLiteral("R", R"("---(content)---")");

	// All prefix variants
	testRawStringLiteral("u8R", R"---("(text)")---");
	testRawStringLiteral("uR", R"---("(text)")---");
	testRawStringLiteral("UR", R"---("(text)")---");
	testRawStringLiteral("LR", R"---("(text)")---");

	// Content with special characters
	testRawStringLiteral("R", "\"(line1\nline2)\"");  // keep: \n must be a real newline char
	testRawStringLiteral("R", R"---("(has "quotes" inside)")---");

	// Empty content
	testRawStringLiteral("R", R"---("()")---");
}


void CppParserTest::testTokenizerStringSuffixes()
{
	// C++14 std::string literal suffix
	testStringSuffix(R"("hello"s)", R"("hello"s)");

	// C++17 std::string_view literal suffix
	testStringSuffix(R"("hello"sv)", R"("hello"sv)");

	// User-defined literal suffix
	testStringSuffix(R"("hello"_mylit)", R"("hello"_mylit)");

	// No suffix — unchanged behavior
	testStringSuffix(R"("hello" )", R"("hello")");
}


void CppParserTest::testParseStaticAssert()
{
	NameSpace::SymbolTable st;
	parseString(R"(static_assert(sizeof(int) >= 4, "int too small");)", st);
	// static_assert should be skipped without adding symbols
	assertTrue (st.empty());
}


void CppParserTest::testParseAlignas()
{
	// alignas on a member variable — this is the pattern from MPSCQueue.h
	// that caused the original infinite loop.  parseVarFunc() must consume
	// the alignas(...) prefix without misinterpreting it as a function call.
	NameSpace::SymbolTable st;
	parseString(R"(
struct CacheLine
{
    alignas(64) int data;
};
)", st);
	// The parser must not hang on alignas(...) and must find the struct
	assertTrue (st.find("CacheLine") != st.end());
}


void CppParserTest::testParseNoexceptExpr()
{
	NameSpace::SymbolTable st;
	parseString("void func() noexcept(true);\n", st);
	assertTrue (st.find("func") != st.end());

	Symbol* pSym = st.find("func")->second;
	Function* pFunc = dynamic_cast<Function*>(pSym);
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->flags() & Function::FN_NOEXCEPT);
}


void CppParserTest::testParseDeleteDefault()
{
	NameSpace::SymbolTable st;
	parseString(R"(
class Foo
{
public:
    Foo() = default;
    Foo(const Foo&) = delete;
};
)", st);
	assertTrue (st.find("Foo") != st.end());

	// The class and its constructors have the same name; the class is declared first.
	Symbol* pSym = st.lower_bound("Foo")->second;
	Struct* pClass = dynamic_cast<Struct*>(pSym);
	assertTrue (pClass != nullptr);

	// Find the default constructor and deleted copy constructor
	bool foundDefault = false;
	bool foundDeleted = false;
	for (auto it = pClass->begin(); it != pClass->end(); ++it)
	{
		Function* pFunc = dynamic_cast<Function*>(it->second);
		if (pFunc && pFunc->name() == "Foo")
		{
			if (pFunc->isDefault())
				foundDefault = true;
			if (pFunc->isDeleted())
				foundDeleted = true;
		}
	}
	assertTrue (foundDefault);
	assertTrue (foundDeleted);
}


void CppParserTest::testParseExplicitConstructor()
{
	NameSpace::SymbolTable st;
	parseString(R"(
class Foo
{
public:
    Foo();
    explicit Foo(int x);
};
)", st);

	Symbol* pSym = st.lower_bound("Foo")->second;
	Struct* pClass = dynamic_cast<Struct*>(pSym);
	assertTrue (pClass != nullptr);

	bool foundExplicit = false;
	for (auto it = pClass->begin(); it != pClass->end(); ++it)
	{
		const auto* pFunc = dynamic_cast<const Function*>(it->second);
		if (pFunc != nullptr && pFunc->name() == "Foo")
		{
			assertTrue (pFunc->isConstructor());
			assertTrue (pFunc->getReturnParameter().empty());
			if (pFunc->countParameters() == 1)
			{
				assertTrue ((pFunc->flags() & Function::FN_EXPLICIT) != 0);
				foundExplicit = true;
			}
			else
			{
				assertTrue ((pFunc->flags() & Function::FN_EXPLICIT) == 0);
			}
		}
	}
	assertTrue (foundExplicit);
}


void CppParserTest::testParseConditionallyExplicitConstructor()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class Foo
{
public:
	template <typename T>
	explicit(!std::convertible_to<T, int>)
	Foo(const T& value): _value(static_cast<int>(value)) {}

	constexpr explicit(sizeof(int) > 2) Foo(int x, int y);

private:
	int _value;
};
)", st);

	const auto* pClass = dynamic_cast<const Struct*>(st.lower_bound("Foo")->second);
	assertTrue (pClass != nullptr);

	int constructors = 0;
	for (const auto& [name, pSymbol]: *pClass)
	{
		const auto* pFunc = dynamic_cast<const Function*>(pSymbol);
		if (pFunc == nullptr) continue;
		++constructors;
		assertTrue (pFunc->name() == "Foo");
		assertTrue (pFunc->isConstructor());
		assertTrue ((pFunc->flags() & Function::FN_EXPLICIT) != 0);
		assertTrue (pFunc->getReturnParameter().empty());
	}
	assertEqual (2, constructors);
}


void CppParserTest::testParseOverrideIsVirtual()
{
	// The base class is not known to the parser, as std::streambuf is not when PocoDoc parses POCO headers.
	NameSpace::SymbolTable st;
	parseString(R"(
class Derived: public Unknown
{
public:
	~Derived() override;
	void f() override;
	void g() const noexcept override;
	void h() final;
	void i();
};
)", st);

	assertTrue (st.find("Derived") != st.end());
	const auto* pClass = dynamic_cast<const Struct*>(st.lower_bound("Derived")->second);
	assertTrue (pClass != nullptr);
	assertTrue (pClass->hasVirtualDestructor());

	const auto* pDestructor = pClass->destructor();
	assertTrue (pDestructor != nullptr);
	assertTrue (pDestructor->isVirtual());

	for (const std::string name: {"f", "g", "h"})
	{
		const auto* pFunc = dynamic_cast<const Function*>(pClass->lookupMember(name));
		assertTrue (pFunc != nullptr);
		assertTrue (pFunc->isVirtual());
	}

	const auto* pFunc = dynamic_cast<const Function*>(pClass->lookupMember("i"));
	assertTrue (pFunc != nullptr);
	assertFalse (pFunc->isVirtual());
}


void CppParserTest::testParseAnonymousNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace
{
    int hidden = 42;
}
)", st);
	// Anonymous namespace contents should be skipped — no symbols added
	assertTrue (st.empty());
}


void CppParserTest::testParseFriendInline()
{
	NameSpace::SymbolTable st;
	parseString(R"(
class Foo
{
public:
    friend bool operator==(const Foo& a, const Foo& b) { return true; }
    int value() const;
};
)", st);
	assertTrue (st.find("Foo") != st.end());

	Symbol* pSym = st.find("Foo")->second;
	Struct* pClass = dynamic_cast<Struct*>(pSym);
	assertTrue (pClass != nullptr);

	// The member function after the friend declaration should be visible
	bool foundValue = false;
	for (auto it = pClass->begin(); it != pClass->end(); ++it)
	{
		if (it->second->name() == "value")
			foundValue = true;
	}
	assertTrue (foundValue);
}


void CppParserTest::testParseNestedNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace A::B::C
{
    class Foo
    {
    public:
        void bar();
    };
}
)", st);
	
	// Check that namespace A exists
	assertTrue (st.find("A") != st.end());
	Symbol* pSymA = st.find("A")->second;
	NameSpace* pNSA = dynamic_cast<NameSpace*>(pSymA);
	assertTrue (pNSA != nullptr);
	
	// Check that namespace B exists within A
	Symbol* pSymB = pNSA->lookup("B");
	assertTrue (pSymB != nullptr);
	NameSpace* pNSB = dynamic_cast<NameSpace*>(pSymB);
	assertTrue (pNSB != nullptr);
	
	// Check that namespace C exists within B
	Symbol* pSymC = pNSB->lookup("C");
	assertTrue (pSymC != nullptr);
	NameSpace* pNSC = dynamic_cast<NameSpace*>(pSymC);
	assertTrue (pNSC != nullptr);
	
	// Check that class Foo exists within C
	Symbol* pSymFoo = pNSC->lookup("Foo");
	assertTrue (pSymFoo != nullptr);
	Struct* pFoo = dynamic_cast<Struct*>(pSymFoo);
	assertTrue (pFoo != nullptr);
	
	// Check the full name
	assertTrue (pFoo->fullName() == "A::B::C::Foo");
}


void CppParserTest::testParseInlineNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace InlineNamespaceOuter
{
	inline namespace Literals
	{
		int operator ""_n(unsigned long long value);
	}
	void after();
	inline void inlineFunction() {}
	inline extern int inlineExtern();
	inline namespace Literals
	{
		void more();
	}
}
inline namespace InlineNamespaceTop
{
	void top();
}
)", st);

	const auto* pLiterals = dynamic_cast<const NameSpace*>(NameSpace::root()->lookup("InlineNamespaceOuter::Literals"));
	assertTrue (pLiterals != nullptr);
	assertTrue (pLiterals->isInline());
	assertTrue (pLiterals->lookup("operator \"\"_n") != nullptr);
	assertTrue (pLiterals->lookup("more") != nullptr);
	assertTrue (NameSpace::root()->lookup("InlineNamespaceOuter::after") != nullptr);
	const auto* pInlineFunction = dynamic_cast<const Function*>(NameSpace::root()->lookup("InlineNamespaceOuter::inlineFunction"));
	assertTrue (pInlineFunction != nullptr);
	assertTrue ((pInlineFunction->flags() & Function::FN_INLINE) != 0);
	assertTrue (NameSpace::root()->lookup("InlineNamespaceOuter::inlineExtern") != nullptr);
	const auto* pTop = dynamic_cast<const NameSpace*>(NameSpace::root()->lookup("InlineNamespaceTop"));
	assertTrue (pTop != nullptr);
	assertTrue (pTop->isInline());
	assertTrue (pTop->lookup("top") != nullptr);
}


void CppParserTest::testParseInlineNestedNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace A::inline B::C
{
    void func();
}
)", st);
	
	// Check that namespace A exists
	assertTrue (st.find("A") != st.end());
	Symbol* pSymA = st.find("A")->second;
	NameSpace* pNSA = dynamic_cast<NameSpace*>(pSymA);
	assertTrue (pNSA != nullptr);
	assertTrue (!pNSA->isInline());
	
	// Check that namespace B exists within A and is inline
	Symbol* pSymB = pNSA->lookup("B");
	assertTrue (pSymB != nullptr);
	NameSpace* pNSB = dynamic_cast<NameSpace*>(pSymB);
	assertTrue (pNSB != nullptr);
	assertTrue (pNSB->isInline());
	
	// Check that namespace C exists within B and is not inline
	Symbol* pSymC = pNSB->lookup("C");
	assertTrue (pSymC != nullptr);
	NameSpace* pNSC = dynamic_cast<NameSpace*>(pSymC);
	assertTrue (pNSC != nullptr);
	assertTrue (!pNSC->isInline());
	
	// Check that func exists within C
	Symbol* pSymFunc = pNSC->lookup("func");
	assertTrue (pSymFunc != nullptr);
	assertTrue (pSymFunc->fullName() == "A::B::C::func");
}


void CppParserTest::testParseRepeatedNestedNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace A::B
{
	class X {};
}
namespace A::B
{
	class Y {};
}
)", st);

	assertTrue (st.find("A") != st.end());
	NameSpace* pNSA = dynamic_cast<NameSpace*>(st.find("A")->second);
	assertTrue (pNSA != nullptr);

	NameSpace* pNSB = dynamic_cast<NameSpace*>(pNSA->lookup("B"));
	assertTrue (pNSB != nullptr);

	Symbol* pSymX = pNSB->lookup("X");
	assertTrue (pSymX != nullptr);
	Struct* pX = dynamic_cast<Struct*>(pSymX);
	assertTrue (pX != nullptr);

	Symbol* pSymY = pNSB->lookup("Y");
	assertTrue (pSymY != nullptr);
	Struct* pY = dynamic_cast<Struct*>(pSymY);
	assertTrue (pY != nullptr);

	assertTrue (pX->fullName() == "A::B::X");
	assertTrue (pY->fullName() == "A::B::Y");
}


void CppParserTest::testParseNamespaceShadowingOuterNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace Shadow {
namespace Detail {
void outerFunc();
}
namespace Inner {
namespace Detail {
void innerFunc();
}
}
namespace Detail {
void outerFunc2();
}
}
namespace Shadow::Inner::Detail {
void innerFunc2();
}
)", st);

	const auto fullNameOf = [this, &st](const std::string& name)
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		return it->second->fullName();
	};

	assertTrue (fullNameOf("outerFunc") == "Shadow::Detail::outerFunc");
	assertTrue (fullNameOf("outerFunc2") == "Shadow::Detail::outerFunc2");
	assertTrue (fullNameOf("innerFunc") == "Shadow::Inner::Detail::innerFunc");
	assertTrue (fullNameOf("innerFunc2") == "Shadow::Inner::Detail::innerFunc2");
}


void CppParserTest::testParseSingleNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace Solo
{
	class Only {};
}
)", st);

	assertTrue (st.find("Solo") != st.end());
	NameSpace* pNSSolo = dynamic_cast<NameSpace*>(st.find("Solo")->second);
	assertTrue (pNSSolo != nullptr);

	Symbol* pSymOnly = pNSSolo->lookup("Only");
	assertTrue (pSymOnly != nullptr);
	Struct* pOnly = dynamic_cast<Struct*>(pSymOnly);
	assertTrue (pOnly != nullptr);
	assertTrue (pOnly->fullName() == "Solo::Only");
}


void CppParserTest::testParseDeepNestedNamespace()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace A::B::C::D::E
{
	class Deep {};
}
class GlobalAfter {};
)", st);

	assertTrue (st.find("A") != st.end());
	NameSpace* pNSA = dynamic_cast<NameSpace*>(st.find("A")->second);
	assertTrue (pNSA != nullptr);

	NameSpace* pNSB = dynamic_cast<NameSpace*>(pNSA->lookup("B"));
	assertTrue (pNSB != nullptr);
	NameSpace* pNSC = dynamic_cast<NameSpace*>(pNSB->lookup("C"));
	assertTrue (pNSC != nullptr);
	NameSpace* pNSD = dynamic_cast<NameSpace*>(pNSC->lookup("D"));
	assertTrue (pNSD != nullptr);
	NameSpace* pNSE = dynamic_cast<NameSpace*>(pNSD->lookup("E"));
	assertTrue (pNSE != nullptr);

	Symbol* pSymDeep = pNSE->lookup("Deep");
	assertTrue (pSymDeep != nullptr);
	Struct* pDeep = dynamic_cast<Struct*>(pSymDeep);
	assertTrue (pDeep != nullptr);
	assertTrue (pDeep->fullName() == "A::B::C::D::E::Deep");

	// Verify parser state after namespace pop loop by checking a following global symbol.
	assertTrue (st.find("GlobalAfter") != st.end());
	Symbol* pSymGlobalAfter = st.find("GlobalAfter")->second;
	assertTrue (pSymGlobalAfter != nullptr);
	Struct* pGlobalAfter = dynamic_cast<Struct*>(pSymGlobalAfter);
	assertTrue (pGlobalAfter != nullptr);
	assertTrue (pGlobalAfter->fullName() == "GlobalAfter");
}


void CppParserTest::testNamespaceInGlobalSymbolTableOnce()
{
	// A namespace that several headers open is listed once, in whichever form it is opened.
	NameSpace::SymbolTable st;
	parseString(R"(
namespace OnceOuter::OnceInner
{
	class OnceFirst {};
}
)", st);

	assertTrue (st.count("OnceOuter") == 1);
	assertTrue (st.count("OnceInner") == 1);

	parseString(R"(
namespace OnceOuter
{
namespace OnceInner
{
	class OnceSecond {};
}
}
)", st);
	parseString(R"(
namespace OnceOuter::OnceInner
{
	class OnceThird {};
}
)", st);

	assertTrue (st.count("OnceOuter") == 1);
	assertTrue (st.count("OnceInner") == 1);

	const Symbol* pInner = st.find("OnceInner")->second;
	assertTrue (pInner->kind() == Symbol::SYM_NAMESPACE);
	assertTrue (pInner->fullName() == "OnceOuter::OnceInner");
	const auto* pNSInner = static_cast<const NameSpace*>(pInner);
	assertTrue (pNSInner->lookup("OnceFirst") != nullptr);
	assertTrue (pNSInner->lookup("OnceSecond") != nullptr);
	assertTrue (pNSInner->lookup("OnceThird") != nullptr);

	// The namespaces exist for the whole process; a symbol table that does not list them yet gets them.
	NameSpace::SymbolTable stSecond;
	parseString(R"(
namespace OnceOuter::OnceInner
{
	class OnceFourth {};
}
)", stSecond);

	assertTrue (stSecond.count("OnceOuter") == 1);
	assertTrue (stSecond.count("OnceInner") == 1);
}


void CppParserTest::testLookupOverloadedFunction()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace Overloaded
{
	void func();
	void func(int a);
	void func(int a, int b);
}
)", st);

	const auto itNS = st.find("Overloaded");
	assertTrue (itNS != st.end());
	auto* pNS = dynamic_cast<NameSpace*>(itNS->second);
	assertTrue (pNS != nullptr);

	auto* pFunc = dynamic_cast<Function*>(pNS->lookup("func"));
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->fullName() == "Overloaded::func");
	assertTrue (pFunc->countParameters() == 0);
}


void CppParserTest::testLookupInjectedClassName()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace DefaultCtorFirst {
	struct Node { Node(); Node(int value); struct Child {}; };
	inline Node::Node() {}
}
namespace IntCtorFirst {
	struct Node { Node(int value); Node(); struct Child {}; };
	inline Node::Node(int value) {}
}
)", st);

	const auto check = [this](const std::string& ns, int firstParameterCount)
	{
		const auto* pNS = dynamic_cast<const NameSpace*>(NameSpace::root()->lookupMember(ns));
		assertTrue (pNS != nullptr);
		const auto* pNode = dynamic_cast<const Struct*>(pNS->lookup("Node"));
		assertTrue (pNode != nullptr);
		const auto* pCtor = dynamic_cast<const Function*>(pNS->lookup("Node::Node"));
		assertTrue (pCtor != nullptr);
		assertTrue (pCtor->isConstructor());
		assertEqual (firstParameterCount, pCtor->countParameters());
		assertTrue ((pCtor->flags() & Function::FN_INLINE) != 0);
		assertTrue (pNode->lookup("Node") == pNode);
		const auto* pChild = dynamic_cast<const Struct*>(pNode->lookupMember("Child"));
		assertTrue (pChild != nullptr);
		assertTrue (pNode->lookup("Node::Child") == pChild);
		assertTrue (pChild->lookup("Node") == pNode);
		assertTrue (pChild->lookup("Child::Node") == nullptr);
	};
	check("DefaultCtorFirst", 0);
	check("IntCtorFirst", 1);
}


void CppParserTest::testLookupQualifiedName()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace FunctionFirst {
	void Config();
	struct Config { enum Mode { On }; };
}
namespace TypeFirst {
	struct Config { enum Mode { On }; };
	void Config();
}
)", st);

	const auto check = [this](const std::string& ns, Symbol::Kind firstKind)
	{
		const auto* pNS = dynamic_cast<const NameSpace*>(NameSpace::root()->lookupMember(ns));
		assertTrue (pNS != nullptr);
		const auto* pFirst = pNS->lookup("Config");
		assertTrue (pFirst != nullptr);
		assertTrue (pFirst->kind() == firstKind);
		const auto* pMode = pNS->lookup("Config::Mode");
		assertTrue (pMode != nullptr);
		assertTrue (pMode->kind() == Symbol::SYM_ENUM);
		assertTrue (pMode->fullName() == ns + "::Config::Mode");
	};
	check("TypeFirst", Symbol::SYM_STRUCT);
	check("FunctionFirst", Symbol::SYM_FUNCTION);
}


void CppParserTest::testLookupQualifiedNameShadowing()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace ClassFirst {
	struct Config { enum Mode { On }; };
	void Config();
	namespace Inner { struct Config {}; }
}
)", st);

	const auto* pInner = dynamic_cast<const NameSpace*>(NameSpace::root()->lookup("ClassFirst::Inner"));
	assertTrue (pInner != nullptr);
	assertTrue (pInner->nameSpace()->lookup("Config::Mode") != nullptr);
	if (const auto* pMode = pInner->lookup("Config::Mode"); pMode != nullptr)
		failmsg("unexpected enclosing symbol " + pMode->fullName());
}


void CppParserTest::testParseOutOfClassDefinition()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace OutOfClassByCount {
	class Widget { public: void set(); void set(int a); void set(int a, int b); };
	inline void Widget::set(int a, int b) {}
}
namespace OutOfClassByType {
	class Widget { public: void put(int i); void put(const std::string& s); };
	inline void Widget::put(const std::string& s) {}
}
namespace OutOfClassConst {
	class Widget { public: int get(); int get() const; };
	inline int Widget::get() const { return 0; }
}
namespace OutOfClassConstructor {
	class Node { public: Node(); Node(int value); };
	inline Node::Node(int value) {}
}
namespace OutOfClassDefaultArgument {
	class Widget { public: void scale(double, int = 1); void scale(int, int = 1); };
	inline void Widget::scale(double factor, int steps) {}
}
namespace OutOfClassQualifiedType {
	class Widget { public: using Ptr = int*; void take(Ptr p); void take(const std::string& s); };
	inline void Widget::take(Widget::Ptr p) {}
}
namespace OutOfClassNoMatch {
	class Widget { public: void set(); void set(int a); void set(long a); };
	inline void Widget::set(double d) {}
	inline void Widget::set(int a, int b, int c) {}
}
namespace OutOfClassTryBlock {
	class Node { public: Node(); Node(int value); private: int _v; };
	inline Node::Node(int value) try : _v(value) {} catch (...) {}
}
namespace OutOfClassByValueConst {
	class Widget { public: void put(int i); void put(long l); };
	inline void Widget::put(const long v) {}
}
namespace OutOfClassConstPointer {
	class Widget { public: void put(char* p); void put(long l); };
	inline void Widget::put(char* const p) {}
}
namespace OutOfClassUnnamedClassType {
	struct Payload {};
	class Widget { public: void take(const Payload value); void take(long value); };
	inline void Widget::take(const Payload) {}
}
namespace OutOfClassAmbiguousUnqualified {
	namespace A { struct string {}; }
	namespace B { struct string {}; }
	class Widget { public: void take(A::string s); void take(B::string s); };
	inline void Widget::take(C::string s) {}
}
namespace OutOfClassOperator {
	class Widget { public: bool operator == (int i) const; bool operator == (const std::string& s) const; };
	inline bool Widget::operator == (const std::string& s) const { return true; }
}
namespace OutOfClassDefaulted {
	class Node { public: Node(); Node(int value); Node(const Node& other) = default; };
	inline Node::Node() = default;
}
namespace OutOfClassFreeFunction { void f(); void f(int); }
inline void OutOfClassFreeFunction::f(int x) {}
namespace OutOfClassTemplateMember {
	template <typename T> class Holder { public: void set(); void set(const T& value); static const int VALUE; };
	template <typename T> inline void Holder<T>::set(const T& value) {}
	template <typename T> const int Holder<T>::VALUE = 1;
}
namespace OutOfClassQualifiedTemplateMember {
	template <typename T> class Holder { public: void set(); void set(int value); };
}
template <typename T> inline void OutOfClassQualifiedTemplateMember::Holder<T>::set(int value) {}
namespace OutOfClassCallOperator {
	class Hash { public: int operator () (int key) const; int operator () (long key) const; };
	inline int Hash::operator () (long key) const { return 0; }
}
namespace OutOfClassSpecialization {
	template <typename T> class Holder { public: void clear(); void set(const T& v); };
	template <> inline void Holder<int>::clear() {}
	template <typename T> class Box { public: void put(T v); };
	template <typename T> class Box<T*> { public: void put(T* v); };
	template <typename T> inline void Box<T*>::put(T* v) {}
}
namespace OutOfClassAttribute {
	class Widget { public: void put(long a); void put(int a); };
	inline void Widget::put([[maybe_unused]] long a) {}
}
namespace OutOfClassTemplateArgumentPointer {
	class Widget { public: void put(std::vector<int*> v); void put(int a); };
	inline void Widget::put(const std::vector<int*> v) {}
}
namespace OutOfClassConstrainedMemberTemplate {
	template <typename T> class Holder { public: Holder(); template <typename U> requires (sizeof(U) > 1) Holder(const U& value); };
	template <typename T> template <typename U> requires (sizeof(U) > 1) inline Holder<T>::Holder(const U& value) {}
}
)", st);

	// Checks that exactly the overloads selected by isDefined are inline.
	const auto checkInline = [this](const std::string& scope, const std::string& name, std::size_t overloadCount,
		const auto& isDefined)
	{
		const auto* pScope = dynamic_cast<const NameSpace*>(NameSpace::root()->lookup(scope));
		assertTrue (pScope != nullptr);
		std::size_t count = 0;
		for (const auto& [symbolName, pSymbol]: *pScope)
		{
			if (symbolName != name || pSymbol->kind() != Symbol::SYM_FUNCTION) continue;
			const auto& func = static_cast<const Function&>(*pSymbol);
			if (((func.flags() & Function::FN_INLINE) != 0) != isDefined(func))
				failmsg("unexpected inline flag of " + scope + "::" + func.signature());
			++count;
		}
		assertEqual (overloadCount, count);
	};
	const auto parameterCount = [](int n)
	{
		return [n](const Function& func) { return func.countParameters() == n; };
	};
	const auto firstParameterType = [](const std::string& type)
	{
		return [type](const Function& func)
		{
			return func.countParameters() > 0 && (*func.begin())->declType() == type;
		};
	};

	checkInline("OutOfClassByCount::Widget", "set", 3, parameterCount(2));
	checkInline("OutOfClassByType::Widget", "put", 2, firstParameterType("std::string"));
	checkInline("OutOfClassConst::Widget", "get", 2, [](const Function& func) { return func.isConst(); });
	checkInline("OutOfClassConstructor::Node", "Node", 2, parameterCount(1));
	checkInline("OutOfClassDefaultArgument::Widget", "scale", 2, firstParameterType("double"));
	checkInline("OutOfClassQualifiedType::Widget", "take", 2, firstParameterType("Ptr"));
	checkInline("OutOfClassNoMatch::Widget", "set", 3, [](const Function&) { return false; });
	checkInline("OutOfClassTryBlock::Node", "Node", 2, parameterCount(1));
	checkInline("OutOfClassByValueConst::Widget", "put", 2, firstParameterType("long"));
	checkInline("OutOfClassConstPointer::Widget", "put", 2,
		[](const Function& func) { return (*func.begin())->isPointer(); });
	checkInline("OutOfClassUnnamedClassType::Widget", "take", 2, firstParameterType("Payload"));
	checkInline("OutOfClassAmbiguousUnqualified::Widget", "take", 2, [](const Function&) { return false; });
	checkInline("OutOfClassOperator::Widget", "operator ==", 2, firstParameterType("std::string"));
	checkInline("OutOfClassDefaulted::Node", "Node", 3, parameterCount(0));
	checkInline("OutOfClassFreeFunction", "f", 2, parameterCount(1));
	checkInline("OutOfClassTemplateMember::Holder", "set", 2, parameterCount(1));
	const auto* pTemplateScope = dynamic_cast<const NameSpace*>(NameSpace::root()->lookup("OutOfClassTemplateMember"));
	assertTrue (pTemplateScope != nullptr);
	assertEqual (1, std::ranges::distance(*pTemplateScope));
	checkInline("OutOfClassQualifiedTemplateMember::Holder", "set", 2, parameterCount(1));
	checkInline("OutOfClassCallOperator::Hash", "operator ()", 2, firstParameterType("long"));
	checkInline("OutOfClassCallOperator", "operator ()", 0, [](const Function&) { return false; });
	checkInline("OutOfClassSpecialization::Holder", "clear", 1, [](const Function&) { return false; });
	checkInline("OutOfClassSpecialization::Box", "put", 1, [](const Function&) { return false; });
	checkInline("OutOfClassAttribute::Widget", "put", 2, firstParameterType("long"));
	checkInline("OutOfClassTemplateArgumentPointer::Widget", "put", 2,
		[](const Function& func) { return (*func.begin())->declType() != "int"; });
	checkInline("OutOfClassConstrainedMemberTemplate::Holder", "Holder", 2, parameterCount(1));
}


void CppParserTest::testInheritedMethods()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace InheritedOrder {
class Base { public: void get(); void base(); private: void hidden(); };
class Mid: public Base { public: void get(); };
class Other { public: void other(); };
class Leaf: public Mid, public Other { };
class Left: public Base { };
class Right: public Base { };
class Bottom: public Left, public Right { };
class Second { public: void get(); };
class Wide: public Left, public Second { };
}
)", st);
	Utility::fixup(st);

	const auto inheritedMethods = [this](const std::string& className)
	{
		const auto* pClass = dynamic_cast<const Struct*>(NameSpace::root()->lookup("InheritedOrder::" + className));
		assertTrue (pClass != nullptr);
		Struct::Functions functions;
		pClass->inheritedMethods(functions);
		return functions;
	};
	const auto named = [](const std::string& name)
	{
		return [name](const Function* pFunc) { return pFunc->name() == name; };
	};

	const auto leafMethods = inheritedMethods("Leaf");
	const auto itGet = std::ranges::find_if(leafMethods, named("get"));
	assertTrue (itGet != leafMethods.end());
	assertTrue ((*itGet)->nameSpace()->name() == "Mid");
	assertTrue (std::ranges::any_of(leafMethods, named("other")));
	assertTrue (std::ranges::any_of(leafMethods, named("base")));
	assertTrue (std::ranges::none_of(leafMethods, named("hidden")));

	const auto bottomMethods = inheritedMethods("Bottom");
	assertEqual (1, std::ranges::count_if(bottomMethods, named("get")));
	assertEqual (1, std::ranges::count_if(bottomMethods, named("base")));

	// a direct base class comes before the bases of another direct base class
	const auto wideMethods = inheritedMethods("Wide");
	const auto itWideGet = std::ranges::find_if(wideMethods, named("get"));
	assertTrue (itWideGet != wideMethods.end());
	assertTrue ((*itWideGet)->nameSpace()->name() == "Second");
}


void CppParserTest::testParameterSignatureType()
{
	assertTrue (Parameter::signatureType("int a") == "int");
	assertTrue (Parameter::signatureType("int") == "int");
	assertTrue (Parameter::signatureType("unsigned int") == "unsigned int");
	assertTrue (Parameter::signatureType("const Foo") == "Foo");
	assertTrue (Parameter::signatureType("int steps = 1") == "int");
	assertTrue (Parameter::signatureType("const long v") == "long");
	assertTrue (Parameter::signatureType("const std::string & s") == "const std::string &");
	assertTrue (Parameter::signatureType("char * const p") == "char *");
	assertTrue (Parameter::signatureType("const std::vector < int * > v") == "std::vector < int * >");
	assertTrue (Parameter::signatureType("[[maybe_unused]]long a") == "long");
	assertTrue (Parameter::signatureType("[[maybe_unused]] const Foo & f") == "const Foo &");
	assertTrue (Parameter::signatureType("const Poco::Net::Socket & s", true) == "const Socket &");
	assertTrue (Parameter::signatureType("Widget::Ptr p", true) == "Ptr");
	assertTrue (Parameter::signatureType("int a[4]") == "int[4]");
	assertTrue (Parameter::signatureType("int[4]") == "int[4]");
	assertTrue (Parameter::signatureType("const unsigned char block[64]") == "const unsigned char[64]");
	assertTrue (Parameter::signatureType("const char * const names[]") == "const char * const[]");
	assertTrue (Parameter::signatureType("void (* cb)(int)") == "void (*)(int)");
	assertTrue (Parameter::signatureType("void (*)(int)") == "void (*)(int)");
	assertTrue (Parameter::signatureType("void (Base::* method)(const int &)") == "void (Base::*)(const int &)");
	assertTrue (Parameter::signatureType("int (& arr)[3]") == "int (&)[3]");
	assertTrue (Parameter::signatureType("bool (C::* matcher)(const int &)const") == "bool (C::*)(const int &)const");
	assertTrue (Parameter::signatureType("void (C::* m)()const &") == "void (C::*)()const &");
	assertTrue (Parameter::signatureType("decltype (sizeof (int))size_2") == "decltype (sizeof (int))");
}


void CppParserTest::testParseUnnamedParameters()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace UnnamedParameters {
void f(int, const Foo, unsigned int, std::string);
void g(const char* format, ...);
template <typename... Args> void h(Args...);
void k(bool (Foo::* matcher)(int) const);
}
)", st);

	const auto signature = [this](const std::string& name)
	{
		const auto* pFunc = dynamic_cast<const Function*>(NameSpace::root()->lookup("UnnamedParameters::" + name));
		assertTrue (pFunc != nullptr);
		return pFunc->signature();
	};
	assertEqual ("void f(int, Foo, unsigned int, std::string)", signature("f"));
	assertEqual ("void g(const char *, ...)", signature("g"));
	assertEqual ("template < typename ... Args > void h(Args ...)", signature("h"));

	const auto* pVariadic = dynamic_cast<const Function*>(NameSpace::root()->lookup("UnnamedParameters::g"));
	assertTrue (pVariadic != nullptr);
	assertEqual ("...", (*(pVariadic->begin() + 1))->declaration());

	const auto* pMemberPointer = dynamic_cast<const Function*>(NameSpace::root()->lookup("UnnamedParameters::k"));
	assertTrue (pMemberPointer != nullptr);
	assertEqual ("bool (Foo::* matcher)(int)const", (*pMemberPointer->begin())->declaration());
	assertEqual ("void k(bool (Foo::*)(int)const)", signature("k"));
}


void CppParserTest::testOverriddenDeclaratorParameters()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace Declarators {
class Base
{
public:
	virtual void array(int a[4]);
	virtual void callback(void (*cb)(int));
	virtual void block(const unsigned char block[64]);
};
class Derived: public Base
{
public:
	void array(int values[4]) override;
	void callback(void (*fn)(int)) override;
	void block(unsigned char block[64]);
};
}
)", st);
	Utility::fixup(st);

	const auto overridden = [this](const std::string& name)
	{
		const auto* pFunc = dynamic_cast<const Function*>(NameSpace::root()->lookup("Declarators::Derived::" + name));
		assertTrue (pFunc != nullptr);
		return pFunc->getOverridden();
	};
	assertTrue (overridden("array") != nullptr);
	assertTrue (overridden("callback") != nullptr);
	assertTrue (overridden("block") == nullptr);
}


void CppParserTest::testParseConcept()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
concept Integral = std::is_integral_v<T>;
	/// Integral documentation.

template <typename T>
concept Wide = sizeof(T) > 4;
)", st);

	const auto itIntegral = st.find("Integral");
	assertTrue (itIntegral != st.end());
	assertTrue (itIntegral->second->kind() == Symbol::SYM_CONCEPT);
	const auto* pIntegral = dynamic_cast<const Decl*>(itIntegral->second);
	assertTrue (pIntegral != nullptr);
	assertTrue (pIntegral->declaration().find("concept Integral") != std::string::npos);
	assertTrue (pIntegral->declaration().find("is_integral_v") != std::string::npos);
	assertTrue (pIntegral->getDocumentation().find("Integral documentation.") != std::string::npos);

	const auto itWide = st.find("Wide");
	assertTrue (itWide != st.end());
	assertTrue (itWide->second->kind() == Symbol::SYM_CONCEPT);
}


void CppParserTest::testParseConceptRequiresExpression()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
concept HasSize = requires (const T& t)
{
	{ t.size() } -> std::convertible_to<std::size_t>;
	t.empty();
};
	/// HasSize documentation.
)", st);

	const auto it = st.find("HasSize");
	assertTrue (it != st.end());
	assertTrue (it->second->kind() == Symbol::SYM_CONCEPT);
	const auto* pConcept = dynamic_cast<const Decl*>(it->second);
	assertTrue (pConcept != nullptr);
	const std::string& decl = pConcept->declaration();
	assertTrue (decl.find("convertible_to") != std::string::npos);
	assertTrue (decl.find("empty") != std::string::npos);
	assertTrue (decl.back() == '}');
	assertTrue (pConcept->getDocumentation().find("HasSize documentation.") != std::string::npos);
}


void CppParserTest::testParseConceptConjunction()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
concept SizedIntegral = Integral<T> && (HasSize<T> || std::is_enum_v<T>);
)", st);

	const auto it = st.find("SizedIntegral");
	assertTrue (it != st.end());
	assertTrue (it->second->kind() == Symbol::SYM_CONCEPT);
	const auto* pConcept = dynamic_cast<const Decl*>(it->second);
	assertTrue (pConcept != nullptr);
	assertTrue (pConcept->declaration().find("is_enum_v") != std::string::npos);
}


void CppParserTest::testParseFunctionTrailingRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
T twice(T v) requires Integral<T>;
)", st);

	const auto it = st.find("twice");
	assertTrue (it != st.end());
	const auto* pFunc = dynamic_cast<const Function*>(it->second);
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->countParameters() == 1);
	assertTrue (pFunc->getRequiresClause() == "requires Integral < T >");
}


void CppParserTest::testParseFunctionTemplateHeadRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires Integral<T>
T half(T v);

template <typename T> requires requires (const T& t) { t.size(); }
std::size_t count(const T& t);
)", st);

	assertTrue (st.find("requires") == st.end());

	const auto itHalf = st.find("half");
	assertTrue (itHalf != st.end());
	const auto* pHalf = dynamic_cast<const Function*>(itHalf->second);
	assertTrue (pHalf != nullptr);
	assertTrue (pHalf->declaration().find("requires Integral") != std::string::npos);
	assertTrue (pHalf->countParameters() == 1);
	assertTrue (pHalf->getReturnParameter() == "T");

	const auto itCount = st.find("count");
	assertTrue (itCount != st.end());
	const auto* pCount = dynamic_cast<const Function*>(itCount->second);
	assertTrue (pCount != nullptr);
	assertTrue (pCount->declaration().find("requires requires") != std::string::npos);
	assertTrue (pCount->countParameters() == 1);
}


void CppParserTest::testParseFunctionBothRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires Integral<T>
T both(T v) requires HasSize<T>;
)", st);

	const auto it = st.find("both");
	assertTrue (it != st.end());
	const auto* pFunc = dynamic_cast<const Function*>(it->second);
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->countParameters() == 1);
}


void CppParserTest::testParseParenthesizedRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires (!std::is_pointer_v<T>)
void store(T v);

template <typename T>
void keep(T v) requires (!std::is_pointer_v<T> && sizeof(T) > 1);
)", st);

	assertTrue (st.find("requires") == st.end());

	const auto itStore = st.find("store");
	assertTrue (itStore != st.end());
	const auto* pStore = dynamic_cast<const Function*>(itStore->second);
	assertTrue (pStore != nullptr);
	assertTrue (pStore->declaration().find("is_pointer_v") != std::string::npos);
	assertTrue (pStore->countParameters() == 1);

	const auto itKeep = st.find("keep");
	assertTrue (itKeep != st.end());
	assertTrue (dynamic_cast<const Function*>(itKeep->second) != nullptr);
}


void CppParserTest::testParseSpecifierAfterRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class Holder
{
public:
	template <typename T> requires (sizeof(T) > 1)
	explicit Holder(const T& value);

	template <typename T> requires (sizeof(T) > 1)
	static int size(const T& value);
};
)", st);

	const auto* pHolder = dynamic_cast<const Struct*>(st.lower_bound("Holder")->second);
	assertTrue (pHolder != nullptr);

	int functions = 0;
	for (const auto& [name, pSymbol]: *pHolder)
	{
		const auto* pFunc = dynamic_cast<const Function*>(pSymbol);
		if (pFunc == nullptr) continue;
		++functions;
		assertTrue ((pFunc->flags() & (pFunc->isConstructor() ? Function::FN_EXPLICIT : Function::FN_STATIC)) != 0);
		assertTrue (pFunc->declaration().find(pFunc->isConstructor() ? "> 1) explicit Holder" : "> 1) static int size") != std::string::npos);
	}
	assertEqual (2, functions);
}


void CppParserTest::testParseRequiresConjunction()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
T sum(T a, T b) requires Integral<T> && HasSize<T>;

template <typename T> requires std::is_integral<T>::value || std::is_same_v<T, std::vector<int>>
T pick(T v);

template <typename T> requires true
T always(T v) requires (Integral<T>) && false;

template <typename T> requires (Integral<T>) && false
T never(T v) requires true;

template <typename T> requires std::is_integral<T>::type::value && Outer<int>::Inner<T>::value
T nested(T v) requires std::is_integral<T>::type::value && Outer<int>::Inner<T>::value;
)", st);

	assertTrue (st.find("requires") == st.end());

	const auto itAlways = st.find("always");
	assertTrue (itAlways != st.end());
	const auto* pAlways = dynamic_cast<const Function*>(itAlways->second);
	assertTrue (pAlways != nullptr);
	assertTrue (pAlways->declaration().find("requires true") != std::string::npos);
	assertTrue (pAlways->countParameters() == 1);

	const auto itNever = st.find("never");
	assertTrue (itNever != st.end());
	const auto* pNever = dynamic_cast<const Function*>(itNever->second);
	assertTrue (pNever != nullptr);
	assertTrue (pNever->declaration().find("&& false") != std::string::npos);
	assertTrue (pNever->countParameters() == 1);

	const auto itNested = st.find("nested");
	assertTrue (itNested != st.end());
	const auto* pNested = dynamic_cast<const Function*>(itNested->second);
	assertTrue (pNested != nullptr);
	assertTrue (pNested->declaration().find(">::type::value &&") != std::string::npos);
	assertTrue (pNested->declaration().find(">::Inner") != std::string::npos);
	assertTrue (pNested->countParameters() == 1);

	const auto itSum = st.find("sum");
	assertTrue (itSum != st.end());
	const auto* pSum = dynamic_cast<const Function*>(itSum->second);
	assertTrue (pSum != nullptr);
	assertTrue (pSum->countParameters() == 2);

	const auto itPick = st.find("pick");
	assertTrue (itPick != st.end());
	const auto* pPick = dynamic_cast<const Function*>(itPick->second);
	assertTrue (pPick != nullptr);
	assertTrue (pPick->declaration().find(">::value ||") != std::string::npos);
	assertTrue (pPick->countParameters() == 1);
}


void CppParserTest::testParseClassTemplateRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires Integral<T>
class Counter
	/// Counter documentation.
{
public:
	explicit Counter(T start);
	T count() const;
};
)", st);

	// The class and its constructor have the same name; the class is declared first.
	const auto it = st.lower_bound("Counter");
	assertTrue (it != st.end());
	const auto* pClass = dynamic_cast<const Struct*>(it->second);
	assertTrue (pClass != nullptr);
	assertTrue (pClass->declaration().find("requires Integral") != std::string::npos);
	assertTrue (pClass->getDocumentation().find("Counter documentation.") != std::string::npos);
	assertTrue (pClass->lookup("count") != nullptr);
}


void CppParserTest::testParseMemberTemplateRequires()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class Holder
{
public:
	template <typename T>
	void set(T&& v) requires (!std::is_pointer_v<std::remove_cvref_t<T>>);
	int size() const;
};
)", st);

	const auto it = st.find("Holder");
	assertTrue (it != st.end());
	const auto* pClass = dynamic_cast<const Struct*>(it->second);
	assertTrue (pClass != nullptr);
	assertTrue (dynamic_cast<const Function*>(pClass->lookup("set")) != nullptr);
	assertTrue (dynamic_cast<const Function*>(pClass->lookup("size")) != nullptr);
}


void CppParserTest::testParseMemberRequiresQualifiers()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
class Box
{
public:
	Box(const Box& other) requires std::copyable<T> = default;
	T value() const requires Integral<T>;
	void swap(Box& other) noexcept requires std::swappable<T>;
	void clear() requires HasSize<T> { }
	int plain() const;
};
)", st);

	// The class and its constructor have the same name; the class is declared first.
	const auto it = st.lower_bound("Box");
	assertTrue (it != st.end());
	const auto* pClass = dynamic_cast<const Struct*>(it->second);
	assertTrue (pClass != nullptr);

	bool foundCopy = false;
	for (const auto& [name, pSym]: *pClass)
	{
		const auto* pFunc = dynamic_cast<const Function*>(pSym);
		if (pFunc != nullptr && pFunc->isConstructor() && pFunc->isDefault())
			foundCopy = true;
	}
	assertTrue (foundCopy);

	const auto* pValue = dynamic_cast<const Function*>(pClass->lookup("value"));
	assertTrue (pValue != nullptr);
	assertTrue (pValue->isConst());

	const auto* pSwap = dynamic_cast<const Function*>(pClass->lookup("swap"));
	assertTrue (pSwap != nullptr);
	assertTrue (pSwap->flags() & Function::FN_NOEXCEPT);

	const auto* pClear = dynamic_cast<const Function*>(pClass->lookup("clear"));
	assertTrue (pClear != nullptr);
	assertTrue (pClear->flags() & Function::FN_INLINE);

	assertTrue (pClass->lookup("plain") != nullptr);
}


void CppParserTest::testParseConstrainedParameters()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <Integral T>
T half(T v);

void print(const Integral auto& v);
)", st);

	const auto itHalf = st.find("half");
	assertTrue (itHalf != st.end());
	assertTrue (dynamic_cast<const Function*>(itHalf->second) != nullptr);

	const auto itPrint = st.find("print");
	assertTrue (itPrint != st.end());
	assertTrue (dynamic_cast<const Function*>(itPrint->second) != nullptr);
}


void CppParserTest::testParseOperatorInConstraint()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename F>
concept HasCallOp = requires { &F::operator(); };

template <typename F>
concept Indexable = requires (F f) { f.operator[](0); };

template <typename F> requires requires { &F::operator(); }
void callIt(F f);

template <typename F> requires requires (F f) { f.operator bool(); }
void convertIt(F f);

template <typename T> requires Integral<T>
bool operator == (const T& a, const T& b);
)", st);

	assertTrue (st.find("operator ()") == st.end());
	assertTrue (st.find("operator []") == st.end());

	const auto itCallOp = st.find("HasCallOp");
	assertTrue (itCallOp != st.end());
	assertTrue (itCallOp->second->kind() == Symbol::SYM_CONCEPT);
	const auto itIndexable = st.find("Indexable");
	assertTrue (itIndexable != st.end());
	assertTrue (itIndexable->second->kind() == Symbol::SYM_CONCEPT);

	const auto itCallIt = st.find("callIt");
	assertTrue (itCallIt != st.end());
	assertTrue (dynamic_cast<const Function*>(itCallIt->second) != nullptr);
	const auto itConvertIt = st.find("convertIt");
	assertTrue (itConvertIt != st.end());
	assertTrue (dynamic_cast<const Function*>(itConvertIt->second) != nullptr);

	const auto itEqual = st.find("operator ==");
	assertTrue (itEqual != st.end());
	assertTrue (dynamic_cast<const Function*>(itEqual->second) != nullptr);
}


void CppParserTest::testParseRequiresTemplateArgumentComparison()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
void small(T v) requires std::bool_constant<(sizeof(T) > 1)>::value;

template <typename T> requires std::bool_constant<(sizeof(T) > sizeof(int))>::value
void large(T v);
)", st);

	assertTrue (st.find("sizeof") == st.end());

	const auto itSmall = st.find("small");
	assertTrue (itSmall != st.end());
	assertTrue (dynamic_cast<const Function*>(itSmall->second) != nullptr);

	const auto itLarge = st.find("large");
	assertTrue (itLarge != st.end());
	const auto* pLarge = dynamic_cast<const Function*>(itLarge->second);
	assertTrue (pLarge != nullptr);
	assertTrue (pLarge->countParameters() == 1);
}


void CppParserTest::testParseRequiresAlternativeTokens()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires Integral<T> and (sizeof(T) > 1)
void both(T v);

template <typename T>
void either(T v) requires (Integral<T>) or HasSize<T>;
)", st);

	assertTrue (st.find("and") == st.end());

	const auto itBoth = st.find("both");
	assertTrue (itBoth != st.end());
	const auto* pBoth = dynamic_cast<const Function*>(itBoth->second);
	assertTrue (pBoth != nullptr);
	assertTrue (pBoth->declaration().find(" and ") != std::string::npos);

	const auto itEither = st.find("either");
	assertTrue (itEither != st.end());
	assertTrue (dynamic_cast<const Function*>(itEither->second) != nullptr);
}


void CppParserTest::testParseRequiresTemplateDisambiguator()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires T::template Pred<int>::value && (sizeof(T) > 1)
void head(T v);

template <typename T>
void trailing(T v) requires T::template Pred<int>::value;
)", st);

	const auto itHead = st.find("head");
	assertTrue (itHead != st.end());
	const auto* pHead = dynamic_cast<const Function*>(itHead->second);
	assertTrue (pHead != nullptr);
	assertTrue (pHead->declaration().find("T::template Pred") != std::string::npos);

	const auto itTrailing = st.find("trailing");
	assertTrue (itTrailing != st.end());
	assertTrue (dynamic_cast<const Function*>(itTrailing->second) != nullptr);
}


void CppParserTest::testParseRequiresLiteral()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"code(
template <typename T> requires (sizeof(")") == sizeof(char[2]))
void quoted(T v);

template <typename T> requires (sizeof("\")") > 1 && ')' != '(')
void escaped(T v);
)code", st);

	assertTrue (st.find("sizeof") == st.end());

	const auto itQuoted = st.find("quoted");
	assertTrue (itQuoted != st.end());
	assertTrue (dynamic_cast<const Function*>(itQuoted->second) != nullptr);

	const auto itEscaped = st.find("escaped");
	assertTrue (itEscaped != st.end());
	assertTrue (dynamic_cast<const Function*>(itEscaped->second) != nullptr);
}


void CppParserTest::testParseRequiresExpressionOutsideConcept()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
inline constexpr bool hasX = requires { typename T::x; };

template <typename T>
inline constexpr bool hasF = requires (T t) { t.f(); };

static const int SHIFTED = (1 << 3);

template <typename T>
struct Checked
{
	static_assert(requires (T t) { t.f(); }, "needs f");
	static constexpr bool hasG = requires (T t) { t.f(); t.g(); };
	int afterChecks();
};
)", st);

	for (const auto* pName: {"hasX", "hasF", "SHIFTED", "hasG"})
	{
		const auto it = st.find(pName);
		assertTrue (it != st.end());
		assertTrue (it->second->kind() == Symbol::SYM_VARIABLE);
	}
	assertTrue (st.find("afterChecks") != st.end());
}


void CppParserTest::testParseConstrainedMembers()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
class Holder
{
public:
	explicit Holder(T v) requires Integral<T>: _v(v), _w(0) { }
	~Holder() requires std::is_trivially_destructible_v<T> = default;
	~Holder() requires (!std::is_trivially_destructible_v<T>);
	T get() const;
	int afterHolder();

private:
	T _v;
	int _w;
};

template <typename T> requires Integral<T>
T Holder<T>::get() const
{
	return _v;
}

template <typename T> requires Integral<T>
struct Pair
{
	T first;
	T second;
};

template <typename T> requires Integral<T>
union Either
{
	T value;
	char bytes[4];
};
)", st);

	// The class and its constructor have the same name; the class is declared first.
	const auto itHolder = st.lower_bound("Holder");
	assertTrue (itHolder != st.end());
	const auto* pHolder = dynamic_cast<const Struct*>(itHolder->second);
	assertTrue (pHolder != nullptr);
	int destructors = 0;
	bool foundConstructor = false;
	for (const auto& [name, pSym]: *pHolder)
	{
		const auto* pFunc = dynamic_cast<const Function*>(pSym);
		if (pFunc != nullptr && pFunc->isDestructor())
			++destructors;
		if (pFunc != nullptr && pFunc->isConstructor() && pFunc->countParameters() == 1)
			foundConstructor = true;
	}
	assertTrue (destructors == 2);
	assertTrue (foundConstructor);
	assertTrue (pHolder->lookup("afterHolder") != nullptr);

	const auto itPair = st.find("Pair");
	assertTrue (itPair != st.end());
	assertTrue (dynamic_cast<const Struct*>(itPair->second) != nullptr);
	const auto itEither = st.find("Either");
	assertTrue (itEither != st.end());
	assertTrue (dynamic_cast<const Struct*>(itEither->second) != nullptr);
}


void CppParserTest::testParseConceptForms()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename... Ts>
concept AllIntegral = (Integral<Ts> && ...);

template <typename T>
concept Deep = requires (T t)
{
	requires Integral<T>;
	requires requires (T x) { x.inner(); };
	{ t.f() } noexcept -> std::same_as<int>;
	typename T::value_type;
} && std::copyable<T>;
	/// Deep documentation.
)", st);

	const auto itAll = st.find("AllIntegral");
	assertTrue (itAll != st.end());
	assertTrue (itAll->second->kind() == Symbol::SYM_CONCEPT);

	const auto itDeep = st.find("Deep");
	assertTrue (itDeep != st.end());
	assertTrue (itDeep->second->kind() == Symbol::SYM_CONCEPT);
	const auto* pDeep = dynamic_cast<const Decl*>(itDeep->second);
	assertTrue (pDeep != nullptr);
	assertTrue (pDeep->declaration().find("copyable") != std::string::npos);
	assertTrue (pDeep->getDocumentation().find("Deep documentation.") != std::string::npos);
}


void CppParserTest::testParseRequiresSyntaxErrors()
{
	parseExpectingSyntaxError("template <typename T> requires");
	parseExpectingSyntaxError("template <typename T> requires Integral<T> &&");
	parseExpectingSyntaxError("template <typename T> void f(T v) requires 42;");
	parseExpectingSyntaxError("template <typename T> requires requires (T t) void f(T v);");
	parseExpectingSyntaxError("template <typename T> concept = true;");
	parseExpectingSyntaxError("template <typename T> concept");
	parseExpectingSyntaxError("template <typename T> concept Open = true");
}


void CppParserTest::testParseVariableInitializer()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
static constexpr bool A2 = sizeof(long) > 4;
inline const int VALUE = compute(*DEFAULT_PTR);
static const std::size_t N = sizeof(T) * N_ELEMENTS;
)", st);

	const auto itA2 = st.find("A2");
	assertTrue (itA2 != st.end());
	const auto* pA2 = dynamic_cast<const Variable*>(itA2->second);
	assertTrue (pA2 != nullptr);
	assertTrue (pA2->declaration().find("sizeof") != std::string::npos);
	assertTrue (pA2->declaration().find("> 4") != std::string::npos);

	const auto itValue = st.find("VALUE");
	assertTrue (itValue != st.end());
	assertTrue (itValue->second->kind() == Symbol::SYM_VARIABLE);
	assertTrue (st.find("DEFAULT_PTR") == st.end());

	const auto itN = st.find("N");
	assertTrue (itN != st.end());
	const auto* pN = dynamic_cast<const Variable*>(itN->second);
	assertTrue (pN != nullptr);
	assertTrue (pN->declType() == "std::size_t");
	assertTrue (!pN->isPointer());
}


void CppParserTest::testParseFunctionTemplateReturnType()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T, bool B = (sizeof(T) > 4)>
T pick(T v);

template <typename T, bool B = requires (T t) { { t.f() } -> std::same_as<int>; }>
void probe(T v);
)", st);

	const auto itPick = st.find("pick");
	assertTrue (itPick != st.end());
	const auto* pPick = dynamic_cast<const Function*>(itPick->second);
	assertTrue (pPick != nullptr);
	assertTrue (pPick->getReturnParameter() == "T");

	const auto itProbe = st.find("probe");
	assertTrue (itProbe != st.end());
	const auto* pProbe = dynamic_cast<const Function*>(itProbe->second);
	assertTrue (pProbe != nullptr);
	assertTrue (pProbe->getReturnParameter() == "void");
}


void CppParserTest::testParseTrailingRequiresOverloads()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
class Chooser
{
public:
	void f(T v) requires A<T>;
	void f(T v) requires B<T>;
};
)", st);

	const auto it = st.find("Chooser");
	assertTrue (it != st.end());
	const auto* pClass = dynamic_cast<const Struct*>(it->second);
	assertTrue (pClass != nullptr);
	std::vector<std::string> clauses;
	for (const auto& [name, pSym]: *pClass)
	{
		const auto* pFunc = dynamic_cast<const Function*>(pSym);
		if (pFunc != nullptr && name == "f")
			clauses.push_back(pFunc->getRequiresClause());
	}
	assertTrue (clauses.size() == 2);
	assertTrue (clauses[0].find("A") != std::string::npos);
	assertTrue (clauses[1].find("B") != std::string::npos);
}


void CppParserTest::testParseRequiresDecltype()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires decltype(T{})::value
void dt(T v);
)", st);

	const auto it = st.find("dt");
	assertTrue (it != st.end());
	const auto* pFunc = dynamic_cast<const Function*>(it->second);
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->getReturnParameter() == "void");
}


void CppParserTest::testParseDecltypeType()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class Keys
{
public:
	[[nodiscard]] static decltype(auto) keyOf(int name) noexcept { return name; }
	decltype(auto) first() const;
	static decltype(sizeof(int)) size(int a, int b);
	static constexpr decltype(0) decltypeLimit = 4;
	operator decltype(0)() const;
};

decltype(auto) forward(int& v);
inline decltype(0 + 1) sum(int a, int b) { return a + b; }
decltype(0 != 1) differs(int a);
std::vector<decltype(0)> list();
inline constexpr decltype(0) decltypeCount = 2;

struct Fwd
{
	template <typename T> decltype(&T::operator ()) callOp();
};
)", st);

	const auto findFunc = [this, &st](const std::string& fullName) -> const Function*
	{
		const auto [it, end] = st.equal_range(fullName.substr(fullName.rfind(':') + 1));
		const auto itFunc = std::ranges::find_if(it, end, [&fullName](const auto& entry) { return entry.second->fullName() == fullName; });
		assertTrue (itFunc != end);
		const auto* pFunc = dynamic_cast<const Function*>(itFunc->second);
		assertTrue (pFunc != nullptr);
		return pFunc;
	};

	const auto* pKeyOf = findFunc("Keys::keyOf");
	assertTrue (pKeyOf->getReturnParameter() == "decltype (auto)");
	assertTrue (pKeyOf->countParameters() == 1);
	assertTrue (pKeyOf->isStatic());
	assertTrue ((pKeyOf->flags() & Function::FN_INLINE) != 0);
	assertTrue ((pKeyOf->flags() & Function::FN_NOEXCEPT) != 0);
	assertTrue (pKeyOf->getAttributeList().find("nodiscard") != std::string::npos);
	assertTrue (pKeyOf->declaration().find("decltype (auto) keyOf") != std::string::npos);

	const auto* pFirst = findFunc("Keys::first");
	assertTrue (pFirst->getReturnParameter() == "decltype (auto)");
	assertTrue (pFirst->isConst());

	const auto* pSize = findFunc("Keys::size");
	assertTrue (pSize->getReturnParameter() == "decltype (sizeof (int))");
	assertTrue (pSize->countParameters() == 2);

	assertTrue (findFunc("forward")->getReturnParameter() == "decltype (auto)");
	const auto* pSum = findFunc("sum");
	assertTrue (pSum->getReturnParameter() == "decltype (0 + 1)");
	assertTrue (pSum->countParameters() == 2);
	assertTrue (findFunc("differs")->getReturnParameter() == "decltype (0 != 1)");
	assertTrue (findFunc("list")->getReturnParameter().find("decltype (0)") != std::string::npos);
	assertTrue (findFunc("Keys::operator decltype (0)")->isConst());

	for (const std::string fullName: {"Keys::decltypeLimit", "decltypeCount"})
	{
		const auto it = st.find(fullName.substr(fullName.rfind(':') + 1));
		assertTrue (it != st.end());
		const auto* pVar = dynamic_cast<const Variable*>(it->second);
		assertTrue (pVar != nullptr);
		assertTrue (pVar->fullName() == fullName);
		assertTrue (pVar->declaration().find("decltype (0) decltype") != std::string::npos);
	}
	assertTrue (!st.contains("decltype"));
	assertTrue (findFunc("Fwd::callOp")->countParameters() == 0);
	assertTrue (!st.contains("operator ()"));
}


void CppParserTest::testParseRequiresExpressionInTemplateArgument()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T> requires C<requires (T t) { t > 0; }>
void gt(T v);
)", st);

	const auto it = st.find("gt");
	assertTrue (it != st.end());
	const auto* pFunc = dynamic_cast<const Function*>(it->second);
	assertTrue (pFunc != nullptr);
	assertTrue (pFunc->countParameters() == 1);
}


void CppParserTest::testParseNestedGroupsInTemplateArguments()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
void fill(std::array<int, (N < 2 ? 1 : 2)> a, int b);
void g(std::vector<int> v = {1, 2}, int c);
std::array<int, (N < 2 ? 1 : 2)> make();
)", st);

	const auto itFill = st.find("fill");
	assertTrue (itFill != st.end());
	const auto* pFill = dynamic_cast<const Function*>(itFill->second);
	assertTrue (pFill != nullptr);
	assertTrue (pFill->countParameters() == 2);

	const auto itG = st.find("g");
	assertTrue (itG != st.end());
	const auto* pG = dynamic_cast<const Function*>(itG->second);
	assertTrue (pG != nullptr);
	assertTrue (pG->countParameters() == 2);

	const auto itMake = st.find("make");
	assertTrue (itMake != st.end());
	const auto* pMake = dynamic_cast<const Function*>(itMake->second);
	assertTrue (pMake != nullptr);
	assertTrue (pMake->countParameters() == 0);
}


void CppParserTest::testParseQualifiedBaseClass()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class D: public Outer<int>::Inner
{
};

class E: public ns::Base<int>
{
};
)", st);

	const auto itD = st.find("D");
	assertTrue (itD != st.end());
	const auto* pD = dynamic_cast<const Struct*>(itD->second);
	assertTrue (pD != nullptr);
	assertTrue (pD->baseEnd() - pD->baseBegin() == 1);
	assertTrue (pD->baseBegin()->name.find("Inner") != std::string::npos);

	const auto itE = st.find("E");
	assertTrue (itE != st.end());
	const auto* pE = dynamic_cast<const Struct*>(itE->second);
	assertTrue (pE != nullptr);
	assertTrue (pE->baseEnd() - pE->baseBegin() == 1);
	assertTrue (pE->baseBegin()->name == "ns::Base < int >");

	NameSpace::SymbolTable st2;
	parseFollowedByPlainDeclarations(R"(
struct G: ::ns::Base<int>
{
};

struct H: public decltype(makeBase())
{
};
)", st2);

	const auto itG = st2.find("G");
	assertTrue (itG != st2.end());
	const auto* pG = dynamic_cast<const Struct*>(itG->second);
	assertTrue (pG != nullptr);
	assertTrue (pG->baseEnd() - pG->baseBegin() == 1);
	assertTrue (pG->baseBegin()->name == "::ns::Base < int >");

	const auto itH = st2.find("H");
	assertTrue (itH != st2.end());
	const auto* pH = dynamic_cast<const Struct*>(itH->second);
	assertTrue (pH != nullptr);
	assertTrue (pH->baseEnd() - pH->baseBegin() == 1);
	assertTrue (pH->baseBegin()->name.find("makeBase") != std::string::npos);
}


void CppParserTest::testParseFreeFunctionAttributes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
namespace Poco::Impl {
[[noreturn]] void Foundation_API throwAnyCastError(const char* function, const std::type_info* pHeld, const std::type_info& requested);
[[nodiscard]] bool Foundation_API isJSONString(const Var& any);
[[nodiscard]] bool isEmpty(const Var& any);
[[nodiscard]] [[deprecated("use isEmpty")]] bool empty(const Var& any);
[[nodiscard, gnu::pure]] int combined(int x);
[[nodiscard]] inline int inlined(int x)
{
	return x;
}
[[nodiscard]] constexpr int doubled(int x)
{
	return 2*x;
}
[[maybe_unused]] inline constexpr int limit = 8;

class Holder
{
public:
	[[nodiscard]] [[deprecated]] int held() const;
};
}

[[nodiscard]] int globalFunc(int x)
{
	return x;
}
)", st);

	const auto findFunc = [this, &st](const std::string& name) -> const Function*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pFunc = dynamic_cast<const Function*>(it->second);
		assertTrue (pFunc != nullptr);
		return pFunc;
	};

	const auto* pThrow = findFunc("throwAnyCastError");
	assertTrue (pThrow->fullName() == "Poco::Impl::throwAnyCastError");
	assertTrue (pThrow->getAttributeList() == "[[noreturn]]");
	assertTrue (pThrow->countParameters() == 3);

	const auto* pIsJSON = findFunc("isJSONString");
	assertTrue (pIsJSON->fullName() == "Poco::Impl::isJSONString");
	assertTrue (pIsJSON->getAttributeList() == "[[nodiscard]]");
	assertTrue (pIsJSON->countParameters() == 1);

	assertTrue (findFunc("isEmpty")->getAttributeList() == "[[nodiscard]]");
	assertTrue (findFunc("empty")->getAttributeList() == R"([[nodiscard]] [[deprecated ("use isEmpty")]])");
	assertTrue (findFunc("combined")->getAttributeList() == "[[nodiscard, gnu::pure]]");

	const auto* pInlined = findFunc("inlined");
	assertTrue (pInlined->getAttributeList() == "[[nodiscard]]");
	assertTrue ((pInlined->flags() & Function::FN_INLINE) != 0);

	const auto* pDoubled = findFunc("doubled");
	assertTrue (pDoubled->getAttributeList() == "[[nodiscard]]");
	assertTrue (pDoubled->countParameters() == 1);

	const auto itLimit = st.find("limit");
	assertTrue (itLimit != st.end());
	const auto* pLimit = dynamic_cast<const Variable*>(itLimit->second);
	assertTrue (pLimit != nullptr);
	assertTrue (pLimit->getAttributeList() == "[[maybe_unused]]");

	assertTrue (findFunc("held")->getAttributeList() == "[[nodiscard]] [[deprecated]]");

	const auto* pGlobal = findFunc("globalFunc");
	assertTrue (pGlobal->fullName() == "globalFunc");
	assertTrue (pGlobal->getAttributeList() == "[[nodiscard]]");
}


void CppParserTest::testParseFunctionTemplateAttributes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
namespace N {
template <typename T>
[[nodiscard]] T pickFirst(T a, T b);

template <typename T> requires Integral<T>
[[nodiscard]] constexpr T half(T v)
{
	return v / 2;
}
}
)", st);

	const auto itPick = st.find("pickFirst");
	assertTrue (itPick != st.end());
	const auto* pPick = dynamic_cast<const Function*>(itPick->second);
	assertTrue (pPick != nullptr);
	assertTrue (pPick->getAttributeList() == "[[nodiscard]]");
	assertTrue (pPick->getReturnParameter() == "T");
	assertTrue (pPick->countParameters() == 2);

	const auto itHalf = st.find("half");
	assertTrue (itHalf != st.end());
	const auto* pHalf = dynamic_cast<const Function*>(itHalf->second);
	assertTrue (pHalf != nullptr);
	assertTrue (pHalf->getAttributeList() == "[[nodiscard]]");
	assertTrue (pHalf->declaration().find("requires Integral") != std::string::npos);
	assertTrue (pHalf->countParameters() == 1);
}


void CppParserTest::testParseUnterminatedAttribute()
{
	parseExpectingSyntaxError("[[nodiscard int f();");
	parseExpectingSyntaxError("namespace N { [[nodiscard");
	parseExpectingSyntaxError("class [[deprecated C {};");
	parseExpectingSyntaxError("class __declspec C {};");
	parseExpectingSyntaxError("struct alignas S {};");
	parseExpectingSyntaxError("using L [[deprecated = int;");
	parseExpectingSyntaxError("enum class [[deprecated E { E1 };");
	parseExpectingSyntaxError("enum E { E1 [[deprecated, E2 };");
	parseExpectingSyntaxError("template <> struct H<int");
}


void CppParserTest::testParseClassHeadAttributes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class [[deprecated("x")]] C
{
public:
	int f() const;
};

struct [[nodiscard]] S final
{
};

struct alignas(64) A
{
	int x;
};

class [[deprecated("x")]] F;

class AfterForward
{
};

template <typename T>
struct H;

template <>
struct [[deprecated("x")]] H<int>
{
};

template <>
struct [[deprecated("x")]] H<long>;

class AfterSpecialization
{
};

class __attribute__((visibility("default"))) G
{
};

class __declspec(dllexport) D
{
};

class [[deprecated("x")]] __declspec(dllexport) DD
{
};

union [[deprecated("u")]] U
{
	int i;
	float r;
};
)", st);

	const auto findStruct = [this, &st](const std::string& name) -> const Struct*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pStruct = dynamic_cast<const Struct*>(it->second);
		assertTrue (pStruct != nullptr);
		return pStruct;
	};

	const auto* pC = findStruct("C");
	assertTrue (pC->name() == "C");
	assertTrue (pC->declaration() == "class C");
	assertTrue (pC->getAttributeList() == R"([[deprecated ("x")]])");
	const auto itF = st.find("f");
	assertTrue (itF != st.end());
	const auto* pF = dynamic_cast<const Function*>(itF->second);
	assertTrue (pF != nullptr);
	assertTrue (pF->fullName() == "C::f");

	const auto* pS = findStruct("S");
	assertTrue (pS->name() == "S");
	assertTrue (pS->getAttributeList() == "[[nodiscard]]");
	assertTrue (pS->isFinal());

	const auto* pA = findStruct("A");
	assertTrue (pA->name() == "A");
	assertTrue (pA->getAttributeList().empty());
	const auto itX = st.find("x");
	assertTrue (itX != st.end());
	const auto* pX = dynamic_cast<const Variable*>(itX->second);
	assertTrue (pX != nullptr);
	assertTrue (pX->fullName() == "A::x");

	assertTrue (st.find("F") == st.end());
	findStruct("AfterForward");
	findStruct("AfterSpecialization");

	const auto* pG = findStruct("G");
	assertTrue (pG->name() == "G");
	assertTrue (pG->getAttributeList().empty());

	const auto* pD = findStruct("D");
	assertTrue (pD->name() == "D");
	assertTrue (pD->getAttributeList().empty());

	const auto* pDD = findStruct("DD");
	assertTrue (pDD->declaration() == "class DD");
	assertTrue (pDD->getAttributeList() == R"([[deprecated ("x")]])");

	const auto* pU = findStruct("U");
	assertTrue (!pU->isClass());
	assertTrue (pU->getAttributeList() == R"([[deprecated ("u")]])");
}


void CppParserTest::testParseAliasAttributes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
using L [[deprecated("x")]] = int;

namespace N {
using NL [[deprecated]] [[maybe_unused]] = long;
}

class WithAlias
{
public:
	using M [[deprecated("x")]] = unsigned;
};

using Plain = char;
)", st);

	const auto findAlias = [this, &st](const std::string& name) -> const TypeAlias*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pAlias = dynamic_cast<const TypeAlias*>(it->second);
		assertTrue (pAlias != nullptr);
		return pAlias;
	};

	const auto* pL = findAlias("L");
	assertTrue (pL->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue (pL->declaration() == "using L = int");

	const auto* pNL = findAlias("NL");
	assertTrue (pNL->fullName() == "N::NL");
	assertTrue (pNL->getAttributeList() == "[[deprecated]] [[maybe_unused]]");
	assertTrue (pNL->declaration() == "using NL = long");

	const auto* pM = findAlias("M");
	assertTrue (pM->fullName() == "WithAlias::M");
	assertTrue (pM->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue (pM->declaration() == "using M = unsigned");

	const auto* pPlain = findAlias("Plain");
	assertTrue (pPlain->getAttributeList().empty());
	assertTrue (pPlain->declaration() == "using Plain = char");
}


void CppParserTest::testParseEnumAttributes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
enum class [[deprecated("x")]] E
{
	E1,
	E2
};

enum [[deprecated("x")]] PE
{
	PE1
};

enum class [[deprecated("x")]] TE: int
{
	TE1
};

enum V
{
	V1 [[deprecated("x")]] = 1,
	V2 = 2
};

enum W
{
	W1 [[deprecated]],
	W2
};
)", st);

	const auto findEnum = [this, &st](const std::string& name) -> const Enum*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pEnum = dynamic_cast<const Enum*>(it->second);
		assertTrue (pEnum != nullptr);
		return pEnum;
	};
	const auto findValue = [this, &st](const std::string& name) -> const EnumValue*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pValue = dynamic_cast<const EnumValue*>(it->second);
		assertTrue (pValue != nullptr);
		return pValue;
	};

	const auto* pE = findEnum("E");
	assertTrue (pE->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue ((pE->flags() & Enum::ENUM_IS_CLASS) != 0);
	findValue("E1");
	findValue("E2");

	const auto* pPE = findEnum("PE");
	assertTrue (pPE->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue ((pPE->flags() & Enum::ENUM_IS_CLASS) == 0);
	findValue("PE1");

	const auto* pTE = findEnum("TE");
	assertTrue (pTE->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue (pTE->baseType() == "int");
	findValue("TE1");

	assertTrue (findEnum("V")->getAttributeList().empty());
	const auto* pV1 = findValue("V1");
	assertTrue (pV1->getAttributeList() == R"([[deprecated ("x")]])");
	assertTrue (pV1->value() == "1");
	const auto* pV2 = findValue("V2");
	assertTrue (pV2->getAttributeList().empty());
	assertTrue (pV2->value() == "2");

	const auto* pW1 = findValue("W1");
	assertTrue (pW1->getAttributeList() == "[[deprecated]]");
	assertTrue (pW1->value().empty());
	const auto* pW2 = findValue("W2");
	assertTrue (pW2->getAttributeList().empty());
	assertTrue (pW2->value().empty());
}


void CppParserTest::testParseUsingEnum()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class UsingEnumFile
{
public:
	enum class Mode
	{
		READ, /// read only
		WRITE
	};

	using enum Mode;
		/// using-enum doc

	void usingEnumClose();
		/// Closes the file.
};

namespace UsingEnumScope {
using enum UsingEnumFile::Mode;
	/// using-enum doc

int afterUsingEnum();
}
)", st);

	const auto itClose = st.find("usingEnumClose");
	assertTrue (itClose != st.end());
	assertTrue (itClose->second->fullName() == "UsingEnumFile::usingEnumClose");
	assertTrue (itClose->second->getDocumentation() == " Closes the file.");
	const auto itAfter = st.find("afterUsingEnum");
	assertTrue (itAfter != st.end());
	assertTrue (itAfter->second->fullName() == "UsingEnumScope::afterUsingEnum");
	assertTrue (itAfter->second->getDocumentation().empty());

	// The declaration does not copy the enumerators.
	assertTrue (st.count("READ") == 1);
	const auto* pScope = dynamic_cast<const NameSpace*>(NameSpace::root()->lookupMember("UsingEnumScope"));
	assertTrue (pScope != nullptr);
	assertTrue (pScope->lookupMember("READ") == nullptr);

	parseExpectingSyntaxError("using enum;");
	parseExpectingSyntaxError("using enum 1;");
	parseExpectingSyntaxError("using enum UsingEnumFile::;");
	parseExpectingSyntaxError("using enum UsingEnumFile::Mode");
}


void CppParserTest::testLookupImportedEnumerator()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
namespace ImportedEnumerator {
struct Source
{
	enum class Mode { READ, WRITE };
};
class OfOtherClass { public: using enum Source::Mode; };
class OfAbsoluteName { public: using enum ::ImportedEnumerator::Source::Mode; };
class OfMissingEnum { public: using enum Missing; using enum Source::Missing; using enum Missing::Mode; };
class OfLaterEnum { public: using enum Later::Mode; };
class WithOwnMember { public: using enum Source::Mode; void WRITE(); };
class MutualFirst { public: using enum MutualSecond::Mode; };
class MutualSecond { public: using enum MutualFirst::Mode; };
namespace Scope { using enum Source::Mode; class Nested {}; }
}
)", st);

	const auto check = [this](const std::string& name, const std::string& expected)
	{
		const auto* pSymbol = NameSpace::root()->lookup("ImportedEnumerator::" + name);
		const std::string found = pSymbol != nullptr ? pSymbol->fullName() : "";
		if (found != expected) failmsg(name + " resolves to '" + found + "'");
	};

	check("OfOtherClass::READ", "ImportedEnumerator::Source::READ");
	check("OfOtherClass::MISSING", "");
	check("OfAbsoluteName::WRITE", "ImportedEnumerator::Source::WRITE");
	check("OfMissingEnum::READ", "");
	check("WithOwnMember::READ", "ImportedEnumerator::Source::READ");
	check("WithOwnMember::WRITE", "ImportedEnumerator::WithOwnMember::WRITE");
	check("MutualFirst::READ", "");
	check("MutualSecond::READ", "");
	check("Scope::READ", "ImportedEnumerator::Source::READ");

	const auto* pNested = dynamic_cast<const Struct*>(NameSpace::root()->lookup("ImportedEnumerator::Scope::Nested"));
	assertTrue (pNested != nullptr);
	const auto* pRead = pNested->lookup("READ");
	assertTrue (pRead != nullptr);
	assertTrue (pRead->fullName() == "ImportedEnumerator::Source::READ");

	// The enumeration can be in a header that is parsed after the one that imports it.
	check("OfLaterEnum::LATE", "");
	NameSpace::SymbolTable stLater;
	parseString("namespace ImportedEnumerator { struct Later { enum class Mode { LATE }; }; }", stLater);
	check("OfLaterEnum::LATE", "ImportedEnumerator::Later::LATE");
}


void CppParserTest::testLookupEnumQualifiedEnumerator()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace EnumQualified {
class Channel
{
public:
	enum class Input { NONE = 1, OPEN = 2 };
	enum class Output { NONE = 3 };
	enum Plain { PLAIN = 4 };
};
}
)", st);

	const auto check = [this](const std::string& name, const std::string& expectedValue)
	{
		const auto* pValue = dynamic_cast<const EnumValue*>(NameSpace::root()->lookup("EnumQualified::Channel::" + name));
		assertTrue (pValue != nullptr);
		assertEqual (expectedValue, pValue->value());
	};
	check("Input::NONE", "1");
	check("Input::OPEN", "2");
	check("Output::NONE", "3");
	check("Plain::PLAIN", "4");
	assertTrue (NameSpace::root()->lookup("EnumQualified::Channel::Output::OPEN") == nullptr);
	assertTrue (NameSpace::root()->lookup("EnumQualified::Channel::Input::NONE::NONE") == nullptr);
}


void CppParserTest::testParseFunctionPointerAlias()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class AliasOwner
{
public:
	using FunctionAlias = void (*)(int, const std::string&);
		/// Function pointer.
	using MemberAlias = int (AliasOwner::*)(int) const;
	using SignatureAlias = void(int);
	using ObjectAlias = std::function<void(int)>;
};
)", st);

	const auto findAlias = [this, &st](const std::string& name) -> const TypeAlias*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pAlias = dynamic_cast<const TypeAlias*>(it->second);
		assertTrue (pAlias != nullptr);
		assertTrue (pAlias->fullName() == "AliasOwner::" + name);
		return pAlias;
	};

	const auto* pFunction = findAlias("FunctionAlias");
	assertTrue (pFunction->getDocumentation() == " Function pointer.");
	assertEqual (std::string("void (*)(int, const std::string &)"), pFunction->baseType());
	findAlias("MemberAlias");
	findAlias("SignatureAlias");
	findAlias("ObjectAlias");
}


void CppParserTest::testParseOpaqueEnum()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
//@ opaqueAttr
enum class OpaqueMode: int;
	/// opaque declaration doc

int afterOpaqueEnum();

enum class [[nodiscard]] OpaqueOnly;

class OpaqueOwner
{
public:
	enum class Kind: std::uint8_t;
};

enum class OpaqueMode: int
	/// The mode.
{
	OPAQUE_ON
};
)", st);

	const auto itAfter = st.find("afterOpaqueEnum");
	assertTrue (itAfter != st.end());
	assertTrue (itAfter->second->getDocumentation().empty());
	assertTrue (!itAfter->second->getAttributes().has("opaqueAttr"));

	assertTrue (st.count("OpaqueMode") == 1);
	const auto* pMode = dynamic_cast<const Enum*>(st.find("OpaqueMode")->second);
	assertTrue (pMode != nullptr);
	assertTrue (pMode->getDocumentation() == " The mode.");
	assertEqual (1, std::ranges::distance(*pMode));
	assertTrue (!st.contains("OpaqueOnly"));
	assertTrue (!st.contains("Kind"));

	parseExpectingSyntaxError("enum;");
	parseExpectingSyntaxError("enum class;");
}


void CppParserTest::testParseEnumValueBrackets()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
enum class BracketValues
{
	BRACKET_CALL = compute(1, 2),
	BRACKET_BRACES = int{3},
	BRACKET_NESTED = (compute(1, int{2}) << 1) | 1,
	BRACKET_LAST
};
)", st);

	const auto check = [this, &st](const std::string& name, const std::string& expectedValue)
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pValue = dynamic_cast<const EnumValue*>(it->second);
		assertTrue (pValue != nullptr);
		assertEqual (expectedValue, pValue->value());
	};
	check("BRACKET_CALL", "compute (1, 2)");
	check("BRACKET_BRACES", "int { 3 }");
	check("BRACKET_NESTED", "(compute (1, int { 2 })<< 1)| 1");
	check("BRACKET_LAST", "");

	parseExpectingSyntaxError("enum class BracketUnclosed { BRACKET_OPEN = compute(1 };");
}


void CppParserTest::testParseMemberNamedLikeOuterSymbol()
{
	NameSpace::SymbolTable st;
	parseString(R"(
namespace OuterSymbol {
inline constexpr int SIZE = 3;
enum class Level { LOW };
class Buffer
{
public:
	static constexpr int SIZE = 11;
		/// Size of the buffer.
	static const Level LOW;
};
const Level Buffer::LOW = Level::LOW;
}
)", st);

	const auto* pScope = dynamic_cast<const NameSpace*>(NameSpace::root()->lookupMember("OuterSymbol"));
	assertTrue (pScope != nullptr);
	const auto* pBuffer = dynamic_cast<const Struct*>(pScope->lookupMember("Buffer"));
	assertTrue (pBuffer != nullptr);

	const auto* pSize = dynamic_cast<const Variable*>(pBuffer->lookupMember("SIZE"));
	assertTrue (pSize != nullptr);
	assertTrue (pSize->declaration() == "static constexpr int SIZE = 11");
	assertTrue (pSize->getDocumentation() == " Size of the buffer.");
	assertTrue (dynamic_cast<const Variable*>(pBuffer->lookupMember("LOW")) != nullptr);

	// The definition of a static member outside its class adds no symbol to
	// SIZE, Level, LOW and Buffer in the namespace, and SIZE and LOW in the class.
	assertEqual (4, std::ranges::distance(*pScope));
	assertEqual (2, std::ranges::distance(*pBuffer));
}


void CppParserTest::testSymbolIsDeprecated()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class [[deprecated]] DeprecatedClass
{
};

class [[nodiscard]] KeptClass
{
};

//@ deprecated
class DocDeprecatedClass
{
};

using DeprecatedAlias [[deprecated("x")]] = int;
using SoonAlias [[deprecated_soon]] = int;
using PlainAlias = int;

enum Level
{
	LEVEL_OLD [[deprecated("x")]],
	LEVEL_KEPT [[nodiscard]],
	//@ deprecated
	LEVEL_DOC,
	LEVEL_PLAIN
};

[[nodiscard]] [[deprecated("x")]] int deprecatedFunc(int x);
[[nodiscard, deprecated]] int listedFunc(int x);
[[nodiscard]] int keptFunc(int x);
//@ deprecated
int docDeprecatedFunc(int x);
int plainFunc(int x);
[[gnu::deprecated]] int gnuFunc(int x);
[[nodiscard("check the result, deprecated callers ignore it")]] int checkedFunc(int x);
[[using gnu: deprecated]] int usingGnuFunc(int x);
[[using vendor: other, deprecated]] int usingVendorFunc(int x);
[[clang::annotate("tag", deprecated)]] int annotatedFunc(int x);

[[deprecated("x")]] inline constexpr int deprecatedVar = 1;
[[deprecated_soon]] inline constexpr int soonVar = 2;
//@ deprecated
inline constexpr int docDeprecatedVar = 3;
inline constexpr int plainVar = 4;

int deprecatedAfterNameVar [[deprecated("x")]];
void deprecatedAfterNameFunc [[deprecated]] ();
AttrHolder<int [[maybe_unused]]> attrInTemplateArg;
)", st);

	const auto isDeprecated = [this, &st](const std::string& name) -> bool
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		return it->second->isDeprecated();
	};

	assertTrue (isDeprecated("DeprecatedClass"));
	assertTrue (!isDeprecated("KeptClass"));
	assertTrue (isDeprecated("DocDeprecatedClass"));

	assertTrue (isDeprecated("DeprecatedAlias"));
	assertTrue (!isDeprecated("SoonAlias"));
	assertTrue (!isDeprecated("PlainAlias"));

	assertTrue (!isDeprecated("Level"));
	assertTrue (isDeprecated("LEVEL_OLD"));
	assertTrue (!isDeprecated("LEVEL_KEPT"));
	assertTrue (isDeprecated("LEVEL_DOC"));
	assertTrue (!isDeprecated("LEVEL_PLAIN"));

	assertTrue (isDeprecated("deprecatedFunc"));
	assertTrue (isDeprecated("listedFunc"));
	assertTrue (!isDeprecated("keptFunc"));
	assertTrue (isDeprecated("docDeprecatedFunc"));
	assertTrue (!isDeprecated("plainFunc"));
	assertTrue (isDeprecated("gnuFunc"));
	assertTrue (!isDeprecated("checkedFunc"));
	assertTrue (isDeprecated("usingGnuFunc"));
	assertTrue (!isDeprecated("usingVendorFunc"));
	assertTrue (!isDeprecated("annotatedFunc"));

	assertTrue (isDeprecated("deprecatedVar"));
	assertTrue (!isDeprecated("soonVar"));
	assertTrue (isDeprecated("docDeprecatedVar"));
	assertTrue (!isDeprecated("plainVar"));

	assertTrue (isDeprecated("deprecatedAfterNameVar"));
	const auto* pAfterNameVar = dynamic_cast<const Variable*>(st.find("deprecatedAfterNameVar")->second);
	assertTrue (pAfterNameVar != nullptr);
	assertTrue (pAfterNameVar->declaration().find("[[") == std::string::npos);
	assertTrue (isDeprecated("deprecatedAfterNameFunc"));

	// an attribute in a template argument belongs to the type, not to the variable
	const auto itInTemplateArg = st.find("attrInTemplateArg");
	assertTrue (itInTemplateArg != st.end());
	assertTrue (itInTemplateArg->second->getAttributeList().find("maybe_unused") == std::string::npos);
}


void CppParserTest::testParseBraceInitializers()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class S
{
public:
	int _type{Unknown};
	const std::size_t _workersCount { defaultWorkersCount() };
	long _rtt{std::numeric_limits<long>::max()};
	std::vector<int> _values{1, 2, 3};
	std::array<int, 2> _pair{{1, 2}};
	std::function<void()> _callback{[]() { return; }};

	int member() const;
};

inline const int braced{compute(1)};
)", st);

	const auto findVar = [this, &st](const std::string& name) -> const Variable*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pVar = dynamic_cast<const Variable*>(it->second);
		assertTrue (pVar != nullptr);
		return pVar;
	};

	const auto* pType = findVar("_type");
	assertTrue (pType->fullName() == "S::_type");
	assertTrue (pType->declaration().find("Unknown") != std::string::npos);

	const auto* pWorkers = findVar("_workersCount");
	assertTrue (pWorkers->fullName() == "S::_workersCount");
	assertTrue (pWorkers->declaration().find("defaultWorkersCount") != std::string::npos);

	const auto* pRtt = findVar("_rtt");
	assertTrue (pRtt->fullName() == "S::_rtt");
	assertTrue (pRtt->declaration().find("numeric_limits") != std::string::npos);

	const auto* pValues = findVar("_values");
	assertTrue (pValues->fullName() == "S::_values");
	assertTrue (pValues->declaration().find("1, 2, 3") != std::string::npos);

	const auto* pPair = findVar("_pair");
	assertTrue (pPair->fullName() == "S::_pair");
	assertTrue (pPair->declaration().find("1, 2") != std::string::npos);

	const auto* pCallback = findVar("_callback");
	assertTrue (pCallback->fullName() == "S::_callback");
	assertTrue (pCallback->declaration().find("return") != std::string::npos);

	const auto* pBraced = findVar("braced");
	assertTrue (pBraced->fullName() == "braced");
	assertTrue (pBraced->declaration().find("compute") != std::string::npos);

	assertTrue (!st.contains("defaultWorkersCount"));
	assertTrue (!st.contains("compute"));
	assertTrue (std::ranges::none_of(st, [](const auto& entry) { return entry.first.find('}') != std::string::npos; }));

	const auto itMember = st.find("member");
	assertTrue (itMember != st.end());
	const auto* pMember = dynamic_cast<const Function*>(itMember->second);
	assertTrue (pMember != nullptr);
	assertTrue (pMember->fullName() == "S::member");
}


void CppParserTest::testParseQualifiedClassDefinition()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
class Pool
{
public:
	class Handle;
	void reset();
};

class Pool::Handle : public Base
{
public:
	Handle();
	~Handle();
	int get() const;
};

namespace Nest {
class Outer
{
public:
	class Inner;
};
}

class Nest::Outer::Inner
{
public:
	int x() const;
};

namespace M {
class X;
}

class M::X
{
public:
	int y() const;
};

class Unknown::Lost
	/// lost class doc
{
public:
	int lost() const;
		/// lost doc
};

int afterLost();

template <>
class Special<int>
	/// special doc
{
};

int afterSpecial();

struct ns::Thing* pThing;

class Fwd::Declared;

int notAScope();

class notAScope::Bad
{
	int bad() const;
};

struct Pool pool{1};

class Sealed
{
	class Secret;
protected:
	class Guarded;
public:
	class Open;
};

class Sealed::Secret
{
};

class Sealed::Guarded
{
};

class Sealed::Open
{
};
)", st);

	// The constructor of a class has the name of the class.
	const auto findStruct = [this, &st](const std::string& name) -> const Struct*
	{
		const auto [it, itEnd] = st.equal_range(name);
		const auto itStruct = std::find_if(it, itEnd, [](const auto& entry) { return dynamic_cast<const Struct*>(entry.second) != nullptr; });
		assertTrue (itStruct != itEnd);
		return dynamic_cast<const Struct*>(itStruct->second);
	};
	const auto findFunc = [this, &st](const std::string& name) -> const Function*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pFunc = dynamic_cast<const Function*>(it->second);
		assertTrue (pFunc != nullptr);
		return pFunc;
	};

	const auto* pHandle = findStruct("Handle");
	assertTrue (pHandle->fullName() == "Pool::Handle");
	assertTrue (pHandle->declaration() == "class Handle");
	assertTrue (pHandle->baseEnd() - pHandle->baseBegin() == 1);
	assertTrue (pHandle->baseBegin()->name == "Base");
	assertTrue (findFunc("get")->fullName() == "Pool::Handle::get");
	assertTrue (findFunc("reset")->fullName() == "Pool::reset");

	assertTrue (findStruct("Inner")->fullName() == "Nest::Outer::Inner");
	assertTrue (findFunc("x")->fullName() == "Nest::Outer::Inner::x");

	assertTrue (findStruct("X")->fullName() == "M::X");
	assertTrue (findFunc("y")->fullName() == "M::X::y");

	assertTrue (!st.contains("Lost"));
	assertTrue (!st.contains("lost"));
	// The documentation of a skipped class does not go to the next symbol.
	assertTrue (findFunc("afterLost")->getDocumentation().empty());
	assertTrue (findFunc("afterSpecial")->getDocumentation().empty());

	const auto itThing = st.find("pThing");
	assertTrue (itThing != st.end());
	const auto* pThing = dynamic_cast<const Variable*>(itThing->second);
	assertTrue (pThing != nullptr);
	assertTrue (pThing->declaration().find("ns::Thing") != std::string::npos);

	assertTrue (!st.contains("Declared"));
	assertTrue (!st.contains("Fwd::Declared"));
	assertTrue (!st.contains("Bad"));
	assertTrue (!st.contains("bad"));

	const auto itPool = st.find("pool");
	assertTrue (itPool != st.end());
	const auto* pPool = dynamic_cast<const Variable*>(itPool->second);
	assertTrue (pPool != nullptr);
	assertTrue (pPool->declaration().find("struct Pool") != std::string::npos);

	assertTrue (findStruct("Secret")->getAccess() == Symbol::ACC_PRIVATE);
	assertTrue (findStruct("Guarded")->getAccess() == Symbol::ACC_PROTECTED);
	assertTrue (findStruct("Open")->getAccess() == Symbol::ACC_PUBLIC);
}


void CppParserTest::testParseBitFields()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
struct BitFields
{
	int bitPlain : 3;
	unsigned bitInit : 4 = 1;
	int bitBraced : 2 {0};
	int : 0;
	unsigned int : 4;
	std::uint8_t : 4;
	int bitWidth : WIDTH;
	int bitExpr : sizeof(int) * 2;
	decltype(0) : 0;
	decltype(0) bitDecltype : 3;
	UInt8 : 4;
	unsigned bitAttr [[maybe_unused]] : 3;
	int : 0;
		/// padding doc
	//@ paddingAttr
	int bitAfterPadding;
	int bitAfter;
};
)", st);

	const auto findVar = [this, &st](const std::string& name) -> const Variable*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pVar = dynamic_cast<const Variable*>(it->second);
		assertTrue (pVar != nullptr);
		assertTrue (pVar->fullName() == "BitFields::" + name);
		return pVar;
	};

	findVar("bitPlain");
	assertTrue (findVar("bitInit")->declaration().find("= 1") != std::string::npos);
	findVar("bitBraced");
	findVar("bitWidth");
	assertTrue (findVar("bitExpr")->declaration().find("sizeof") != std::string::npos);
	assertTrue (findVar("bitDecltype")->declaration().find("decltype") != std::string::npos);
	const auto isDecltypeVar = [](const auto& entry)
	{
		const auto* pVar = dynamic_cast<const Variable*>(entry.second);
		return pVar != nullptr && pVar->declaration().find("decltype") != std::string::npos;
	};
	assertTrue (std::ranges::count_if(st, isDecltypeVar) == 1);
	assertTrue (findVar("bitAttr")->getAttributeList().find("maybe_unused") != std::string::npos);
	const auto* pAfterPadding = findVar("bitAfterPadding");
	assertTrue (pAfterPadding->getDocumentation().empty());
	assertTrue (pAfterPadding->getAttributes().has("paddingAttr"));
	findVar("bitAfter");

	// unnamed bit-fields are padding, not members
	assertTrue (std::ranges::none_of(st, [](const auto& entry) { return entry.first.find(':') != std::string::npos; }));
	assertTrue (!st.contains("int"));
	assertTrue (!st.contains("uint8_t"));
	assertTrue (!st.contains("UInt8"));
}


void CppParserTest::testParseArraySizes()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
template <typename T>
struct Arrays
{
	alignas(T) std::byte aligned[sizeof(T)];
	char arrSizeof[sizeof(T)];
	const char* arrTwo[2][sizeof(T)] = {};
	int arrNested[SIZES[0]];
	int arrCondition[(N < 4) ? 4 : N];
	int arrPlain[4] = {f(1), 2};
	std::unique_ptr<char[]> pArray;
	Holder<int[A < B]> arrArgument(int a);
	void* operator new[](std::size_t size);
	int operator [] (int index) const;
	int arrAfter;
};
)", st);

	const auto findVar = [this, &st](const std::string& name) -> const Variable*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		const auto* pVar = dynamic_cast<const Variable*>(it->second);
		assertTrue (pVar != nullptr);
		return pVar;
	};

	const auto isAligned = [](const auto& entry)
	{
		const auto* pVar = dynamic_cast<const Variable*>(entry.second);
		return pVar != nullptr && pVar->declaration().ends_with("aligned[sizeof (T)]");
	};
	assertTrue (std::ranges::count_if(st, isAligned) == 1);
	assertEqual ("char", findVar("arrSizeof")->declType());
	assertEqual ("char arrSizeof[sizeof (T)]", findVar("arrSizeof")->declaration());
	assertEqual ("char", findVar("arrTwo")->declType());
	assertTrue (findVar("arrTwo")->isPointer());
	assertEqual ("int arrNested[SIZES[0]]", findVar("arrNested")->declaration());
	assertEqual ("int", findVar("arrCondition")->declType());
	assertEqual ("int", findVar("arrPlain")->declType());
	findVar("pArray");
	findVar("arrAfter");

	const auto countFunctions = [&st](const std::string& name)
	{
		return std::ranges::count_if(st, [&name](const auto& entry) { return entry.first == name && entry.second->kind() == Symbol::SYM_FUNCTION; });
	};
	assertTrue (countFunctions("arrArgument") == 1);
	assertTrue (countFunctions("operator new") == 1);
	assertTrue (countFunctions("operator []") == 1);
}


void CppParserTest::testParseSkippedDeclarationComments()
{
	NameSpace::SymbolTable st;
	parseFollowedByPlainDeclarations(R"(
namespace
{
	/// anonymous namespace doc
	//@ anonAttr
	int anonHidden();
}

int afterAnonNamespace();

extern "C"
{
	/// extern block doc
	int externCFunc();
}
	/// extern trailing doc
//@ externAttr
int afterExternBlock();

class FriendBody
	/// Compares values.
{
public:
	friend bool operator == (const FriendBody&, const FriendBody&)
	{
		/// friend body doc
		return true;
	}
	int afterFriendBody();
};

class FriendDecl
	/// Grants access.
{
public:
	friend class FriendOfDecl;
		/// friend declaration doc
	int afterFriendDecl();
};

class OutOfLine
{
public:
	int outOfLineMember() const;
		/// Returns the member.
};

inline int OutOfLine::outOfLineMember() const
{
	/// definition body doc
	return 0;
}

int afterOutOfLine();

static_assert(sizeof(int) >= 4);
	/// static assertion doc

int afterStaticAssert();

namespace SkippedDocsOuter {
namespace
{
	/// inner anonymous namespace doc
	int innerAnonHidden();
}
	/// after anonymous namespace doc
int afterInnerAnonNamespace();
}

class AssertFirst
	/// Checks sizes.
{
public:
	static_assert(sizeof(int) >= 4);
		/// member static assertion doc
	int afterAssertFirst();
};

//@ specAttr
template <>
class SpecNoBody<long>
	/// specialization doc
;

int afterSpecNoBody();

namespace UsedDocsNs {
int usedDocsNsFunc();
}

namespace UsingDocsOuter {
using namespace UsedDocsNs;
	/// using-directive doc

int afterUsingDirective();
}

class StaticDef
{
public:
	static int staticDefMember;
		/// The member.
};

int StaticDef::staticDefMember = 0;
	/// definition doc

int afterStaticDef();

extern int externDeclVar;
	/// extern declaration doc

int afterExternDecl();
)", st);

	const auto findSymbol = [this, &st](const std::string& name) -> const Symbol*
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		return it->second;
	};

	assertTrue (findSymbol("afterAnonNamespace")->getDocumentation().empty());
	assertTrue (!findSymbol("afterAnonNamespace")->getAttributes().has("anonAttr"));
	assertTrue (findSymbol("afterExternBlock")->getDocumentation().empty());
	assertTrue (findSymbol("afterExternBlock")->getAttributes().has("externAttr"));
	assertTrue (findSymbol("afterFriendBody")->getDocumentation().empty());
	assertTrue (findSymbol("afterFriendDecl")->getDocumentation().empty());
	assertTrue (findSymbol("afterOutOfLine")->getDocumentation().empty());
	assertTrue (findSymbol("afterStaticAssert")->getDocumentation().empty());
	assertTrue (findSymbol("SkippedDocsOuter")->getDocumentation().empty());
	assertTrue (findSymbol("afterInnerAnonNamespace")->getDocumentation().empty());
	assertTrue (findSymbol("afterSpecNoBody")->getDocumentation().empty());
	assertTrue (!findSymbol("afterSpecNoBody")->getAttributes().has("specAttr"));
	assertTrue (findSymbol("afterUsingDirective")->getDocumentation().empty());
	assertTrue (findSymbol("afterStaticDef")->getDocumentation().empty());
	assertTrue (findSymbol("afterExternDecl")->getDocumentation().empty());

	const std::string friendBodyDoc = findSymbol("FriendBody")->getDocumentation();
	assertTrue (friendBodyDoc.find("Compares values.") != std::string::npos);
	assertTrue (friendBodyDoc.find("friend") == std::string::npos);
	const std::string friendDeclDoc = findSymbol("FriendDecl")->getDocumentation();
	assertTrue (friendDeclDoc.find("Grants access.") != std::string::npos);
	assertTrue (friendDeclDoc.find("friend") == std::string::npos);
	const std::string assertFirstDoc = findSymbol("AssertFirst")->getDocumentation();
	assertTrue (assertFirstDoc.find("Checks sizes.") != std::string::npos);
	assertTrue (assertFirstDoc.find("static assertion") == std::string::npos);

	const std::string memberDoc = findSymbol("outOfLineMember")->getDocumentation();
	assertTrue (memberDoc.find("Returns the member.") != std::string::npos);
	assertTrue (memberDoc.find("body") == std::string::npos);
	const std::string staticMemberDoc = findSymbol("staticDefMember")->getDocumentation();
	assertTrue (staticMemberDoc.find("The member.") != std::string::npos);
	assertTrue (staticMemberDoc.find("definition") == std::string::npos);
}


void CppParserTest::testOtherFilesAreNotParsed()
{
	checkOtherFilesAreNotParsed("\n", "skip");
}


void CppParserTest::testLineMarkerForms()
{
	NameSpace::SymbolTable st;
	parseString(R"(int formsBefore();
#line 7 "other.h"
int formsOtherLine();
#line 12 "test.h"
int formsAfterLine();
  # 3 "other.h" 1
int formsOtherIndented();
#pragma pack(1)
#linear 3 "test.h"
int formsOtherLinear();
	# 20 "test.h" 2
int formsAfterIndented();
#pragma once
int formsAfterPragma();
# 5
int formsAfterNoFile();
)", st);

	assertTrue (st.contains("formsBefore"));
	assertTrue (st.contains("formsAfterLine"));
	assertTrue (st.contains("formsAfterIndented"));
	assertTrue (st.contains("formsAfterPragma"));
	assertTrue (st.contains("formsAfterNoFile"));
	assertTrue (!st.contains("formsOtherLine"));
	assertTrue (!st.contains("formsOtherIndented"));
	assertTrue (!st.contains("formsOtherLinear"));

	NameSpace::SymbolTable stEnd;
	parseString("int formsEndBefore();\n# 1 \"other.h\" 1\nint formsEndOther();\n", stEnd);
	assertTrue (stEnd.contains("formsEndBefore"));
	assertTrue (!stEnd.contains("formsEndOther"));

	NameSpace::SymbolTable stNoNewline;
	parseString("int markerEndBefore();\n# 1 \"other.h\"", stNoNewline);
	assertTrue (stNoNewline.contains("markerEndBefore"));

	// A preprocessor escapes a backslash and a quote in the file name of a line marker.
	NameSpace::SymbolTable stBackslash;
	std::istringstream backslashInput(R"(#line 1 "back\\slash.h"
int markerBackslash();
)");
	Parser backslashParser(stBackslash, "back\\slash.h", backslashInput);
	backslashParser.parse();
	assertTrue (stBackslash.contains("markerBackslash"));

	NameSpace::SymbolTable stQuote;
	std::istringstream quoteInput(R"(# 1 "quo\"te.h"
int markerQuote();
)");
	Parser quoteParser(stQuote, "quo\"te.h", quoteInput);
	quoteParser.parse();
	assertTrue (stQuote.contains("markerQuote"));
}


void CppParserTest::testOtherFilesWithCarriageReturns()
{
	checkOtherFilesAreNotParsed("\r\n", "crlf");
}


void CppParserTest::checkOtherFilesAreNotParsed(const std::string& lineEnd, const std::string& prefix)
{
	NameSpace::SymbolTable st;
	parseString("int " + prefix + "Before();" + lineEnd
		+ "# 1 \"other.h\" 1" + lineEnd
		+ "/// Documentation in another file." + lineEnd
		+ "class " + prefix + "OtherClass { void " + prefix + "OtherMember(); };" + lineEnd
		+ "int " + prefix + "OtherFunc() { return '\"'; }" + lineEnd
		+ "# 40 \"test.h\" 2" + lineEnd
		+ "int " + prefix + "After();" + lineEnd, st);

	const auto itBefore = st.find(prefix + "Before");
	assertTrue (itBefore != st.end());
	assertTrue (itBefore->second->getDocumentation().empty());
	assertTrue (!st.contains(prefix + "OtherClass"));
	assertTrue (!st.contains(prefix + "OtherMember"));
	assertTrue (!st.contains(prefix + "OtherFunc"));
	const auto itAfter = st.find(prefix + "After");
	assertTrue (itAfter != st.end());

	NameSpace::SymbolTable stPlain;
	parseString("# 40 \"test.h\"" + lineEnd + "int " + prefix + "AfterPlain();" + lineEnd, stPlain);
	const auto itPlain = stPlain.find(prefix + "AfterPlain");
	assertTrue (itPlain != stPlain.end());
	assertEqual (itPlain->second->getLineNumber(), itAfter->second->getLineNumber());
}


void CppParserTest::setUp()
{
}


void CppParserTest::tearDown()
{
}


CppUnit::Test* CppParserTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("CppParserTest");

	CppUnit_addTest(pSuite, CppParserTest, testParseDir);
	CppUnit_addTest(pSuite, CppParserTest, testExtractName);
	CppUnit_addTest(pSuite, CppParserTest, testExtractNameTemplateHead);
	CppUnit_addTest(pSuite, CppParserTest, testNumberLiterals);
	CppUnit_addTest(pSuite, CppParserTest, testTokenizerRawStrings);
	CppUnit_addTest(pSuite, CppParserTest, testTokenizerStringSuffixes);
	CppUnit_addTest(pSuite, CppParserTest, testParseStaticAssert);
	CppUnit_addTest(pSuite, CppParserTest, testParseAlignas);
	CppUnit_addTest(pSuite, CppParserTest, testParseNoexceptExpr);
	CppUnit_addTest(pSuite, CppParserTest, testParseDeleteDefault);
	CppUnit_addTest(pSuite, CppParserTest, testParseExplicitConstructor);
	CppUnit_addTest(pSuite, CppParserTest, testParseConditionallyExplicitConstructor);
	CppUnit_addTest(pSuite, CppParserTest, testParseOverrideIsVirtual);
	CppUnit_addTest(pSuite, CppParserTest, testParseAnonymousNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseFriendInline);
	CppUnit_addTest(pSuite, CppParserTest, testParseNestedNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseInlineNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseInlineNestedNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseRepeatedNestedNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseNamespaceShadowingOuterNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseSingleNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testParseDeepNestedNamespace);
	CppUnit_addTest(pSuite, CppParserTest, testNamespaceInGlobalSymbolTableOnce);
	CppUnit_addTest(pSuite, CppParserTest, testLookupOverloadedFunction);
	CppUnit_addTest(pSuite, CppParserTest, testLookupInjectedClassName);
	CppUnit_addTest(pSuite, CppParserTest, testLookupQualifiedName);
	CppUnit_addTest(pSuite, CppParserTest, testLookupQualifiedNameShadowing);
	CppUnit_addTest(pSuite, CppParserTest, testParseOutOfClassDefinition);
	CppUnit_addTest(pSuite, CppParserTest, testInheritedMethods);
	CppUnit_addTest(pSuite, CppParserTest, testParameterSignatureType);
	CppUnit_addTest(pSuite, CppParserTest, testParseUnnamedParameters);
	CppUnit_addTest(pSuite, CppParserTest, testOverriddenDeclaratorParameters);
	CppUnit_addTest(pSuite, CppParserTest, testParseConcept);
	CppUnit_addTest(pSuite, CppParserTest, testParseConceptRequiresExpression);
	CppUnit_addTest(pSuite, CppParserTest, testParseConceptConjunction);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionTrailingRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionTemplateHeadRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionBothRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseParenthesizedRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseSpecifierAfterRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresConjunction);
	CppUnit_addTest(pSuite, CppParserTest, testParseClassTemplateRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseMemberTemplateRequires);
	CppUnit_addTest(pSuite, CppParserTest, testParseMemberRequiresQualifiers);
	CppUnit_addTest(pSuite, CppParserTest, testParseConstrainedParameters);
	CppUnit_addTest(pSuite, CppParserTest, testParseOperatorInConstraint);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresTemplateArgumentComparison);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresAlternativeTokens);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresTemplateDisambiguator);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresLiteral);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresExpressionOutsideConcept);
	CppUnit_addTest(pSuite, CppParserTest, testParseConstrainedMembers);
	CppUnit_addTest(pSuite, CppParserTest, testParseConceptForms);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresSyntaxErrors);
	CppUnit_addTest(pSuite, CppParserTest, testParseVariableInitializer);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionTemplateReturnType);
	CppUnit_addTest(pSuite, CppParserTest, testParseTrailingRequiresOverloads);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresDecltype);
	CppUnit_addTest(pSuite, CppParserTest, testParseDecltypeType);
	CppUnit_addTest(pSuite, CppParserTest, testParseRequiresExpressionInTemplateArgument);
	CppUnit_addTest(pSuite, CppParserTest, testParseNestedGroupsInTemplateArguments);
	CppUnit_addTest(pSuite, CppParserTest, testParseQualifiedBaseClass);
	CppUnit_addTest(pSuite, CppParserTest, testParseFreeFunctionAttributes);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionTemplateAttributes);
	CppUnit_addTest(pSuite, CppParserTest, testParseUnterminatedAttribute);
	CppUnit_addTest(pSuite, CppParserTest, testParseClassHeadAttributes);
	CppUnit_addTest(pSuite, CppParserTest, testParseAliasAttributes);
	CppUnit_addTest(pSuite, CppParserTest, testParseEnumAttributes);
	CppUnit_addTest(pSuite, CppParserTest, testParseUsingEnum);
	CppUnit_addTest(pSuite, CppParserTest, testLookupImportedEnumerator);
	CppUnit_addTest(pSuite, CppParserTest, testLookupEnumQualifiedEnumerator);
	CppUnit_addTest(pSuite, CppParserTest, testParseFunctionPointerAlias);
	CppUnit_addTest(pSuite, CppParserTest, testParseOpaqueEnum);
	CppUnit_addTest(pSuite, CppParserTest, testParseEnumValueBrackets);
	CppUnit_addTest(pSuite, CppParserTest, testParseMemberNamedLikeOuterSymbol);
	CppUnit_addTest(pSuite, CppParserTest, testSymbolIsDeprecated);
	CppUnit_addTest(pSuite, CppParserTest, testParseBraceInitializers);
	CppUnit_addTest(pSuite, CppParserTest, testParseQualifiedClassDefinition);
	CppUnit_addTest(pSuite, CppParserTest, testParseBitFields);
	CppUnit_addTest(pSuite, CppParserTest, testParseArraySizes);
	CppUnit_addTest(pSuite, CppParserTest, testParseSkippedDeclarationComments);
	CppUnit_addTest(pSuite, CppParserTest, testOtherFilesAreNotParsed);
	CppUnit_addTest(pSuite, CppParserTest, testLineMarkerForms);
	CppUnit_addTest(pSuite, CppParserTest, testOtherFilesWithCarriageReturns);

	return pSuite;
}
