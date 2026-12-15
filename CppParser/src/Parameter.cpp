//
// Parameter.cpp
//
// Library: CppParser
// Package: SymbolTable
// Module:  Parameter
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/CppParser/Parameter.h"
#include "Poco/CppParser/NameSpace.h"
#include "Poco/CppParser/TypeDef.h"
#include "Poco/CppParser/Utility.h"
#include "Poco/String.h"
#include "Poco/NumberFormatter.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Ascii.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>


using namespace std::string_literals;


namespace Poco::CppParser {


namespace {


constexpr std::string_view ATTRIBUTE_LIST_OPEN("[[");
constexpr std::string_view ATTRIBUTE_LIST_CLOSE("]]");


// Words that end a parameter declaration without a name
constexpr auto TYPE_KEYWORDS = std::to_array<std::string_view>({
	"char", "char8_t", "char16_t", "char32_t", "wchar_t", "bool", "short", "int", "long", "signed", "unsigned",
	"float", "double", "void", "auto", "const", "volatile"});


// Words that do not name a type on their own
constexpr auto TYPE_QUALIFIERS = std::to_array<std::string_view>({
	"const", "volatile", "struct", "class", "enum", "union", "typename"});


// Words after the parameter list of a function type
constexpr auto FUNCTION_QUALIFIERS = std::to_array<std::string_view>({"const", "volatile", "noexcept"});


[[nodiscard]] std::vector<std::string> splitWords(const std::string& text)
{
	const Poco::StringTokenizer tokenizer(text, " \t", Poco::StringTokenizer::TOK_IGNORE_EMPTY);
	return std::vector<std::string>(tokenizer.begin(), tokenizer.end());
}


} // namespace


int Parameter::_count(0);


Parameter::Parameter(const std::string& decl, Function* /*pFunction*/):
	Decl(handleDecl(decl), nullptr), // handle init values
	_type(),
	_isRef(false),
	_isPointer(false),
	_isConst(false)
{
	std::size_t pos = declaration().rfind(name());
	std::string tmp;
	if (pos == 0 && name().size() == declaration().size())
		tmp = declaration();
	else
		tmp = declaration().substr(0, pos);
	_type = Poco::trim(tmp);
	std::size_t rightCut = _type.size();
	while (rightCut > 0 && (_type[rightCut-1] == '&' || _type[rightCut-1] == '*' || _type[rightCut-1] == '\t' || _type[rightCut-1] == ' '))
	{
		if (_type[rightCut-1] == '&')
			_isRef = true;
		if (_type[rightCut-1] == '*')
			_isPointer = true;
		--rightCut;
	}
	_type = Poco::trim(_type.substr(0, rightCut));
	if (_type.find("const ") == 0)
	{
		_isConst = true;
		_type = _type.substr(6);
	}
	if (_type.find("const\t") == 0)
	{
		_type = _type.substr(6);
		_isConst = true;
	}

	Poco::trimInPlace(_type);
	pos = decl.find("=");
	_hasDefaultValue = (pos != std::string::npos);
	if (_hasDefaultValue)
	{
		_defaultDecl = decl.substr(pos + 1);
		Poco::trimInPlace(_defaultDecl);
		std::size_t posStart = _defaultDecl.find("(");
		std::size_t posEnd = _defaultDecl.rfind(")");
		if (posStart != std::string::npos && posEnd != std::string::npos)
		{
			_defaultValue = _defaultDecl.substr(posStart + 1, posEnd-posStart - 1);
		}
		else
		{
			poco_assert (posStart == std::string::npos && posEnd == std::string::npos);
			_defaultValue = _defaultDecl;
		}
		Poco::trimInPlace(_defaultValue);
	}
}


Parameter::~Parameter()
{
}


Symbol::Kind Parameter::kind() const
{
	return Symbol::SYM_PARAMETER;
}


bool Parameter::vectorType(const std::string& type, NameSpace* pNS)
{
	bool ret = type.find("vector") != std::string::npos;
	if (!ret)
	{
		Symbol* pSym = pNS->lookup(type);
		if (pSym)
		{
			if (pSym->kind() == Symbol::SYM_TYPEDEF)
			{
				TypeDef* pType = static_cast<TypeDef*>(pSym);
				ret = pType->baseType().find("vector") != std::string::npos;
			}
			else if (pSym->kind() == Symbol::SYM_TYPEALIAS)
			{
				TypeAlias* pType = static_cast<TypeAlias*>(pSym);
				ret = pType->baseType().find("vector") != std::string::npos;
			}
		}
	}
	return ret;
}


std::string Parameter::signatureType(std::string_view decl, bool unqualified)
{
	std::string text(decl);
	std::size_t attributePos = text.find(ATTRIBUTE_LIST_OPEN);
	while (attributePos != std::string::npos)
	{
		const std::size_t closePos = text.find(ATTRIBUTE_LIST_CLOSE, attributePos);
		const std::size_t end = closePos == std::string::npos ? text.size() : closePos + ATTRIBUTE_LIST_CLOSE.size();
		text.replace(attributePos, end - attributePos, " ");
		attributePos = text.find(ATTRIBUTE_LIST_OPEN, attributePos);
	}
	if (const std::size_t defaultPos = text.find('='); defaultPos != std::string::npos)
		text.resize(defaultPos);
	std::vector<std::string> words = splitWords(text);
	const bool isDeclarator = endsWithDeclarator(words);
	if (endsWithName(words))
		words.pop_back();
	// A top-level const of a parameter passed by value or of a pointer does not change the signature.
	// The const of an array or a function pointer declarator belongs to the elements or the result.
	bool byValue = !isDeclarator;
	int templateDepth = 0;
	for (const char c: text)
	{
		if (c == '<')
			++templateDepth;
		else if (c == '>')
			--templateDepth;
		else if (templateDepth == 0 && (c == '*' || c == '&'))
			byValue = false;
	}
	if (byValue && !words.empty() && words.front() == "const")
		words.erase(words.begin());
	if (words.size() > 1 && words.back() == "const" && (byValue || words[words.size() - 2].ends_with('*')))
		words.pop_back();
	std::string type = Poco::cat(" "s, words.begin(), words.end());
	if (isDeclarator)
		eraseDeclaratorName(type);
	if (unqualified)
	{
		std::size_t pos = 0;
		while ((pos = type.find("::", pos)) != std::string::npos)
		{
			std::size_t start = pos;
			while (start > 0 && isIdent(type[start - 1])) --start;
			type.erase(start, pos + 2 - start);
			pos = start;
		}
	}
	return type;
}


bool Parameter::endsWithDeclarator(const std::vector<std::string>& words)
{
	auto it = words.rbegin();
	while (it != words.rend() && (*it == "&" || *it == "&&")) ++it;
	if (it == words.rend()) return false;
	if (it->ends_with(']')) return true;
	// the parser writes qualifiers and a name after ')' without a space, as in "(int)const" or "decltype (x)n"
	const std::size_t close = it->rfind(')');
	if (close == std::string::npos) return false;
	return std::ranges::all_of(std::string_view(*it).substr(close + 1), isIdent);
}


bool Parameter::endsWithName(const std::vector<std::string>& words)
{
	if (words.size() < 2) return false;
	const std::string& last = words.back();
	const auto isQualifier = [](const std::string& word)
	{
		return std::ranges::find(TYPE_QUALIFIERS, word) != TYPE_QUALIFIERS.end();
	};
	return !Poco::Ascii::isDigit(last.front()) && std::ranges::all_of(last, isIdent) &&
		std::ranges::find(TYPE_KEYWORDS, last) == TYPE_KEYWORDS.end() &&
		!std::ranges::all_of(words.begin(), words.end() - 1, isQualifier);
}


void Parameter::eraseDeclaratorName(std::string& type)
{
	// The name of a pointer or a reference to a function or an array ends a parenthesized
	// declarator, as in "void (C::* name)(int)" or "int (& name)[3]".
	std::size_t close = type.find(')');
	while (close != std::string::npos)
	{
		std::size_t nameStart = close;
		while (nameStart > 0 && isIdent(type[nameStart - 1])) --nameStart;
		std::size_t declaratorEnd = nameStart;
		while (declaratorEnd > 0 && type[declaratorEnd - 1] == ' ') --declaratorEnd;
		const char before = declaratorEnd > 0 ? type[declaratorEnd - 1] : ' ';
		if (nameStart < close && (before == '*' || before == '&'))
		{
			type.erase(declaratorEnd, close - declaratorEnd);
			return;
		}
		close = type.find(')', close + 1);
	}
	// a name after a parenthesized type, as in "decltype (x)name"
	if (const std::size_t lastClose = type.rfind(')'); lastClose != std::string::npos)
	{
		const std::string_view suffix = std::string_view(type).substr(lastClose + 1);
		if (!suffix.empty() && std::ranges::all_of(suffix, isIdent) &&
			std::ranges::find(FUNCTION_QUALIFIERS, suffix) == FUNCTION_QUALIFIERS.end())
		{
			type.erase(lastClose + 1);
			return;
		}
	}
	const std::size_t bracket = type.find('[');
	if (bracket == std::string::npos) return;
	std::size_t nameStart = bracket;
	while (nameStart > 0 && isIdent(type[nameStart - 1])) --nameStart;
	if (nameStart < bracket && endsWithName(splitWords(type.substr(0, bracket))))
	{
		while (nameStart > 0 && type[nameStart - 1] == ' ') --nameStart;
		type.erase(nameStart, bracket - nameStart);
	}
}


std::string Parameter::handleDecl(const std::string& decl)
{
	std::size_t pos = decl.find('=');
	std::string result(decl.substr(0, pos));
	// now check if we have to add a paramName
	Poco::trimInPlace(result);
	const std::vector<std::string> words = splitWords(result);
	const bool isEllipsis = !words.empty() && words.back().ends_with("...");
	if (!endsWithName(words) && !endsWithDeclarator(words) && !isEllipsis)
	{
		result.append(" ");
		result.append("param");
		result.append(Poco::NumberFormatter::format(++_count));
		//never add the default val it breaks the upper class parser
	}
	return result;
}


} // namespace Poco::CppParser
