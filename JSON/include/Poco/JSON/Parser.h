//
// Parser.h
//
// Library: JSON
// Package: JSON
// Module:  Parser
//
// Definition of the Parser class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSON_JSONParser_INCLUDED
#define JSON_JSONParser_INCLUDED


#include "Poco/JSON/JSON.h"
#include "Poco/JSON/ParserImpl.h"
#include "Poco/JSON/ParseHandler.h"
#include "Poco/Dynamic/Var.h"
#include <string>


namespace Poco::JSON {


class JSON_API Parser: private ParserImpl
	/// A parser for reading RFC 4627 compliant JSON from strings or streams.
	///
	/// Simple usage example:
	///
	///    std::string json = "{ \"name\" : \"Franky\", \"children\" : [ \"Jonas\", \"Ellen\" ] }";
	///    Parser parser;
	///    Var result = parser.parse(json);
	///    // ... use result (see next example)
	///    parser.reset();
	///    std::ostringstream ostr;
	///    PrintHandler::Ptr pHandler = new PrintHandler(ostr);
	///    parser.setHandler(pHandler);
	///    parser.parse(json);
	///    // ostr.str() == "{\"name\":\"Franky\",\"children\":[\"Jonas\",\"Ellen\"]}"
	/// ----
	///
	/// The result of parsing a valid JSON document will be either an Object
	/// or an Array. Therefore the result of parse() is a Poco::Dynamic::Var
	/// containing a Poco::SharedPtr to an Object or Array instance.
	///
	/// If processing JSON tokens fails, the parser attempts to reset its handler
	/// and rethrows the original exception, suppressing exceptions from reset().
	/// A handler whose reset() fails may be unsuitable for reuse. Previously
	/// written output is not rolled back. Successful parses do not reset the handler.
	///
	/// Example:
	///
	///    std::string json = "{ \"name\" : \"Franky\", \"children\" : [ \"Jonas\", \"Ellen\" ] }";
	///    Parser parser;
	///    Var result = parser.parse(json);
	///    Object::Ptr pObject = result.extract<Object::Ptr>();
	///    std::string name = pObject->getValue<std::string>("name");
	///    Array::Ptr pChildren = pObject->getArray("children");
	/// ----
{
public:

	explicit Parser(const Handler::Ptr& pHandler = new ParseHandler);
		/// Creates JSON Parser, using the given Handler and buffer size.

	Parser(const Parser&) = delete;
	Parser& operator = (const Parser&) = delete;

	~Parser() override;
		/// Destroys JSON Parser.

	void reset();
		/// Resets the parser.

	void setAllowComments(bool comments);
		/// Allow or disallow comments. By default, comments are not allowed.
		///
		/// If set to true, comments will be filtered out of the input data
		/// before passing the JSON on to the parser. This will impact performance,
		/// especially when reading from a std::istream.

	[[nodiscard]] bool getAllowComments() const;
		/// Returns true if comments are allowed, false otherwise.
		///
		/// By default, comments are not allowed.

	void setAllowNullByte(bool nullByte);
		/// Allow or disallow null byte in strings.
		///
		/// By default, null byte is allowed (true).
		///
		/// If set to false, an additional check for "\u0000" will be performed
		/// before passing the JSON on to the parser. This will impact performance,
		/// especially when reading from a std::istream.

	[[nodiscard]] bool getAllowNullByte() const;
		/// Returns true if null byte is allowed, false otherwise.
		///
		/// By default, null bytes are allowed.

	void setDepth(std::size_t depth);
		/// Sets the allowed JSON depth.
		///
		/// Default maximum depth is 128. Setting this value too high
		/// may result in a stack overflow when parsing a (malicious)
		/// JSON document.

	[[nodiscard]] std::size_t getDepth() const;
		/// Returns the allowed JSON depth.

	void setValueLimit(std::size_t limit);
		/// Sets the maximum number of values in a JSON document: its
		/// objects, arrays, strings, numbers, booleans and nulls, at any
		/// depth. The name of a member does not count.
		///
		/// The limit protects a program that parses the text of others: a
		/// value can take hundreds of times more memory than its text, most
		/// of all an empty object, for which parse() may need up to about
		/// 1 KB. A document with more values throws a JSONException.
		///
		/// Specify 0 for unlimited, which is the default.

	[[nodiscard]] std::size_t getValueLimit() const;
		/// Returns the maximum number of values in a JSON document,
		/// 0 for unlimited.

	Dynamic::Var parse(const std::string& json);
		/// Parses JSON from a string.

	Dynamic::Var parse(std::istream& in);
		/// Parses JSON from an input stream.

	void setHandler(const Handler::Ptr& pHandler);
		/// Set the Handler.

	[[nodiscard]] const Handler::Ptr& getHandler();
		/// Returns the Handler.

	[[nodiscard]] Dynamic::Var asVar() const;
		/// Returns the result of parsing

	[[nodiscard]] Dynamic::Var result() const;
		/// Returns the result of parsing as Dynamic::Var
};


//
// inlines
//
inline void Parser::setAllowComments(bool comments)
{
	setAllowCommentsImpl(comments);
}


inline bool Parser::getAllowComments() const
{
	return getAllowCommentsImpl();
}


inline void Parser::setAllowNullByte(bool nullByte)
{
	setAllowNullByteImpl(nullByte);
}


inline bool Parser::getAllowNullByte() const
{
	return getAllowNullByteImpl();
}


inline void Parser::setDepth(std::size_t depth)
{
	setDepthImpl(depth);
}


inline std::size_t Parser::getDepth() const
{
	return getDepthImpl();
}


inline void Parser::setValueLimit(std::size_t limit)
{
	setValueLimitImpl(limit);
}


inline std::size_t Parser::getValueLimit() const
{
	return getValueLimitImpl();
}


inline const Handler::Ptr& Parser::getHandler()
{
	return getHandlerImpl();
}


inline Dynamic::Var Parser::result() const
{
	return resultImpl();
}


inline Dynamic::Var Parser::asVar() const
{
	return asVarImpl();
}


inline void Parser::reset()
{
	resetImpl();
}


inline Dynamic::Var Parser::parse(const std::string& json)
{
	return parseImpl(json);
}


inline Dynamic::Var Parser::parse(std::istream& in)
{
	return parseImpl(in);
}


} // namespace Poco::JSON


#endif // JSON_JSONParser_INCLUDED
