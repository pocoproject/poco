//
// RequestStateSigner.h
//
// Library: AI/MCP
// Package: Core
// Module:  RequestStateSigner
//
// Definition of the RequestStateSigner class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_RequestStateSigner_INCLUDED
#define AIMCP_RequestStateSigner_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/Object.h"
#include "Poco/Timespan.h"
#include <cstddef>
#include <string>


namespace Poco::AI::MCP {


class AIMCP_API RequestStateSigner
	/// Signs the request state a handler sends with an input_required
	/// result (see InputRequiredException), and checks the state the client
	/// sends back. The state passes through the client, which may have
	/// changed it, kept it for too long, or taken it from another request
	/// or another caller: a handler whose decisions depend on its state
	/// signs it.
	///
	/// A signed state carries a JSON object, the time it expires at, and an
	/// HMAC (SHA-256) with the key of the signer over both, the purpose the
	/// handler names and the principal of the caller (Identity::principal).
	/// The purpose ties a state to what it was made for: the name of the
	/// tool, and what else of the request the state depends on.
	///
	/// The state is signed, not encrypted: the client can read it.
	///
	/// Servers that answer the requests of one client in turn, behind a load
	/// balancer, share one key. A signer has no state of its own after its
	/// construction: one serves the requests of all threads.
{
public:
	static constexpr std::size_t KEY_SIZE = 32;
		/// The size of a key generateKey() makes, in bytes.

	static constexpr int DEFAULT_LIFETIME_SECONDS = 600;
		/// How long a state is good for by default, in seconds.

	explicit RequestStateSigner(const std::string& key, const Poco::Timespan& lifetime = Poco::Timespan(DEFAULT_LIFETIME_SECONDS, 0));
		/// Creates a signer with a key, the bytes of a secret, and the time
		/// a state is good for, counted from its signing.
		///
		/// Throws Poco::InvalidArgumentException if the key is empty.

	~RequestStateSigner();
		/// Destroys the signer.

	[[nodiscard]] std::string sign(const Poco::JSON::Object::Ptr& state, const std::string& purpose, const RequestContext& context) const;
		/// Returns the request state for a JSON object, signed for the
		/// purpose and the caller of the request.
		///
		/// Throws Poco::InvalidArgumentException if state is null.

	[[nodiscard]] Poco::JSON::Object::Ptr verify(const std::string& requestState, const std::string& purpose, const RequestContext& context) const;
		/// Returns the JSON object of a request state this signer, or one
		/// with its key, signed for the purpose and the caller of the
		/// request; null for an empty request state, which a request of the
		/// first round carries.
		///
		/// Throws RequestRefusedException with code INVALID_PARAMS, which
		/// refuses the request, for a state that was changed, has expired,
		/// or was signed with another key, for another purpose or for
		/// another caller.

	[[nodiscard]] static std::string generateKey();
		/// Returns a new random key of KEY_SIZE bytes, from the random
		/// source of the system.
		///
		/// Throws Poco::SystemException if the system has no such source, or
		/// it fails.

private:
	[[nodiscard]] std::string signature(const std::string& payload, const std::string& purpose, const RequestContext& context) const;

	std::string _key;
	Poco::Timespan _lifetime;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_RequestStateSigner_INCLUDED
