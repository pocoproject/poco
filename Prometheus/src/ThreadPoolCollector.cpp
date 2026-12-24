//
// ThreadPoolCollector.cpp
//
// Library: Prometheus
// Package: Collectors
// Module:  ThreadPoolCollector
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Prometheus/ThreadPoolCollector.h"
#include "Poco/Ascii.h"
#include "Poco/Timestamp.h"


using namespace std::string_literals;


namespace Poco::Prometheus {


const std::string ThreadPoolCollector::NAME_PREFIX{"poco_threadpool"s};


ThreadPoolCollector::ThreadPoolCollector():
	Collector(NAME_PREFIX, nullptr),
	_threadPoolName("default"s),
	_threadPool(Poco::ThreadPool::defaultPool())
{
	buildMetrics();
	Registry::defaultRegistry().registerCollector(this);
}


ThreadPoolCollector::ThreadPoolCollector(const Poco::ThreadPool& threadPool):
	Collector(collectorName(threadPool.name()), nullptr),
	_threadPoolName(threadPool.name()),
	_threadPool(threadPool)
{
	buildMetrics();
	Registry::defaultRegistry().registerCollector(this);
}


ThreadPoolCollector::ThreadPoolCollector(const std::string& name, const Poco::ThreadPool& threadPool, Registry* pRegistry):
	Collector(collectorName(name), nullptr),
	_threadPoolName(name),
	_threadPool(threadPool)
{
	buildMetrics();
	if (pRegistry != nullptr) pRegistry->registerCollector(this);
}


ThreadPoolCollector::~ThreadPoolCollector()
{
	unregister();
}


void ThreadPoolCollector::exportTo(Exporter& exporter) const
{
	const std::vector<std::string> labelNames{"name"s};
	const std::vector<std::string> labelValues{_threadPoolName};

	for (const auto& p: _metrics)
	{
		exporter.writeHeader(*p);
		exporter.writeSample(*p, labelNames, labelValues, p->value(), Poco::Timestamp(0));
	}
}


void ThreadPoolCollector::buildMetrics()
{
	const Poco::ThreadPool& threadPool = _threadPool;

	_metrics.push_back(std::make_unique<CallbackIntGauge>(
		NAME_PREFIX + "_max_threads"s,
		"Maximum number of threads available in the thread pool (capacity)"s,
		nullptr,
		[&threadPool]()
		{
			return threadPool.capacity();
		}));

	_metrics.push_back(std::make_unique<CallbackIntGauge>(
		NAME_PREFIX + "_used_threads"s,
		"Number of currently used threads"s,
		nullptr,
		[&threadPool]()
		{
			return threadPool.used();
		}));

	_metrics.push_back(std::make_unique<CallbackIntGauge>(
		NAME_PREFIX + "_allocated_threads"s,
		"Number of currently allocated threads"s,
		nullptr,
		[&threadPool]()
		{
			return threadPool.allocated();
		}));
}


std::string ThreadPoolCollector::collectorName(const std::string& threadPoolName)
{
	std::string result(NAME_PREFIX);
	if (!threadPoolName.empty())
	{
		result += '_';
		for (const char c: threadPoolName)
		{
			if (Poco::Ascii::isAlphaNumeric(c) || c == '_')
				result += c;
			else
				result += '_';
		}
	}
	return result;
}


} // namespace Poco::Prometheus
