//
// RegularExpressionTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RegularExpressionTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RegularExpression.h"
#include "Poco/Exception.h"


using Poco::RegularExpression;
using Poco::RegularExpressionException;


RegularExpressionTest::RegularExpressionTest(const std::string& name): CppUnit::TestCase(name)
{
}


RegularExpressionTest::~RegularExpressionTest() = default;


void RegularExpressionTest::testIndex()
{
	RegularExpression re("[0-9]+");
	RegularExpression::Match match;
	assertTrue (re.match("", 0, match) == 0);
	assertTrue (re.match("123", 3, match) == 0);
}


void RegularExpressionTest::testMatch1()
{
	RegularExpression re("[0-9]+");
	assertTrue (re.match("123"));
	assertTrue (!re.match("123cd"));
	assertTrue (!re.match("abcde"));
	assertTrue (re.match("ab123", 2));
}


void RegularExpressionTest::testMatch2()
{
	RegularExpression re("[0-9]+");
	RegularExpression::Match match;
	assertTrue (re.match("123", 0, match) == 1);
	assertTrue (match.offset == 0);
	assertTrue (match.length == 3);

	assertTrue (re.match("abc123def", 0, match) == 1);
	assertTrue (match.offset == 3);
	assertTrue (match.length == 3);

	assertTrue (re.match("abcdef", 0, match) == 0);
	assertTrue (match.offset == std::string::npos);
	assertTrue (match.length == 0);

	assertTrue (re.match("abc123def", 3, match) == 1);
	assertTrue (match.offset == 3);
	assertTrue (match.length == 3);
}


void RegularExpressionTest::testMatch3()
{
	RegularExpression re("[0-9]+");
	RegularExpression::MatchVec match;
	assertTrue (re.match("123", 0, match) == 1);
	assertTrue (match.size() == 1);
	assertTrue (match[0].offset == 0);
	assertTrue (match[0].length == 3);

	assertTrue (re.match("abc123def", 0, match) == 1);
	assertTrue (match.size() == 1);
	assertTrue (match[0].offset == 3);
	assertTrue (match[0].length == 3);

	assertTrue (re.match("abcdef", 0, match) == 0);
	assertTrue (match.size() == 0);

	assertTrue (re.match("abc123def", 3, match) == 1);
	assertTrue (match.size() == 1);
	assertTrue (match[0].offset == 3);
	assertTrue (match[0].length == 3);
}


void RegularExpressionTest::testMatch4()
{
	RegularExpression re("([0-9]+) ([0-9]+)");
	RegularExpression::MatchVec matches;
	assertTrue (re.match("123 456", 0, matches) == 3);
	assertTrue (matches.size() == 3);
	assertTrue (matches[0].offset == 0);
	assertTrue (matches[0].length == 7);
	assertTrue (matches[1].offset == 0);
	assertTrue (matches[1].length == 3);
	assertTrue (matches[2].offset == 4);
	assertTrue (matches[2].length == 3);

	assertTrue (re.match("abc123 456def", 0, matches) == 3);
	assertTrue (matches.size() == 3);
	assertTrue (matches[0].offset == 3);
	assertTrue (matches[0].length == 7);
	assertTrue (matches[1].offset == 3);
	assertTrue (matches[1].length == 3);
	assertTrue (matches[2].offset == 7);
	assertTrue (matches[2].length == 3);
}


void RegularExpressionTest::testMatch5()
{
	std::string digits = "0123";
	assertTrue (RegularExpression::match(digits, "[0-9]+"));
	std::string alphas = "abcd";
	assertTrue (!RegularExpression::match(alphas, "[0-9]+"));
}


void RegularExpressionTest::testMatch6()
{
	RegularExpression expr("^([a-z]*)?$");
	assertTrue (expr.match("", 0, 0));
	assertTrue (expr.match("abcde", 0, 0));
	assertTrue (!expr.match("123", 0, 0));
}


