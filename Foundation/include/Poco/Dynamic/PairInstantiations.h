//
// PairInstantiations.h
//
// Library: Foundation
// Package: Dynamic
// Module:  PairInstantiations
//
// Declares the explicit instantiations of the predefined Pair types and their holders
// in Foundation, so that every user of Pair.h uses them instead of instantiating its
// own copy.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_PairInstantiations_INCLUDED
#define Foundation_PairInstantiations_INCLUDED


#include "Poco/Dynamic/Pair.h"
#include <string>


namespace Poco::Dynamic {


//
// The Pair types that Foundation instantiates together with their holders:
// POCO_VAR_PAIR_TYPES(F) applies F to each.
//
#define POCO_VAR_PAIR_TYPES(F) \
	F(Pair<std::string>) \
	F(Pair<int>)


POCO_VAR_PAIR_TYPES(Foundation_DECLARE_INSTANTIATION)
POCO_VAR_PAIR_TYPES(POCO_DECLARE_VAR_HOLDER)


} // namespace Poco::Dynamic


#endif // Foundation_PairInstantiations_INCLUDED
