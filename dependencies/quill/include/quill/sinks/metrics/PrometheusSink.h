/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/Metric.h" // IWYU pragma: export
#include "quill/core/QuillError.h"
#include "quill/core/Spinlock.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/MetricRecord.h"
#include "quill/sinks/Sink.h" // IWYU pragma: export

#include <prometheus/check_names.h>
#include <prometheus/collectable.h>
#include <prometheus/counter.h>
#include <prometheus/exposer.h>
#include <prometheus/family.h>
#include <prometheus/gauge.h>
#include <prometheus/histogram.h>
#include <prometheus/labels.h>
#include <prometheus/metric_type.h>
#include <prometheus/registry.h>
#include <prometheus/summary.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @brief Optional sink that forwards Quill metric samples to a prometheus-cpp registry.
 *
 * Only translation units including this header require prometheus-cpp headers and linking against
 * `prometheus-cpp::core` and `prometheus-cpp::pull`. Quill itself does not depend on
 * prometheus-cpp.
 */
class PrometheusSink final : public Sink
{
public:
  using Registry = prometheus::Registry;
  using Exposer = prometheus::Exposer;
  using Labels = prometheus::Labels;
  using HistogramBuckets = std::vector<double>;

  /**
   * Returns `count` linearly-spaced bucket boundaries starting at `start` with step `width`.
   *
   * Example: linear_buckets(0.0, 5.0, 5) -> {0, 5, 10, 15, 20}
   *
   * `start` may be negative. `width` must be > 0 so the sequence is strictly increasing, as
   * Prometheus requires. Both must be finite.
   */
  QUILL_NODISCARD static HistogramBuckets linear_buckets(double start, double width, size_t count)
  {
    if (!std::isfinite(start) || !std::isfinite(width) || !(width > 0.0))
    {
      QUILL_THROW(QuillError{
        "PrometheusSink::linear_buckets() requires a finite start and a finite width > 0"});
    }

    HistogramBuckets buckets;
    buckets.reserve(count);

    for (size_t idx = 0; idx < count; ++idx)
    {
      buckets.push_back(start + (static_cast<double>(idx) * width));
    }

    return buckets;
  }

  /**
   * Returns `count` exponentially-spaced bucket boundaries: `start, start*factor, start*factor^2, ...`.
   *
   * Example: exponential_buckets(1.0, 2.0, 5) -> {1, 2, 4, 8, 16}
   * Example: exponential_buckets(0.001, 10.0, 4) -> {0.001, 0.01, 0.1, 1}
   *
   * Use this for quantities that span several orders of magnitude (latencies, sizes). `start` must
   * be > 0 and `factor` must be > 1 so the sequence is strictly increasing, as Prometheus requires.
   * Both must be finite.
   */
  QUILL_NODISCARD static HistogramBuckets exponential_buckets(double start, double factor, size_t count)
  {
    if (!std::isfinite(start) || !(start > 0.0))
    {
      QUILL_THROW(QuillError{"PrometheusSink::exponential_buckets() requires a finite start > 0"});
    }

    if (!std::isfinite(factor) || !(factor > 1.0))
    {
      QUILL_THROW(QuillError{"PrometheusSink::exponential_buckets() requires a finite factor > 1"});
    }

    HistogramBuckets buckets;
    buckets.reserve(count);

    double value = start;

    for (size_t idx = 0; idx < count; ++idx)
    {
      buckets.push_back(value);
      value *= factor;
    }

    return buckets;
  }

  struct ExposerConfiguration
  {
    std::string bind_address{"127.0.0.1:8080"};
    size_t num_threads{1};
    std::vector<std::string> server_options;
    std::string uri{"/metrics"};
    CivetCallbacks const* callbacks{nullptr};
  };

  /**
   * A single quantile target for a summary metric.
   *
   * `quantile` is the target rank from 0 to 1; for example, 0.5 is the median and 0.99 is p99.
   * `error` is the allowed absolute error around that rank used by the CKMS streaming algorithm:
   * smaller `error` produces more accurate quantiles but uses more memory and CPU.
   *
   * Common defaults: `{0.5, 0.05}`, `{0.9, 0.01}`, `{0.99, 0.001}` — these mirror what
   * prometheus-cpp and the official Prometheus client libraries suggest, and match the typical
   * cost/accuracy trade-off (looser error at the median, tighter at the tails).
   */
  struct SummaryQuantile
  {
    double quantile;
    double error;
  };