void RegularExpressionTest::testMatchDateTime()
{
	RegularExpression re(
		R"(([\+-]?\d{4}(?!\d{2}\b))((-?)((0[1-9]|1[0-2])(\3([12]\d|0[1-9]|3[01]))?|W([0-4]\d|5[0-2])(-?[1-7])?|(00[1-9]|0[1-9]\d|[12]\d{2}|3([0-5]\d|6[1-6])))([T\s]((([01]\d|2[0-3])((:?)[0-5]\d)?|24\:?00)([\.,]\d+(?!:))?)?(\17[0-5]\d([\.,]\d+)?)?([zZ]|([\+-])([01]\d|2[0-3]):?([0-5]\d)?)?)?)?)"
	);
	assert (re.match("2005-01-08T12:30:00Z"));
}


void RegularExpressionTest::testExtract()
{
	RegularExpression re("[0-9]+");
	std::string str;
	assertTrue (re.extract("123", str) == 1);
	assertTrue (str == "123");

	assertTrue (re.extract("abc123def", 0, str) == 1);
	assertTrue (str == "123");

	assertTrue (re.extract("abcdef", 0, str) == 0);
	assertTrue (str == "");

	assertTrue (re.extract("abc123def", 3, str) == 1);
	assertTrue (str == "123");
}


void RegularExpressionTest::testSplit1()
{
	RegularExpression re("[0-9]+");
	std::vector<std::string> strings;
	assertTrue (re.split("123", 0, strings) == 1);
	assertTrue (strings.size() == 1);
	assertTrue (strings[0] == "123");

	assertTrue (re.split("abc123def", 0, strings) == 1);
	assertTrue (strings.size() == 1);
	assertTrue (strings[0] == "123");

	assertTrue (re.split("abcdef", 0, strings) == 0);
	assertTrue (strings.empty());

	assertTrue (re.split("abc123def", 3, strings) == 1);
	assertTrue (strings.size() == 1);
	assertTrue (strings[0] == "123");
}


void RegularExpressionTest::testSplit2()
{
	RegularExpression re("([0-9]+) ([0-9]+)");
	std::vector<std::string> strings;
	assertTrue (re.split("123 456", 0, strings) == 3);
	assertTrue (strings.size() == 3);
	assertTrue (strings[0] == "123 456");
	assertTrue (strings[1] == "123");
	assertTrue (strings[2] == "456");

	assertTrue (re.split("abc123 456def", 0, strings) == 3);
	assertTrue (strings.size() == 3);
	assertTrue (strings[0] == "123 456");
	assertTrue (strings[1] == "123");
	assertTrue (strings[2] == "456");
}


void RegularExpressionTest::testSubst1()
{
	RegularExpression re("[0-9]+");
	std::string s = "123";
	assertTrue (re.subst(s, "ABC") == 1);
	assertTrue (s == "ABC");
	assertTrue (re.subst(s, "123") == 0);

	s = "123";
	assertTrue (re.subst(s, "AB$0CD") == 1);
	assertTrue (s == "AB123CD");

	s = "123";
	assertTrue (re.subst(s, "AB$1CD") == 1);
	assertTrue (s == "ABCD");

	s = "123";
	assertTrue (re.subst(s, "AB$2CD") == 1);
	assertTrue (s == "ABCD");

	s = "123";
	assertTrue (re.subst(s, "AB$$CD") == 1);
	assertTrue (s == "AB$$CD");

	s = "123";
	assertTrue (re.subst(s, "AB$0CD", RegularExpression::RE_NO_VARS) == 1);
	assertTrue (s == "AB$0CD");
}


void RegularExpressionTest::testSubst2()
{
	RegularExpression re("([0-9]+) ([0-9]+)");
	std::string s = "123 456";
	assertTrue (re.subst(s, "$2-$1") == 1);
	assertTrue (s == "456-123");
}


void RegularExpressionTest::testSubst3()
{
	RegularExpression re("[0-9]+");
	std::string s = "123 456 789";
	assertTrue (re.subst(s, "n", RegularExpression::RE_GLOBAL) == 3);
	assertTrue (s == "n n n");
}


