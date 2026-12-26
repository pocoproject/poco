//
// Parser.cpp
//
// Library: CppParser
// Package: CppParser
// Module:  Parser
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/CppParser/Parser.h"
#include "Poco/CppParser/Concept.h"
#include "Poco/CppParser/CppToken.h"
#include "Poco/CppParser/Decl.h"
#include "Poco/CppParser/Enum.h"
#include "Poco/CppParser/EnumValue.h"
#include "Poco/CppParser/Function.h"
#include "Poco/CppParser/NameSpace.h"
#include "Poco/CppParser/Parameter.h"
#include "Poco/CppParser/Struct.h"
#include "Poco/CppParser/TypeDef.h"
#include "Poco/CppParser/Variable.h"
#include "Poco/CppParser/AttributesParser.h"
#include "LineMarker.h"
#include "Poco/Path.h"
#include "Poco/String.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <ios>
#include <istream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <cctype>


using Poco::Token;
using Poco::WhitespaceToken;
using Poco::Path;
using Poco::NumberFormatter;
using Poco::SyntaxException;
using Poco::icompare;
using Poco::trimInPlace;
using namespace std::string_literals;


namespace Poco::CppParser {


// Context-sensitive identifiers (not reserved keywords in C++,
// but have special meaning in certain contexts)
static const std::string ID_OVERRIDE("override");
static const std::string ID_FINAL("final");


namespace {


// Compiler-specific attributes with a parenthesized argument
constexpr std::string_view ID_DECLSPEC("__declspec");
constexpr std::string_view ID_ATTRIBUTE("__attribute__");


[[nodiscard]] bool isVendorAttribute(const Token* pToken)
{
	return pToken->is(Token::IDENTIFIER_TOKEN) && (pToken->asString() == ID_DECLSPEC || pToken->asString() == ID_ATTRIBUTE);
}


// Returns the declaration that a definition outside its class or namespace defines, or null.
[[nodiscard]] Function* findDeclaration(const NameSpace& current, const std::string& name,
	const std::vector<std::string>& params, bool isConst)
{
	const Symbol* pFirst = current.lookup(name);
	if (pFirst == nullptr || pFirst->nameSpace() == nullptr)
		return nullptr;

	std::vector<Function*> candidates;
	for (const auto& [memberName, pSymbol]: *pFirst->nameSpace())
	{
		if (memberName == pFirst->name() && pSymbol->kind() == Symbol::SYM_FUNCTION)
			candidates.push_back(static_cast<Function*>(pSymbol));
	}
	const auto single = [](const std::vector<Function*>& functions)
	{
		return functions.size() == 1 ? functions.front() : nullptr;
	};
	if (candidates.size() <= 1) return single(candidates);

	std::erase_if(candidates, [&](const Function* pFunc)
	{
		return static_cast<std::size_t>(pFunc->countParameters()) != params.size() || pFunc->isConst() != isConst;
	});
	if (candidates.size() <= 1) return single(candidates);

	const auto withParameterTypes = [&](bool unqualified)
	{
		std::vector<Function*> matches;
		std::ranges::copy_if(candidates, std::back_inserter(matches), [&](const Function* pFunc)
		{
			return std::ranges::equal(params, *pFunc, {},
				[&](const std::string& param) { return Parameter::signatureType(param, unqualified); },
				[&](const Parameter* pParam) { return Parameter::signatureType(pParam->declaration(), unqualified); });
		});
		return matches;
	};
	auto matches = withParameterTypes(false);
	if (matches.empty()) matches = withParameterTypes(true);
	return single(matches);
}


} // namespace


Parser::Parser(NameSpace::SymbolTable& gst, const std::string& file, std::istream& istr):
	_gst(gst),
	_input(istr),
	_istr(istr),
	_tokenizer(_istr),
	_file(file),
	_currentDirectory(Path::current())
{
	Path p(file);
	p.makeAbsolute(_currentDirectory);
	_path = p.toString();
	_currentPath = _path;

	_nsStack.push_back(NameSpace::root());
}


Parser::~Parser() = default;


inline bool Parser::isIdentifier(const Token* pToken)
{
	return pToken->is(Token::IDENTIFIER_TOKEN) || isOperator(pToken, OperatorToken::OP_DBL_COLON);
}


inline bool Parser::isOperator(const Token* pToken, int kind)
{
	return pToken->is(Token::OPERATOR_TOKEN) && pToken->asInteger() == kind;
}


inline bool Parser::isKeyword(const Token* pToken, int kind)
{
	return pToken->is(Token::KEYWORD_TOKEN) && pToken->asInteger() == kind;
}


inline bool Parser::isConjunction(const Token* pToken)
{
	return isOperator(pToken, OperatorToken::OP_AND) || isOperator(pToken, OperatorToken::OP_OR) ||
		isKeyword(pToken, IdentifierToken::KW_AND) || isKeyword(pToken, IdentifierToken::KW_OR);
}


inline bool Parser::isEOF(const Token* pToken)
{
	return pToken->is(Token::EOF_TOKEN);
}


void Parser::expectOperator(const Token* pToken, int kind, const std::string& msg)
{
	if (!isOperator(pToken, kind))
		syntaxError(msg + ", found " + pToken->tokenString());
}


void Parser::syntaxError(const std::string& msg)
{
	throw SyntaxException("Expected", msg);
}


inline void Parser::append(std::string& decl, const std::string& token)
{
	if (!decl.empty())
	{
		char last = decl[decl.length() - 1];
		if (token != "::" &&
			token != "." &&
			token != ")" &&
			token != "->" &&
			token != "," &&
			token != "[" &&
			token != "]" &&
			token != "[[" &&
			token != "]]" &&
			last != '~' &&
			last != ':' &&
			last != '(' &&
			last != ')' &&
			last != '[' &&
			last != ']' &&
			last != ' '
			)
			decl.append(" ");
	}
	decl.append(token);
	if (token == "const"
	 || token == "constexpr"
	 || token == "static"
	 || token == "mutable"
	 || token == "inline"
	 || token == "virtual"
	 || token == "volatile"
	 || token == "register"
	 || token == "thread_local")
		decl.append(" ");
}


inline void Parser::append(std::string& decl, const Token* pToken)
{
	poco_check_ptr (pToken);
	append(decl, pToken->tokenString());
}


void Parser::parse()
{
	try
	{
		const Token* pNext = next();
		pNext = parseFile(pNext);
		if (!isEOF(pNext))
			syntaxError("Additional tokens behind supposed EOF");
	}
	catch (SyntaxException& exc)
	{
		std::string m(exc.message());
		std::string where(_currentPath);
		where.append("(");
		where.append(NumberFormatter::format(_istr.getCurrentLineNumber()));
		where.append(")");
		throw SyntaxException(m, where);
	}
}


const Token* Parser::parseFile(const Token* pNext)
{
	while (pNext->is(Token::IDENTIFIER_TOKEN) || pNext->is(Token::KEYWORD_TOKEN) || isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
	{
		switch (pNext->asInteger())
		{
		case IdentifierToken::KW_NAMESPACE:
			pNext = parseNameSpace(pNext);
			break;
		case IdentifierToken::KW_STRUCT:
		case IdentifierToken::KW_CLASS:
		case IdentifierToken::KW_UNION:
			pNext = parseClass(pNext);
			break;
		case IdentifierToken::KW_TEMPLATE:
			pNext = parseTemplate(pNext);
			break;
		case IdentifierToken::KW_TYPEDEF:
			pNext = parseTypeDef(pNext);
			break;
		case IdentifierToken::KW_USING:
			pNext = parseUsing(pNext);
			break;
		case IdentifierToken::KW_ENUM:
			pNext = parseEnum(pNext);
			break;
		case IdentifierToken::KW_STATIC_ASSERT:
			pNext = parseStaticAssert(pNext);
			break;
		default:
			pNext = parseVarFunc(pNext);
		}
	}
	return pNext;
}


const Token* Parser::parseNameSpace(const Token* pNext, bool isInline)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_NAMESPACE));

	pNext = next();
	if (pNext->is(Token::IDENTIFIER_TOKEN))
	{
		_access = Symbol::ACC_PUBLIC;
		
		std::vector<std::string> namespaceNames;
		std::vector<bool> inlineFlags;
		
		// The first name is inline after the keyword: inline namespace A
		std::string name = pNext->tokenString();
		namespaceNames.push_back(name);
		inlineFlags.push_back(isInline);
		pNext = next();
		
		while (isOperator(pNext, OperatorToken::OP_DBL_COLON))
		{
			pNext = next();
			bool isInline = false;
			
			if (isKeyword(pNext, IdentifierToken::KW_INLINE))
			{
				isInline = true;
				pNext = next();
			}
			
			if (!pNext->is(Token::IDENTIFIER_TOKEN))
			{
				syntaxError("namespace name after ::");
			}
			
			namespaceNames.push_back(pNext->tokenString());
			inlineFlags.push_back(isInline);
			pNext = next();
		}

		if (isOperator(pNext, OperatorToken::OP_ASSIGN))
		{
			// namespace alias: namespace B = A::C;
			pNext = next();
			while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
			{
				pNext = next();
			}
			if (!isEOF(pNext)) pNext = next();
			return pNext;
		}

		expectOperator(pNext, OperatorToken::OP_OPENBRACE, "{");

		int nestLevel = 0;
		for (size_t i = 0; i < namespaceNames.size(); ++i)
		{
			auto* pSym = currentNameSpace()->lookupMember(namespaceNames[i]);
			auto* pNS = (pSym != nullptr &&
				(pSym->kind() == Symbol::SYM_NAMESPACE || pSym->kind() == Symbol::SYM_STRUCT))
				? static_cast<NameSpace*>(pSym) : nullptr;
			const bool undefined = (pNS == nullptr);
			if (undefined) 
				pNS = new NameSpace(namespaceNames[i], currentNameSpace(), inlineFlags[i]);
			else if (inlineFlags[i])
			{
				// If the namespace already exists but this declaration marks it as inline,
				// update the inline flag
				pNS->setInline(inlineFlags[i]);
			}
			// The global symbol table lists a namespace once, however many headers open it.
			const auto [itListed, itListedEnd] = _gst.equal_range(pNS->name());
			const bool listed = std::ranges::any_of(itListed, itListedEnd, [pNS](const auto& entry) { return entry.second == pNS; });
			pushNameSpace(pNS, -1, !listed);
			nestLevel++;
		}
		
		pNext = next();
		while (pNext->is(Token::IDENTIFIER_TOKEN) || pNext->is(Token::KEYWORD_TOKEN) || isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
		{
			switch (pNext->asInteger())
			{
			case IdentifierToken::KW_NAMESPACE:
				pNext = parseNameSpace(pNext);
				break;
			case IdentifierToken::KW_STRUCT:
			case IdentifierToken::KW_CLASS:
			case IdentifierToken::KW_UNION:
				pNext = parseClass(pNext);
				break;
			case IdentifierToken::KW_TEMPLATE:
				pNext = parseTemplate(pNext);
				break;
			case IdentifierToken::KW_TYPEDEF:
				pNext = parseTypeDef(pNext);
				break;
			case IdentifierToken::KW_USING:
				pNext = parseUsing(pNext);
				break;
			case IdentifierToken::KW_ENUM:
				pNext = parseEnum(pNext);
				break;
			case IdentifierToken::KW_STATIC_ASSERT:
				pNext = parseStaticAssert(pNext);
				break;
			default:
				pNext = parseVarFunc(pNext);
			}
		}
		expectOperator(pNext, OperatorToken::OP_CLOSBRACE, "}");
		pNext = next();
		
		// Pop all nested namespaces
		for (int i = 0; i < nestLevel; ++i)
		{
			popNameSpace();
		}
	}
	else if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
	{
		// Anonymous namespace (namespace { ... }) contains implementation
		// details not relevant for API documentation; skip the entire block.
		_pCurrentSymbol = nullptr;
		pNext = parseBlock(pNext);
		// documentation after a declaration that is not a symbol describes that declaration
		_doc.clear();
		return pNext;
	}
	else syntaxError("namespace name");
	return pNext;
}


