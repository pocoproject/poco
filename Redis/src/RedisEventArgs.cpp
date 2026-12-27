//
// RedisEventArgs.cpp
//
// Library: Redis
// Package: Redis
// Module:  RedisEventArgs
//
// Implementation of the RedisEventArgs class.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Redis/RedisEventArgs.h"


namespace Poco::Redis {


RedisEventArgs::RedisEventArgs(RedisType::Ptr pMessage):
	_message(pMessage),
	_exception(nullptr)
{
}


RedisEventArgs::RedisEventArgs(Exception* pException):
	_message(),
	_exception(pException != nullptr ? pException->clone() : nullptr)
{
}


RedisEventArgs::~RedisEventArgs()
{
	delete _exception;
}


} // namespace Poco::Redis