  using SummaryQuantiles = std::vector<SummaryQuantile>;

  /**
   * Controls how a gauge applies the sample value it receives.
   *
   * - `Set`: replace the gauge with the sample value (the value is the current reading).
   * - `Add`: increment the gauge by the sample value (the value is a delta; pass a negative
   *   sample to subtract).
   * - `Sub`: decrement the gauge by the sample value (the value is a positive magnitude
   *   to remove; equivalent to `Add` with a negated sample).
   */
  enum class GaugeUpdateMode
  {
    Add,
    Set,
    Sub
  };

  explicit PrometheusSink(Registry::InsertBehavior insert_behavior = Registry::InsertBehavior::Merge)
    : _registry(insert_behavior), _insert_behavior(insert_behavior)
  {
  }

  explicit PrometheusSink(ExposerConfiguration const& exposer_config,
                          Registry::InsertBehavior insert_behavior = Registry::InsertBehavior::Merge)
    : _registry(insert_behavior), _insert_behavior(insert_behavior)
  {
    // The exposer owns URI matching. Quill only requires a non-empty route.
    if (exposer_config.uri.empty())
    {
      QUILL_THROW(QuillError{"Prometheus exposer uri must not be empty"});
    }

    if (!exposer_config.server_options.empty())
    {
      _exposer = std::make_unique<Exposer>(exposer_config.server_options, exposer_config.callbacks);
    }
    else
    {
      if (exposer_config.bind_address.empty())
      {
        QUILL_THROW(QuillError{"Prometheus exposer bind_address must not be empty"});
      }

      _exposer = std::make_unique<Exposer>(exposer_config.bind_address, exposer_config.num_threads,
                                           exposer_config.callbacks);
    }

    if (std::optional<std::string> endpoint_bind_address = _resolve_scrape_bind_address(exposer_config))
    {
      if (_bind_address_uses_ephemeral_port(*endpoint_bind_address))
      {
        std::vector<int> const listening_ports = _exposer->GetListeningPorts();

        if (!listening_ports.empty() && listening_ports.front() > 0)
        {
          _replace_bind_address_port(*endpoint_bind_address, listening_ports.front());
        }
      }

      _exposer_scrape_endpoint = std::string{"http://"} + *endpoint_bind_address + exposer_config.uri;
    }

    _exposer->RegisterCollectable(_registry_collectable, exposer_config.uri);
  }

  QUILL_NODISCARD Registry& registry() noexcept { return _registry; }

  QUILL_NODISCARD Registry const& registry() const noexcept { return _registry; }

  QUILL_NODISCARD Exposer* exposer() noexcept { return _exposer.get(); }

  QUILL_NODISCARD Exposer const* exposer() const noexcept { return _exposer.get(); }

  QUILL_NODISCARD std::string const& exposer_scrape_endpoint() const noexcept
  {
    return _exposer_scrape_endpoint;
  }

  QUILL_NODISCARD std::vector<int> exposer_listening_ports() const
  {
    if (_exposer == nullptr)
    {
      return {};
    }

    return _exposer->GetListeningPorts();
  }

  QUILL_NODISCARD bool has_metric(std::string const& metric_key) const
  {
    detail::LockGuard const lock{_spinlock};
    return _metric_keys.find(metric_key) != _metric_keys.end();
  }

  void register_counter(MetricMetadata const* metric_metadata, std::string help, Labels constant_labels = {})
  {
    _register_metric<counter_family_t>(
      metric_metadata, prometheus::MetricType::Counter, std::move(help), std::move(constant_labels),
      [](counter_family_t* family, Labels const& metric_labels, FamilyKey const& family_key)
      { return RegisteredCounter{family_key, &family->Add(metric_labels)}; });
  }

  void register_gauge(MetricMetadata const* metric_metadata, std::string help,
                      GaugeUpdateMode update_mode = GaugeUpdateMode::Set, Labels constant_labels = {})
  {
    _register_metric<gauge_family_t>(
      metric_metadata, prometheus::MetricType::Gauge, std::move(help), std::move(constant_labels),
      [update_mode](gauge_family_t* family, Labels const& metric_labels, FamilyKey const& family_key)
      { return RegisteredGauge{family_key, &family->Add(metric_labels), update_mode}; });
  }

