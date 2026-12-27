//
// Parser.h
//
// Library: JSON
// Package: JSON
// Module:  ParserImpl
//
// Definition of the ParserImpl class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSON_JSONParserImpl_INCLUDED
#define JSON_JSONParserImpl_INCLUDED


#include "Poco/JSON/JSON.h"
#include "Poco/JSON/ParseHandler.h"
#include "Poco/Dynamic/Var.h"
#include <string>


struct json_stream;


namespace Poco::JSON {


class JSON_API ParserImpl
{
public:
	ParserImpl(const ParserImpl&) = delete;
	ParserImpl& operator =(const ParserImpl&) = delete;

protected:
	static constexpr std::size_t JSON_DEFAULT_DEPTH = 128;

	explicit ParserImpl(const Handler::Ptr& pHandler = new ParseHandler);
		/// Creates JSON ParserImpl, using the given Handler and buffer size.

	virtual ~ParserImpl();
		/// Destroys JSON ParserImpl.

	void resetImpl();
		/// Resets the parser.

	void setAllowCommentsImpl(bool comments);
		/// Allow or disallow comments. By default, comments are not allowed.

	[[nodiscard]] bool getAllowCommentsImpl() const;
		/// Returns true if comments are allowed, false otherwise.
		///
		/// By default, comments are not allowed.

	void setAllowNullByteImpl(bool nullByte);
		/// Allow or disallow null byte in strings.
		///
		/// By default, null byte is allowed.

	[[nodiscard]] bool getAllowNullByteImpl() const;
		/// Returns true if null byte is allowed, false otherwise.
		///
		/// By default, null bytes are allowed.

	void setDepthImpl(std::size_t depth);
		/// Sets the allowed JSON depth.

	[[nodiscard]] std::size_t getDepthImpl() const;
		/// Returns the allowed JSON depth.

	void setValueLimitImpl(std::size_t limit);
		/// Sets the limit of the values in a document.

	[[nodiscard]] std::size_t getValueLimitImpl() const;
		/// Returns the limit of the values in a document.

	[[nodiscard]] Dynamic::Var parseImpl(const std::string& json);
		/// Parses JSON from a string.

	[[nodiscard]] Dynamic::Var parseImpl(std::istream& in);
		/// Parses JSON from an input stream.

	void setHandlerImpl(const Handler::Ptr& pHandler);
		/// Set the Handler.

	[[nodiscard]] const Handler::Ptr& getHandlerImpl();
		/// Returns the Handler.

	[[nodiscard]] Dynamic::Var asVarImpl() const;
		/// Returns the result of parsing

	[[nodiscard]] Dynamic::Var resultImpl() const;
		/// Returns the result of parsing as Dynamic::Var

private:
	void handleArray();
	void handleObject();
	void handle();
	void handle(const std::string& json);
	void handle(std::istream& json);
	void countValue();
	void stripComments(std::string& json);
	bool checkError();

	struct json_stream* _pJSON;
	Handler::Ptr _pHandler;
	std::size_t  _depth = JSON_DEFAULT_DEPTH;
	std::size_t  _valueLimit = 0;
	std::size_t  _values = 0;
	char         _decimalPoint = '.';
	bool         _allowNullByte = true;
	bool         _allowComments = false;
};


//
// inlines
//

inline void ParserImpl::resetImpl()
{
	// currently, json stream is opened and closed on every parse request
	// (perhaps there is some optimization room?)
	//json_reset(&_json);
	if (_pHandler != nullptr) _pHandler->reset();
}


inline void ParserImpl::setAllowCommentsImpl(bool comments)
{
	_allowComments = comments;
}


inline bool ParserImpl::getAllowCommentsImpl() const
{
	return _allowComments;
}


inline void ParserImpl::setAllowNullByteImpl(bool nullByte)
{
	_allowNullByte = nullByte;
}


inline bool ParserImpl::getAllowNullByteImpl() const
{
	return _allowNullByte;
}


inline void ParserImpl::setDepthImpl(std::size_t depth)
{
	_depth = static_cast<int>(depth);
}


inline std::size_t ParserImpl::getDepthImpl() const
{
	return static_cast<int>(_depth);
}


inline void ParserImpl::setValueLimitImpl(std::size_t limit)
{
	_valueLimit = limit;
}


inline std::size_t ParserImpl::getValueLimitImpl() const
{
	return _valueLimit;
}


inline void ParserImpl::setHandlerImpl(const Handler::Ptr& pHandler)
{
	_pHandler = pHandler;
}


inline const Handler::Ptr& ParserImpl::getHandlerImpl()
{
	return _pHandler;
}


inline Dynamic::Var ParserImpl::resultImpl() const
{
	return asVarImpl();
}


inline Dynamic::Var ParserImpl::asVarImpl() const
{
	if (_pHandler != nullptr) return _pHandler->asVar();

	return {};
}


} // namespace Poco::JSON


#endif // JSON_JSONParserImpl_INCLUDED
