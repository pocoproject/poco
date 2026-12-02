//
// VarIteratorInstantiations.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIteratorInstantiations
//
// Declares the explicit instantiations of VarIterator and ConstVarIterator in Foundation,
// so that every user of VarIterator.h uses them instead of instantiating its own copy.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_VarIteratorInstantiations_INCLUDED
#define Foundation_VarIteratorInstantiations_INCLUDED


#include "Poco/Dynamic/VarIterator.h"


namespace Poco::Dynamic {


//
// The iterator types that Foundation instantiates: POCO_VAR_ITERATOR_TYPES(F) applies F to each.
//
#define POCO_VAR_ITERATOR_TYPES(F) \
	F(BasicVarIterator<Var>) \
	F(BasicVarIterator<const Var>)


POCO_VAR_ITERATOR_TYPES(Foundation_DECLARE_INSTANTIATION)


} // namespace Poco::Dynamic


#endif // Foundation_VarIteratorInstantiations_INCLUDED