  void register_histogram(MetricMetadata const* metric_metadata, std::string help,
                          HistogramBuckets bucket_boundaries, Labels constant_labels = {})
  {
    // Reject invalid buckets before any family exists. A family this call created would keep its
    // help text after the failure, and one that already existed may belong to the application
    _validate_histogram_buckets(bucket_boundaries);

    _register_metric<histogram_family_t>(
      metric_metadata, prometheus::MetricType::Histogram, std::move(help), std::move(constant_labels),
      [buckets = std::move(bucket_boundaries)](
        histogram_family_t* family, Labels const& metric_labels, FamilyKey const& family_key)
      { return RegisteredHistogram{family_key, &family->Add(metric_labels, buckets)}; });
  }

  void register_summary(MetricMetadata const* metric_metadata, std::string help, SummaryQuantiles quantiles,
                        std::chrono::milliseconds max_age = std::chrono::seconds{60},
                        int age_buckets = 5, Labels constant_labels = {})
  {
    _validate_summary_window(max_age, age_buckets);

    _register_metric<summary_family_t>(
      metric_metadata, prometheus::MetricType::Summary, std::move(help), std::move(constant_labels),
      [quantiles = _to_prometheus_quantiles(quantiles), max_age, age_buckets](
        summary_family_t* family, Labels const& metric_labels, FamilyKey const& family_key)
      {
        return RegisteredSummary{family_key, &family->Add(metric_labels, quantiles, max_age, age_buckets)};
      });
  }

  /** Registers a family whose label combinations can be published through either metric API. */
  void register_counter_family(std::string const& metric_name, std::string help, Labels constant_labels = {})
  {
    _register_metric_family<counter_family_t>(
      metric_name, prometheus::MetricType::Counter, std::move(help), std::move(constant_labels),
      [](counter_family_t* family, Labels const& labels, FamilyKey const& key)
      { return RegisteredCounter{key, &family->Add(labels)}; });
  }

  /**
   * Registers a gauge family, applying update_mode to the runtime label combinations published
   * later. Only the first family registration of a name sets it, see register_histogram_family()
   */
  void register_gauge_family(std::string const& metric_name, std::string help,
                             GaugeUpdateMode update_mode = GaugeUpdateMode::Set, Labels constant_labels = {})
  {
    _register_metric_family<gauge_family_t>(
      metric_name, prometheus::MetricType::Gauge, std::move(help), std::move(constant_labels),
      [update_mode](gauge_family_t* family, Labels const& labels, FamilyKey const& key)
      { return RegisteredGauge{key, &family->Add(labels), update_mode}; });
  }

  /**
   * Registers a histogram family, reusing the bucket boundaries for the runtime series published
   * later. Only the first family registration of a name sets them, also after a metric of that
   * name was registered by pointer. The series that exist keep their settings
   */
  void register_histogram_family(std::string const& metric_name, std::string help,
                                 HistogramBuckets bucket_boundaries, Labels constant_labels = {})
  {
    // The runtime series of the family can be created with these buckets on any publish, so
    // reject invalid ones now
    _validate_histogram_buckets(bucket_boundaries);

    _register_metric_family<histogram_family_t>(
      metric_name, prometheus::MetricType::Histogram, std::move(help), std::move(constant_labels),
      [buckets = std::move(bucket_boundaries)](histogram_family_t* family, Labels const& labels, FamilyKey const& key)
      { return RegisteredHistogram{key, &family->Add(labels, buckets)}; });
  }

  /**
   * Registers a summary family, reusing its quantile and age settings for the runtime series
   * published later. Only the first family registration of a name sets them, see
   * register_histogram_family()
   */
  void register_summary_family(std::string const& metric_name, std::string help, SummaryQuantiles quantiles,
                               std::chrono::milliseconds max_age = std::chrono::seconds{60},
                               int age_buckets = 5, Labels constant_labels = {})
  {
    _validate_summary_window(max_age, age_buckets);

    _register_metric_family<summary_family_t>(
      metric_name, prometheus::MetricType::Summary, std::move(help), std::move(constant_labels),
      [quantiles = _to_prometheus_quantiles(quantiles), max_age, age_buckets](
        summary_family_t* family, Labels const& labels, FamilyKey const& key)
      { return RegisteredSummary{key, &family->Add(labels, quantiles, max_age, age_buckets)}; });
  }

