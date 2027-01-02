/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/Backend.h"
#include "quill/Frontend.h"
#include "quill/Logger.h"                 // IWYU pragma: export
#include "quill/backend/BackendOptions.h" // IWYU pragma: export
#include "quill/backend/SignalHandler.h"  // IWYU pragma: export
#include "quill/core/Attributes.h"
#include "quill/core/FrontendOptions.h"
#include "quill/core/LoggerBase.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/sinks/ConsoleSink.h"
#include "quill/sinks/FileSink.h"
#include "quill/sinks/Sink.h"

#ifndef QUILL_MODULE
  #include <memory>
  #include <string>
  #include <utility>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

namespace detail
{
inline Logger* simple_logger_impl(std::string const& output)
{
  Logger* output_logger = Frontend::get_logger(output);

  if (!output_logger)
  {
    std::shared_ptr<Sink> sink;

    if (output == "stdout" || output == "stderr")
    {
      ConsoleSinkConfig console_sink_config;
      console_sink_config.set_stream(output);
      sink = Frontend::create_or_get_sink<ConsoleSink>(output, console_sink_config);
    }
    else
    {
      sink = Frontend::create_or_get_sink<FileSink>(output);
    }

    output_logger = Frontend::create_or_get_logger(
      output, std::move(sink),
      PatternFormatterOptions{"%(time) [%(thread_id)] %(short_source_location:<28) "
                              "LOG_%(log_level:<9) %(message)%(mdc)"});
  }

  return output_logger;
}

/**
 * The backend worker calls error_notifier while Backend::start() waits for it to start, so a
 * notifier that calls simple_logger() must not start the backend again from the backend thread.
 */
QUILL_NODISCARD inline bool should_start_backend() noexcept
{
  return !Backend::is_running() && !LoggerBase::is_current_thread_backend_thread();
}
} // namespace detail

/**
 * @brief Convenience function for trivial programs and simple use cases.
 *
 * Example usage:
 * @code
 * #include "quill/SimpleSetup.h"
 * #include "quill/LogMacros.h"
 *
 * int main() {
 *   // Log to console (stdout) - defaults to stdout
 *   auto* logger = quill::simple_logger();
 *   LOG_INFO(logger, "Hello from {}!", "Quill");
 *
 *   // Or log to a file
 *   auto* logger2 = quill::simple_logger("test.log");
 *   LOG_INFO(logger2, "This message goes to a file");
 * }
 * @endcode
 *
 * To log without a backend thread, pass the options to the first call:
 * @code
 *   quill::BackendOptions backend_options;
 *   backend_options.synchronous = true;
 *   auto* logger = quill::simple_logger("stdout", backend_options);
 * @endcode
 *
 * @param output The output destination. Use "stdout" (default) or "stderr" for console output,
 *               or provide a filename for file output. The output name is also used as the logger name.
 * @param backend_options Used when this call starts the backend, and ignored when it already runs.
 *
 * @return A pointer to the created or retrieved logger instance.
 */
inline Logger* simple_logger(std::string const& output = "stdout",
                             BackendOptions const& backend_options = BackendOptions{})
{
  Logger* output_logger = detail::simple_logger_impl(output);

  if (detail::should_start_backend())
  {
    Backend::start(backend_options);
  }

  return output_logger;
}

/**
 * @brief Convenience function for trivial programs that also want Quill's built-in signal handler.
 *
 * This helper behaves like simple_logger() but starts the backend with the signal handler enabled.
 * If the backend is already running, the existing backend configuration is reused and no signal
 * handler changes are applied.
 *
 * @param output The output destination. Use "stdout" (default) or "stderr" for console output,
 *               or provide a filename for file output. The output name is also used as the logger name.
 * @param signal_handler_options Signal handler configuration used when the backend is started.
 * @param backend_options Used when this call starts the backend, and ignored when it already runs.
 *
 * @return A pointer to the created or retrieved logger instance.
 */
inline Logger* simple_logger_with_signal_handler(std::string const& output = "stdout",
                                                 SignalHandlerOptions const& signal_handler_options = SignalHandlerOptions{},
                                                 BackendOptions const& backend_options = BackendOptions{})
{
  Logger* output_logger = detail::simple_logger_impl(output);

  if (detail::should_start_backend())
  {
    Backend::start(backend_options, signal_handler_options);
  }

  return output_logger;
}

QUILL_END_EXPORT

QUILL_END_NAMESPACE
