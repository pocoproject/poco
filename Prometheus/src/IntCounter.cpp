//
// IntCounter.cpp
//
// Library: Prometheus
// Package: Core
// Module:  IntCounter
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Prometheus/IntCounter.h"
#include "Poco/Prometheus/Exporter.h"
#include "Poco/Timestamp.h"
#include <vector>


namespace Poco::Prometheus {


IntCounter::~IntCounter()
{
	unregister();
}


void IntCounter::exportTo(Exporter& exporter) const
{
	const std::vector<std::string> EMPTY_VEC;

	exporter.writeHeader(*this);
	exporter.writeSample(*this, EMPTY_VEC, EMPTY_VEC, _value, Poco::Timestamp(0));
}


} // namespace Poco::Prometheus
