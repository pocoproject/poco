//
// StructInstantiations.h
//
// Library: Foundation
// Package: Dynamic
// Module:  StructInstantiations
//
// Declares the explicit instantiations of the predefined Struct types and their holders
// in Foundation, so that every user of Struct.h uses them instead of instantiating its
// own copy.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_StructInstantiations_INCLUDED
#define Foundation_StructInstantiations_INCLUDED


#include "Poco/Dynamic/Struct.h"
#include "Poco/OrderedMap.h"
#include "Poco/OrderedSet.h"
#include <functional>
#include <string>


namespace Poco::Dynamic {


//
// The Struct types that Foundation instantiates together with their holders:
// POCO_VAR_STRUCT_TYPES(F) applies F to each.
//
#define POCO_VAR_STRUCT_TYPES(F) \
	F(Struct<std::string>) \
	F(Struct<int>) \
	F(Struct<std::string, Poco::OrderedMap<std::string, Var, TransparentStringHash, std::equal_to<>>, Poco::OrderedSet<std::string>>) \
	F(Struct<int, OrderedMap<int, Var>, OrderedSet<int>>)


POCO_VAR_STRUCT_TYPES(Foundation_DECLARE_INSTANTIATION)
POCO_DECLARE_VAR_HOLDER(Struct<std::string>)
POCO_DECLARE_VAR_HOLDER(Struct<int>)
// The holders of the ordered structs have no type id: Var recognizes them by type().
Foundation_DECLARE_INSTANTIATION(VarHolderImpl<Poco::OrderedDynamicStruct>)
Foundation_DECLARE_INSTANTIATION(VarHolderImpl<Struct<int, OrderedMap<int, Var>, OrderedSet<int>>>)


} // namespace Poco::Dynamic


#endif // Foundation_StructInstantiations_INCLUDED