const Token* Parser::parseClass(const Token* pNext)
{
	std::string decl;
	return parseClass(pNext, decl);
}


const Token* Parser::parseClass(const Token* pNext, std::string& decl)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_CLASS) || isKeyword(pNext, IdentifierToken::KW_STRUCT) || isKeyword(pNext, IdentifierToken::KW_UNION));

	_pCurrentSymbol = nullptr;
	bool isClass = isKeyword(pNext, IdentifierToken::KW_CLASS);
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	Symbol::Access prevAccess = _access;
	append(decl, pNext);
	Symbol::Access access;
	if (isKeyword(pNext, IdentifierToken::KW_CLASS))
		access = Symbol::ACC_PRIVATE;
	else
		access = Symbol::ACC_PUBLIC;
	pNext = next();
	std::string attrs;
	while (isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET) || isKeyword(pNext, IdentifierToken::KW_ALIGNAS) || isVendorAttribute(pNext))
	{
		if (isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
		{
			pNext = parseAttributes(pNext, attrs);
		}
		else
		{
			// alignment and compiler-specific attributes are not documented
			pNext = next();
			expectOperator(pNext, OperatorToken::OP_OPENPARENT, "(");
			pNext = parseBalanced(pNext, nullptr);
		}
	}
	if (!pNext->is(Token::IDENTIFIER_TOKEN))
		syntaxError("class/struct name");
	std::string name = pNext->tokenString();
	std::string qualifier;
	pNext = next();
	while (isOperator(pNext, OperatorToken::OP_DBL_COLON))
	{
		if (!qualifier.empty()) qualifier.append("::");
		qualifier.append(name);
		pNext = next();
		if (!pNext->is(Token::IDENTIFIER_TOKEN))
			syntaxError("class/struct name");
		name = pNext->tokenString();
		pNext = next();
	}

	bool isFinal = false;
	if (isIdentifier(pNext) && pNext->asString() == ID_FINAL)
	{
		pNext = next();
		isFinal = true;
	}
	if (!isOperator(pNext, OperatorToken::OP_SEMICOLON))
	{
		const bool isDefinition = isOperator(pNext, OperatorToken::OP_COLON) || isOperator(pNext, OperatorToken::OP_OPENBRACE);
		NameSpace* pScope = currentNameSpace();
		if (isDefinition && !qualifier.empty())
			pScope = dynamic_cast<NameSpace*>(pScope->lookup(qualifier));
		// skip a template specialization (the next token is <) and a class whose qualifier names no known class or namespace
		if (isOperator(pNext, OperatorToken::OP_LT) || pScope == nullptr)
		{
			// skip until at { bracket, then parseBlock to ignore it
			// (a declaration without a body ends at the semicolon)
			while (!isOperator(pNext, OperatorToken::OP_OPENBRACE) && !isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
				pNext = next();
			if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
				pNext = parseBlock(pNext); // skip after }
			// the documentation of the skipped class must not go to the next symbol
			_doc.clear();
			_attrs.clear();

			expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
			pNext = next();
			_access = prevAccess;
			_pCurrentSymbol = nullptr;
			return pNext;
		}
		if (isDefinition)
		{
			append(decl, name);
			Struct* pClass = new Struct(decl, isClass, pScope);
			pClass->setAttributeList(attrs);
			if (isFinal) pClass->makeFinal();
			// a member class defined outside its class has the access of its declaration in the class,
			// if the declaration is in the parsed file
			if (const auto itAccess = _memberClassAccess.find(pClass->fullName()); itAccess != _memberClassAccess.end())
				_access = itAccess->second;
			pushNameSpace(pClass, line);
			_access = access;
			if (isOperator(pNext, OperatorToken::OP_COLON))
				pNext = parseBaseClassList(next(), pClass);
			expectOperator(pNext, OperatorToken::OP_OPENBRACE, "{");
			pNext = parseClassMembers(pNext, pClass);
			expectOperator(pNext, OperatorToken::OP_CLOSBRACE, "}");
			pNext = next();
			expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
			popNameSpace();
		}
		else
		{
			append(decl, qualifier.empty() ? name : qualifier + "::" + name);
			return parseVarFunc(pNext, decl);
		}
	}
	else if (qualifier.empty() && currentNameSpace()->kind() == Symbol::SYM_STRUCT)
	{
		_memberClassAccess[currentNameSpace()->fullName() + "::" + name] = _access;
	}
	pNext = next();
	_access = prevAccess;
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseBaseClassList(const Token* pNext, Struct* pClass)
{
	while (isIdentifier(pNext) || pNext->is(Token::KEYWORD_TOKEN))
	{
		bool isVirtual = false;
		Symbol::Access acc = _access;
		while (pNext->is(Token::KEYWORD_TOKEN) && !isKeyword(pNext, IdentifierToken::KW_DECLTYPE))
		{
			switch (pNext->asInteger())
			{
			case IdentifierToken::KW_PUBLIC:
				acc = Symbol::ACC_PUBLIC;
				break;
			case IdentifierToken::KW_PROTECTED:
				acc = Symbol::ACC_PROTECTED;
				break;
			case IdentifierToken::KW_PRIVATE:
				acc = Symbol::ACC_PRIVATE;
				break;
			case IdentifierToken::KW_VIRTUAL:
				isVirtual = true;
				break;
			default:
				syntaxError("public, protected, private or virtual");
			}
			pNext = next();
		}
		std::string id;
		pNext = parseQualifiedId(pNext, id);
		pClass->addBase(id, acc, isVirtual);
		if (isOperator(pNext, OperatorToken::OP_COMMA))
			pNext = next();
	}
	return pNext;
}


const Token* Parser::parseClassMembers(const Token* pNext, Struct* /*pClass*/)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_OPENBRACE));

	pNext = next();
	while (pNext->is(Token::IDENTIFIER_TOKEN) || pNext->is(Token::KEYWORD_TOKEN) || isOperator(pNext, OperatorToken::OP_COMPL) || isOperator(pNext, OperatorToken::OP_DBL_COLON) || isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
	{
		switch (pNext->asInteger())
		{
		case IdentifierToken::KW_PRIVATE:
		case IdentifierToken::KW_PROTECTED:
		case IdentifierToken::KW_PUBLIC:
			pNext = parseAccess(pNext);
			break;
		case IdentifierToken::KW_STRUCT:
		case IdentifierToken::KW_CLASS:
		case IdentifierToken::KW_UNION:
			pNext = parseClass(pNext);
			break;
		case IdentifierToken::KW_TEMPLATE:
			pNext = parseTemplate(pNext);
			break;
		case IdentifierToken::KW_TYPEDEF:
			pNext = parseTypeDef(pNext);
			break;
		case IdentifierToken::KW_USING:
			pNext = parseUsing(pNext);
			break;
		case IdentifierToken::KW_ENUM:
			pNext = parseEnum(pNext);
			break;
		case IdentifierToken::KW_FRIEND:
			pNext = parseFriend(pNext);
			break;
		case IdentifierToken::KW_STATIC_ASSERT:
			pNext = parseStaticAssert(pNext);
			break;
		case OperatorToken::OP_COMPL:
		default:
			pNext = parseVarFunc(pNext);
		}
	}
	return pNext;
}


