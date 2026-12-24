//
// Session.h
//
// Library: NetSSL_OpenSSL
// Package: SSLCore
// Module:  Session
//
// Definition of the Session class.
//
// Copyright (c) 2010, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_Session_INCLUDED
#define NetSSL_Session_INCLUDED


#include "Poco/Net/NetSSL.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <openssl/ssl.h>


namespace Poco::Net {


class NetSSL_API Session: public Poco::RefCountedObject
	/// This class encapsulates a SSL session object
	/// used with session caching on the client side.
	///
	/// For session caching to work, a client must
	/// save the session object from an existing connection,
	/// if it wants to reuse it with a future connection.
{
public:
	using Ptr = Poco::AutoPtr<Session>;

	[[nodiscard]] SSL_SESSION* sslSession() const;
		/// Returns the stored OpenSSL SSL_SESSION object.

	[[nodiscard]] bool isResumable() const;
		/// Returns true if the session is resumable.

protected:
	explicit Session(SSL_SESSION* pSession);
		/// Creates a new Session object, using the given
		/// SSL_SESSION object.
		///
		/// The SSL_SESSION's reference count is not changed.

	~Session() override;
		/// Destroys the Session.
		///
		/// Calls SSL_SESSION_free() on the stored
		/// SSL_SESSION object.

private:
	Session();

	SSL_SESSION* _pSession;

	friend class SecureSocketImpl;
};


//
// inlines
//
inline SSL_SESSION* Session::sslSession() const
{
	return _pSession;
}


} // namespace Poco::Net


#endif // NetSSL_Session_INCLUDED
