//
// Any.cpp
//
// Library: Foundation
// Package: Core
// Module:  Any
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Any.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <string>
#include <typeinfo>


namespace Poco {


#define POCO_DEFINE_ANY_HOLDER(...) Foundation_DEFINE_INSTANTIATION(Any::Holder<__VA_ARGS__>)
POCO_ANY_VALUE_TYPES(POCO_DEFINE_ANY_HOLDER)
#undef POCO_DEFINE_ANY_HOLDER


namespace Impl {


void throwAnyCastError(const char* function, const std::type_info* pHeld, const std::type_info& requested)
{
	std::string message = std::string(function) + ": Failed to convert between Any types ";
	if (pHeld != nullptr)
		message += "(" + Poco::demangle(pHeld->name()) + " => " + Poco::demangle(requested.name()) + ")";
	throw BadCastException(message);
}


} // namespace Impl


} // namespace Poco