const Token* Parser::parseAccess(const Token* pNext)
{
	switch (pNext->asInteger())
	{
	case IdentifierToken::KW_PRIVATE:
		_access = Symbol::ACC_PRIVATE;
		break;
	case IdentifierToken::KW_PROTECTED:
		_access = Symbol::ACC_PROTECTED;
		break;
	case IdentifierToken::KW_PUBLIC:
		_access = Symbol::ACC_PUBLIC;
		break;
	}
	pNext = next();
	expectOperator(pNext, OperatorToken::OP_COLON, ":");
	return next();
}


const Token* Parser::parseTemplate(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_TEMPLATE));

	std::string decl;
	// A member template defined outside its class template has a template head for each
	// enclosing class template and one for itself; each head can have a requires clause.
	do
	{
		append(decl, pNext);
		pNext = next();
		expectOperator(pNext, OperatorToken::OP_LT, "<");
		pNext = parseTemplateArgs(pNext, decl);
		if (isKeyword(pNext, IdentifierToken::KW_REQUIRES))
		{
			pNext = parseRequiresClause(pNext, decl);
			// append() adds no space after a parenthesis, and the next specifier must stay a word of its own
			if (decl.ends_with(')')) decl += ' ';
		}
	}
	while (isKeyword(pNext, IdentifierToken::KW_TEMPLATE));
	if (isKeyword(pNext, IdentifierToken::KW_CONCEPT))
		return parseConcept(pNext, decl);
	else if (isKeyword(pNext, IdentifierToken::KW_CLASS) || isKeyword(pNext, IdentifierToken::KW_STRUCT) || isKeyword(pNext, IdentifierToken::KW_UNION))
		return parseClass(pNext, decl);
	else
		return parseVarFunc(pNext, decl);
}


