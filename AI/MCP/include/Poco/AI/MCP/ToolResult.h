//
// ToolResult.h
//
// Library: AI/MCP
// Package: Core
// Module:  ToolResult
//
// Definition of the ToolResult class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_ToolResult_INCLUDED
#define AIMCP_ToolResult_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/Dynamic/Var.h"
#include <string>


namespace Poco::AI::MCP {


class AIMCP_API ToolResult
	/// The result of a tool call: content blocks, optional structured content
	/// and an error flag. Serializes to the tools/call result
	/// {"content": [...], "structuredContent"?: value, "isError": bool}.
	///
	/// A tool that returns structured content should also return it serialized
	/// in a text block, for clients that read only the content blocks. A tool
	/// that declares an outputSchema must return structured content that
	/// conforms to it.
	///
	/// A result is a value: a copy has blocks and structured content of its
	/// own, so that a handler can keep a prepared result and add to a copy of
	/// it in every call. The objects that addContent(), setStructuredContent()
	/// and fromObject() take, those that structuredContent() and toObject()
	/// return, and the blocks in the array of content() are not copied.
{
public:
	ToolResult();
		/// Creates an empty result that is not an error.

	ToolResult(const ToolResult& other);
		/// Creates a copy that shares no object with the other.

	ToolResult(ToolResult&& other) noexcept;
		/// Takes over the content of the other. A result that was moved from
		/// has no content array: it can be assigned to, copied, moved and
		/// destroyed, while content(), toObject() and the functions that append
		/// a block throw Poco::NullPointerException.

	~ToolResult();
		/// Destroys the result.

	ToolResult& operator = (const ToolResult& other);
		/// Assigns a copy that shares no object with the other.

	ToolResult& operator = (ToolResult&& other) noexcept;
		/// Takes over the content of the other, and leaves the other as the
		/// move constructor does.

	[[nodiscard]] static ToolResult error(const std::string& text);
		/// Returns an error result with one text block. The stack trace that
		/// Poco::Exception appends to its text in a build with
		/// POCO_ENABLE_TRACE is left out.

	ToolResult& addText(const std::string& text);
		/// Appends a text block. Returns *this.

	ToolResult& addImage(const std::string& data, const std::string& mimeType);
		/// Appends an image block; data is the image in base64. Returns *this.

	ToolResult& addAudio(const std::string& data, const std::string& mimeType);
		/// Appends an audio block; data is the audio in base64. Returns *this.

	ToolResult& addResourceLink(const std::string& uri, const std::string& name, const std::string& mimeType = std::string());
		/// Appends a link to a resource the client can read. Returns *this.

	ToolResult& addResource(const ResourceContents& contents);
		/// Appends a resource embedded with its contents. Returns *this.

	ToolResult& addContent(const Poco::JSON::Object::Ptr& block);
		/// Appends a content block as it is, e.g. one taken from another
		/// result. Returns *this.
		///
		/// Throws Poco::InvalidArgumentException if block is null or has no
		/// string type.

	ToolResult& setError(bool isError = true);
		/// Marks the result as an error, or not. Returns *this.

	ToolResult& setStructuredContent(const Poco::Dynamic::Var& structured);
		/// Sets the structured content: any JSON value, e.g. a
		/// Poco::JSON::Object::Ptr; an empty Var is JSON null, a null pointer
		/// is no JSON value. Returns *this.

	ToolResult& removeStructuredContent();
		/// Removes the structured content. Returns *this.

	[[nodiscard]] bool isError() const;
		/// Returns whether the result is a tool execution error.

	[[nodiscard]] const Poco::JSON::Array& content() const;
		/// Returns the array of content blocks. The reference is valid as long
		/// as the result is: keep a result that a function returned in a
		/// variable to go through its blocks.
		///
		/// Throws Poco::NullPointerException for a result that was moved from.

	[[nodiscard]] bool hasStructuredContent() const;
		/// Returns true if the result has structured content, also when it
		/// is null.

	[[nodiscard]] const Poco::Dynamic::Var& structuredContent() const;
		/// Returns the structured content: an empty Var when there is none,
		/// or when it is null; hasStructuredContent() tells them apart.

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Serializes the result to the tools/call result object.
		///
		/// Throws Poco::NullPointerException for a result that was moved from.

	[[nodiscard]] static ToolResult fromObject(const Poco::JSON::Object::Ptr& object);
		/// Parses a tools/call result object.
		///
		/// Throws Poco::DataFormatException if content is missing or not an
		/// array of objects with a string type, or if isError is present and
		/// not a boolean.

private:
	Poco::JSON::Array::Ptr _pContent;
	Poco::Dynamic::Var _structuredContent;
	bool _hasStructuredContent = false;
	bool _isError = false;
};


//
// inlines
//
inline bool ToolResult::isError() const
{
	return _isError;
}


inline const Poco::JSON::Array& ToolResult::content() const
{
	return *_pContent;
}


inline bool ToolResult::hasStructuredContent() const
{
	return _hasStructuredContent;
}


inline const Poco::Dynamic::Var& ToolResult::structuredContent() const
{
	return _structuredContent;
}


} // namespace Poco::AI::MCP


#endif // AIMCP_ToolResult_INCLUDED
