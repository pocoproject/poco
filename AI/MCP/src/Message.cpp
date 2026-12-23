//
// Message.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  Message
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/MCPException.h"
#include "JSONCopy.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/Exception.h"
#include "Poco/UTF8Encoding.h"
#include <algorithm>
#include <exception>
#include <istream>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <typeinfo>


namespace Poco::AI::MCP {


namespace
{
	using Id = Request::Id;
	using ErrorCode = Response::ErrorCode;


	enum class LineResult
	{
		LINE,
		TOO_LONG,
		END
	};


	[[nodiscard]] LineResult readLine(std::istream& in, std::string& line, std::size_t maxSize)
		/// Reads one line without its terminator. A line longer than maxSize
		/// is skipped up to its end and reported as TOO_LONG.
	{
		line.clear();
		std::streambuf* pBuf = in.rdbuf();
		if (pBuf == nullptr || !in.good())
		{
			return LineResult::END;
		}
		bool tooLong = false;
		bool any = false;
		for (;;)
		{
			const int c = pBuf->sbumpc();
			if (c == std::char_traits<char>::eof())
			{
				in.setstate(std::ios::eofbit);
				if (!any) return LineResult::END;
				break;
			}
			any = true;
			if (c == '\n') break;
			if (tooLong) continue;
			if (line.size() >= maxSize)
			{
				tooLong = true;
				line.clear();
				continue;
			}
			line += static_cast<char>(c);
		}
		return tooLong ? LineResult::TOO_LONG : LineResult::LINE;
	}


	[[nodiscard]] bool resemblesMessage(const std::string& text)
		/// Returns true if text begins as a JSON object and names the
		/// protocol, as every message does.
	{
		const std::size_t first = text.find_first_not_of(" \t\r\n");
		return first != std::string::npos && text[first] == '{' && text.find("\"jsonrpc\"", first) != std::string::npos;
	}


	[[nodiscard]] bool isScalar(const std::string& text)
		/// Returns true if text is one JSON value that is neither an object
		/// nor an array, which the parser does not take on its own.
	{
		try
		{
			Poco::JSON::Parser parser;
			constexpr std::size_t ARRAY_AND_VALUE = 2;
			parser.setValueLimit(ARRAY_AND_VALUE);
			const Poco::Dynamic::Var parsed = parser.parse("[" + text + "]");
			const Poco::JSON::Array::Ptr pArray = parsed.extract<Poco::JSON::Array::Ptr>();
			return pArray->size() == 1 && !pArray->isObject(0) && !pArray->isArray(0);
		}
		catch (const Poco::Exception&)
		{
			return false;
		}
	}