const Token* Parser::parseTemplateArgs(const Token* pNext, std::string& decl)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_LT));

	append(decl, pNext);
	int depth = 1;
	pNext = next();
	while (depth > 0 && !isEOF(pNext))
	{
		// '<' and '>' in parentheses and braces are comparisons
		if (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE))
		{
			pNext = parseBalanced(pNext, &decl);
			continue;
		}
		append(decl, pNext);
		if (isOperator(pNext, OperatorToken::OP_LT))
			++depth;
		else if (isOperator(pNext, OperatorToken::OP_GT))
			--depth;
		else if (isOperator(pNext, OperatorToken::OP_SHR))
			depth -= 2;
		pNext = next();
	}
	return pNext;
}


const Token* Parser::parseRequiresClause(const Token* pNext, std::string& decl)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_REQUIRES));

	// A requires clause has no closing delimiter: it ends after the first
	// primary expression that is not followed by &&, ||, and or or.
	do
	{
		append(decl, pNext);
		pNext = next();
		if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
		{
			pNext = parseBalanced(pNext, &decl);
		}
		else if (isKeyword(pNext, IdentifierToken::KW_REQUIRES))
		{
			append(decl, pNext);
			pNext = next();
			if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
				pNext = parseBalanced(pNext, &decl);
			expectOperator(pNext, OperatorToken::OP_OPENBRACE, "{");
			pNext = parseBalanced(pNext, &decl);
		}
		else if (isKeyword(pNext, IdentifierToken::KW_TRUE) || isKeyword(pNext, IdentifierToken::KW_FALSE))
		{
			append(decl, pNext);
			pNext = next();
		}
		else if (isIdentifier(pNext) || isKeyword(pNext, IdentifierToken::KW_DECLTYPE))
		{
			std::string id;
			pNext = parseQualifiedId(pNext, id);
			append(decl, id);
		}
		else syntaxError("constraint expression");
	}
	while (isConjunction(pNext));
	return pNext;
}


const Token* Parser::parseConcept(const Token* pNext, std::string& decl)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_CONCEPT));

	_pCurrentSymbol = nullptr;
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	append(decl, pNext);
	pNext = next();
	if (!pNext->is(Token::IDENTIFIER_TOKEN))
		syntaxError("concept name");
	while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isOperator(pNext, OperatorToken::OP_CLOSBRACE) && !isEOF(pNext))
	{
		if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
		{
			pNext = parseBalanced(pNext, &decl);
		}
		else
		{
			append(decl, pNext);
			pNext = next();
		}
	}
	expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
	auto* pConcept = new Concept(decl, currentNameSpace());
	addSymbol(pConcept, line);

	pNext = next();
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseTypeDef(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_TYPEDEF));

	_pCurrentSymbol = nullptr;
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	std::string decl;
	while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
	{
		append(decl, pNext);
		pNext = next();
	}
	TypeDef* pTypeDef = new TypeDef(decl, currentNameSpace());
	addSymbol(pTypeDef, line);

	pNext = next();
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseUsing(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_USING));

	_pCurrentSymbol = nullptr;
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	pNext = next();
	if (isKeyword(pNext, IdentifierToken::KW_NAMESPACE))
	{
		pNext = next();
		if (isIdentifier(pNext))
		{
			std::string ns;
			pNext = parseIdentifier(pNext, ns);
			currentNameSpace()->importNameSpace(ns);
		}
		else syntaxError("identifier");
	}
	else if (isKeyword(pNext, IdentifierToken::KW_ENUM))
	{
		pNext = next();
		if (!isIdentifier(pNext))
			syntaxError("enumeration name");
		std::string name;
		pNext = parseIdentifier(pNext, name);
		currentNameSpace()->importEnum(name);
	}
	else
	{
		if (isIdentifier(pNext))
		{
			std::string id;
			pNext = parseIdentifier(pNext, id);
			std::string attrs;
			pNext = parseAttributes(pNext, attrs);
			if (isOperator(pNext, OperatorToken::OP_ASSIGN))
			{
				pNext = next();
				std::string decl("using ");
				decl += id;
				decl += " = ";
				while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
				{
					append(decl, pNext);
					pNext = next();
				}
				TypeAlias* pTypeAlias = new TypeAlias(decl, currentNameSpace());
				pTypeAlias->setAttributeList(attrs);
				addSymbol(pTypeAlias, line);
			}
			else
			{
				currentNameSpace()->importSymbol(id);
			}
		}
	}

	if (!isOperator(pNext, OperatorToken::OP_SEMICOLON))
		syntaxError("semicolon");
	pNext = next();
	// the documentation after a declaration that created no symbol describes that declaration
	if (_pCurrentSymbol == nullptr)
		_doc.clear();
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseFriend(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_FRIEND));

	_pCurrentSymbol = nullptr;
	// Friend declarations come in two forms:
	//   friend class Foo;                          - ends with ;
	//   friend bool operator==(A a, B b) { ... }  - inline definition ends with }
	// Skip the entire declaration in both cases.
	pNext = next();
	while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) &&
	       !isOperator(pNext, OperatorToken::OP_OPENBRACE) &&
	       !isEOF(pNext))
		pNext = next();

	if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
		pNext = parseBlock(pNext);
	else if (isOperator(pNext, OperatorToken::OP_SEMICOLON))
		pNext = next();
	_doc.clear();
	return pNext;
}


