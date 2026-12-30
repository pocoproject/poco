//
// HTTPMessage.h
//
// Library: Net
// Package: HTTP
// Module:  HTTPMessage
//
// Definition of the HTTPMessage class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPMessage_INCLUDED
#define Net_HTTPMessage_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Ascii.h"
#include "Poco/Timespan.h"
#include <optional>


namespace Poco::Net {


class MediaType;


class Net_API HTTPMessage: public MessageHeader
	/// The base class for HTTPRequest and HTTPResponse.
	///
	/// Defines the common properties of all HTTP messages.
	/// These are version, content length, content type
	/// and transfer encoding.
	///
	/// Automatic RFC 2047 decoding of header values on read is
	/// disabled by default; call getDecoded() if a decoded value
	/// is needed.
{
public:
	void setVersion(const std::string& version);
		/// Sets the HTTP version for this message.

	[[nodiscard]] const std::string& getVersion() const;
		/// Returns the HTTP version for this message.

	void setContentLength(std::streamsize length);
		/// Sets the Content-Length header.
		///
		/// If length is UNKNOWN_CONTENT_LENGTH, removes
		/// the Content-Length header.

	[[nodiscard]] std::streamsize getContentLength() const;
		/// Returns the content length for this message,
		/// which may be UNKNOWN_CONTENT_LENGTH if
		/// no Content-Length header is present.

#if defined(POCO_HAVE_INT64)
	void setContentLength64(Poco::Int64 length);
		/// Sets the Content-Length header.
		///
		/// If length is UNKNOWN_CONTENT_LENGTH, removes
		/// the Content-Length header.
		///
		/// In contrast to setContentLength(), this method takes
		/// a 64-bit integer as content length.

	[[nodiscard]] Poco::Int64 getContentLength64() const;
		/// Returns the content length for this message,
		/// which may be UNKNOWN_CONTENT_LENGTH if
		/// no Content-Length header is present.
		///
		/// In contrast to getContentLength(), this method
		/// always returns a 64-bit integer for content length.
#endif // defined(POCO_HAVE_INT64)

	[[nodiscard]] bool hasContentLength() const;
		/// Returns true iff a Content-Length header is present.

	void setTransferEncoding(const std::string& transferEncoding);
		/// Sets the transfer encoding for this message.
		///
		/// The value should be either IDENTITY_TRANSFER_CODING
		/// or CHUNKED_TRANSFER_CODING.

	[[nodiscard]] std::string getTransferEncoding() const;
		/// Returns the transfer encoding used for this
		/// message.
		///
		/// Normally, this is the value of the Transfer-Encoding
		/// header field. If no such field is present,
		/// returns IDENTITY_TRANSFER_CODING.

	void setChunkedTransferEncoding(bool flag);
		/// If flag is true, sets the Transfer-Encoding header to
		/// chunked. Otherwise, removes the Transfer-Encoding
		/// header.

	[[nodiscard]] bool getChunkedTransferEncoding() const;
		/// Returns true if the Transfer-Encoding header is set
		/// and its value is chunked.

	void checkFramingHeaders() const;
		/// Throws a MessageException if the Content-Length and
		/// Transfer-Encoding headers do not determine the length
		/// of the body unambiguously: either header occurs more
		/// than once, both are present, or the Content-Length value
		/// is not a decimal number that fits into a 64-bit integer.

	void setContentType(const std::string& mediaType);
		/// Sets the content type for this message.
		///
		/// Specify UNKNOWN_CONTENT_TYPE to remove the
		/// Content-Type header.

	void setContentType(const MediaType& mediaType);
		/// Sets the content type for this message.

	[[nodiscard]] std::string getContentType() const;
		/// Returns the content type for this message.
		///
		/// If no Content-Type header is present,
		/// returns UNKNOWN_CONTENT_TYPE.

	void setKeepAlive(bool keepAlive);
		/// Sets the value of the Connection header field.
		///
		/// The value is set to "Keep-Alive" if keepAlive is
		/// true, or to "Close" otherwise.

	[[nodiscard]] bool getKeepAlive() const;
		/// Returns true if
		///   * the message has a Connection header field and its value is "Keep-Alive"
		///   * the message is a HTTP/1.1 message and not Connection header is set
		/// Returns false otherwise.

	[[nodiscard]] std::optional<Poco::Timespan> getKeepAliveTimeout() const;
		/// Returns the timeout parameter of the Keep-Alive header,
		/// or std::nullopt if the header or the parameter is missing
		/// or not a non-negative integer number of seconds.

	void write(std::ostream& ostr) const override;
		/// Writes the header fields as MessageHeader::write() does,
		/// but throws a MessageException if a field name is not a token
		/// as defined in RFC 9110, or a field value contains a carriage
		/// return or a linefeed, because HTTP does not allow folded lines
		/// (RFC 9112, section 5.2).

	static void writeTrailer(const MessageHeader& trailer, std::ostream& ostr);
		/// Writes the fields of a chunked trailer with the checks of write().

	static const std::string HTTP_1_0;
	static const std::string HTTP_1_1;

	static const std::string IDENTITY_TRANSFER_ENCODING;
	static const std::string CHUNKED_TRANSFER_ENCODING;

	static constexpr int     UNKNOWN_CONTENT_LENGTH = -1;
	static const std::string UNKNOWN_CONTENT_TYPE;

	static const std::string CONTENT_LENGTH;
	static const std::string CONTENT_TYPE;
	static const std::string TRANSFER_ENCODING;
	static const std::string CONNECTION;
	static const std::string PROXY_CONNECTION;

	static const std::string CONNECTION_KEEP_ALIVE;
	static const std::string CONNECTION_CLOSE;

	static const std::string EMPTY;

protected:
	HTTPMessage();
		/// Creates the HTTPMessage with version HTTP/1.0.

	explicit HTTPMessage(const std::string& version);
		/// Creates the HTTPMessage and sets
		/// the version.

	HTTPMessage(const HTTPMessage& other);
		/// Copy constructor.

	HTTPMessage& operator = (const HTTPMessage& other);
		/// Assignment operator.

	~HTTPMessage() override;
		/// Destroys the HTTPMessage.

	[[nodiscard]] static bool isSpaceOrControl(char c);
		/// Returns true if c is a space or a control character, which
		/// a method, a request target and a version must not contain.

private:
	std::string _version;
};


//
// inlines
//
inline const std::string& HTTPMessage::getVersion() const
{
	return _version;
}


inline bool HTTPMessage::hasContentLength() const
{
	return has(CONTENT_LENGTH);
}


inline bool HTTPMessage::isSpaceOrControl(char c)
{
	return c == ' ' || Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL);
}


} // namespace Poco::Net


#endif // Net_HTTPMessage_INCLUDED
