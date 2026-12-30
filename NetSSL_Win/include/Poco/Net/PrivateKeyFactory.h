//
// PrivateKeyFactory.h
//
// Library: NetSSL_Win
// Package: SSLCore
// Module:  PrivateKeyFactory
//
// Definition of the PrivateKeyFactory class.
//
// Copyright (c) 2006-214, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_PrivateKeyFactory_INCLUDED
#define NetSSL_PrivateKeyFactory_INCLUDED


#include "Poco/Net/NetSSL.h"
#include <concepts>


namespace Poco::Net {


class PrivateKeyPassphraseHandler;


class NetSSL_Win_API PrivateKeyFactory
	/// A PrivateKeyFactory is responsible for creating PrivateKeyPassphraseHandlers.
	///
	/// A factory is registered at the PrivateKeyFactoryMgr of the SSLManager
	/// (see the documentation of PrivateKeyPassphraseHandler for an example).
{
public:
	PrivateKeyFactory();
		/// Creates the PrivateKeyFactory.

	virtual ~PrivateKeyFactory();
		/// Destroys the PrivateKeyFactory.

	[[nodiscard]] virtual PrivateKeyPassphraseHandler* create(bool onServer) const = 0;
		/// Creates a new PrivateKeyPassphraseHandler
};


class NetSSL_Win_API PrivateKeyFactoryRegistrar
	/// Registers a PrivateKeyFactory at the PrivateKeyFactoryMgr of the SSLManager
	/// when it is constructed.

{
public:
	PrivateKeyFactoryRegistrar(const std::string& name, PrivateKeyFactory* pFactory);
		/// Registers the PrivateKeyFactory with the given name at the factory manager.

	virtual ~PrivateKeyFactoryRegistrar();
		/// Destroys the PrivateKeyFactoryRegistrar.
};


template <class T>
class PrivateKeyFactoryImpl: public Poco::Net::PrivateKeyFactory
{
public:
	PrivateKeyFactoryImpl() = default;

	~PrivateKeyFactoryImpl() override = default;

	[[nodiscard]] PrivateKeyPassphraseHandler* create(bool server) const override
	{
		static_assert(std::derived_from<T, PrivateKeyPassphraseHandler>,
			"PrivateKeyFactoryImpl requires a class that derives publicly from PrivateKeyPassphraseHandler");
		return new T(server);
	}
};


} // namespace Poco::Net


#endif // NetSSL_PrivateKeyFactory_INCLUDED
