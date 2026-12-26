//
// Transport.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Transport
//
// Definition of the Transport class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_Transport_INCLUDED
#define RemotingNG_TCP_Transport_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/ChannelStream.h"
#include "Poco/RemotingNG/TCP/ClientAuthenticator.h"
#include "Poco/RemotingNG/BinarySerializer.h"
#include "Poco/RemotingNG/BinaryDeserializer.h"
#include "Poco/RemotingNG/Transport.h"
#include "Poco/RemotingNG/Credentials.h"
#include "Poco/DeflatingStream.h"
#include "Poco/InflatingStream.h"
#include "Poco/Timespan.h"
#include "Poco/SharedPtr.h"
#include "Poco/URI.h"
#include "Poco/Logger.h"
#include "Poco/Mutex.h"
#include <atomic>


namespace Poco::RemotingNG::TCP {


class ConnectionManager;


class RemotingNGTCP_API Transport: public Poco::RemotingNG::Transport
	/// The Transport implementation for RemotingNG TCP.
{
public:
	static const std::string PROTOCOL;
	
	explicit Transport(ConnectionManager& connectionManager);
		/// Creates a Transport using the given ConnectionManager.

	explicit Transport(Connection::Ptr pConnection);
		/// Creates a Transport that sends its requests over the given connection only.
		/// It never opens a connection: a request fails with a
		/// Poco::RemotingNG::TransportException once the connection is no longer
		/// established.

	~Transport() override;
		/// Destroys the Transport.

	Transport() = delete;
	Transport(const Transport&) = delete;
	Transport& operator = (const Transport&) = delete;

	[[nodiscard]] Poco::Timespan getTimeout() const;
		/// Returns the response timeout.
		
	void setTimeout(const Poco::Timespan& timeout);
		/// Sets the response timeout.

	[[nodiscard]] bool isCompressionEnabled() const;
		/// Returns true iff zlib deflate compression is enabled for requests.
		/// Default is disabled.
		
	void enableCompression(bool enable);
		/// Enables or disables zlib deflate compression for requests.

	void setAuthenticator(ClientAuthenticator::Ptr pAuthenticator);
		/// Sets the ClientAuthenticator to be used for authentication.
		///
		/// A ClientAuthenticator keeps the state of an authentication in
		/// progress and must not be shared by Transports.
		
	[[nodiscard]] ClientAuthenticator::Ptr getAuthenticator() const;
		/// Returns the ClientAuthenticator.

	void setCredentials(const Credentials& credentials);
		/// Sets the credentials for authentication.
		
	[[nodiscard]] const Credentials& getCredentials() const;
		/// Returns the credentials for authentication.

	void authenticateConnection(Connection::Ptr pConnection);
		/// Authenticates the given connection with the credentials and the
		/// ClientAuthenticator of this Transport, unless the Transport has no
		/// credentials or no ClientAuthenticator, or has authenticated that
		/// connection with its current credentials already.
		///
		/// May be called from another thread than the one that makes requests.
		///
		/// Throws what a request throws if the server refuses the credentials,
		/// or ends the authentication before the ClientAuthenticator is complete.
	
	// Poco::RemotingNG::Transport
	[[nodiscard]] const std::string& endPoint() const override;
	void connect(const std::string& endPoint) override;
	void disconnect() override;
	[[nodiscard]] bool connected() const override;
	Poco::RemotingNG::Serializer& beginMessage(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
	void sendMessage(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
	Poco::RemotingNG::Serializer& beginRequest(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
	Poco::RemotingNG::Deserializer& sendRequest(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
	void endRequest() override;

protected:
	void setupSerializer(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, Poco::RemotingNG::SerializerBase::MessageType messageType, Poco::UInt16 frameFlags);
	void authenticate();
	[[nodiscard]] static bool verifyCredentials(const Credentials& credentials);

private:
	Transport(ConnectionManager* pConnectionManager, Connection::Ptr pConnection);
		/// Creates a Transport; exactly one of the two is set.

	[[nodiscard]] Connection::Ptr connection();
		/// Returns the connection for the next request.
		///
		/// Throws a TransportException if the Transport is bound to a connection
		/// that is no longer established.

	[[nodiscard]] Poco::UInt64 exchangeCredentials(Connection::Ptr pConnection, Poco::UInt32 channel);
		/// Authenticates the connection on the given channel and returns the
		/// authentication token. The caller has locked _authMutex.
		///
		/// Throws an AuthenticationFailedException if the server refuses the
		/// credentials, or ends the authentication before the
		/// ClientAuthenticator is complete.

	static constexpr long DEFAULT_TIMEOUT = 30; // Seconds
	
	ConnectionManager* const _pConnectionManager; // null for a Transport bound to a connection
	const Connection::Ptr _pBoundConnection; // null for a Transport with a ConnectionManager
	BinarySerializer _serializer;
	BinaryDeserializer _deserializer;
	std::string _endPoint;
	Poco::URI _endPointURI;
	Poco::Timespan _timeout;
	bool _compression;
	ClientAuthenticator::Ptr _pClientAuthenticator;
	Credentials _credentials;
	Connection::Ptr _pConnection;
	Poco::UInt32 _channel;
	Poco::UInt64 _authToken;
	Poco::UInt32 _authConnectionId;
	std::atomic<Poco::UInt32> _lastAuthenticatedConnectionId{0}; // the connection that authenticateConnection() last found authenticated with the current credentials
	mutable Poco::FastMutex _authMutex;
	Poco::SharedPtr<ChannelOutputStream> _pRequestStream;
	Poco::SharedPtr<ChannelInputStream> _pReplyStream;
	Poco::SharedPtr<Poco::DeflatingOutputStream> _pDeflatingStream;
	Poco::SharedPtr<Poco::InflatingInputStream> _pInflatingStream;
	Poco::Logger& _logger;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_Transport_INCLUDED