  /**
   * Removes a series and all pointer aliases; samples are ignored until it is registered again.
   *
   * @note With Registry::InsertBehavior::Merge, the default, the family of the series stays in
   * the registry after its last series is removed: the application can hold it. Its name stays
   * reserved with its metric type and constant labels, so registering that name again with another
   * type or other constant labels throws. It also keeps the help text it was first registered
   * with.
   */
  bool unregister_metric(MetricMetadata const* metric_metadata)
  {
    MetricMetadata const& validated_metric = _validate_metric_metadata(metric_metadata);

    detail::LockGuard const lock{_spinlock};
    return _unregister_metric(&validated_metric);
  }

  bool unregister_metric(std::string const& metric_key)
  {
    detail::LockGuard const lock{_spinlock};

    auto metric_key_it = _metric_keys.find(metric_key);
    if (metric_key_it == _metric_keys.end())
    {
      return false;
    }

    auto metric_it = _metrics.find(metric_key_it->second);
    QUILL_ASSERT(metric_it != _metrics.end(),
                 "PrometheusSink _metric_keys is out of sync with _metrics");

    _erase_metric(metric_it);
    return true;
  }

  void write_log(LogRecord const& /* record */) override
  {
    // Intentionally ignore log events.
    //
    // PrometheusSink only exports metric samples, but a logger may still fan out to both normal
    // log sinks and this metrics sink at the same time. In that setup, log events should continue
    // to flow to the regular log sinks without PrometheusSink asserting or throwing here.
  }

  void write_metric(MetricRecord const& record) override
  {
    QUILL_ASSERT(record.metric_metadata,
                 "PrometheusSink::write_metric received a null metric metadata pointer");

    detail::LockGuard const lock{_spinlock};

    auto metric_it = _metrics.find(record.metric_metadata);
    if (metric_it == _metrics.end())
    {
      FamilyHandle* family = _find_family(record.metric_metadata->metric_name());
      if (!family)
      {
        return;
      }

      Labels const labels = _make_metric_labels(*record.metric_metadata);
      auto& series = _metric_series[record.metric_metadata->metric_name()];
      auto series_it = series.find(labels);
      if (series_it != series.end() && !series_it->second)
      {
        return;
      }

      _ensure_metric_not_registered(record.metric_metadata->metric_key());
      if (series_it == series.end())
      {
        series_it = series.emplace(labels, family->create_series(labels)).first;
        ++family->metric_count;
      }

      metric_it = _metrics.emplace(record.metric_metadata, &series_it->second).first;
      _metric_keys.emplace(record.metric_metadata->metric_key(), record.metric_metadata);
    }

    std::visit([value = record.value](auto& registered_metric)
               { _apply_sample(registered_metric, value); }, **metric_it->second);
  }

  void flush_sink(SinkFlushReason) noexcept override {}

  void run_periodic_tasks() noexcept override {}

private:
  QUILL_NODISCARD static std::optional<std::string> _resolve_scrape_bind_address(ExposerConfiguration const& exposer_config)
  {
    if (exposer_config.server_options.empty())
    {
      if (!_can_form_scrape_endpoint(exposer_config.bind_address))
      {
        return std::nullopt;
      }

      return exposer_config.bind_address;
    }

    return _extract_listening_ports_option(exposer_config.server_options);
  }

  QUILL_NODISCARD static std::optional<std::string> _extract_listening_ports_option(std::vector<std::string> const& server_options)
  {
    for (size_t idx = 0; (idx + 1u) < server_options.size(); idx += 2u)
    {
      if (server_options[idx] != "listening_ports")
      {
        continue;
      }

      std::string const& candidate = server_options[idx + 1u];

      if (candidate.empty() || (candidate.find(',') != std::string::npos) || !_can_form_scrape_endpoint(candidate))
      {
        return std::nullopt;
      }

      return candidate;
    }

    return std::nullopt;
  }

  QUILL_NODISCARD static bool _can_form_scrape_endpoint(std::string const& bind_address) noexcept
  {
    size_t const last_colon = bind_address.rfind(':');

    if ((last_colon == std::string::npos) || (last_colon == 0u) ||
        ((last_colon + 1u) >= bind_address.size()))
    {
      return false;
    }

    for (size_t idx = last_colon + 1u; idx < bind_address.size(); ++idx)
    {
      char const ch = bind_address[idx];

      if ((ch < '0') || (ch > '9'))
      {
        return false;
      }
    }

    return true;
  }

