//
// VarTestSupport.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarTestSupport
//
// Types and functions that several test cases of Poco::Dynamic::Var use.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarTestSupport_INCLUDED
#define VarTestSupport_INCLUDED


#include "Poco/Dynamic/Var.h"


namespace VarTestSupport {


class ConvertsToVar
{
public:
	operator Poco::Dynamic::Var () const
	{
		return Poco::Dynamic::Var(7);
	}
};


class Dummy
{
public:
	Dummy(): _val(0)
	{
	}

	Dummy(int val): _val(val)
	{
	}

	operator int () const
	{
		return _val;
	}

	bool operator == (int i) const
	{
		return i == _val;
	}

	friend bool operator == (const Dummy &d1, const Dummy &d2)
	{
		return d1._val == d2._val;
	}

private:
	int _val;
};


enum class Number: int
{
	MINUS_ONE = -1,
	SMALL = 32,
	BIG = 300,
	INEXACT_IN_FLOAT = 16777217
};


template <typename E, typename F>
[[nodiscard]] bool throws(F function)
	/// Returns true if function throws an E.
{
	try
	{
		function();
	}
	catch (E&)
	{
		return true;
	}
	return false;
}


} // namespace VarTestSupport


#endif // VarTestSupport_INCLUDED
