//
// MCPTestHelpers.h
//
// Helpers shared by the AI/MCP tests: requests that carry the _meta object
// of protocol revision 2026-07-28, and accessors of replies.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MCPTestHelpers_INCLUDED
#define MCPTestHelpers_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/JSON/Object.h"
#include <string>


namespace MCPTest {


[[nodiscard]] inline Poco::JSON::Object::Ptr meta()
	/// The _meta object of a request: the protocol revision and no capabilities.
{
	Poco::JSON::Object::Ptr pMeta = new Poco::JSON::Object;
	pMeta->set(Poco::AI::MCP::META_PROTOCOL_VERSION, Poco::AI::MCP::PROTOCOL_VERSION);
	pMeta->set(Poco::AI::MCP::META_CLIENT_CAPABILITIES, Poco::JSON::Object::Ptr(new Poco::JSON::Object));
	return pMeta;
}


[[nodiscard]] inline Poco::JSON::Object::Ptr params(const Poco::JSON::Object::Ptr& pParams = nullptr)
	/// A copy of pParams (or empty params) with the _meta object added.
{
	Poco::JSON::Object::Ptr pCopy = pParams != nullptr ? Poco::JSON::Object::Ptr(new Poco::JSON::Object(*pParams)) : Poco::JSON::Object::Ptr(new Poco::JSON::Object);
	pCopy->set("_meta", meta());
	return pCopy;
}


[[nodiscard]] inline Poco::JSON::Object::Ptr request(const Poco::AI::MCP::Request::Id& id, const std::string& method, const Poco::JSON::Object::Ptr& pParams = nullptr)
	/// A request of the current revision.
{
	return Poco::AI::MCP::Request::make(id, method, params(pParams));
}


[[nodiscard]] inline Poco::JSON::Object::Ptr metaOf(const Poco::JSON::Object::Ptr& pRequest)
	/// The _meta object of a request made with request().
{
	return pRequest->getObject("params")->getObject("_meta");
}


inline Poco::JSON::Object::Ptr declare(const Poco::JSON::Object::Ptr& pRequest, const std::string& capability)
	/// Adds a capability to those the client of a request declares; returns
	/// the request.
{
	metaOf(pRequest)->getObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES)->set(capability, Poco::JSON::Object::Ptr(new Poco::JSON::Object));
	return pRequest;
}


inline Poco::JSON::Object::Ptr holdByValue(Poco::JSON::Object::Ptr pObject, const std::string& name)
	/// Holds the object that the member of that name points to by value, as
	/// an application can and the parser never does; returns pObject.
{
	const Poco::JSON::Object::Ptr pMember = pObject->getObject(name);
	pObject->set(name, *pMember);
	return pObject;
}


[[nodiscard]] inline int errorCode(const Poco::JSON::Object::Ptr& pReply)
	/// The code of an error reply; 0 for a reply that is not an error.
{
	if (pReply == nullptr || !pReply->isObject("error")) return 0;
	return pReply->getObject("error")->getValue<int>("code");
}


[[nodiscard]] inline Poco::JSON::Object::Ptr result(const Poco::JSON::Object::Ptr& pReply)
	/// The result object of a reply, or null.
{
	if (pReply == nullptr || !pReply->isObject("result")) return Poco::JSON::Object::Ptr();
	return pReply->getObject("result");
}


[[nodiscard]] inline int code(Poco::AI::MCP::Response::ErrorCode errorCode)
{
	return static_cast<int>(errorCode);
}


} // namespace MCPTest


#endif // MCPTestHelpers_INCLUDED
