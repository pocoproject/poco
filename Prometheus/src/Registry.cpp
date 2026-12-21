//
// Registry.cpp
//
// Library: Prometheus
// Package: Core
// Module:  Registry
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Prometheus/Registry.h"
#include "Poco/Prometheus/Collector.h"
#include "Poco/Prometheus/Exporter.h"
#include "Poco/Prometheus/Metric.h"
#include "Poco/Exception.h"
#include "Poco/Bugcheck.h"
#include <map>
#include <memory>
#include <variant>
#include <vector>


using namespace std::string_literals;


namespace Poco::Prometheus {


namespace {


class ExportedMetric: public Metric
	/// A copy of the name, type and help text of a metric written to a
	/// GroupingExporter. The metric itself may be gone when the samples are
	/// written to the target exporter, as a Histogram writes its samples
	/// through temporary Gauge objects.
{
public:
	explicit ExportedMetric(const Metric& metric):
		Metric(metric.type(), metric.name(), nullptr)
	{
		setHelp(metric.help());
	}

	~ExportedMetric() override
	{
		unregister();
	}

	void exportTo(Exporter&) const override
	{
	}
};


class GroupingExporter: public Exporter
	/// Collects the headers and samples written by all collectors of a
	/// Registry, and writes them to the target exporter grouped by metric
	/// name: one header for each metric name, followed by all its samples.
	/// Several collectors may export the same metric, for example one
	/// ThreadPoolCollector for each thread pool, and the text exposition
	/// format allows only one group of lines for each metric.
{
public:
	explicit GroupingExporter(Exporter& target):
		_target(target)
	{
	}

	void writeHeader(const Metric& metric) override
	{
		_pFamily = &family(metric.name());
		if (!_pFamily->pHeader)
		{
			_pFamily->pHeader = std::make_unique<ExportedMetric>(metric);
		}
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, float value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, double value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, Poco::UInt32 value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, Poco::Int32 value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, Poco::UInt64 value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, Poco::Int64 value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void writeSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, const std::string& value, const Poco::Timestamp& timestamp) override
	{
		addSample(metric, labelNames, labelValues, value, timestamp);
	}

	void flush()
		/// Writes the collected headers and samples to the target exporter.
	{
		for (const auto& pFamily: _families)
		{
			if (pFamily->pHeader)
			{
				_target.writeHeader(*pFamily->pHeader);
			}
			for (const auto& sample: pFamily->samples)
			{
				std::visit(
					[this, &sample](const auto& value)
					{
						_target.writeSample(*sample.pMetric, sample.labelNames, sample.labelValues, value, sample.timestamp);
					},
					sample.value);
			}
		}
	}

private:
	using Value = std::variant<float, double, Poco::UInt32, Poco::Int32, Poco::UInt64, Poco::Int64, std::string>;

	struct Sample
	{
		const ExportedMetric* pMetric;
		std::vector<std::string> labelNames;
		std::vector<std::string> labelValues;
		Value value;
		Poco::Timestamp timestamp;
	};

	struct Family
	{
		std::unique_ptr<ExportedMetric> pHeader;
		std::map<std::string, std::unique_ptr<ExportedMetric>> metrics;
		std::vector<Sample> samples;
	};

	Family& family(const std::string& name)
	{
		auto& pFamily = _familyIndex[name];
		if (pFamily == nullptr)
		{
			_families.push_back(std::make_unique<Family>());
			pFamily = _families.back().get();
		}
		return *pFamily;
	}

	template <typename T>
	void addSample(const Metric& metric, const std::vector<std::string>& labelNames, const std::vector<std::string>& labelValues, T value, const Poco::Timestamp& timestamp)
	{
		if (_pFamily == nullptr)
		{
			_pFamily = &family(metric.name());
		}
		auto& pMetric = _pFamily->metrics[metric.name()];
		if (!pMetric)
		{
			pMetric = std::make_unique<ExportedMetric>(metric);
		}
		_pFamily->samples.push_back(Sample{pMetric.get(), labelNames, labelValues, Value(std::move(value)), timestamp});
	}

	Exporter& _target;
	std::vector<std::unique_ptr<Family>> _families;
	std::map<std::string, Family*> _familyIndex;
	Family* _pFamily = nullptr;
};


} // namespace


Registry::Registry() = default;


Registry::~Registry()
{
	try
	{
		clear();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void Registry::registerCollector(Collector* pCollector)
{
	poco_check_ptr (pCollector);

	Poco::FastMutex::ScopedLock lock(_mutex);

	const auto it = _collectors.find(pCollector->name());
	if (it == _collectors.end())
	{
		Registry* pRegistry = nullptr;
		if (!pCollector->_pRegistry.compare_exchange_strong(pRegistry, this))
			throw Poco::ExistsException("collector registered with another registry"s, pCollector->name());

		try
		{
			// CodeQL [cpp/local-address-stored]: collector lifetime managed by caller
			_collectors[pCollector->name()] = pCollector;
		}
		catch (...)
		{
			pCollector->_pRegistry = nullptr;
			throw;
		}
	}
	else
	{
		throw Poco::ExistsException("collector"s, pCollector->name());
	}
}


void Registry::unregisterCollector(Collector* pCollector)
{
	poco_check_ptr (pCollector);

	Poco::FastMutex::ScopedLock lock(_mutex);

	const auto it = _collectors.find(pCollector->name());
	if (it != _collectors.end() && it->second == pCollector)
	{
		pCollector->_pRegistry = nullptr;
		_collectors.erase(it);
	}
}


void Registry::unregisterCollector(const std::string& collectorName)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	const auto it = _collectors.find(collectorName);
	if (it != _collectors.end())
	{
		it->second->_pRegistry = nullptr;
		_collectors.erase(it);
	}
}


Collector* Registry::findCollector(const std::string& collectorName) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	const auto it = _collectors.find(collectorName);
	if (it != _collectors.end())
		return it->second;
	else
		return nullptr;
}


void Registry::clear()
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	for (const auto& p: _collectors)
	{
		p.second->_pRegistry = nullptr;
	}
	_collectors.clear();
}


void Registry::exportTo(Exporter& exporter) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	GroupingExporter groupingExporter(exporter);
	for (const auto& p: _collectors)
	{
		p.second->exportTo(groupingExporter);
	}
	groupingExporter.flush();
}


Registry& Registry::defaultRegistry()
{
	static Registry r;
	return r;
}


} // namespace Poco::Prometheus
