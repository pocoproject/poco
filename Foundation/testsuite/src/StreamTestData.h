//
// StreamTestData.h
//
// Test data for the stream tests.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamTestData_INCLUDED
#define StreamTestData_INCLUDED


#include <cstddef>
#include <string>


[[nodiscard]] inline std::string makeData(std::size_t size)
	/// Returns size bytes of printable test data.
{
	std::string data;
	for (std::size_t i = 0; i < size; ++i)
	{
		data += static_cast<char>('a' + i % ('z' - 'a' + 1));
	}
	return data;
}


#endif // StreamTestData_INCLUDED
