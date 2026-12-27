//
// Throws.h
//
// Definition of the throws() test helper.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Throws_INCLUDED
#define Throws_INCLUDED


template <typename E, typename F>
[[nodiscard]] bool throws(F function)
	/// Returns true if function throws an E.
{
	try
	{
		function();
	}
	catch (const E&)
	{
		return true;
	}
	return false;
}


#endif // Throws_INCLUDED
