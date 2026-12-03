//
// AnyInstantiations.h
//
// Library: Foundation
// Package: Core
// Module:  AnyInstantiations
//
// Declares the explicit instantiations of the holders of Any in Foundation, so that
// every user of Any.h uses them instead of instantiating its own copy.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AnyInstantiations_INCLUDED
#define Foundation_AnyInstantiations_INCLUDED


#include "Poco/Any.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <string>


namespace Poco {


//
// The value types of the holders of Any that Foundation instantiates:
// POCO_ANY_VALUE_TYPES(F) applies F to each. The declarations need the complete
// value types, hence the includes of DateTime, LocalDateTime, Timestamp and UUID.
//
#define POCO_ANY_VALUE_TYPES(F) \
	F(bool) \
	F(char) \
	F(signed char) \
	F(unsigned char) \
	F(wchar_t) \
	F(char8_t) \
	F(char16_t) \
	F(char32_t) \
	F(short) \
	F(unsigned short) \
	F(int) \
	F(unsigned) \
	F(long) \
	F(unsigned long) \
	F(long long) \
	F(unsigned long long) \
	F(float) \
	F(double) \
	F(long double) \
	F(std::string) \
	F(std::wstring) \
	F(std::u8string) \
	F(std::u16string) \
	F(std::u32string) \
	F(DateTime) \
	F(LocalDateTime) \
	F(Timestamp) \
	F(UUID)


//
// Declares the explicit instantiation of the holder of Any for the given value type,
// which must have a type id.
//
#define POCO_DECLARE_ANY_HOLDER(...) \
	static_assert(Impl::ANY_TYPE_ID<__VA_ARGS__> != Impl::TYPE_ID_OTHER, \
		"the value type of an explicitly instantiated holder must have a type id"); \
	Foundation_DECLARE_INSTANTIATION(Any::Holder<__VA_ARGS__>)


POCO_ANY_VALUE_TYPES(POCO_DECLARE_ANY_HOLDER)


#undef POCO_DECLARE_ANY_HOLDER


} // namespace Poco


#endif // Foundation_AnyInstantiations_INCLUDED
