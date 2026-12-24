//
// HTTPServerParams.h
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerParams
//
// Definition of the HTTPServerParams class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPServerParams_INCLUDED
#define Net_HTTPServerParams_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/TCPServerParams.h"


namespace Poco::Net {


class Net_API HTTPServerParams: public TCPServerParams
	/// This class is used to specify parameters to both the
	/// HTTPServer, as well as to HTTPRequestHandler objects.
	///
	/// Subclasses may add new parameters to the class.
{
public:
	using Ptr = Poco::AutoPtr<HTTPServerParams>;

	HTTPServerParams();
		/// Creates the HTTPServerParams.
		///
		/// Sets the following default values:
		///   - timeout:              60 seconds
		///   - keepAlive:            true
		///   - maxKeepAliveRequests: 0
		///   - keepAliveTimeout:     15 seconds
		///   - requestHeaderTimeout: 30 seconds
		///   - handlerThreads:       0
		///   - maxQueuedRequests:    0

	void setServerName(const std::string& serverName);
		/// Sets the name and port (name:port) that the server uses to identify itself.
		///
		/// If this is not set to valid DNS name for your host, server-generated
		/// redirections will not work.

	[[nodiscard]] const std::string& getServerName() const;
		/// Returns the name and port (name:port) that the server uses to identify itself.

	void setSoftwareVersion(const std::string& softwareVersion);
		/// Sets the server software name and version that the server uses to identify
		/// itself. If this is set to a non-empty string, the server will
		/// automatically include a Server header field with the value given
		/// here in every response it sends.
		///
		/// The format of the softwareVersion string should be name/version
		/// (e.g. MyHTTPServer/1.0).

	[[nodiscard]] const std::string& getSoftwareVersion() const;
		/// Returns the server software name and version that the server uses to
		/// identify itself.

	void setTimeout(const Poco::Timespan& timeout);
		/// Sets the connection timeout for HTTP connections.

	[[nodiscard]] const Poco::Timespan& getTimeout() const;
		/// Returns the connection timeout for HTTP connections.

	void setKeepAlive(bool keepAlive);
		/// Enables (keepAlive == true) or disables (keepAlive == false)
		/// persistent connections.

	[[nodiscard]] bool getKeepAlive() const;
		/// Returns true if persistent connections are enabled.

	void setKeepAliveTimeout(const Poco::Timespan& timeout);
		/// Sets the keep-alive timeout for persistent HTTP connections.

	[[nodiscard]] const Poco::Timespan& getKeepAliveTimeout() const;
		/// Returns the keep-alive timeout for persistent HTTP connections.

	void setRequestHeaderTimeout(const Poco::Timespan& timeout);
		/// Sets the time a client has to send the request line and
		/// the header fields of a request, counted from the start of
		/// reading the request. The same limit applies to reading the
		/// rest of a request body that the request handler left unread.
		/// A timeout of 0 disables the limit. The connection timeout
		/// also applies to each read.

	[[nodiscard]] const Poco::Timespan& getRequestHeaderTimeout() const;
		/// Returns the time a client has to send the request line and
		/// the header fields of a request.

	void setMaxKeepAliveRequests(int maxKeepAliveRequests);
		/// Specifies the maximum number of requests allowed
		/// during a persistent connection. 0 means unlimited
		/// connections.

	[[nodiscard]] int getMaxKeepAliveRequests() const;
		/// Returns the maximum number of requests allowed
		/// during a persistent connection, or 0 if
		/// unlimited connections are allowed.

	void setAutoDecodeHeaders(bool autoDecode);
		/// Enables or disables automatic HTTP header value conversions, for example
		/// RFC2047.
		/// Default is false: header values are not decoded when reading an HTTP header.

	[[nodiscard]] bool getAutoDecodeHeaders() const;
		/// Returns true if automatic conversion of HTTP header values
		/// when reading HTTP header.

	void setHandlerThreads(int count);
		/// Sets the number of threads in which an HTTPReactorServer runs the request
		/// handlers. With 0 (the default) they run in the reactor threads.
		/// Not supported where PollSet uses select(), see HTTPReactorServer.

	[[nodiscard]] int getHandlerThreads() const;
		/// Returns the number of handler threads of an HTTPReactorServer.

	void setMaxQueuedRequests(int count);
		/// Sets the maximum number of requests that wait for a handler thread of an
		/// HTTPReactorServer. A further request is answered with 503 and its
		/// connection ends. With 0 (the default) there is no limit.
		///
		/// A connection has at most one waiting request. A request counts until a
		/// thread has taken it, also when threads are idle: the limit should be at
		/// least the number of requests that can arrive together. Connections that send one
		/// request after the other can keep the number at the limit; other clients are
		/// refused for as long as that goes on.

	[[nodiscard]] int getMaxQueuedRequests() const;
		/// Returns the maximum number of requests that wait for a handler thread, or
		/// 0 if there is no limit.

protected:
	~HTTPServerParams() override;
		/// Destroys the HTTPServerParams.

private:
	std::string    _serverName;
	std::string    _softwareVersion;
	Poco::Timespan _timeout;
	bool           _keepAlive = true;
	int            _maxKeepAliveRequests = 0;
	Poco::Timespan _keepAliveTimeout;
	Poco::Timespan _requestHeaderTimeout;
	bool           _autoDecodeHeaders = false;
	int            _handlerThreads = 0;
	int            _maxQueuedRequests = 0;
};


//
// inlines
//
inline const std::string& HTTPServerParams::getServerName() const
{
	return _serverName;
}


inline const std::string& HTTPServerParams::getSoftwareVersion() const
{
	return _softwareVersion;
}


inline const Poco::Timespan& HTTPServerParams::getTimeout() const
{
	return _timeout;
}


inline bool HTTPServerParams::getKeepAlive() const
{
	return _keepAlive;
}


inline int HTTPServerParams::getMaxKeepAliveRequests() const
{
	return _maxKeepAliveRequests;
}


inline const Poco::Timespan& HTTPServerParams::getKeepAliveTimeout() const
{
	return _keepAliveTimeout;
}


inline const Poco::Timespan& HTTPServerParams::getRequestHeaderTimeout() const
{
	return _requestHeaderTimeout;
}


inline bool HTTPServerParams::getAutoDecodeHeaders() const
{
	return _autoDecodeHeaders;
}


inline int HTTPServerParams::getHandlerThreads() const
{
	return _handlerThreads;
}


inline int HTTPServerParams::getMaxQueuedRequests() const
{
	return _maxQueuedRequests;
}


} // namespace Poco::Net


#endif // Net_HTTPServerParams_INCLUDED
