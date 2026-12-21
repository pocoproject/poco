//
// JSONParser.cpp
//
// Library: RemotingNG/JSONRPC
// Package: JSONParser
// Module:  JSONParser
//
// Copyright (c) 2010-2013, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/JSONRPC/JSONParser.h"
#include "Poco/RemotingNG/JSONRPC/JSScalar.h"
#include "Poco/RemotingNG/JSONRPC/JSObject.h"
#include "Poco/RemotingNG/JSONRPC/JSArray.h"
#include "Poco/NumberParser.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/Exception.h"


namespace Poco::RemotingNG::JSONRPC {


class DepthGuard
{
public:
	DepthGuard(std::size_t& depth, std::size_t maxDepth):
		_depth(depth)
	{
		if (++_depth > maxDepth) throw Poco::SyntaxException("too many levels");
	}

	~DepthGuard()
	{
		--_depth;
	}

private:
	std::size_t& _depth;
};


JSONParser::JSONParser(std::istream& istr):
	_streambuf(*istr.rdbuf())
{
}


JSONParser::~JSONParser() = default;


JSValue::Ptr JSONParser::parse()
{
	_depth = 0;
	JSValue::Ptr pResult;
	parseValue(_streambuf.sbumpc(), pResult);
	return pResult;
}


int JSONParser::parseValue(int ch, JSValue::Ptr& pValue)
{
	ch = skipWhitespace(ch);
	if (ch == '{')
		return parseObject(ch, pValue);
	else if (ch == '[')
		return parseArray(ch, pValue);
	else if (!isEOF(ch))
		return parseScalar(ch, pValue);
	else
		throw Poco::DataFormatException("no JSON content found");
}


int JSONParser::parseObject(int ch, JSValue::Ptr& pObject)
{
	poco_assert_dbg (ch == '{');

	DepthGuard depthGuard(_depth, _maxDepth);

	pObject = new JSObject;
	ch = skipWhitespace(_streambuf.sbumpc());
	while (ch != '}')
	{
		std::string name;
		ch = skipWhitespace(ch);
		ch = parseString(ch, name);
		ch = skipWhitespace(ch);
		if (ch != ':') throw Poco::SyntaxException("excepted ':'");
		JSValue::Ptr pValue;
		ch = parseValue(_streambuf.sbumpc(), pValue);
		(*pObject)[name] = pValue;
		ch = skipWhitespace(ch);
		if (ch == ',')
			ch = skipWhitespace(_streambuf.sbumpc());
		else if (ch != '}')
			throw Poco::SyntaxException("expected '}' or ','");
	}
	if (ch == '}') ch = _streambuf.sbumpc();
	return ch;
}


int JSONParser::parseArray(int ch, JSValue::Ptr& pArray)
{
	poco_assert_dbg (ch == '[');

	DepthGuard depthGuard(_depth, _maxDepth);

	pArray = new JSArray;
	ch = skipWhitespace(_streambuf.sbumpc());
	while (ch != ']')
	{
		ch = skipWhitespace(ch);
		JSValue::Ptr pValue;
		ch = parseValue(ch, pValue);
		(*pArray)[pArray->size()] = pValue;
		ch = skipWhitespace(ch);
		if (ch == ',')
			ch = skipWhitespace(_streambuf.sbumpc());
		else if (ch != ']')
			throw Poco::SyntaxException("expected ']' or ','");
	}
	if (ch == ']') ch = _streambuf.sbumpc();
	return ch;
}


int JSONParser::parseScalar(int ch, JSValue::Ptr& pObject)
{
	std::string value;
	if (ch == '"')
	{
		ch = parseString(ch, value);
		pObject = new JSScalar(value, JSScalar::JS_STRING);
	}
	else
	{
		while (!isEOF(ch) && !isWhitespace(ch) && ch != ',' && ch != ']' && ch != '}')
		{
			value += static_cast<char>(ch);
			ch = _streambuf.sbumpc();
		}
		if (value == "true" || value == "false")
			pObject = new JSScalar(value, JSScalar::JS_BOOL);
		else if (value != "null")
			pObject = new JSScalar(value, JSScalar::JS_NUMBER); // TODO: check number syntax
	}
	return ch;
}


int JSONParser::parseString(int ch, std::string& str)
{
	str.clear();
	if (ch != '"') throw Poco::SyntaxException(std::string("string expected, but found '") + std::string(1, ch) + "\'");
	ch = _streambuf.sbumpc();
	while (ch != '"' && !isEOF(ch))
	{
		if (ch == '\\')
		{
			ch = _streambuf.sbumpc();
			switch (ch)
			{
			case '"':
			case '\\':
			case '/':
				str += static_cast<char>(ch);
				break;
			case 'b':
				str += '\b';
				break;
			case 'f':
				str += '\f';
				break;
			case 'n':
				str += '\n';
				break;
			case 'r':
				str += '\r';
				break;
			case 't':
				str += '\t';
				break;
			case 'u':
				ch = parseUnicode(ch, str);
				continue;
			default:
				throw Poco::SyntaxException("invalid escape sequence");
			}
		}
		else
		{
			str += static_cast<char>(ch);
		}
		ch = _streambuf.sbumpc();
	}
	if (ch == '"') ch = _streambuf.sbumpc();
	return ch;
}


int JSONParser::parseUnicode(int ch, std::string& str)
{
	poco_assert (ch == 'u');

	int code = 0;
	ch = parseCodeUnit(code);
	if (code >= 0xD800 && code <= 0xDBFF)
	{
		// A character outside the basic multilingual plane is escaped as a pair of
		// UTF-16 surrogates (RFC 8259, section 7). Only the code point they stand
		// for has a UTF-8 encoding, so the second escape has to be read here.
		if (ch != '\\') throw Poco::SyntaxException("unpaired surrogate in string");
		ch = _streambuf.sbumpc();
		if (ch != 'u') throw Poco::SyntaxException("unpaired surrogate in string");
		int low = 0;
		ch = parseCodeUnit(low);
		if (low < 0xDC00 || low > 0xDFFF) throw Poco::SyntaxException("unpaired surrogate in string");
		code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
	}
	else if (code >= 0xDC00 && code <= 0xDFFF) throw Poco::SyntaxException("unpaired surrogate in string");

	unsigned char buffer[8];
	Poco::UTF8Encoding utf8;
	int n = utf8.convert(code, buffer, sizeof(buffer));
	str.append(reinterpret_cast<char*>(&buffer[0]), n);

	return ch;
}


int JSONParser::parseCodeUnit(int& codeUnit)
{
	std::string hex;
	int ch = _streambuf.sbumpc();
	while (ch != -1 && hex.size() < 4)
	{
		hex += static_cast<char>(ch);
		ch = _streambuf.sbumpc();
	}
	if (hex.size() != 4) throw Poco::SyntaxException("bad unicode character reference in string");
	codeUnit = Poco::NumberParser::parseHex(hex);

	return ch;
}


int JSONParser::skipWhitespace(int ch)
{
	while (isWhitespace(ch))
	{
		ch = _streambuf.sbumpc();
	}
	return ch;
}


} // namespace Poco::RemotingNG::JSONRPC