void RegularExpressionTest::testSubst4()
{
	RegularExpression re("[0-9]+");
	std::string s = "ABC 123 456 789 DEF";
	assertTrue (re.subst(s, "n", RegularExpression::RE_GLOBAL) == 3);
	assertTrue (s == "ABC n n n DEF");
}


void RegularExpressionTest::testSubst5()
{
	RegularExpression re("\\s+$", RegularExpression::RE_MULTILINE | RegularExpression::RE_NEWLINE_ANYCRLF);
	std::string s = "ABC 123  \n456 789 \nDEF  ";
	assertTrue (re.subst(s, "", RegularExpression::RE_GLOBAL) == 3);
	assertTrue (s == "ABC 123\n456 789\nDEF");
}


void RegularExpressionTest::testDefaultNewline()
{
	RegularExpression::Match match;

	RegularExpression line("^b$", RegularExpression::RE_MULTILINE);
	assertTrue (line.match("a\nb\nc", 0, match) == 1);
	assertTrue (match.offset == 2);
	assertTrue (line.match("a\rb\rc", 0, match) == 0);

	RegularExpression dot("a.b");
	assertTrue (dot.match("a\rb", 0, match) == 1);
	assertTrue (dot.match("a\nb", 0, match) == 0);

	RegularExpression atEnd("b$");
	assertTrue (atEnd.match("ab\n", 0, match) == 1);
	assertTrue (match.offset == 1);
	assertTrue (atEnd.match("ab\r", 0, match) == 0);

	RegularExpression lineLF("^b$", RegularExpression::RE_MULTILINE | RegularExpression::RE_NEWLINE_LF);
	assertTrue (lineLF.match("a\nb\nc", 0, match) == 1);

	RegularExpression lineCR("^b$", RegularExpression::RE_MULTILINE | RegularExpression::RE_NEWLINE_CR);
	assertTrue (lineCR.match("a\rb\rc", 0, match) == 1);
	assertTrue (match.offset == 2);
	assertTrue (lineCR.match("a\nb\nc", 0, match) == 0);
}


void RegularExpressionTest::testStaticMatchOptions()
{
	assertTrue (RegularExpression::match("a\rb", "a.b"));
	assertTrue (!RegularExpression::match("a\rb", "a.b", RegularExpression::RE_NEWLINE_CR));
	assertTrue (RegularExpression::match("a\nb", "a.b", RegularExpression::RE_NEWLINE_CR));
	assertTrue (RegularExpression::match("b", "(?<n>a)|(?<n>b)", RegularExpression::RE_DUPNAMES));
}