const Token* Parser::parseVarFunc(const Token* pNext)
{
	std::string decl;
	return parseVarFunc(pNext, decl);
}


const Token* Parser::parseVarFunc(const Token* pNext, std::string& decl)
{
	_pCurrentSymbol = nullptr;
	std::string attrs;
	pNext = parseAttributes(pNext, attrs);
	if (isKeyword(pNext, IdentifierToken::KW_EXTERN))
	{
		pNext = parseExtern(pNext);
	}
	else
	{
		while (isKeyword(pNext, IdentifierToken::KW_ALIGNAS))
		{
			// alignas takes a parenthesized argument and is part
			// of the declaration, not a function name
			append(decl, pNext);
			pNext = next();
			if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
			{
				pNext = parseBalanced(pNext, &decl);
			}
		}
		const auto isDeclaratorName = [&decl](const Token* pToken) { return pToken->is(Token::IDENTIFIER_TOKEN) && !decl.empty() && !decl.ends_with("::"); };
		bool endsWithName = isDeclaratorName(pNext);
		if (!isOperator(pNext, OperatorToken::OP_COLON) && !isKeyword(pNext, IdentifierToken::KW_DECLTYPE) && !isKeyword(pNext, IdentifierToken::KW_EXPLICIT))
		{
			// an inline namespace begins like an inline variable or function
			const bool startsWithInline = isKeyword(pNext, IdentifierToken::KW_INLINE);
			append(decl, pNext);
			pNext = next();
			if (startsWithInline && isKeyword(pNext, IdentifierToken::KW_NAMESPACE))
				return parseNameSpace(pNext, true);
		}
		bool isOperatorKeyword = false;
		bool isUnnamedBitField = false;
		int tmplDepth = 0;
		std::size_t declaratorLength = std::string::npos;
		while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !(tmplDepth == 0 && isOperator(pNext, OperatorToken::OP_OPENPARENT)) && !isEOF(pNext))
		{
			if (tmplDepth == 0 && isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
			{
				pNext = parseAttributes(pNext, attrs);
				continue;
			}
			if (isKeyword(pNext, IdentifierToken::KW_DECLTYPE))
			{
				// the parentheses of decltype belong to the type, they do not start a parameter list
				append(decl, pNext);
				pNext = next();
				if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
					pNext = parseBalanced(pNext, &decl);
				// append() writes no space after ')'
				if (pNext->is(Token::IDENTIFIER_TOKEN) || pNext->is(Token::KEYWORD_TOKEN))
					decl.append(" ");
				endsWithName = false;
				isOperatorKeyword = false;
				continue;
			}
			if (isKeyword(pNext, IdentifierToken::KW_EXPLICIT))
			{
				// the parentheses after explicit hold its condition, which is left out; they do not start a parameter list
				append(decl, pNext);
				pNext = next();
				if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
					pNext = parseBalanced(pNext, nullptr);
				continue;
			}
			if (!isOperatorKeyword && isOperator(pNext, OperatorToken::OP_OPENBRACKET))
			{
				// the size of an array can contain parentheses, which do not start a parameter list
				if (tmplDepth == 0)
					declaratorLength = std::min(declaratorLength, decl.size());
				pNext = parseBalanced(pNext, &decl);
				endsWithName = false;
				continue;
			}
			if (!isOperatorKeyword && tmplDepth == 0 && (isOperator(pNext, OperatorToken::OP_ASSIGN) || isOperator(pNext, OperatorToken::OP_OPENBRACE) || isOperator(pNext, OperatorToken::OP_COLON)))
			{
				// The initializer of a variable, after '=' or in braces, and a bit-field width after ':' can contain parentheses,
				// which do not start a parameter list, and ';' in braces (a requires-expression, a lambda).
				isUnnamedBitField = isOperator(pNext, OperatorToken::OP_COLON) && !endsWithName;
				declaratorLength = std::min(declaratorLength, decl.size());
				while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
				{
					if (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE))
					{
						pNext = parseBalanced(pNext, &decl);
					}
					else
					{
						append(decl, pNext);
						pNext = next();
					}
				}
				break;
			}
			if (tmplDepth > 0 && (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE)))
			{
				// '<' and '>' in parentheses and braces are comparisons
				pNext = parseBalanced(pNext, &decl);
				isOperatorKeyword = false;
				continue;
			}
			if (!isOperatorKeyword && isOperator(pNext, OperatorToken::OP_LT)) 
				tmplDepth++;
			else if (!isOperatorKeyword && isOperator(pNext, OperatorToken::OP_GT) && tmplDepth > 0)
				tmplDepth--;
			else if (!isOperatorKeyword && isOperator(pNext, OperatorToken::OP_SHR) && tmplDepth > 1)
				tmplDepth -= 2;
			endsWithName = isDeclaratorName(pNext);
			append(decl, pNext);
			isOperatorKeyword = isKeyword(pNext, IdentifierToken::KW_OPERATOR);
			pNext = next();
		}
		if (isOperator(pNext, OperatorToken::OP_SEMICOLON))
		{
			std::string name = Symbol::extractName(decl.substr(0, declaratorLength));
			// A qualified name belongs to the definition of a static member, which the class declares. Another variable
			// can have the name of a symbol in an enclosing scope.
			const auto* pScope = currentNameSpace();
			const auto* pDeclared = name.find(':') == std::string::npos ? pScope->lookupMember(name) : pScope->lookup(name);
			if (!isUnnamedBitField && pDeclared == nullptr)
			{
				Variable* pVar = new Variable(decl, declaratorLength, currentNameSpace());
				pVar->setAttributeList(attrs);
				addSymbol(pVar, static_cast<int>(_istr.getCurrentLineNumber()));
			}
			pNext = next();
		}
		else if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
		{
			if (isOperatorKeyword)
			{
				decl += " (";
				pNext = next();
				expectOperator(pNext, OperatorToken::OP_CLOSPARENT, ")");
				append(decl, pNext);
				pNext = next();
				expectOperator(pNext, OperatorToken::OP_OPENPARENT, "(");
			}
			pNext = parseFunc(pNext, attrs, decl);
		}
	}
	// the documentation after a declaration that created no symbol describes that declaration
	if (_pCurrentSymbol == nullptr)
		_doc.clear();
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseExtern(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_EXTERN));

	pNext = next();
	if (pNext->is(Token::STRING_LITERAL_TOKEN))
		pNext = next();
	if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
	{
		pNext = parseBlock(pNext);
	}
	else
	{
		while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
			pNext = next();
	}
	if (isOperator(pNext, OperatorToken::OP_SEMICOLON))
		pNext = next();
	return pNext;
}


