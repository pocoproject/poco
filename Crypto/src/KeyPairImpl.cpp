//
// KeyPairImpl.cpp
//
//
// Library: Crypto
// Package: CryptoCore
// Module:  KeyPairImpl
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/KeyPairImpl.h"


namespace Poco::Crypto {


KeyPairImpl::KeyPairImpl(const std::string& name, Type type):
	_name(name),
	_type(type)
{
}


KeyPairImpl::~KeyPairImpl() = default;


} // namespace Poco::Crypto
