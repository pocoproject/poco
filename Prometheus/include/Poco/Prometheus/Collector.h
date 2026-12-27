//
// Collector.h
//
// Library: Prometheus
// Package: Core
// Module:  Collector
//
// Definition of the Collector class.
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Prometheus_Collector_INCLUDED
#define Prometheus_Collector_INCLUDED


#include "Poco/Prometheus/Prometheus.h"
#include "Poco/Prometheus/Registry.h"
#include <atomic>


namespace Poco::Prometheus {


class Exporter;
class Registry;


class Prometheus_API Collector
	/// This is the base class for all metrics, such as
	/// Counter, Gauge and Histogram.
	///
	/// Collector objects automatically register themselves
	/// with the default Registry (unless a nullptr is passed to the
	/// constructor's pRegistry parameter), and unregister themselves
	/// when they are destroyed. A Collector is registered with
	/// at most one Registry at a time.
	///
	/// A Registry::exportTo() running in another thread can use a
	/// Collector as soon as it is registered. A class derived from
	/// Collector therefore passes nullptr as the Registry to the
	/// constructor of its base class and registers itself with
	/// Registry::registerCollector() in the last statement of its
	/// own constructor, as Counter, Gauge and the other concrete
	/// collector classes of this library do.
	///
	/// A class derived from Collector must call unregister() at the
	/// start of its destructor, before any member that exportTo()
	/// uses is destroyed; otherwise a Registry::exportTo() running
	/// in another thread can use a partially destroyed object.
	/// The Collector destructor calls it as well, but too late for
	/// this.
	///
	/// Both rules apply to every class in the hierarchy, also to a
	/// class derived from Counter, Gauge or another collector class
	/// of this library, whether or not it adds members.
	///
	/// A Registry must not be destroyed while a Collector registered
	/// with it is destroyed or used in another thread.
{
public:
	Collector() = delete;
	Collector(const Collector&) = delete;
	Collector(Collector&&) = delete;
	Collector& operator = (const Collector&) = delete;
	Collector& operator = (Collector&&) = delete;

	[[nodiscard]] const std::string& name() const;
		/// Returns the metric's name.

	virtual void exportTo(Exporter& exporter) const = 0;
		/// Writes the given Metric to the Exporter.

	virtual ~Collector();
		/// Unregisters and destroys the Collector.

protected:
	explicit Collector(const std::string& name);
		/// Creates a Collector with the given name
		/// and registers it with the default Registry.
		///
		/// The name must be a valid metric name and match the regular
		/// expression [a-zA-Z_:][a-zA-Z0-9_:]*.

	Collector(const std::string& name, Registry* pRegistry);
		/// Creates a Collector with the given name
		/// and registers it with the given Registry (if not nullptr).
		///
		/// The name must be a valid metric name and match the regular
		/// expression [a-zA-Z_:][a-zA-Z0-9_:]*.

	void unregister();
		/// Removes the Collector from the Registry it is registered with.
		///
		/// Does nothing if the Collector is not registered with a Registry.

	[[nodiscard]] static const std::string& validateName(const std::string& name);

private:
	const std::string _name;
	std::atomic<Registry*> _pRegistry{nullptr};

	friend class Registry;
};


//
// inlines
//


inline Collector::Collector(const std::string& name):
	_name(validateName(name))
{
	Registry::defaultRegistry().registerCollector(this);
}


inline Collector::Collector(const std::string& name, Registry* pRegistry):
	_name(validateName(name))
{
	if (pRegistry != nullptr) pRegistry->registerCollector(this);
}


inline const std::string& Collector::name() const
{
	return _name;
}


} // namespace Poco::Prometheus


#endif // Prometheus_Collector_INCLUDED