	[[nodiscard]] std::size_t characterLength(const std::string& text, std::size_t pos)
		/// The length of the UTF-8 character that starts at pos, or 0 if none
		/// does.
	{
		const auto first = static_cast<unsigned char>(text[pos]);
		// ASCII, which is most of a message, needs no call.
		if (first < 0x80) return 1;
		std::size_t length = 1;
		if (first >= 0xF0) length = 4;
		else if (first >= 0xE0) length = 3;
		else if (first >= 0xC0) length = 2;
		if (length > text.size() - pos) return 0;
		unsigned char bytes[Poco::UTF8Encoding::MAX_SEQUENCE_LENGTH] = {};
		for (std::size_t i = 0; i < length; ++i) bytes[i] = static_cast<unsigned char>(text[pos + i]);
		return Poco::UTF8Encoding::isLegal(bytes, static_cast<int>(length)) ? length : 0;
	}
}


Poco::JSON::Object::Ptr Request::make(const Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params)
{
	Poco::JSON::Object::Ptr pRequest = new Poco::JSON::Object;
	pRequest->set("jsonrpc", JSONRPC_VERSION);
	pRequest->set("id", id);
	pRequest->set("method", method);
	if (params != nullptr)
	{
		pRequest->set("params", params);
	}
	return pRequest;
}


Poco::JSON::Object::Ptr Request::makeNotification(const std::string& method, const Poco::JSON::Object::Ptr& params)
{
	Poco::JSON::Object::Ptr pNotification = new Poco::JSON::Object;
	pNotification->set("jsonrpc", JSONRPC_VERSION);
	pNotification->set("method", method);
	if (params != nullptr)
	{
		pNotification->set("params", params);
	}
	return pNotification;
}


Poco::JSON::Object::Ptr Response::result(const Id& id, const Poco::Dynamic::Var& result)
{
	Poco::JSON::Object::Ptr pResponse = new Poco::JSON::Object;
	pResponse->set("jsonrpc", JSONRPC_VERSION);
	pResponse->set("id", id);
	pResponse->set("result", result);
	return pResponse;
}


Poco::JSON::Object::Ptr Response::error(const Id& id, ErrorCode code, const std::string& message, const Poco::JSON::Object::Ptr& data)
{
	Poco::JSON::Object::Ptr pError = new Poco::JSON::Object;
	pError->set("code", static_cast<int>(code));
	pError->set("message", Impl::withoutTrace(message));
	if (data != nullptr)
	{
		pError->set("data", data);
	}

	Poco::JSON::Object::Ptr pResponse = new Poco::JSON::Object;
	pResponse->set("jsonrpc", JSONRPC_VERSION);
	if (!id.isEmpty())
	{
		pResponse->set("id", id);
	}
	pResponse->set("error", pError);
	return pResponse;
}


bool isValidId(const Poco::Dynamic::Var& id)
{
	if (id.isEmpty()) return false;
	if (id.isString()) return true;
	return id.isInteger();
}


bool sameId(const Id& first, const Id& second)
{
	if (!isValidId(first) || !isValidId(second)) return false;
	try
	{
		if (second.isString()) return first.isString() && first.extract<std::string>() == second.extract<std::string>();
		return !first.isString() && first.convert<Poco::Int64>() == second.convert<Poco::Int64>();
	}
	catch (const Poco::Exception&)
	{
		return false;
	}
}


bool isResponseTo(const Poco::JSON::Object::Ptr& message, const Id& id)
{
	if (message == nullptr || !(message->has("result") || message->has("error"))) return false;
	return sameId(message->get("id"), id);
}


std::string serialize(const Poco::JSON::Object::Ptr& message)
{
	std::ostringstream os;
	// Default indent 0 produces a single compact line with no embedded newlines.
	Poco::JSON::Stringifier::stringify(message, os);
	return Impl::wellFormed(os.str());
}


void writeMessage(std::ostream& out, const Poco::JSON::Object::Ptr& message)
{
	const std::string line = serialize(message) + '\n';
	try
	{
		out << line;
		out.flush();
	}
	catch (const std::exception& exc)
	{
		// A stream throws by itself if std::ios::exceptions() says so.
		throw Poco::WriteFileException("The MCP message stream is closed", exc.what());
	}
	if (!out.good())
	{
		throw Poco::WriteFileException("The MCP message stream is closed");
	}
}


Poco::JSON::Object::Ptr parseMessage(const std::string& text, std::size_t maxValues)
{
	Poco::Dynamic::Var parsed;
	try
	{
		Poco::JSON::Parser parser;
		parser.setValueLimit(maxValues);
		parsed = parser.parse(text);
	}
	catch (const Poco::Exception& exc)
	{
		if (resemblesMessage(text))
		{
			throw UnreadableMessageException("Parse error", exc.message(), static_cast<int>(ErrorCode::PARSE_ERROR));
		}
		if (isScalar(text))
		{
			throw MCPException("Message is not a JSON object", static_cast<int>(ErrorCode::INVALID_REQUEST));
		}
		throw MCPException("Parse error", exc.message(), static_cast<int>(ErrorCode::PARSE_ERROR));
	}
	if (parsed.type() != typeid(Poco::JSON::Object::Ptr))
	{
		throw MCPException("Message is not a JSON object", static_cast<int>(ErrorCode::INVALID_REQUEST));
	}
	return parsed.extract<Poco::JSON::Object::Ptr>();
}


Poco::JSON::Object::Ptr readMessage(std::istream& in, std::size_t maxSize, std::size_t maxValues)
{
	std::string line;
	for (;;)
	{
		const LineResult result = readLine(in, line, maxSize);
		if (result == LineResult::END)
		{
			return Poco::JSON::Object::Ptr();
		}
		if (result == LineResult::TOO_LONG)
		{
			throw MessageTooLargeException("Message exceeds the size limit", static_cast<int>(ErrorCode::INVALID_REQUEST));
		}
		if (line.find_first_not_of(" \t\r") == std::string::npos)
		{
			continue;
		}
		return parseMessage(line, maxValues);
	}
}


namespace Impl {


std::string wellFormed(std::string text)
{
	const std::string replacement("\xEF\xBF\xBD");
	std::string result;
	std::size_t copied = 0;
	std::size_t pos = 0;
	while (pos < text.size())
	{
		const std::size_t length = characterLength(text, pos);
		if (length > 0)
		{
			pos += length;
			continue;
		}
		result.append(text, copied, pos - copied).append(replacement);
		do
		{
			++pos;
		}
		while (pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80);
		copied = pos;
	}
	if (copied == 0) return text;
	return result.append(text, copied, std::string::npos);
}


std::string caughtText()
{
	try
	{
		throw;
	}
	catch (const Poco::Exception& exc)
	{
		return exc.displayText();
	}
	catch (const std::exception& exc)
	{
		return exc.what();
	}
	catch (...)
	{
		return "unknown exception";
	}
}


std::string withoutTrace(std::string text)
{
	// The line break of Poco::Exception and the first line of cpptrace.
	const std::string::size_type begin = text.find("\nStack trace (most recent call first):");
	if (begin == std::string::npos) return text;
	text.resize(begin);
	// Without a message only the trace follows the name of the exception.
	if (text.ends_with(": ")) text.resize(text.size() - 2);
	return text;
}


Poco::JSON::Object::Ptr objectMember(const Poco::JSON::Object::Ptr& object, const std::string& name)
{
	if (object == nullptr) return Poco::JSON::Object::Ptr();
	const Poco::Dynamic::Var member = object->get(name);
	if (member.type() == typeid(Poco::JSON::Object::Ptr)) return member.extract<Poco::JSON::Object::Ptr>();
	if (member.type() == typeid(Poco::JSON::Object)) return copyObject(member.extract<Poco::JSON::Object>());
	return Poco::JSON::Object::Ptr();
}


Poco::JSON::Array::Ptr arrayMember(const Poco::JSON::Object::Ptr& object, const std::string& name)
{
	if (object == nullptr) return Poco::JSON::Array::Ptr();
	const Poco::Dynamic::Var member = object->get(name);
	if (member.type() == typeid(Poco::JSON::Array)) return copyArray(member.extract<Poco::JSON::Array>());
	if (member.type() != typeid(Poco::JSON::Array::Ptr)) return Poco::JSON::Array::Ptr();
	const Poco::JSON::Array::Ptr& pArray = member.extract<Poco::JSON::Array::Ptr>();
	const bool holdsValues = pArray != nullptr && std::any_of(pArray->begin(), pArray->end(), [](const Poco::Dynamic::Var& element)
	{
		return element.type() == typeid(Poco::JSON::Object) || element.type() == typeid(Poco::JSON::Array);
	});
	return holdsValues ? copyArray(*pArray) : pArray;
}


} // namespace Impl


} // namespace Poco::AI::MCP