  QUILL_NODISCARD static bool _bind_address_uses_ephemeral_port(std::string const& bind_address) noexcept
  {
    size_t const last_colon = bind_address.rfind(':');

    if (last_colon == std::string::npos || (last_colon + 1u) >= bind_address.size())
    {
      return false;
    }

    bool has_digit = false;

    for (size_t idx = last_colon + 1u; idx < bind_address.size(); ++idx)
    {
      char const ch = bind_address[idx];

      if ((ch < '0') || (ch > '9'))
      {
        return false;
      }

      has_digit = true;

      if (ch != '0')
      {
        return false;
      }
    }

    return has_digit;
  }

  static void _replace_bind_address_port(std::string& bind_address, int port)
  {
    QUILL_ASSERT(port > 0, "port must be positive in PrometheusSink::_replace_bind_address_port()");

    size_t const last_colon = bind_address.rfind(':');
    QUILL_ASSERT(last_colon != std::string::npos,
                 "bind_address must contain a ':' in PrometheusSink::_replace_bind_address_port()");

    bind_address.resize(last_colon + 1u);
    bind_address.append(std::to_string(port));
  }

  using counter_family_t = prometheus::Family<prometheus::Counter>;
  using gauge_family_t = prometheus::Family<prometheus::Gauge>;
  using histogram_family_t = prometheus::Family<prometheus::Histogram>;
  using summary_family_t = prometheus::Family<prometheus::Summary>;

  struct FamilyKey
  {
    prometheus::MetricType type;
    std::string metric_name;
    Labels constant_labels;
  };

  struct RegisteredCounter
  {
    FamilyKey family_key;
    prometheus::Counter* metric;
  };

  struct RegisteredGauge
  {
    FamilyKey family_key;
    prometheus::Gauge* metric;
    GaugeUpdateMode update_mode;
  };

  struct RegisteredHistogram
  {
    FamilyKey family_key;
    prometheus::Histogram* metric;
  };

  struct RegisteredSummary
  {
    FamilyKey family_key;
    prometheus::Summary* metric;
  };

  using family_variant_t =
    std::variant<counter_family_t*, gauge_family_t*, histogram_family_t*, summary_family_t*>;

  using metric_variant_t =
    std::variant<RegisteredCounter, RegisteredGauge, RegisteredHistogram, RegisteredSummary>;
  using metric_series_t = std::optional<metric_variant_t>;

  struct FamilyHandle
  {
    std::string help;
    // Set by the first metric or family registration, which the first family registration
    // replaces; called only for new label combinations, the series that exist keep theirs
    std::function<metric_variant_t(Labels const&)> create_series;
    size_t metric_count{0};
    family_variant_t family;
    bool keep_empty{false};
  };

private:
  bool _unregister_metric(MetricMetadata const* metric_metadata)
  {
    auto metric_it = _metrics.find(metric_metadata);
    if (metric_it == _metrics.end())
    {
      return false;
    }

    _erase_metric(metric_it);
    return true;
  }

  void _erase_metric(std::unordered_map<MetricMetadata const*, metric_series_t*>::iterator metric_it)
  {
    auto* series = metric_it->second;
    FamilyKey const family_key =
      std::visit([](auto const& registered_metric) { return registered_metric.family_key; }, **series);

    auto family_it = _families.find(family_key);
    QUILL_ASSERT(family_it != _families.end(), "PrometheusSink family handle is missing");

    std::visit([&family_handle = family_it->second](auto const& registered_metric)
               { _remove_metric_from_family(family_handle, registered_metric); }, **series);
    series->reset();

    // Both publishing APIs may have cached pointers to the same Prometheus series.
    for (auto it = _metrics.begin(); it != _metrics.end();)
    {
      if (it->second == series)
      {
        _metric_keys.erase(it->first->metric_key());
        it = _metrics.erase(it);
      }
      else
      {
        ++it;
      }
    }

    if (family_it->second.metric_count > 0)
    {
      --family_it->second.metric_count;
    }

    if (family_it->second.metric_count == 0 && !family_it->second.keep_empty)
    {
      // A registry that merges gives the family of a name to every caller that registers it, so
      // the application can hold this one, with or without series of its own. It is then left in
      // the registry, where a family without series is not exposed
      if (_insert_behavior != Registry::InsertBehavior::Merge)
      {
        std::visit([this](auto* family) { _registry.Remove(*family); }, family_it->second.family);
      }

      _families.erase(family_it);
    }
  }