const Token* Parser::parseFunc(const Token* pNext, const std::string& attrs, std::string& decl)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_OPENPARENT));

	int line = static_cast<int>(_istr.getCurrentLineNumber());
	Function* pFunc = nullptr;
	std::string name = Symbol::extractName(decl);
	if (name.find(':') == std::string::npos)
	{
		pFunc = new Function(decl, currentNameSpace());
		pFunc->setAttributeList(attrs);
		addSymbol(pFunc, line);
	}
	std::vector<std::string> params;
	pNext = parseParameters(pNext, params);
	if (pFunc != nullptr)
	{
		for (const auto& param: params)
			pFunc->addParameter(new Parameter(param, pFunc));
	}
	expectOperator(pNext, OperatorToken::OP_CLOSPARENT, ")");
	pNext = next();
	bool isConst = false;
	while (pNext->is(Poco::Token::IDENTIFIER_TOKEN) || pNext->is(Poco::Token::KEYWORD_TOKEN))
	{
		if (isKeyword(pNext, IdentifierToken::KW_CONST))
		{
			isConst = true;
			if (pFunc != nullptr) pFunc->makeConst();
			pNext = next();
			continue;
		}
		if (isKeyword(pNext, IdentifierToken::KW_THROW))
		{
			while (!isOperator(pNext, OperatorToken::OP_ASSIGN) && !isOperator(pNext, OperatorToken::OP_SEMICOLON) &&
				   !isOperator(pNext, OperatorToken::OP_OPENBRACE) && !isEOF(pNext))
				pNext = next();
		}
		else if (isKeyword(pNext, IdentifierToken::KW_NOEXCEPT))
		{
			if (pFunc != nullptr) pFunc->makeNoexcept();
			pNext = next();
			if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
			{
				pNext = parseBalanced(pNext, nullptr);
			}
		}
		else if (isIdentifier(pNext) && pNext->asString() == ID_OVERRIDE)
		{
			if (pFunc != nullptr) pFunc->makeOverride();
			pNext = next();
		}
		else if (isIdentifier(pNext) && pNext->asString() == ID_FINAL)
		{
			if (pFunc != nullptr) pFunc->makeFinal();
			pNext = next();
		}
		else if (isKeyword(pNext, IdentifierToken::KW_REQUIRES))
		{
			std::string constraint;
			pNext = parseRequiresClause(pNext, constraint);
			if (pFunc != nullptr) pFunc->setRequiresClause(constraint);
		}
		else if (isKeyword(pNext, IdentifierToken::KW_TRY))
		{
			break; // handled below
		}
		else break;
	}
	bool isDefinition = false;
	if (isOperator(pNext, OperatorToken::OP_ASSIGN))
	{
		pNext = next();
		if (!pNext->is(Token::INTEGER_LITERAL_TOKEN) && !isKeyword(pNext, IdentifierToken::KW_DEFAULT) && !isKeyword(pNext, IdentifierToken::KW_DELETE))
			syntaxError("0, default or delete");
		if (isKeyword(pNext, IdentifierToken::KW_DEFAULT))
		{
			if (pFunc != nullptr) pFunc->makeDefault();
			else isDefinition = true;
		}
		else if (isKeyword(pNext, IdentifierToken::KW_DELETE))
		{
			if (pFunc != nullptr) pFunc->makeDelete();
		}
		else
		{
			if (pFunc != nullptr) pFunc->makePureVirtual();
		}
		pNext = next();
		expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
	}
	else if (isOperator(pNext, OperatorToken::OP_OPENBRACE) || isOperator(pNext, OperatorToken::OP_COLON))
	{
		while (!isOperator(pNext, OperatorToken::OP_OPENBRACE) && !isEOF(pNext))
			pNext = next();

		pNext = parseBlock(pNext);
		isDefinition = true;
	}
	else if (isKeyword(pNext, IdentifierToken::KW_TRY))
	{
		pNext = next();
		if (isOperator(pNext, OperatorToken::OP_OPENBRACE) || isOperator(pNext, OperatorToken::OP_COLON))
		{
			while (!isOperator(pNext, OperatorToken::OP_OPENBRACE) && !isEOF(pNext))
				pNext = next();

			pNext = parseBlock(pNext);

			if (isKeyword(pNext, IdentifierToken::KW_CATCH))
			{
				while (!isOperator(pNext, OperatorToken::OP_OPENBRACE) && !isEOF(pNext))
					pNext = next();

				pNext = parseBlock(pNext);
			}
			else syntaxError("expected catch block");
			isDefinition = true;
		}
		else syntaxError("expected member initialization or block");
	}
	else
	{
		expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
	}
	if (isDefinition)
	{
		if (pFunc == nullptr)
			pFunc = findDeclaration(*currentNameSpace(), name, params, isConst);
		if (pFunc != nullptr)
			pFunc->makeInline();
	}
	if (isOperator(pNext, OperatorToken::OP_SEMICOLON))
		pNext = next();
	return pNext;
}


const Token* Parser::parseParameters(const Token* pNext, std::vector<std::string>& params)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_OPENPARENT));

	pNext = next();
	while (!isOperator(pNext, OperatorToken::OP_CLOSPARENT) && !isEOF(pNext))
	{
		std::string decl;
		int tdepth = 0;
		while ((tdepth > 0 || (!isOperator(pNext, OperatorToken::OP_CLOSPARENT) && !isOperator(pNext, OperatorToken::OP_COMMA))) && !isEOF(pNext))
		{
			if (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE))
			{
				pNext = parseBalanced(pNext, &decl);
				continue;
			}
			append(decl, pNext);
			if (isOperator(pNext, OperatorToken::OP_LT))
				++tdepth;
			else if (isOperator(pNext, OperatorToken::OP_GT))
				--tdepth;
			else if (isOperator(pNext, OperatorToken::OP_SHR))
				tdepth -= 2;
			pNext = next();
		}
		if (isOperator(pNext, OperatorToken::OP_COMMA))
			pNext = next();
		if (decl != "void") // don't add the void parameter, I simply check here to avoid throwing away void*
			params.push_back(std::move(decl));
	}
	return pNext;
}


