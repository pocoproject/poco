//
// JSONParser.h
//
// Library: RemotingNG/JSONRPC
// Package: JSONParser
// Module:  JSONParser
//
// Definition of the JSONParser class.
//
// Copyright (c) 2010-2013, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_JSONRPC_JSONParser_INCLUDED
#define RemotingNG_JSONRPC_JSONParser_INCLUDED


#include "Poco/RemotingNG/JSONRPC/JSONRPC.h"
#include "Poco/RemotingNG/JSONRPC/JSValue.h"
#include <istream>


namespace Poco::RemotingNG::JSONRPC {


class RemotingNGJSONRPC_API JSONParser
	/// A simple parser for JSON.
{
public:
	JSONParser(std::istream& istr);
		/// Creates a JSONParser for parsing the given stream.
	
	~JSONParser();
		/// Destroys the JSONParser.

	JSONParser() = delete;
	JSONParser(const JSONParser&) = delete;
	JSONParser& operator = (const JSONParser&) = delete;
		
	[[nodiscard]] JSValue::Ptr parse();
		/// Reads a JSValue from the stream.

	void setMaxDepth(std::size_t maxDepth);
		/// Sets the maximum allowed depth of the JSON document.

	[[nodiscard]] std::size_t getMaxDepth() const;
		/// Returns the maximum allowed depth of the JSON document.

	constexpr static std::size_t MAX_DEPTH = 50;

protected:
	int parseValue(int ch, JSValue::Ptr& pValue);
	[[nodiscard]] int parseObject(int ch, JSValue::Ptr& pObject);
	[[nodiscard]] int parseArray(int ch, JSValue::Ptr& pArray);
	[[nodiscard]] int parseScalar(int ch, JSValue::Ptr& pScalar);
	[[nodiscard]] int parseString(int ch, std::string& str);
	[[nodiscard]] int parseUnicode(int ch, std::string& str);
	[[nodiscard]] int parseCodeUnit(int& codeUnit);
	[[nodiscard]] int skipWhitespace(int ch);
	[[nodiscard]] static bool isWhitespace(int ch);
	[[nodiscard]] static bool isEOF(int ch);

private:
	std::streambuf& _streambuf;
	std::size_t _depth = 0;
	std::size_t _maxDepth = MAX_DEPTH;
};


//
// inlines
//
inline void JSONParser::setMaxDepth(std::size_t maxDepth)
{
	_maxDepth = maxDepth;
}


inline std::size_t JSONParser::getMaxDepth() const
{
	return _maxDepth;
}


inline bool JSONParser::isWhitespace(int ch)
{
	return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f';
}


inline bool JSONParser::isEOF(int ch)
{
	return ch == -1;
}


} // namespace Poco::RemotingNG::JSONRPC


#endif // RemotingNG_JSONRPC_JSONParser_INCLUDED
