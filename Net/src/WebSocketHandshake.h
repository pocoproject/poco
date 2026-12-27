//
// WebSocketHandshake.h
//
// Library: Net
// Package: WebSocket
// Module:  WebSocketHandshake
//
// Definition of the isWebSocketHandshake() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_WebSocketHandshake_INCLUDED
#define Net_WebSocketHandshake_INCLUDED


#include "Poco/Net/HTTPRequest.h"
#include "Poco/String.h"


namespace Poco::Net {


[[nodiscard]] inline bool isWebSocketHandshake(const HTTPRequest& request)
	/// Returns true if the request asks for an upgrade to the WebSocket protocol.
{
	return Poco::icompare(request.get("Upgrade", ""), "websocket") == 0 && request.hasToken("Connection", "upgrade");
}


} // namespace Poco::Net


#endif // Net_WebSocketHandshake_INCLUDED
