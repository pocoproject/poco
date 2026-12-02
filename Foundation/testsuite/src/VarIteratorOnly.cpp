//
// VarIteratorOnly.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarIteratorOnly
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarIteratorOnly.h"
#include "Poco/Dynamic/VarIterator.h"


int sumByIterator(const Poco::Dynamic::Var& var)
{
	int sum = 0;
	for (auto it = var.begin(); it != var.end(); ++it)
	{
		sum += it->convert<int>();
	}
	return sum;
}
