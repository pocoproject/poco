//
// CertificateHandlerFactory.h
//
// Library: NetSSL_Win
// Package: SSLCore
// Module:  CertificateHandlerFactory
//
// Definition of the CertificateHandlerFactory class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_CertificateHandlerFactory_INCLUDED
#define NetSSL_CertificateHandlerFactory_INCLUDED


#include "Poco/Net/NetSSL.h"
#include <concepts>


namespace Poco::Net {


class InvalidCertificateHandler;


class NetSSL_Win_API CertificateHandlerFactory
	/// A CertificateHandlerFactory is responsible for creating InvalidCertificateHandlers.
	///
	/// A factory is registered at the CertificateHandlerFactoryMgr of the SSLManager
	/// (see the documentation of InvalidCertificateHandler for an example).
{
public:
	CertificateHandlerFactory();
		/// Creates the CertificateHandlerFactory.

	virtual ~CertificateHandlerFactory();
		/// Destroys the CertificateHandlerFactory.

	[[nodiscard]] virtual InvalidCertificateHandler* create(bool server) const = 0;
		/// Creates a new InvalidCertificateHandler. Set server to true if the certificate handler is used on the server side.
};


class NetSSL_Win_API CertificateHandlerFactoryRegistrar
	/// Registers a CertificateHandlerFactory at the CertificateHandlerFactoryMgr of the SSLManager
	/// when it is constructed.
{
public:
	CertificateHandlerFactoryRegistrar(const std::string& name, CertificateHandlerFactory* pFactory);
		/// Registers the CertificateHandlerFactory with the given name at the factory manager.

	virtual ~CertificateHandlerFactoryRegistrar();
		/// Destroys the CertificateHandlerFactoryRegistrar.
};


template <class T>
class CertificateHandlerFactoryImpl: public Poco::Net::CertificateHandlerFactory
{
public:
	CertificateHandlerFactoryImpl() = default;

	~CertificateHandlerFactoryImpl() override = default;

	[[nodiscard]] InvalidCertificateHandler* create(bool server) const override
	{
		static_assert(std::derived_from<T, InvalidCertificateHandler>,
			"CertificateHandlerFactoryImpl requires a class that derives publicly from InvalidCertificateHandler");
		return new T(server);
	}
};


} // namespace Poco::Net


#endif // NetSSL_CertificateHandlerFactory_INCLUDED
