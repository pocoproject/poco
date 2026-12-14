//
// VarHolderInstantiations.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarHolderInstantiations
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Dynamic/VarHolderInstantiations.h"
#include "Poco/Dynamic/VarInstantiations.h"
#include "Poco/Dynamic/VarIteratorInstantiations.h"
#include "Poco/Dynamic/StructInstantiations.h"
#include "Poco/Dynamic/PairInstantiations.h"


namespace Poco::Dynamic {


//
// Explicit instantiations of the number, sequence, struct and pair holders,
// of the structs, the pairs and the iterators.
//
// They have a file of their own because GCC limits how much a translation unit
// may grow through inlining (--param inline-unit-growth), and these instantiations
// use that limit up. In one file with the holder members of VarHolder.cpp, GCC
// does not inline the small functions that those members call: copying a Var that
// holds a string takes about 20% longer, moving a struct into a Var about 10%.
// For the same reason, a function that must be fast is not defined in this file.
//


#define POCO_DEFINE_VAR_HOLDER(...) Foundation_DEFINE_INSTANTIATION(VarHolderImpl<__VA_ARGS__>)


POCO_VAR_NUMBER_TYPES(POCO_DEFINE_VAR_HOLDER)
POCO_VAR_SEQUENCE_TYPES(POCO_DEFINE_VAR_HOLDER)
POCO_VAR_ITERATOR_TYPES(Foundation_DEFINE_INSTANTIATION)
POCO_VAR_STRUCT_TYPES(Foundation_DEFINE_INSTANTIATION)
POCO_VAR_STRUCT_TYPES(POCO_DEFINE_VAR_HOLDER)
POCO_VAR_PAIR_TYPES(Foundation_DEFINE_INSTANTIATION)
POCO_VAR_PAIR_TYPES(POCO_DEFINE_VAR_HOLDER)


#undef POCO_DEFINE_VAR_HOLDER


} // namespace Poco::Dynamic
