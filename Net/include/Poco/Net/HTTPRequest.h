//
// HTTPRequest.h
//
// Library: Net
// Package: HTTP
// Module:  HTTPRequest
//
// Definition of the HTTPRequest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPRequest_INCLUDED
#define Net_HTTPRequest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/HTTPMessage.h"


namespace Poco::Net {


class Net_API HTTPRequest: public HTTPMessage
	/// This class encapsulates an HTTP request
	/// message.
	///
	/// In addition to the properties common to
	/// all HTTP messages, a HTTP request has
	/// a method (e.g. GET, HEAD, POST, etc.) and
	/// a request URI.
{
public:
	HTTPRequest();
		/// Creates a GET / HTTP/1.0 HTTP request.

	explicit HTTPRequest(const std::string& version);
		/// Creates a GET / HTTP/1.x request with
		/// the given version (HTTP/1.0 or HTTP/1.1).

	HTTPRequest(const std::string& method, const std::string& uri);
		/// Creates a HTTP/1.0 request with the given method and URI.

	HTTPRequest(const std::string& method, const std::string& uri, const std::string& version);
		/// Creates a HTTP request with the given method, URI and version.

	HTTPRequest(const HTTPRequest& other);
		/// Creates a HTTP request by copying another one.

	~HTTPRequest() override;
		/// Destroys the HTTPRequest.

	HTTPRequest& operator = (const HTTPRequest&);
		/// Assignment operator.

	void setMethod(const std::string& method);
		/// Sets the method. write() rejects an empty method and
		/// a method with a space or a control character.

	[[nodiscard]] const std::string& getMethod() const;
		/// Returns the method.

	void setURI(const std::string& uri);
		/// Sets the request URI. write() rejects an empty URI and
		/// a URI with a space or a control character.

	[[nodiscard]] const std::string& getURI() const;
		/// Returns the request URI.

	void setHost(const std::string& host);
		/// Sets the value of the Host header field.

	void setHost(const std::string& host, Poco::UInt16 port);
		/// Sets the value of the Host header field.
		///
		/// If the given port number is a non-standard
		/// port number (other than 80 or 443), it is
		/// included in the Host header field.

	[[nodiscard]] const std::string& getHost() const;
		/// Returns the value of the Host header field.
		///
		/// Throws a NotFoundException if the request
		/// does not have a Host header field.

	void setCookies(const NameValueCollection& cookies);
		/// Adds a Cookie header with the names and
		/// values from cookies.

	void getCookies(NameValueCollection& cookies) const;
		/// Fills cookies with the cookies extracted
		/// from the Cookie headers in the request.
		///
		/// Throws a MessageException if the Cookie headers
		/// contain more than 1000 ';'-separated entries.

	[[nodiscard]] bool hasCredentials() const;
		/// Returns true iff the request contains authentication
		/// information in the form of an Authorization header.

	void getCredentials(std::string& scheme, std::string& authInfo) const;
		/// Returns the authentication scheme and additional authentication
		/// information contained in this request.
		///
		/// Throws a NotAuthenticatedException if no authentication information
		/// is contained in the request.

	void setCredentials(const std::string& scheme, const std::string& authInfo);
		/// Sets the authentication scheme and information for
		/// this request.

	void removeCredentials();
		/// Removes any credentials from the request.

	[[nodiscard]] bool getExpectContinue() const;
		/// Returns true if the request contains an
		/// "Expect: 100-continue" header.

	void setExpectContinue(bool expectContinue);
		/// Adds a "Expect: 100-continue" header to the request if
		/// expectContinue is true, otherwise removes the Expect header.

	[[nodiscard]] bool hasProxyCredentials() const;
		/// Returns true iff the request contains proxy authentication
		/// information in the form of an Proxy-Authorization header.

	void getProxyCredentials(std::string& scheme, std::string& authInfo) const;
		/// Returns the proxy authentication scheme and additional proxy authentication
		/// information contained in this request.
		///
		/// Throws a NotAuthenticatedException if no proxy authentication information
		/// is contained in the request.

	void setProxyCredentials(const std::string& scheme, const std::string& authInfo);
		/// Sets the proxy authentication scheme and information for
		/// this request.

	void removeProxyCredentials();
		/// Removes any proxy credentials from the request.

	void validate() const;
		/// Throws a MessageException if the method or the URI is empty,
		/// the method, the URI or the version contains a space or a control
		/// character, or a header field is invalid (see HTTPMessage::write()).

	void write(std::ostream& ostr) const override;
		/// Writes the HTTP request to the given
		/// output stream.
		///
		/// Throws a MessageException, before anything is written,
		/// if validate() does.

	void read(std::istream& istr) override;
		/// Reads the HTTP request from the
		/// given input stream.
		///
		/// Throws a MessageException if the URI or the version
		/// contains a control character.

	static const std::string HTTP_GET;
	static const std::string HTTP_HEAD;
	static const std::string HTTP_PUT;
	static const std::string HTTP_POST;
	static const std::string HTTP_OPTIONS;
	static const std::string HTTP_DELETE;
	static const std::string HTTP_TRACE;
	static const std::string HTTP_CONNECT;
	static const std::string HTTP_PATCH;

	static const std::string HOST;
	static const std::string COOKIE;
	static const std::string AUTHORIZATION;
	static const std::string PROXY_AUTHORIZATION;
	static const std::string UPGRADE;
	static const std::string EXPECT;

protected:
	void getCredentials(const std::string& header, std::string& scheme, std::string& authInfo) const;
		/// Returns the authentication scheme and additional authentication
		/// information contained in the given header of request.
		///
		/// Throws a NotAuthenticatedException if no authentication information
		/// is contained in the request.

	void setCredentials(const std::string& header, const std::string& scheme, const std::string& authInfo);
		/// Writes the authentication scheme and information for
		/// this request to the given header.

private:
	static constexpr int MAX_METHOD_LENGTH  = 32;
	static constexpr int MAX_URI_LENGTH     = 16384;
	static constexpr int MAX_VERSION_LENGTH = 8;
	static constexpr int MAX_COOKIES        = 1000;

	std::string _method;
	std::string _uri;
};


//
// inlines
//
inline const std::string& HTTPRequest::getMethod() const
{
	return _method;
}


inline const std::string& HTTPRequest::getURI() const
{
	return _uri;
}


} // namespace Poco::Net


#endif // Net_HTTPRequest_INCLUDED
