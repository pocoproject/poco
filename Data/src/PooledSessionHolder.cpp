//
// PooledSessionHolder.cpp
//
// Library: Data
// Package: SessionPooling
// Module:  PooledSessionHolder
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/PooledSessionHolder.h"


namespace Poco::Data {


PooledSessionHolder::PooledSessionHolder(SessionPool& owner, SessionImpl* pSessionImpl):
	_owner(owner),
	_pImpl(pSessionImpl, true)
{
	poco_check_ptr (pSessionImpl);

	_autoCommit = pSessionImpl->isAutocommit();
}


PooledSessionHolder::~PooledSessionHolder() = default;


} // namespace Poco::Data
