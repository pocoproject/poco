//
// GuardedBase.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "GuardedBase.h"


GuardedBase::GuardedBase() = default;


GuardedBase::~GuardedBase() = default;


int GuardedBase::baseInt(int i)
{
	return i;
}


void GuardedBase::fireBaseEvent(const std::string& arg)
{
	std::string mutableArg(arg);
	baseEvent(this, mutableArg);
}
