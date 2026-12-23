//
// HTTPRequestFraming.h
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPRequestFraming
//
// Definition of the HTTPRequestFraming class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPRequestFraming_INCLUDED
#define Net_HTTPRequestFraming_INCLUDED


#include "Poco/Types.h"
#include <cstddef>
#include <optional>
#include <string_view>


namespace Poco::Net {


class HTTPRequestFraming final
	/// Finds the end of the request at the start of a buffer. Keeps its
	/// position, so that bytes that were checked are not looked at again
	/// when more are appended.
	///
	/// A CR is accepted only before an LF, and an LF only after a CR, in the
	/// header, the chunk size lines and the trailer. The header fields are
	/// read as the request handler reads them.
{
public:
	HTTPRequestFraming() = default;

	[[nodiscard]] std::optional<std::size_t> findEnd(std::string_view buffer);
		/// Returns the size of the request, or nothing if its end is not
		/// received. The buffer begins with the bytes of the previous call,
		/// unless reset() was called. Further calls return the same size.
		///
		/// Throws a MessageException if the framing of the request is
		/// malformed. After an exception, reset() is the only call allowed.

	[[nodiscard]] bool headerComplete() const;
		/// Returns true if findEnd() has read the header of the request to its end.

	void reset();
		/// Starts with a new request.

private:
	enum class Part
	{
		REQUEST_LINE,
		FIELDS,
		BODY,
		CHUNK_SIZE,
		CHUNK_DATA,
		TRAILER,
		COMPLETE
	};

	static constexpr std::string_view CRLF {"\r\n"};

	[[nodiscard]] std::optional<std::string_view> nextLine(std::string_view buffer);
		/// Returns the line at _start without its CR LF and moves behind it,
		/// or nothing if its end is not received.

	void finishLine(std::string_view buffer, std::string_view line);
		/// Evaluates the line that nextLine() returned and sets the next part.

	void finishData(std::string_view buffer);
		/// Moves behind the body or the chunk, which is received up to _end,
		/// and sets the next part.

	void readFields(std::string_view fields);
		/// Reads the header fields, and sets the next part and the end of a body
		/// that is not chunked.

	void setEnd(Poco::UInt64 size);
		/// Sets _end to size bytes after _start. Throws a MessageException if
		/// that exceeds the range of std::size_t.

	Part        _part {Part::REQUEST_LINE};
	std::size_t _start {0};
		/// Of the current line, chunk or body; the end of the request if it is complete.
	std::size_t _checked {0};
		/// There is no line end between _start and this position.
	std::size_t _fields {0};
		/// The start of the header fields.
	std::size_t _end {0};
		/// Of the body, or of the chunk with its CR LF.
};


//
// inlines
//
inline bool HTTPRequestFraming::headerComplete() const
{
	return _part != Part::REQUEST_LINE && _part != Part::FIELDS;
}


} // namespace Poco::Net


#endif // Net_HTTPRequestFraming_INCLUDED