const Token* Parser::parseBlock(const Token* pNext)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_OPENBRACE));

	pNext = next();
	while (!isOperator(pNext, OperatorToken::OP_CLOSBRACE) && !isEOF(pNext))
	{
		if (isOperator(pNext, OperatorToken::OP_OPENBRACE))
			pNext = parseBalanced(pNext, nullptr);
		else
			pNext = next();
	}
	// The comments buffered in a skipped block belong to no symbol; those after it can belong to the next declaration.
	_doc.clear();
	_attrs.clear();
	return isEOF(pNext) ? pNext : next();
}


const Token* Parser::parseEnum(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_ENUM));

	std::string baseType;
	int flags = 0;
	_pCurrentSymbol = nullptr;
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	pNext = next();

	if (isKeyword(pNext, IdentifierToken::KW_CLASS) || isKeyword(pNext, IdentifierToken::KW_STRUCT))
	{
		flags = Enum::ENUM_IS_CLASS;
		pNext = next();
	}

	std::string attrs;
	pNext = parseAttributes(pNext, attrs);

	std::string name;
	if (pNext->is(Token::IDENTIFIER_TOKEN))
	{
		name = pNext->tokenString();
		pNext = next();
	}

	if (isOperator(pNext, OperatorToken::OP_COLON))
	{
		pNext = next();
		if (pNext->is(Token::KEYWORD_TOKEN))
		{
			while (pNext->is(Token::KEYWORD_TOKEN)) // int, unsigned int, etc.
			{
				if (!baseType.empty()) baseType += ' ';
				baseType += pNext->tokenString();
				pNext = next();
			}
		}
		else
		{
			pNext = parseIdentifier(pNext, baseType);
		}
	}

	if (!name.empty() && isOperator(pNext, OperatorToken::OP_SEMICOLON))
	{
		// an opaque declaration creates no symbol: its attributes and its documentation must not go to the next one
		_attrs.clear();
		pNext = next();
		_doc.clear();
		return pNext;
	}

	expectOperator(pNext, OperatorToken::OP_OPENBRACE, "{");
	Enum* pEnum = new Enum(name, currentNameSpace(), baseType, flags);
	pEnum->setAttributeList(attrs);
	addSymbol(pEnum, line);
	pNext = next();
	while (pNext->is(Token::IDENTIFIER_TOKEN))
	{
		pNext = parseEnumValue(pNext, pEnum);
	}
	expectOperator(pNext, OperatorToken::OP_CLOSBRACE, "}");
	pNext = next();
	expectOperator(pNext, OperatorToken::OP_SEMICOLON, ";");
	pNext = next();
	_pCurrentSymbol = nullptr;
	return pNext;
}


const Token* Parser::parseEnumValue(const Token* pNext, Enum* pEnum)
{
	_pCurrentSymbol = nullptr;
	_doc.clear();
	int line = static_cast<int>(_istr.getCurrentLineNumber());
	std::string name = pNext->tokenString();
	std::string value;
	pNext = next();
	std::string attrs;
	pNext = parseAttributes(pNext, attrs);
	if (isOperator(pNext, OperatorToken::OP_ASSIGN))
	{
		pNext = next();
		while (!isOperator(pNext, OperatorToken::OP_COMMA) && !isOperator(pNext, OperatorToken::OP_CLOSBRACE) && !isEOF(pNext))
		{
			if (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE))
			{
				pNext = parseBalanced(pNext, &value);
			}
			else
			{
				append(value, pNext);
				pNext = next();
			}
		}
	}
	EnumValue* pValue = new EnumValue(name, value, pEnum);
	pValue->setAttributeList(attrs);
	addSymbol(pValue, line, true);
	if (isOperator(pNext, OperatorToken::OP_COMMA))
		pNext = next();
	else if (!isOperator(pNext, OperatorToken::OP_CLOSBRACE))
		syntaxError(", or }");
	return pNext;
}


const Token* Parser::parseIdentifier(const Token* pNext, std::string& id)
{
	poco_assert (pNext->is(Token::IDENTIFIER_TOKEN) || isOperator(pNext, OperatorToken::OP_DBL_COLON));
	id.append(pNext->tokenString());
	if (isOperator(pNext, OperatorToken::OP_DBL_COLON))
	{
		pNext = next();
		if (!pNext->is(Token::IDENTIFIER_TOKEN)) syntaxError("identifier");
		id.append(pNext->tokenString());
	}
	pNext = next();
	while (isOperator(pNext, OperatorToken::OP_DBL_COLON))
	{
		id.append("::");
		pNext = next();
		if (!pNext->is(Token::IDENTIFIER_TOKEN)) syntaxError("identifier");
		id.append(pNext->tokenString());
		pNext = next();
	}
	return pNext;
}


const Token* Parser::parseQualifiedId(const Token* pNext, std::string& id)
{
	poco_assert (isIdentifier(pNext) || isKeyword(pNext, IdentifierToken::KW_DECLTYPE));

	if (isOperator(pNext, OperatorToken::OP_DBL_COLON))
	{
		id.append(pNext->tokenString());
		pNext = next();
	}
	if (isKeyword(pNext, IdentifierToken::KW_DECLTYPE))
	{
		id.append(pNext->tokenString());
		pNext = next();
		expectOperator(pNext, OperatorToken::OP_OPENPARENT, "(");
		pNext = parseBalanced(pNext, &id);
	}
	else
	{
		if (!pNext->is(Token::IDENTIFIER_TOKEN)) syntaxError("identifier");
		id.append(pNext->tokenString());
		pNext = next();
	}
	while (true)
	{
		if (isOperator(pNext, OperatorToken::OP_LT))
			pNext = parseTemplateArgs(pNext, id);
		if (!isOperator(pNext, OperatorToken::OP_DBL_COLON))
			break;
		id.append(pNext->tokenString());
		pNext = next();
		if (isKeyword(pNext, IdentifierToken::KW_TEMPLATE))
		{
			id.append(pNext->tokenString()).append(" ");
			pNext = next();
		}
		if (!pNext->is(Token::IDENTIFIER_TOKEN)) syntaxError("identifier");
		id.append(pNext->tokenString());
		pNext = next();
	}
	return pNext;
}