void RegularExpressionTest::testSubstEmptyMatch()
{
	// a pattern that matches the empty string only
	RegularExpression none("x*");
	std::string s = "abc";
	assertEqual (4, none.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-a-b-c-", s);

	s = "abc";
	assertEqual (1, none.subst(s, "-"));
	assertEqual ("-abc", s);

	s = "";
	assertEqual (1, none.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-", s);

	// the empty string matches after a match that is not empty, and before one
	RegularExpression some("b*");
	s = "abc";
	assertEqual (4, some.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-a--c-", s);

	// a match that is not empty at the position of an empty match
	RegularExpression lazy("a??");
	s = "ab";
	assertEqual (4, lazy.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("---b-", s);

	s = "axb";
	assertEqual (1, none.subst(s, "-", RegularExpression::RE_GLOBAL | RegularExpression::RE_NOTEMPTY));
	assertEqual ("a-b", s);

	// assertions match the empty string
	RegularExpression begin("^");
	s = "abc";
	assertEqual (1, begin.subst(s, "> ", RegularExpression::RE_GLOBAL));
	assertEqual ("> abc", s);

	RegularExpression end("$");
	s = "abc";
	assertEqual (1, end.subst(s, "!"));
	assertEqual ("abc!", s);

	RegularExpression boundary("\\b");
	s = "ab cd";
	assertEqual (4, boundary.subst(s, "|", RegularExpression::RE_GLOBAL));
	assertEqual ("|ab| |cd|", s);

	RegularExpression tail(",?$");
	s = "a,b";
	assertEqual (1, tail.subst(s, ";", RegularExpression::RE_GLOBAL));
	assertEqual ("a,b;", s);

	s = "a,b,";
	assertEqual (2, tail.subst(s, ";", RegularExpression::RE_GLOBAL));
	assertEqual ("a,b;;", s);

	// the search goes on after a complete UTF-8 sequence
	RegularExpression utf8("x*", RegularExpression::RE_UTF8);
	s = "a\xC3\xA4" "b";
	assertEqual (4, utf8.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-a-\xC3\xA4-b-", s);

	// and after a complete CR LF pair, if that is a newline
	RegularExpression crlf("x*", RegularExpression::RE_NEWLINE_CRLF);
	s = "a\r\nb";
	assertEqual (4, crlf.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-a-\r\n-b-", s);

	RegularExpression lf("x*", RegularExpression::RE_NEWLINE_LF);
	s = "a\r\nb";
	assertEqual (5, lf.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-a-\r-\n-b-", s);

	// but not if the pattern matches LF itself
	RegularExpression crlfOrLf("x*|\\n", RegularExpression::RE_NEWLINE_CRLF);
	s = "\r\n";
	assertEqual (4, crlfOrLf.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-\r---", s);
}


void RegularExpressionTest::testSubstSearchesUnchangedSubject()
{
	// the begin of the subject stays where it was
	RegularExpression first("^a");
	std::string s = "aaa";
	assertEqual (1, first.subst(s, "", RegularExpression::RE_GLOBAL));
	assertEqual ("aa", s);

	// a lookbehind assertion does not see a replacement
	RegularExpression after("(?<=a)b");
	s = "abb";
	assertEqual (1, after.subst(s, "a", RegularExpression::RE_GLOBAL));
	assertEqual ("aab", s);

	// a replacement that matches the pattern is not replaced again
	RegularExpression a("a");
	s = "aXa";
	assertEqual (2, a.subst(s, "aa", RegularExpression::RE_GLOBAL));
	assertEqual ("aaXaa", s);

	// an error leaves the subject as it was
	RegularExpression utf8("b", RegularExpression::RE_UTF8);
	s = "ab\xFF" "b";
	try
	{
		utf8.subst(s, "c", RegularExpression::RE_GLOBAL);
		failmsg("invalid UTF-8 - must throw");
	}
	catch (RegularExpressionException&)
	{
	}
	assertEqual ("ab\xFF" "b", s);

	// also if the error follows replacements
	constexpr std::size_t LIMIT_EXCEEDING_LENGTH = 24;
	RegularExpression limited("(*LIMIT_MATCH=1000)(?:a+)+b|x");
	const std::string original = std::string("x x ") + std::string(LIMIT_EXCEEDING_LENGTH, 'a');
	s = original;
	try
	{
		limited.subst(s, "y", RegularExpression::RE_GLOBAL);
		failmsg("match limit exceeded - must throw");
	}
	catch (RegularExpressionException&)
	{
	}
	assertTrue (s == original);
}


void RegularExpressionTest::testSubstUnsetGroup()
{
	RegularExpression either("(a)|(b)");
	std::string s = "ab";
	assertEqual (2, either.subst(s, "[$1$2]", RegularExpression::RE_GLOBAL));
	assertEqual ("[a][b]", s);

	s = "b";
	assertEqual (1, either.subst(s, "[$1]"));
	assertEqual ("[]", s);

	RegularExpression optional("(a)?(b)(c)?");
	s = "b";
	assertEqual (1, optional.subst(s, "$3$2$1$0"));
	assertEqual ("bb", s);
}


void RegularExpressionTest::testSubstOffset()
{
	RegularExpression re("a");
	std::string s = "aaaa";
	assertEqual (2, re.subst(s, 2, "b", RegularExpression::RE_GLOBAL));
	assertEqual ("aabb", s);

	s = "aaaa";
	assertEqual (1, re.subst(s, 2, "b"));
	assertEqual ("aaba", s);

	s = "aaaa";
	assertEqual (0, re.subst(s, 4, "b", RegularExpression::RE_GLOBAL));
	assertEqual (0, re.subst(s, 5, "b", RegularExpression::RE_GLOBAL));
	assertEqual ("aaaa", s);

	// the subject before the offset is still there for the pattern
	RegularExpression after("(?<=a)b");
	s = "abab";
	assertEqual (2, after.subst(s, 1, "c", RegularExpression::RE_GLOBAL));
	assertEqual ("acac", s);

	// the subject before the offset is not valid UTF-8 and is not checked
	RegularExpression utf8("b", RegularExpression::RE_UTF8);
	s = "\x80" "abab";
	assertEqual (2, utf8.subst(s, 1, "c", RegularExpression::RE_GLOBAL));
	assertTrue (s == "\x80" "acac");

	RegularExpression end("$");
	s = "abc";
	assertEqual (1, end.subst(s, 3, "!", RegularExpression::RE_GLOBAL));
	assertEqual ("abc!", s);
}


void RegularExpressionTest::testSubstManyMatches()
{
	const int count = 20000;
	std::string s;
	std::string shorter;
	std::string longer;
	for (int i = 0; i < count; ++i)
	{
		s += "ab12 ";
		shorter += "ab# ";
		longer += "ab<12> ";
	}

	RegularExpression re("[0-9]+");
	std::string subject = s;
	assertEqual (count, re.subst(subject, "#", RegularExpression::RE_GLOBAL));
	assertTrue (subject == shorter);

	subject = s;
	assertEqual (count, re.subst(subject, "<$0>", RegularExpression::RE_GLOBAL));
	assertTrue (subject == longer);

	RegularExpression utf8("[0-9]+", RegularExpression::RE_UTF8);
	subject = s;
	assertEqual (count, utf8.subst(subject, "#", RegularExpression::RE_GLOBAL));
	assertTrue (subject == shorter);
}


void RegularExpressionTest::testSubstSplitCharacter()
{
	// \C matches one byte of a UTF-8 character. The search for the
	// next match cannot start inside the character, and the subject
	// stays as it was.
	RegularExpression re("\\C", RegularExpression::RE_UTF8);
	std::string s = "a\xC3\xA4";
	try
	{
		re.subst(s, "x", RegularExpression::RE_GLOBAL);
		failmsg("match ends inside a character - must throw");
	}
	catch (RegularExpressionException&)
	{
	}
	assertTrue (s == "a\xC3\xA4");

	try
	{
		re.subst(s, "x", RegularExpression::RE_GLOBAL | RegularExpression::RE_NO_UTF8_CHECK);
		failmsg("match ends inside a character - must throw");
	}
	catch (RegularExpressionException&)
	{
	}
	assertTrue (s == "a\xC3\xA4");

	assertEqual (1, re.subst(s, "x"));
	assertTrue (s == "x\xC3\xA4");
}


void RegularExpressionTest::testSubstOne()
{
	class Substitution: public RegularExpression
	{
	public:
		using RegularExpression::RegularExpression;
		using RegularExpression::substOne;
	};

	Substitution re("[0-9]+");
	std::string s = "ab 12 cd 345";
	std::string::size_type pos = re.substOne(s, 0, "<$0>", 0);
	assertEqual ("ab <12> cd 345", s);
	assertTrue (pos == 7);

	pos = re.substOne(s, pos, "n", 0);
	assertEqual ("ab <12> cd n", s);
	assertTrue (pos == 12);

	pos = re.substOne(s, pos, "n", 0);
	assertEqual ("ab <12> cd n", s);
	assertTrue (pos == std::string::npos);

	// RE_GLOBAL does not apply to substOne()
	s = "1 2 3";
	pos = re.substOne(s, 0, "n", RegularExpression::RE_GLOBAL);
	assertEqual ("n 2 3", s);
	assertTrue (pos == 1);

	// the end of the subject is searched, too
	Substitution end("$");
	s = "abc";
	pos = end.substOne(s, 3, "!", 0);
	assertEqual ("abc!", s);
	assertTrue (pos == 4);
}


void RegularExpressionTest::testSubstAnchored()
{
	// an anchored search does not go on after a match of the empty string
	RegularExpression space("\\s*");
	std::string s = "  a b";
	assertEqual (2, space.subst(s, "", RegularExpression::RE_ANCHORED | RegularExpression::RE_GLOBAL));
	assertEqual ("a b", s);

	RegularExpression none("x*");
	s = "ab";
	assertEqual (1, none.subst(s, "-", RegularExpression::RE_ANCHORED | RegularExpression::RE_GLOBAL));
	assertEqual ("-ab", s);

	RegularExpression anchored("x*", RegularExpression::RE_ANCHORED);
	s = "ab";
	assertEqual (1, anchored.subst(s, "-", RegularExpression::RE_GLOBAL));
	assertEqual ("-ab", s);
}


void RegularExpressionTest::testError()
{
	try
	{
		RegularExpression re("(0-9]");
		failmsg("bad regexp - must throw exception");
	}
	catch (RegularExpressionException&)
	{
	}
}


void RegularExpressionTest::testGroup()
{
	RegularExpression::MatchVec matches;
	RegularExpression re("(?P<group1>[a-z]+) (?P<group2>[0-9]+)");
	assertTrue (re.match("abcd 1234", 0, matches) == 3);
	assertTrue (matches[0].name == "");
	assertTrue (matches[1].name == "group1");
	assertTrue (matches[2].name == "group2");
}


void RegularExpressionTest::testMatchCaptureGroupCount()
{
	// Reproduces a bug where the MatchVec overload of match() returned
	// only 1 result (full match) instead of 2 (full match + capture group).
	// This caused JSONConfiguration::getIndexes() to fail when parsing
	// array indices like "prop3[1]" because matches[1] was missing.
	RegularExpression re("\\[([0-9]+)\\]");
	RegularExpression::MatchVec matches;

	assertTrue (re.match("prop3[1]", 0, matches) == 2);
	assertTrue (matches.size() == 2);
	// matches[0] is the full match: "[1]"
	assertTrue (matches[0].offset == 5);
	assertTrue (matches[0].length == 3);
	// matches[1] is the captured group: "1"
	assertTrue (matches[1].offset == 6);
	assertTrue (matches[1].length == 1);

	// Verify the captured substring is the index number
	std::string num("prop3[1]", matches[1].offset, matches[1].length);
	assertTrue (num == "1");

	// Also test with a multi-digit index
	assertTrue (re.match("arr[42]", 0, matches) == 2);
	assertTrue (matches.size() == 2);
	assertTrue (matches[0].offset == 3);
	assertTrue (matches[0].length == 4);
	assertTrue (matches[1].offset == 4);
	assertTrue (matches[1].length == 2);

	std::string num2("arr[42]", matches[1].offset, matches[1].length);
	assertTrue (num2 == "42");
}


void RegularExpressionTest::setUp()
{
}


void RegularExpressionTest::tearDown()
{
}


CppUnit::Test* RegularExpressionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RegularExpressionTest");

	CppUnit_addTest(pSuite, RegularExpressionTest, testIndex);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch1);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch2);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch3);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch4);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch5);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatch6);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatchDateTime);
	CppUnit_addTest(pSuite, RegularExpressionTest, testExtract);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSplit1);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSplit2);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubst1);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubst2);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubst3);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubst4);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubst5);
	CppUnit_addTest(pSuite, RegularExpressionTest, testDefaultNewline);
	CppUnit_addTest(pSuite, RegularExpressionTest, testStaticMatchOptions);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstEmptyMatch);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstSearchesUnchangedSubject);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstUnsetGroup);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstOffset);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstManyMatches);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstSplitCharacter);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstOne);
	CppUnit_addTest(pSuite, RegularExpressionTest, testSubstAnchored);
	CppUnit_addTest(pSuite, RegularExpressionTest, testError);
	CppUnit_addTest(pSuite, RegularExpressionTest, testGroup);
	CppUnit_addTest(pSuite, RegularExpressionTest, testMatchCaptureGroupCount);

	return pSuite;
}
