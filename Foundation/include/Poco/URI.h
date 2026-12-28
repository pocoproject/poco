//
// URI.h
//
// Library: Foundation
// Package: URI
// Module:  URI
//
// Definition of the URI class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_URI_INCLUDED
#define Foundation_URI_INCLUDED


#include "Poco/Foundation.h"
#include <vector>
#include <utility>


namespace Poco {


class Path;


class Foundation_API URI
	/// A Uniform Resource Identifier, as specified in RFC 3986.
	///
	/// The URI class provides methods for building URIs from their
	/// parts, as well as for splitting URIs into their parts.
	/// Furthermore, the class provides methods for resolving
	/// relative URIs against base URIs.
	///
	/// The class automatically performs a few normalizations on
	/// all URIs and URI parts passed to it:
	///   * scheme identifiers are converted to lower case
	///   * percent-encoded characters are decoded (except for the user-info, query string
	///     and fragment string)
	///   * optionally, dot segments are removed from paths (see normalize())
	///
	/// Note that dealing with query strings and fragment strings requires some precautions,
	/// as, internally, query strings and fragment strings are stored in percent-encoded
	/// form, as is the user-info, while the path is stored in decoded form. While parsing
	/// query strings and fragment strings from properly encoded URLs generally works,
	/// explicitly setting query strings (fragment strings) with setQuery() (setFragment())
	/// or extracting query strings (fragment strings) with getQuery() (getFragment()) may
	/// lead to ambiguities. See the descriptions of setQuery(), setRawQuery(), getQuery(),
	/// getRawQuery(), setFragment(), setRawFragment(), getFragment() and getRawFragment()
	/// for more information.
	///
	/// A path that is parsed or set with setRawPath() is also kept in the percent-encoded
	/// form it was given in. toString(), getPathEtc() and getPathAndQuery() write that form,
	/// so that percent-encoded characters such as "%2F" are kept, except where getRawPath()
	/// describes otherwise. See getPath(), getRawPath() and setRawPath().
	/// As these outputs keep the client's encoding, lookups and access checks that must
	/// match how a request is dispatched use getPath() (or operator== where the RFC 3986
	/// distinction is wanted), not toString(), getPathEtc() or getPathAndQuery().
	///
	/// A host, user-info, query or fragment part that contains a control character
	/// (0x00 to 0x1F or 0x7F) is rejected with a URISyntaxException; in the user-info,
	/// also a percent-encoded one. Such characters
	/// in the path are accepted by the parser and by setPath(), as the path is
	/// percent-encoded on output; setRawPath() rejects them.
	///
	/// A port in the authority is decimal digits with a value from 1 to 65535; any other
	/// text after the colon is rejected with a URISyntaxException. An empty port is no port.
{
public:
	using QueryParameters = std::vector<std::pair<std::string, std::string>>;

	URI();
		/// Creates an empty URI.

	explicit URI(const std::string& uri);
		/// Parses an URI from the given string. Throws a
		/// SyntaxException if the uri is not valid.

	explicit URI(const char* uri);
		/// Parses an URI from the given string. Throws a
		/// SyntaxException if the uri is not valid.

	URI(const std::string& scheme, const std::string& pathEtc);
		/// Creates an URI from its parts.

	URI(const std::string& scheme, const std::string& authority, const std::string& pathEtc);
		/// Creates an URI from its parts.

	URI(const std::string& scheme, const std::string& authority, const std::string& path, const std::string& query);
		/// Creates an URI from its parts.

	URI(const std::string& scheme, const std::string& authority, const std::string& path, const std::string& query, const std::string& fragment);
		/// Creates an URI from its parts.

	URI(const URI& uri);
		/// Copy constructor. Creates an URI from another one.

	URI(URI&& uri) noexcept;
		/// Move constructor.

	URI(const URI& baseURI, const std::string& relativeURI);
		/// Creates an URI from a base URI and a relative URI, according to
		/// the algorithm in section 5.2 of RFC 3986.

	explicit URI(const Path& path);
		/// Creates a URI from a path.
		///
		/// The path will be made absolute, and a file:// URI
		/// will be built from it.

	~URI();
		/// Destroys the URI.

	URI& operator = (const URI& uri);
		/// Assignment operator.

	URI& operator = (URI&& uri) noexcept;
		/// Move assignment.

	URI& operator = (const std::string& uri);
		/// Parses and assigns an URI from the given string. Throws a
		/// SyntaxException if the uri is not valid.

	URI& operator = (const char* uri);
		/// Parses and assigns an URI from the given string. Throws a
		/// SyntaxException if the uri is not valid.

	void swap(URI& uri) noexcept;
		/// Swaps the URI with another one.

	void clear();
		/// Clears all parts of the URI.

	[[nodiscard]] std::string toString() const;
		/// Returns a string representation of the URI.
		///
		/// Characters in the path, query and fragment parts will be
		/// percent-encoded as necessary.

	[[nodiscard]] std::string toStringWithoutUserInfo() const;
		/// Returns the same string as toString(), without the user-info.
		///
		/// The user-info can contain a password; use this for exception
		/// messages and logs.

	[[nodiscard]] const std::string& getScheme() const;
		/// Returns the scheme part of the URI.

	void setScheme(const std::string& scheme);
		/// Sets the scheme part of the URI. The given scheme
		/// is converted to lower-case.
		///
		/// A list of registered URI schemes can be found
		/// at <http://www.iana.org/assignments/uri-schemes>.

	[[nodiscard]] const std::string& getUserInfo() const;
		/// Returns the user-info part of the URI, percent-encoded
		/// as in the URI.
		///
		/// To get a user name and a password from it, split it at
		/// the first ':' and decode() each part.

	void setUserInfo(const std::string& userInfo);
		/// Sets the user-info part of the URI, which must be
		/// percent-encoded. A ':' or '%' in a user name or password
		/// must be written as "%3A" or "%25". Other characters that are
		/// not allowed in the user-info, such as '@' or '/', are encoded.
		///
		/// Throws a URISyntaxException if a '%' does not start a
		/// percent-encoded character, or if a character, encoded or not,
		/// is a control character.

	[[nodiscard]] const std::string& getHost() const;
		/// Returns the host part of the URI.

	void setHost(const std::string& host);
		/// Sets the host part of the URI.

	[[nodiscard]] unsigned short getPort() const;
		/// Returns the port number part of the URI.
		///
		/// If no port number (0) has been specified, the
		/// well-known port number (e.g., 80 for http) for
		/// the given scheme is returned if it is known.
		/// Otherwise, 0 is returned.

	void setPort(unsigned short port);
		/// Sets the port number part of the URI.

	[[nodiscard]] unsigned short getSpecifiedPort() const;
		/// Returns the port number part of the URI.
		///
		/// If no explicit port number has been specified,
		/// returns 0.

	[[nodiscard]] std::string getAuthority() const;
		/// Returns the authority part (userInfo, host and port)
		/// of the URI.
		///
		/// If the port number is a well-known port
		/// number for the given scheme (e.g., 80 for http), it
		/// is not included in the authority.

	void setAuthority(const std::string& authority);
		/// Parses the given authority part for the URI and sets
		/// the user-info, host, port components accordingly.

	[[nodiscard]] const std::string& getPath() const;
		/// Returns the decoded path part of the URI.
		///
		/// Decoding loses the difference between '/' and "%2F";
		/// use getRawPath() where it matters.

	void setPath(const std::string& path);
		/// Sets the path part of the URI.
		///
		/// Percent-encoded characters in the given path are decoded,
		/// and the path is percent-encoded again on output.

	[[nodiscard]] std::string getRawPath() const;
		/// Returns the path part of the URI in percent-encoded form.
		///
		/// This is the path as it was parsed or given to setRawPath(),
		/// with characters that must not appear literally in a path
		/// percent-encoded. A path set with setPath() is returned
		/// percent-encoded.
		///
		/// If the URI has an authority or is a file URI, a stored raw path
		/// is returned only if it starts with '/' exactly when getPath()
		/// does; otherwise the percent-encoded getPath() is returned.

	void setRawPath(const std::string& path);
		/// Sets the path part of the URI from its percent-encoded form.
		///
		/// Throws a URISyntaxException if the path contains '?', '#',
		/// a space, a control character or a malformed percent-encoded
		/// character.

	[[nodiscard]] std::string getQuery() const;
		/// Returns the decoded query part of the URI.
		///
		/// Note that encoded ampersand characters ('&', "%26")
		/// will be decoded, which could cause ambiguities if the query
		/// string contains multiple parameters and a parameter name
		/// or value contains an ampersand as well.
		/// In such a case it's better to use getRawQuery() or
		/// getQueryParameters().

	void setQuery(const std::string& query);
		/// Sets the query part of the URI.
		///
		/// The query string will be percent-encoded. If the query
		/// already contains percent-encoded characters, these
		/// will be double-encoded, which is probably not what's
		/// intended by the caller. Furthermore, ampersand ('&')
		/// characters in the query will not be encoded. This could
		/// lead to ambiguity issues if the query string contains multiple
		/// name-value parameters separated by ampersand, and if any
		/// name or value also contains an ampersand. In such a
		/// case, it's better to use setRawQuery() with a properly
		/// percent-encoded query string, or use addQueryParameter()
		/// or setQueryParameters(), which take care of appropriate
		/// percent encoding of parameter names and values.

	void addQueryParameter(const std::string& param, const std::string& val = "");
		/// Adds "param=val" to the query; "param" may not be empty.
		/// If val is empty, only '=' is appended to the parameter.
		///
		/// In addition to regular encoding, function also encodes '&' and '=',
		/// if found in param or val.

	[[nodiscard]] const std::string& getRawQuery() const;
		/// Returns the query string in raw form, which usually
		/// means percent encoded.

	void setRawQuery(const std::string& query);
		/// Sets the query part of the URI.
		///
		/// The given query string must be properly percent-encoded.

	[[nodiscard]] QueryParameters getQueryParameters(bool plusIsSpace = true) const;
		/// Returns the decoded query string parameters as a vector
		/// of name-value pairs.

	void setQueryParameters(const QueryParameters& params);
		/// Sets the query part of the URI from a vector
		/// of query parameters.
		///
		/// Calls addQueryParameter() for each parameter name and value.

	[[nodiscard]] std::string getFragment() const;
		/// Returns the fragment part of the URI.

	void setFragment(const std::string& fragment);
		/// Sets the fragment part of the URI.

	[[nodiscard]] std::string getRawFragment() const;
		/// Returns the fragment part of the URI in raw form.

	void setRawFragment(const std::string& fragment);
		/// Sets the fragment part of the URI.
		///
		/// The given fragment string must be properly percent-encoded

	void setPathEtc(const std::string& pathEtc);
		/// Sets the path, query and fragment parts of the URI.

	[[nodiscard]] std::string getPathEtc() const;
		/// Returns the encoded path, query and fragment parts of the URI.

	[[nodiscard]] std::string getPathAndQuery() const;
		/// Returns the encoded path and query parts of the URI.

	void resolve(const std::string& relativeURI);
		/// Resolves the given relative URI against the base URI.
		/// See section 5.2 of RFC 3986 for the algorithm used.

	void resolve(const URI& relativeURI);
		/// Resolves the given relative URI against the base URI.
		/// See section 5.2 of RFC 3986 for the algorithm used.

	[[nodiscard]] bool isRelative() const;
		/// Returns true if the URI is a relative reference, false otherwise.
		///
		/// A relative reference does not contain a scheme identifier.
		/// Relative references are usually resolved against an absolute
		/// base reference.

	[[nodiscard]] bool empty() const;
		/// Returns true if the URI is empty, false otherwise.

	[[nodiscard]] bool operator == (const URI& uri) const;
		/// Returns true if both URIs are identical, false otherwise.
		///
		/// Two URIs are identical if their scheme, authority,
		/// path, query and fragment part are identical.
		///
		/// Paths are compared in percent-encoded form, normalized as in
		/// section 6.2.2 of RFC 3986: percent-encoded unreserved characters
		/// are decoded and the hex digits of the other ones are upper-cased.
		/// So "/a%41" equals "/aA", while "/a%2Fb" does not equal "/a/b".

	[[nodiscard]] bool operator == (const std::string& uri) const;
		/// Parses the given URI and returns true if both URIs are identical,
		/// false otherwise.

	[[nodiscard]] bool operator != (const URI& uri) const;
		/// Returns true if both URIs are identical, false otherwise.

	[[nodiscard]] bool operator != (const std::string& uri) const;
		/// Parses the given URI and returns true if both URIs are identical,
		/// false otherwise.

	void normalize();
		/// Normalizes the URI by removing all but leading . and .. segments from the path.
		///
		/// If the first path segment in a relative path contains a colon (:),
		/// such as in a Windows path containing a drive letter, a dot segment (./)
		/// is prepended in accordance with section 3.3 of RFC 3986.

	void getPathSegments(std::vector<std::string>& segments) const;
		/// Places the single path segments (delimited by slashes) into the
		/// given vector.
		///
		/// The segments are taken from the decoded path, where "%2F" is a
		/// slash. Split getRawPath() where the difference matters.

	static void encode(const std::string& str, const std::string& reserved, std::string& encodedStr);
		/// URI-encodes the given string by escaping reserved and non-ASCII
		/// characters. The encoded string is appended to encodedStr.

	static void decode(const std::string& str, std::string& decodedStr, bool plusAsSpace = false);
		/// URI-decodes the given string by replacing percent-encoded
		/// characters with the actual character. The decoded string
		/// is appended to decodedStr.
		///
		/// When plusAsSpace is true, non-encoded plus signs in the query are decoded as spaces.
		/// (http://www.w3.org/TR/html401/interact/forms.html#h-17.13.4.1)

protected:
	[[nodiscard]] bool equals(const URI& uri) const;
		/// Returns true if both uri's are equivalent.

	[[nodiscard]] bool isWellKnownPort() const;
		/// Returns true if the URI's port number is a well-known one
		/// (for example, 80, if the scheme is http).

	[[nodiscard]] unsigned short getWellKnownPort() const;
		/// Returns the well-known port number for the URI's scheme,
		/// or 0 if the port number is not known.

	void parse(const std::string& uri);
		/// Parses and assigns an URI from the given string. Throws a
		/// SyntaxException if the uri is not valid.

	void parseAuthority(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the user-info, host and port from the given data.

	void parseHostAndPort(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the host and port from the given data.

	void parsePath(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the path from the given data.

	void parsePathEtc(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the path, query and fragment from the given data.

	void parseQuery(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the query from the given data.

	void parseFragment(std::string::const_iterator& it, const std::string::const_iterator& end);
		/// Parses and sets the fragment from the given data.

	void mergePath(const std::string& path);
		/// Appends a path to the URI's path.

	void removeDotSegments(bool removeLeading = true);
		/// Removes all dot segments from the path.

	static void getPathSegments(const std::string& path, std::vector<std::string>& segments);
		/// Places the single path segments (delimited by slashes) into the
		/// given vector.

	void buildPath(const std::vector<std::string>& segments, bool leadingSlash, bool trailingSlash);
		/// Builds the path from the given segments.

	static const std::string RESERVED_USER_INFO;
	static const std::string RESERVED_PATH;
	static const std::string RESERVED_QUERY;
	static const std::string RESERVED_QUERY_PARAM;
	static const std::string RESERVED_FRAGMENT;
	static const std::string ILLEGAL;

private:
	static void checkControlChars(const std::string& str);
		/// Throws a URISyntaxException if str contains a control character.

	static void encodeChar(char c, const std::string& reserved, std::string& encodedStr);
		/// Appends c to encodedStr. A control character, a space, a non-ASCII
		/// character and a character in ILLEGAL or reserved are percent-encoded.

	[[nodiscard]] static std::string encodeKeepingEscapes(const std::string& str, const std::string& reserved);
		/// Percent-encodes the characters of str that encode() encodes,
		/// except for the percent-encoded characters already in it, which
		/// are kept as written. Every '%' in str must start a well-formed
		/// percent-encoded character, as decode() checks.

	[[nodiscard]] URI rawPathURI() const;
		/// Returns a URI with the scheme of this URI whose path is the raw
		/// path of this URI, with segments that decode to "." or ".." in
		/// literal form, so that the path algorithms can run on the raw path.
		/// The scheme is kept so that buildPath() treats the raw path and the
		/// decoded path alike.

	[[nodiscard]] bool isRawPathUsable(const std::string& rawPath) const;
		/// Returns true if rawPath may be written as the path of this URI.
		/// After the "//" that toString() writes for a URI with an authority
		/// or a file URI, rawPath must start with '/' exactly when the decoded
		/// path does, or the output parses back to a different path. Any other
		/// URI keeps a raw path such as "%2Fx", which parses back to the same path.

	void setRawPathIfEquivalent(const std::string& rawPath);
		/// Keeps rawPath as the raw path if it contains a percent-encoded character,
		/// decodes to the decoded path and isRawPathUsable() allows it, otherwise
		/// drops the raw path.

	void copyPath(const URI& uri);
		/// Copies the decoded and the raw path of uri, with the strong
		/// exception guarantee: an exception leaves both paths of this URI
		/// unchanged.

	std::string    _scheme;
	std::string    _userInfo;
	std::string    _host;
	unsigned short _port;
	std::string    _path;
	std::string    _rawPath;
	std::string    _query;
	std::string    _fragment;
};


//
// inlines
//
inline const std::string& URI::getScheme() const
{
	return _scheme;
}


inline const std::string& URI::getUserInfo() const
{
	return _userInfo;
}


inline const std::string& URI::getHost() const
{
	return _host;
}


inline const std::string& URI::getPath() const
{
	return _path;
}


inline const std::string& URI::getRawQuery() const
{
	return _query;
}


inline std::string URI::getRawFragment() const
{
	return _fragment;
}


inline unsigned short URI::getSpecifiedPort() const
{
	return _port;
}


inline void swap(URI& u1, URI& u2) noexcept
{
	u1.swap(u2);
}


} // namespace Poco


#endif // Foundation_URI_INCLUDED
