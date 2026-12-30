//
// ServerConnectionFactory.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  ServerConnectionFactory
//
// Definition of the ServerConnectionFactory class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_ServerConnectionFactory_INCLUDED
#define RemotingNG_TCP_ServerConnectionFactory_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/Net/TCPServerConnectionFactory.h"


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API ServerConnectionFactory: public Poco::Net::TCPServerConnectionFactory
	/// The TCPServerConnectionFactory for RemotingNG TCP Transport connections.
{
public:
	explicit ServerConnectionFactory(Listener::Ptr pListener);
		/// Creates a ServerConnectionFactory using the given Listener instance.

	~ServerConnectionFactory() override;
		/// Destroys the ServerConnectionFactory.

	// TCPServerConnectionFactory
	[[nodiscard]] Poco::Net::TCPServerConnection* createConnection(const Poco::Net::StreamSocket& socket) override;

private:
	Listener::Ptr _pListener;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_ServerConnectionFactory_INCLUDED