  friend bool operator<(FamilyKey const& lhs, FamilyKey const& rhs) noexcept
  {
    return std::tie(lhs.type, lhs.metric_name, lhs.constant_labels) <
      std::tie(rhs.type, rhs.metric_name, rhs.constant_labels);
  }

  static MetricMetadata const& _validate_metric_metadata(MetricMetadata const* metric_metadata)
  {
    if (QUILL_UNLIKELY(metric_metadata == nullptr))
    {
      QUILL_THROW(QuillError{"PrometheusSink requires a valid MetricMetadata pointer"});
    }

    if (QUILL_UNLIKELY(metric_metadata->event() != MacroMetadata::Event::Metric))
    {
      QUILL_THROW(QuillError{"PrometheusSink requires MetricMetadata created for Event::Metric"});
    }

    return *metric_metadata;
  }

  void _ensure_metric_not_registered(std::string const& metric_key) const
  {
    if (_metric_keys.find(metric_key) != _metric_keys.end())
    {
      QUILL_THROW(QuillError{"PrometheusSink metric \"" + metric_key + "\" is already registered"});
    }
  }

  template <typename TFamily, typename TAdder>
  void _register_metric_family(std::string const& metric_name, prometheus::MetricType metric_type,
                               std::string help, Labels constant_labels, TAdder adder)
  {
    _validate_prometheus_metadata(metric_type, metric_name, constant_labels, {});

    QUILL_TRY
    {
      detail::LockGuard const lock{_spinlock};

      FamilyKey const key{metric_type, metric_name, std::move(constant_labels)};
      FamilyHandle& handle = _get_or_create_family<TFamily>(key, std::move(help));

      // The first registration of the family sets how its new runtime label combinations are
      // created, also when a metric registered by pointer created the family before it
      if (!handle.keep_empty)
      {
        _configure_family<TFamily>(handle, key, std::move(adder));
        handle.keep_empty = true;
      }

      // The family registers its label combinations again, also those unregister_metric() removed
      auto series_it = _metric_series.find(metric_name);
      if (series_it != _metric_series.end())
      {
        auto& label_series = series_it->second;
        for (auto it = label_series.begin(); it != label_series.end();)
        {
          it = it->second ? std::next(it) : label_series.erase(it);
        }
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate(); write_metric() takes
      // it for every sample.
      throw;
    }
#endif
  }

  /** Sets how the family creates the series of new label combinations */
  template <typename TFamily, typename TAdder>
  void _configure_family(FamilyHandle& handle, FamilyKey const& key, TAdder adder)
  {
    auto* family = std::get<TFamily*>(handle.family);
    handle.create_series = [family, key, adder = std::move(adder)](Labels const& labels)
    {
      _validate_prometheus_metadata(key.type, key.metric_name, key.constant_labels, labels);
      return adder(family, labels, key);
    };
  }

  FamilyHandle* _find_family(std::string const& metric_name)
  {
    for (auto& entry : _families)
    {
      if (entry.second.create_series && entry.first.metric_name == metric_name)
      {
        return &entry.second;
      }
    }
    return nullptr;
  }

  template <typename TFamily, typename TAdder>
  void _register_metric(MetricMetadata const* metric_metadata, prometheus::MetricType metric_type,
                        std::string help, Labels constant_labels, TAdder adder)
  {
    MetricMetadata const& validated_metric = _validate_metric_metadata(metric_metadata);
    Labels const metric_labels = _make_metric_labels(validated_metric);
    _validate_prometheus_metadata(metric_type, validated_metric.metric_name(), constant_labels, metric_labels);

    QUILL_TRY
    {
      detail::LockGuard const lock{_spinlock};
      _ensure_metric_not_registered(validated_metric.metric_key());

      FamilyKey const family_key{metric_type, validated_metric.metric_name(), std::move(constant_labels)};
      FamilyHandle& family_handle = _get_or_create_family<TFamily>(family_key, std::move(help));
      auto& label_series = _metric_series[validated_metric.metric_name()];
      auto series_it = label_series.find(metric_labels);
      if ((series_it == label_series.end()) || !series_it->second)
      {
        // Add the series before inserting its entry. An empty entry marks unregistered labels, so
        // one left behind by a throwing adder would drop every later sample for these labels
        auto* family = std::get<TFamily*>(family_handle.family);
        metric_series_t new_series{adder(family, metric_labels, family_key)};
        series_it = label_series.insert_or_assign(metric_labels, std::move(new_series)).first;
        ++family_handle.metric_count;
      }

      auto& series = series_it->second;

      if (!family_handle.create_series)
      {
        _configure_family<TFamily>(family_handle, family_key, std::move(adder));
      }

      _metrics.emplace(metric_metadata, &series);
      _metric_keys.emplace(validated_metric.metric_key(), metric_metadata);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      // Release the lock before an uncaught rethrow can invoke terminate(); write_metric() takes
      // it for every sample.
      throw;
    }
#endif
  }

  /** Throws for bucket boundaries prometheus::Histogram rejects, using its own check */
  static void _validate_histogram_buckets(HistogramBuckets const& bucket_boundaries)
  {
    // prometheus-cpp checks strict ordering. Callers must keep NaNs out of the boundaries.
    prometheus::Histogram const histogram{bucket_boundaries};
    (void)histogram;
  }

  /**
   * Throws for a window that prometheus::Summary does not check: it divides max_age by
   * age_buckets, and rotates its buckets without end when the result is not positive
   */
  static void _validate_summary_window(std::chrono::milliseconds max_age, int age_buckets)
  {
    // The duration that prometheus::Summary keeps max_age in
    using summary_duration_t = std::chrono::steady_clock::duration;

    // Checked before max_age is converted, which overflows for a duration that it cannot hold
    bool const is_valid = (age_buckets > 0) && (max_age > std::chrono::milliseconds::zero()) &&
      (max_age <= std::chrono::duration_cast<std::chrono::milliseconds>((summary_duration_t::max)())) &&
      (summary_duration_t{max_age}.count() >= age_buckets);

    if (!is_valid)
    {
      QUILL_THROW(
        QuillError{"PrometheusSink summaries require age_buckets > 0 and a max_age of at least "
                   "age_buckets clock ticks that std::chrono::steady_clock::duration can hold"});
    }
  }

  static Labels _make_metric_labels(MetricMetadata const& metric_metadata)
  {
    Labels labels;

    for (MetricLabel const& label : metric_metadata.labels())
    {
      auto const insert_result = labels.emplace(label.key, label.value);

      if (!insert_result.second)
      {
        QUILL_THROW(QuillError{"PrometheusSink metric \"" + metric_metadata.metric_key() +
                               "\" contains duplicate label key \"" + label.key + "\""});
      }
    }

    return labels;
  }

  static void _validate_prometheus_metadata(prometheus::MetricType metric_type, std::string const& metric_name,
                                            Labels const& constant_labels, Labels const& metric_labels)
  {
    if (!prometheus::CheckMetricName(metric_name))
    {
      QUILL_THROW(QuillError{"Invalid Prometheus metric name \"" + metric_name + "\""});
    }

    for (auto const& label : constant_labels)
    {
      if (!prometheus::CheckLabelName(label.first, metric_type))
      {
        QUILL_THROW(QuillError{"Invalid Prometheus constant label name \"" + label.first + "\""});
      }
    }

    for (auto const& label : metric_labels)
    {
      if (!prometheus::CheckLabelName(label.first, metric_type))
      {
        QUILL_THROW(QuillError{"Invalid Prometheus metric label name \"" + label.first + "\""});
      }

      if (constant_labels.find(label.first) != constant_labels.end())
      {
        QUILL_THROW(QuillError{"Prometheus label \"" + label.first +
                               "\" is defined both as a constant label and as a metric label"});
      }
    }
  }

  static prometheus::Summary::Quantiles _to_prometheus_quantiles(SummaryQuantiles const& quantiles)
  {
    // Quantile targets pass through to prometheus-cpp, including 0 and 1.
    prometheus::Summary::Quantiles prometheus_quantiles;
    prometheus_quantiles.reserve(quantiles.size());

    for (SummaryQuantile const& quantile : quantiles)
    {
      prometheus_quantiles.emplace_back(
        prometheus::detail::CKMSQuantiles::Quantile{quantile.quantile, quantile.error});
    }

    return prometheus_quantiles;
  }

  template <typename TFamily>
  FamilyHandle& _get_or_create_family(FamilyKey const& family_key, std::string help)
  {
    auto family_it = _families.find(family_key);
    if (family_it != _families.end())
    {
      if (family_it->second.help != help)
      {
        QUILL_THROW(QuillError{"Prometheus family \"" + family_key.metric_name +
                               "\" is already registered with different help text"});
      }

      return family_it->second;
    }

    FamilyHandle family_handle;
    family_handle.help = std::move(help);

    if constexpr (std::is_same_v<TFamily, counter_family_t>)
    {
      family_handle.family = &prometheus::BuildCounter()
                                .Name(family_key.metric_name)
                                .Help(family_handle.help)
                                .Labels(family_key.constant_labels)
                                .Register(_registry);
    }
    else if constexpr (std::is_same_v<TFamily, gauge_family_t>)
    {
      family_handle.family = &prometheus::BuildGauge()
                                .Name(family_key.metric_name)
                                .Help(family_handle.help)
                                .Labels(family_key.constant_labels)
                                .Register(_registry);
    }
    else if constexpr (std::is_same_v<TFamily, histogram_family_t>)
    {
      family_handle.family = &prometheus::BuildHistogram()
                                .Name(family_key.metric_name)
                                .Help(family_handle.help)
                                .Labels(family_key.constant_labels)
                                .Register(_registry);
    }
    else
    {
      static_assert(std::is_same_v<TFamily, summary_family_t>, "Unsupported Prometheus family type");
      family_handle.family = &prometheus::BuildSummary()
                                .Name(family_key.metric_name)
                                .Help(family_handle.help)
                                .Labels(family_key.constant_labels)
                                .Register(_registry);
    }

    auto const insert_result = _families.emplace(family_key, std::move(family_handle));
    return insert_result.first->second;
  }

  static void _remove_metric_from_family(FamilyHandle& family_handle, RegisteredCounter const& registered_metric)
  {
    std::get<counter_family_t*>(family_handle.family)->Remove(registered_metric.metric);
  }

  static void _remove_metric_from_family(FamilyHandle& family_handle, RegisteredGauge const& registered_metric)
  {
    std::get<gauge_family_t*>(family_handle.family)->Remove(registered_metric.metric);
  }

  static void _remove_metric_from_family(FamilyHandle& family_handle, RegisteredHistogram const& registered_metric)
  {
    std::get<histogram_family_t*>(family_handle.family)->Remove(registered_metric.metric);
  }

  static void _remove_metric_from_family(FamilyHandle& family_handle, RegisteredSummary const& registered_metric)
  {
    std::get<summary_family_t*>(family_handle.family)->Remove(registered_metric.metric);
  }

  static void _apply_sample(RegisteredCounter& registered_metric, double value)
  {
    registered_metric.metric->Increment(value);
  }

  static void _apply_sample(RegisteredGauge& registered_metric, double value)
  {
    switch (registered_metric.update_mode)
    {
    case GaugeUpdateMode::Add:
      registered_metric.metric->Increment(value);
      break;
    case GaugeUpdateMode::Sub:
      registered_metric.metric->Decrement(value);
      break;
    case GaugeUpdateMode::Set:
      registered_metric.metric->Set(value);
      break;
    }
  }

  static void _apply_sample(RegisteredHistogram& registered_metric, double value)
  {
    registered_metric.metric->Observe(value);
  }

  static void _apply_sample(RegisteredSummary& registered_metric, double value)
  {
    registered_metric.metric->Observe(value);
  }

private:
  Registry _registry;
  Registry::InsertBehavior _insert_behavior; /**< The one of _registry, which does not tell it */
  std::shared_ptr<prometheus::Collectable> _registry_collectable{
    &_registry, [](prometheus::Collectable*) noexcept {}};
  std::unique_ptr<Exposer> _exposer;
  std::string _exposer_scrape_endpoint;
  mutable detail::Spinlock _spinlock;
  std::map<FamilyKey, FamilyHandle> _families;
  // Keep removed series as empty entries even after their registry family is released.
  // Registry rejects a second family of the same name with different constant labels or type.
  std::map<std::string, std::map<Labels, metric_series_t>> _metric_series;
  std::unordered_map<MetricMetadata const*, metric_series_t*> _metrics;
  std::unordered_map<std::string, MetricMetadata const*> _metric_keys;
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
