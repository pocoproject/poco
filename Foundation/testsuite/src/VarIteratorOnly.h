//
// VarIteratorOnly.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIteratorOnly
//
// Declaration of a function defined in a translation unit that includes
// only Poco/Dynamic/VarIterator.h.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarIteratorOnly_INCLUDED
#define VarIteratorOnly_INCLUDED


namespace Poco::Dynamic {


class Var;


} // namespace Poco::Dynamic


int sumByIterator(const Poco::Dynamic::Var& var);
	/// Returns the sum of the elements of var, visited with its iterators.


#endif // VarIteratorOnly_INCLUDED
