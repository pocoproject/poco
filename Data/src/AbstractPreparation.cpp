//
// AbstractPreparation.cpp
//
// Library: Data
// Package: DataCore
// Module:  AbstractPreparation
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/AbstractPreparation.h"


namespace Poco::Data {


AbstractPreparation::AbstractPreparation(PreparatorPtr pPreparator):
	_pPreparator(pPreparator)
{
	poco_assert_dbg (_pPreparator != nullptr);
}


AbstractPreparation::~AbstractPreparation() = default;


} // namespace Poco::Data
