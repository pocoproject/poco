//
// Connection.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Connection
//
// Definition of the Connection class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Connection_INCLUDED
#define MongoDB_Connection_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Timespan.h"
#include <string>
#include <vector>


namespace Poco::MongoDB {


class OpMsgMessage;


class MongoDB_API Connection
	/// Represents a connection to a MongoDB server
	/// using the MongoDB wire protocol.
	///
	/// See https://docs.mongodb.com/manual/reference/mongodb-wire-protocol/
	/// for more information on the wire protocol.
	///
	/// THREAD SAFETY:
	/// This class is NOT thread-safe. A single Connection instance must not be
	/// used concurrently from multiple threads without external synchronization.
	/// Concurrent calls to sendRequest() will result in interleaved data on the
	/// socket and corrupted responses.
	///
	/// For multi-threaded applications, use one of these patterns:
	/// - Each thread has its own Connection instance
	/// - Use ObjectPool<Connection> with PooledConnection for connection pooling
	/// - Protect shared Connection with external mutex
	///
	/// TCP_NODELAY is set on the TCP sockets that a Connection creates, so that
	/// requests are not delayed by Nagle's algorithm. A socket given to the
	/// constructor or to connect() as a Poco::Net::StreamSocket, or created by a
	/// SocketFactory subclass, is used as it is.
{
public:
	using Ptr = Poco::SharedPtr<Connection>;

	class MongoDB_API SocketFactory
	{
	public:
		SocketFactory();
			/// Creates the SocketFactory.

		virtual ~SocketFactory();
			/// Destroys the SocketFactory.

		[[nodiscard]] virtual Poco::Net::StreamSocket createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure);
			/// Creates a Poco::Net::StreamSocket (if secure is false), or a
			/// Poco::Net::SecureStreamSocket (if secure is true) connected to the
			/// given host and port number.
			///
			/// The default implementation sets TCP_NODELAY on the socket and
			/// throws a Poco::NotImplementedException if secure is true.
	};

	Connection();
		/// Creates an unconnected Connection.
		///
		/// Use this when you want to connect later on.

	explicit Connection(const std::string& hostAndPort);
		/// Creates a Connection connected to the given MongoDB instance at host:port.
		///
		/// The host and port must be separated with a colon.

	Connection(const std::string& uri, SocketFactory& socketFactory);
		/// Creates a Connection connected to the given MongoDB instance at the
		/// given URI.
		///
		/// See the corresponding connect() method for more information.

	Connection(const std::string& host, int port);
		/// Creates a Connection connected to the given MongoDB instance at host and port.

	explicit Connection(const Poco::Net::SocketAddress& addrs);
		/// Creates a Connection connected to the given MongoDB instance at the given address.

	explicit Connection(const Poco::Net::StreamSocket& socket);
		/// Creates a Connection connected to the given MongoDB instance using the given socket,
		/// which must already be connected.

	virtual ~Connection();
		/// Destroys the Connection.

	[[nodiscard]] Poco::Net::SocketAddress address() const;
		/// Returns the address of the MongoDB server.

	[[nodiscard]] const Poco::Net::StreamSocket& socket() const noexcept;
		/// Returns the socket of the connection.

	void connect(const std::string& hostAndPort);
		/// Connects to the given MongoDB server.
		///
		/// The host and port must be separated with a colon.

	void connect(const std::string& uri, SocketFactory& socketFactory);
		/// Connects to the given MongoDB instance at the given URI.
		///
		/// The URI must be in standard MongoDB connection string URI format:
		///
		///     mongodb://<user>:<password>@hostname.com:<port>/database-name?options
		///
		/// The URI starts with "mongodb://", in lower case, and names one host.
		/// The user name, the password and the database name are percent-decoded.
		/// Characters of the user name and the password that have a meaning in a
		/// URI, among them '@', ':', '/', '?' and '%', must be percent-encoded, and
		/// so must an '@' in the database name. A '#' does not start a fragment and
		/// is not valid in the host. A database name must not contain '/', '\', a
		/// space, '"' or '$'. The default port is 27017.
		///
		/// The following options are supported, separated by '&' or ';'. Their names are
		/// not case-sensitive, and a ';' of a value is percent-encoded:
		///
		///   - tls (or ssl, historical alias): "true" or "false". If true, a custom SocketFactory
		///     subclass creating a SecureStreamSocket must be supplied. "tls"
		///     is the canonical option name since MongoDB 4.2; "ssl" remains
		///     accepted as a synonym.
		///   - connectTimeoutMS: Socket connection timeout in milliseconds.
		///   - socketTimeoutMS: Socket send/receive timeout in milliseconds.
		///   - authSource: The database that authentication uses. The default is the
		///     database of the URI, or "admin" if the URI has none.
		///   - authMechanism: "SCRAM-SHA-256" or "SCRAM-SHA-1". The default is the
		///     mechanism that the server reports for the user. Another value is
		///     ignored in a URI without a user name.
		///
		/// The values of the options that only ReplicaSetURI uses, such as
		/// readPreference, are checked and have no effect. Unknown options, and an
		/// integer or boolean option with an empty value, are silently ignored.
		///
		/// If the URI has a user name, authenticates with Database::authenticate().
		/// The connection is closed if authentication does not succeed.
		///
		/// The URI is checked before the socket is created; the text of an exception
		/// that rejects it contains no part of the URI. Throws:
		///
		///   - Poco::UnknownURISchemeException if the URI does not start with "mongodb://".
		///   - Poco::SyntaxException if the URI, its user information or the value of
		///     an option is not valid, for an option without '=', if tls and ssl have
		///     different values, or for a SCRAM authMechanism without a user name.
		///   - Poco::InvalidArgumentException if the URI names several hosts, or if a user
		///     name is given without a password.
		///   - Poco::NotImplementedException for a password that is not ASCII, unless
		///     authMechanism is "SCRAM-SHA-1".
		///   - Poco::NoPermissionException if the server rejects the credentials.
		///   - The exceptions of the SocketFactory and of Database::authenticate().

