//
// VarHolderInstantiations.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarHolderInstantiations
//
// Declares the explicit instantiations of the number and time holders in Foundation,
// so that every user of VarHolder.h uses them instead of instantiating its own copy.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarHolderInstantiations_INCLUDED
#define Foundation_VarHolderInstantiations_INCLUDED


#include "Poco/Dynamic/VarHolder.h"


namespace Poco::Dynamic {


//
// The value types of the number holders and of the time holders that Foundation
// instantiates: POCO_VAR_NUMBER_TYPES(F) and POCO_VAR_TIME_TYPES(F) apply F to each.
//
#define POCO_VAR_NUMBER_TYPES(F) \
	F(signed char) \
	F(unsigned char) \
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
	F(long double)

#define POCO_VAR_TIME_TYPES(F) \
	F(DateTime) \
	F(LocalDateTime) \
	F(Timestamp)


//
// Declares the explicit instantiation of the holder of the given value type,
// which must have a type id.
//
#define POCO_DECLARE_VAR_HOLDER(...) \
	static_assert(VarHolder::holderTypeId<VarHolderImpl<__VA_ARGS__>, __VA_ARGS__>() != Poco::Impl::TYPE_ID_OTHER, \
		"the value type of an explicitly instantiated holder must have a type id"); \
	Foundation_DECLARE_INSTANTIATION(VarHolderImpl<__VA_ARGS__>)


//
// Declares the explicit instantiation of the implementation of the time holder
// of the given value type, from which VarHolderImpl of that type inherits.
//
#define POCO_DECLARE_TIME_HOLDER(...) Foundation_DECLARE_INSTANTIATION(Impl::TimeVarHolder<__VA_ARGS__>)


POCO_VAR_NUMBER_TYPES(POCO_DECLARE_VAR_HOLDER)
POCO_VAR_TIME_TYPES(POCO_DECLARE_TIME_HOLDER)


} // namespace Poco::Dynamic


#endif // Foundation_VarHolderInstantiations_INCLUDED