const Poco::Token* Parser::parseAttributes(const Poco::Token* pNext, std::string& attrs)
{
	while (isOperator(pNext, OperatorToken::OP_DBL_OPENBRACKET))
	{
		if (!attrs.empty())
			attrs.append(" ");
		append(attrs, pNext);
		pNext = next();
		while (!isOperator(pNext, OperatorToken::OP_DBL_CLOSBRACKET) && !isEOF(pNext))
		{
			append(attrs, pNext);
			pNext = next();
		}
		expectOperator(pNext, OperatorToken::OP_DBL_CLOSBRACKET, "]]");
		append(attrs, pNext);
		pNext = next();
	}
	return pNext;
}


const Token* Parser::parseBalanced(const Token* pNext, std::string* pDecl)
{
	poco_assert (isOperator(pNext, OperatorToken::OP_OPENPARENT) || isOperator(pNext, OperatorToken::OP_OPENBRACE) || isOperator(pNext, OperatorToken::OP_OPENBRACKET));

	const int open = pNext->asInteger();
	int close = OperatorToken::OP_CLOSBRACE;
	if (open == OperatorToken::OP_OPENPARENT)
		close = OperatorToken::OP_CLOSPARENT;
	else if (open == OperatorToken::OP_OPENBRACKET)
		close = OperatorToken::OP_CLOSBRACKET;
	int depth = 0;
	do
	{
		if (isOperator(pNext, open))
			++depth;
		else if (isOperator(pNext, close))
			--depth;
		else if (open == OperatorToken::OP_OPENBRACKET && isOperator(pNext, OperatorToken::OP_DBL_CLOSBRACKET))
			depth -= 2;
		if (pDecl != nullptr) append(*pDecl, pNext);
		pNext = next();
	}
	while (depth > 0 && !isEOF(pNext));
	return pNext;
}


const Token* Parser::parseStaticAssert(const Token* pNext)
{
	poco_assert (isKeyword(pNext, IdentifierToken::KW_STATIC_ASSERT));

	_pCurrentSymbol = nullptr;
	// skip static_assert(...); - not a declaration
	pNext = next();
	if (isOperator(pNext, OperatorToken::OP_OPENPARENT))
	{
		// the condition can contain a requires-expression with ';' in braces
		pNext = parseBalanced(pNext, nullptr);
	}
	while (!isOperator(pNext, OperatorToken::OP_SEMICOLON) && !isEOF(pNext))
		pNext = next();
	if (isOperator(pNext, OperatorToken::OP_SEMICOLON))
		pNext = next();
	_doc.clear();
	return pNext;
}


void Parser::addSymbol(Symbol* pSymbol, int lineNumber, bool addGST)
{
	pSymbol->setLineNumber(lineNumber);
	pSymbol->setFile(_currentPath);
	pSymbol->setPackage(_package);
	pSymbol->setLibrary(_library);
	pSymbol->setAccess(_access);
	_pCurrentSymbol = pSymbol;
	if (addGST)
		_gst.insert(NameSpace::SymbolTable::value_type(pSymbol->name(), pSymbol));
	if (!_doc.empty())
		pSymbol->addDocumentation(_doc);
	if (!_attrs.empty())
	{
		Attributes attrs;
		std::istringstream istr(_attrs);
		AttributesParser parser(attrs, istr);
		parser.parse();
		pSymbol->setAttributes(attrs);
		_attrs.clear();
	}
	_doc.clear();
}


void Parser::pushNameSpace(NameSpace* pNameSpace, int lineNumber, bool addGST)
{
	addSymbol(pNameSpace, lineNumber, addGST);
	_nsStack.push_back(pNameSpace);
}


void Parser::popNameSpace()
{
	_nsStack.pop_back();
}


NameSpace* Parser::currentNameSpace() const
{
	return _nsStack.back();
}


const Token* Parser::next()
{
	const Token* pNext = nextPreprocessed();
	while (!_inFile && !isEOF(pNext))
		pNext = nextPreprocessed();
	return pNext;
}


const Token* Parser::nextPreprocessed()
{
	const Token* pNext = nextToken();
	while (pNext->is(Token::PREPROCESSOR_TOKEN))
	{
		handleDirective(pNext->tokenString());
		if (!_inFile) skipOtherFiles();
		pNext = nextToken();
	}
	return pNext;
}


void Parser::handleDirective(std::string_view directive)
{
	const auto marker = parseLineMarker(directive);
	if (!marker.has_value()) return;

	_istr.setCurrentLineNumber(marker->line);
	// Most line markers repeat the file of the marker before them.
	if (marker->file.has_value() && *marker->file != _markerFile)
	{
		_markerFile = *marker->file;
		Path p(_markerFile);
		// The current directory is read once per Parser, not for each line marker.
		p.makeAbsolute(_currentDirectory);
		_currentPath = p.toString();
		_inFile = (icompare(_path, _currentPath) == 0);
	}
}


void Parser::skipOtherFiles()
{
	// The text of other files is most of the input and is not parsed: it is read without the tokenizer.
	// A line marker in a comment or a string literal of another file is taken for a marker.
	_istr.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
	std::string line;
	while (!_inFile && std::getline(_input, line))
	{
		handleDirective(line);
	}
}


const Token* Parser::nextToken()
{
	const Token* pNext = _tokenizer.next();
	while (pNext->is(Token::COMMENT_TOKEN) || pNext->is(Token::SPECIAL_COMMENT_TOKEN))
	{
		if (pNext->is(Token::SPECIAL_COMMENT_TOKEN))
		{
			if (_pCurrentSymbol != nullptr)
			{
				_pCurrentSymbol->addDocumentation(pNext->asString());
				_doc.clear();
			}
			else if (_inFile)
			{
				if (!_doc.empty()) _doc += "\n";
				_doc += pNext->asString();
			}
		}
		else if (pNext->is(Token::COMMENT_TOKEN) && _inFile)
		{
			const std::string& comment = pNext->tokenString();
			if (comment.starts_with("//@"))
			{
				_attrs.append(comment.substr(3));
			}
			else if (comment.starts_with("// Package:"))
			{
				_package = comment.substr(11);
				trimInPlace(_package);
			}
			else if (comment.starts_with("// Library:"))
			{
				_library = comment.substr(11);
				trimInPlace(_library);
			}
		}
		pNext = _tokenizer.next();
	}
	return pNext;
}


} // namespace Poco::CppParser
