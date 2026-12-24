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
#include "Poco/JSON/Object.h"
#include <chrono>
#include <cstddef>
#include <string>


namespace Poco::AI::MCP {


struct RequestContext;


class AIMCP_API RequestStateSigner
	/// Signs the request state a handler sends with an input_required
	/// result (see InputRequiredException) and checks the state the client
	/// sends back, which the client may have changed, kept too long or
	/// taken from another caller.
	///
	/// A signed state carries a JSON object, its expiry time and an HMAC
	/// (SHA-256) over both, the purpose and the caller's principal
	/// (Identity::principal). The purpose names what the state is for: the
	/// tool, and what else of the request the state depends on. The state is
	/// signed, not encrypted: the client can read it.
	///
	/// A state is valid for every request of its purpose and caller until it
	/// expires, also more than once; a handler that must act on a state only
	/// once tracks the states it took. Callers that no transport signed in
	/// share the empty principal.
	///
	/// Servers behind a load balancer share one key. A signer does not change
	/// after construction: it can be copied, but not assigned, and one serves
	/// all threads.
{
public:
	static constexpr std::size_t KEY_SIZE = 32;
		/// The size of a key generateKey() makes, in bytes.

	static constexpr std::size_t MIN_KEY_SIZE = 16;
		/// The minimum size of a key, in bytes.

	static constexpr std::chrono::seconds DEFAULT_LIFETIME{600};
		/// How long a state is good for by default.

	RequestStateSigner() = delete;

	explicit RequestStateSigner(const std::string& key, std::chrono::milliseconds lifetime = DEFAULT_LIFETIME);
		/// Creates a signer with a secret key and the lifetime of a state,
		/// counted from its signing, a hundred years at most.
		///
		/// Throws Poco::InvalidArgumentException if the key is shorter than
		/// MIN_KEY_SIZE.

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

	const std::string _key;
	const std::chrono::milliseconds _lifetime;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_RequestStateSigner_INCLUDED