	void connect(const std::string& host, int port);
		/// Connects to the given MongoDB server.

	void connect(const Poco::Net::SocketAddress& addrs);
		/// Connects to the given MongoDB server.

	void connect(const Poco::Net::SocketAddress& addrs, const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout = 0);
		/// Connects to the given MongoDB server with the specified connect timeout.
		/// If connectTimeout is non-zero, the connection attempt will be aborted
		/// after the specified time.
		/// If socketTimeout is non-zero, the send and receive timeouts on the socket
		/// will be set after a successful connection.

	void connect(const Poco::Net::StreamSocket& socket);
		/// Connects using an already connected socket.

	void disconnect();
		/// Disconnects from the MongoDB server.

	[[nodiscard]] bool isConnected() const noexcept;
		/// Returns true if the socket is open.

	void sendRequest(OpMsgMessage& request, OpMsgMessage& response);
		/// Sends a request to the MongoDB server and receives the response
		/// using OP_MSG wire protocol.
		///
		/// Throws IOException if the request cannot be sent or the response cannot
		/// be received, also after a timeout, which is nested in it. Throws the
		/// exceptions of OpMsgMessage::send() for a request that is rejected before
		/// anything is written, such as InvalidArgumentException, which is also thrown
		/// for a one-way request (MSG_MORE_TO_COME is set).
		///
		/// The connection is closed if the request cannot be sent, or if the
		/// response cannot be received or is malformed, so that the rest of it
		/// is not read as the next response. It stays open when the request is
		/// rejected, and when the response is complete but holds an unsupported
		/// element type.

	void sendRequest(OpMsgMessage& request);
		/// Sends an unacknowledged request to the MongoDB server using
		/// OP_MSG wire protocol.
		/// No response is sent by the server.
		///
		/// Throws IOException, also after a timeout, if the request cannot be sent, and
		/// closes the connection. Throws InvalidArgumentException before anything is
		/// written for a request that would get a reply (no MSG_MORE_TO_COME and not a
		/// write command set with OpMsgMessage::setCommandName()), and the exceptions of
		/// OpMsgMessage::send(); the connection stays open then.
		///
		/// The request stays a one-way request after the call.

	void readResponse(OpMsgMessage& response);
		/// Reads additional response data when previous message's flag moreToCome
		/// indicates that server will send more data.
		/// NOTE: See comments in OpMsgCursor code.
		///
		/// Throws IOException if the response cannot be received, also after a
		/// timeout, which is nested in it.
		///
		/// The connection is closed if the response cannot be received or is
		/// malformed, but not for an unsupported element type.


protected:
	void connect();

private:
	friend class ReplicaSet;

	void authenticate(const std::string& database, const std::string& username, const std::string& password, const std::string& mechanism);
		/// Authenticates with Database::authenticate() against the database, "admin" if
		/// it is empty. Throws Poco::NoPermissionException if the credentials are rejected.

	void setReadPreferenceElement(std::vector<char> element);
		/// Sets the encoded element $readPreference that every request carries; empty: none.

	void writeRequest(OpMsgMessage& request);
		/// Writes the request; closes the connection and throws IOException if it cannot be sent.

	Poco::Net::SocketAddress _address;
	Poco::Net::StreamSocket _socket;
	std::vector<char> _readPreferenceElement;
};


//
// inlines
//
inline Net::SocketAddress Connection::address() const
{
	return _address;
}


inline const Net::StreamSocket& Connection::socket() const noexcept
{
	return _socket;
}


inline bool Connection::isConnected() const noexcept
{
	return !_socket.isNull() && _socket.impl()->initialized();
}


} // namespace Poco::MongoDB


#endif // MongoDB_Connection_INCLUDED
