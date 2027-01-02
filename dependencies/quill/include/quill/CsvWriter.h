/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/Frontend.h"
#include "quill/Logger.h"
#include "quill/core/Attributes.h"
#include "quill/core/ClockSource.h" // IWYU pragma: export
#include "quill/core/Common.h"
#include "quill/core/Filesystem.h"
#include "quill/core/FrontendOptions.h" // IWYU pragma: export
#include "quill/core/LogLevel.h"
#include "quill/core/LoggerManager.h"
#include "quill/core/MacroMetadata.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/sinks/FileSink.h"
#include "quill/sinks/RotatingFileSink.h"
#include "quill/sinks/RotatingSink.h" // IWYU pragma: export
#include "quill/sinks/Sink.h"

#ifndef QUILL_MODULE
  #include <cstdint>
  #include <filesystem>
  #include <memory>
  #include <string>
  #include <type_traits>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @brief A CSV writer class for asynchronous logging of CSV files.
 *
 * This class facilitates the asynchronous logging of CSV files, where formatting
 * and I/O operations are handled by the backend worker thread.
 *
 * Call close() before Backend::stop() when deterministic logger removal and file closure
 * are required. The destructor only requests the cleanup and does not wait for it, but with
 * BackendOptions::synchronous it can run the sinks on this thread.
 * A file whose sink is shared, e.g. by writers that are given the same file name, is closed when
 * the last owner of the sink releases it.
 *
 * A writer that is given a file name makes the file sink write the header, see
 * FileSinkConfig::set_file_header(): every file the sink creates starts with it, including each
 * file of a rotating sink, and a file that is appended to and already has content gets no header.
 *
 * Writers that are given the same file name share its file sink, which writes the header once
 * in every file, so writers with the same schema need no should_write_header=false and can be
 * created in any order. The sink keeps the header of the writer that created it: a later writer
 * that asks for a header that the sink does not write, e.g. after a writer with
 * should_write_header=false, throws QuillError. Writers that are given a sink log a header row
 * each instead, so set should_write_header=false for all but one of them. To check whether
 * a dropping queue accepted the header, pass should_write_header=false to all of them and
 * check write_header() on one writer before submitting rows.
 *
 * @tparam TCsvSchema A user-defined struct specifying the CSV schema at compile-time.
 * @tparam TFrontendOptions The FrontendOptions of the threads that use the writer. If no custom frontend options are used, then use quill::FrontendOptions.
 *
 * The TCsvSchema struct should define the CSV header and format, for example:
 *
 * @code
 * struct OrderCsvSchema
 * {
 *   static constexpr char const* header = "order_id,symbol,quantity,price,side";
 *   static constexpr char const* format = "{},{},{},{:.2f},{}";
 * };
 * @endcode
 */
template <typename TCsvSchema, typename TFrontendOptions>
class CsvWriter
{
public:
  using frontend_t = FrontendImpl<TFrontendOptions>;
  using clock_source_t = typename LoggerImpl<TFrontendOptions>::clock_source_t;

  CsvWriter(CsvWriter const&) = delete;
  CsvWriter& operator=(CsvWriter const&) = delete;
  CsvWriter(CsvWriter&&) = delete;
  CsvWriter& operator=(CsvWriter&&) = delete;

  /**
   * Constructs a CsvWriter object that writes to a file.
   *
   * @param filename The name of the CSV file to write to.
   * @param open_mode The mode in which to open the file: 'a' to append, the default, as the other
   * writers do, or 'w' to truncate it. A file that does not exist is created, with the header.
   * @param filename_append Option to append to the filename (None, StartDate, StartDateTime).
   * @param clock ClockSource::tsc(), ClockSource::system(), or ClockSource::custom(clock), for the
   * timestamps that order the rows. A non-default frontend clock_type requires a matching
   * user-clock reference.
   */
  explicit CsvWriter(std::string const& filename, char open_mode = 'a',
                     FilenameAppendOption filename_append = FilenameAppendOption::None,
                     clock_source_t clock = ClockSource::tsc())
  {
    FileSinkConfig sink_config{_make_file_sink_config(open_mode, filename_append)};
    _create_file_logger<FileSink>(filename, sink_config, true, clock);
  }

  /**
   * Constructs a CsvWriter object that writes to a file.
   *
   * @param filename The name of the CSV file to write to.
   * @param sink_config Configuration settings for the file sink.
   * @param should_write_header Whether to write the header at the beginning of the CSV file.
   * @param clock The clock of the timestamps that order the rows, see the constructor above.
   */
  CsvWriter(std::string const& filename, FileSinkConfig sink_config,
            bool should_write_header = true, clock_source_t clock = ClockSource::tsc())
  {
    _create_file_logger<FileSink>(filename, sink_config, should_write_header, clock);
  }

  /**
   * Constructs a CsvWriter object that writes to a rotating file.
   *
   * @param filename The name of the CSV file to write to.
   * @param sink_config Configuration settings for the file sink.
   * @param should_write_header Whether to write the header at the beginning of each CSV file.
   * @param clock The clock of the timestamps that order the rows, see the constructor above.
   */
  CsvWriter(std::string const& filename, RotatingFileSinkConfig sink_config,
            bool should_write_header = true, clock_source_t clock = ClockSource::tsc())
  {
    _create_file_logger<RotatingFileSink>(filename, sink_config, should_write_header, clock);
  }

  /**
   * The three constructors above for a file that is given by path. Use them for a path that a
   * std::string cannot spell: on Windows a std::string name is decoded with the active code
   * page, while a path built from a wide string keeps every character.
   */
  template <typename TPath, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  explicit CsvWriter(TPath const& filename, char open_mode = 'a',
                     FilenameAppendOption filename_append = FilenameAppendOption::None,
                     clock_source_t clock = ClockSource::tsc())
  {
    FileSinkConfig sink_config{_make_file_sink_config(open_mode, filename_append)};
    _create_file_logger<FileSink>(filename, sink_config, true, clock);
  }

  /***/
  template <typename TPath, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  CsvWriter(TPath const& filename, FileSinkConfig sink_config, bool should_write_header = true,
            clock_source_t clock = ClockSource::tsc())
  {
    _create_file_logger<FileSink>(filename, sink_config, should_write_header, clock);
  }

  /***/
  template <typename TPath, std::enable_if_t<std::is_same_v<TPath, fs::path>, int> = 0>
  CsvWriter(TPath const& filename, RotatingFileSinkConfig sink_config,
            bool should_write_header = true, clock_source_t clock = ClockSource::tsc())
  {
    _create_file_logger<RotatingFileSink>(filename, sink_config, should_write_header, clock);
  }

  /**
   * Constructs a CsvWriter object that writes to a specified sink.
   *
   * @param unique_name A unique name for this CsvWriter instance.
   * @param sink The sink to output the data to (e.g., a ConsoleSink or a user-defined Sink).
   * @param should_write_header Whether to write the header at the beginning of the CSV file.
   * @param clock The clock of the timestamps that order the rows, see the constructor above.
   */
  CsvWriter(std::string const& unique_name, std::shared_ptr<Sink> sink,
            bool should_write_header = true, clock_source_t clock = ClockSource::tsc())
  {
    std::vector<std::shared_ptr<Sink>> sinks;
    sinks.push_back(std::move(sink));
    _create_logger(unique_name, std::move(sinks), clock);

    if (should_write_header)
    {
      _write_header_or_remove_logger();
    }
  }

  /**
   * Constructs a CsvWriter object that writes to multiple sinks.
   *
   * @param unique_name A unique name for this CsvWriter instance.
   * @param sinks A list of sinks to output the data to.
   * @param should_write_header Whether to write the header at the beginning of the CSV file.
   * @param clock The clock of the timestamps that order the rows, see the constructor above.
   */
  CsvWriter(std::string const& unique_name, std::vector<std::shared_ptr<Sink>> sinks,
            bool should_write_header = true, clock_source_t clock = ClockSource::tsc())
  {
    _create_logger(unique_name, std::move(sinks), clock);

    if (should_write_header)
    {
      _write_header_or_remove_logger();
    }
  }

  /**
   * Destructor for CsvWriter.
   *
   * The destructor performs best-effort asynchronous cleanup. Call close() before
   * Backend::stop() when deterministic logger removal and file closure are required.
   */
  ~CsvWriter() { frontend_t::remove_logger(_logger); }

  /**
   * Appends a row to the CSV file. This function is also thread safe.
   *
   * @note Fields are written verbatim. A string field containing a comma, double quote or line
   * break corrupts the CSV structure; pass such fields through utility::csv_escape_field() from
   * quill/Utility.h or sanitize them beforehand.
   *
   * @param fields The fields to append to the CSV row.
   * @return true if the row was queued, false if it was disabled or dropped.
   */
  template <typename... Args>
  bool append_row(Args&&... fields)
  {
    _throw_if_closed("append_row()");

    if (_is_disabled())
    {
      return false;
    }

    return _logger->log_statement(&_line_metadata, static_cast<Args&&>(fields)...);
  }

  /**
   * Queues the CSV header as an ordinary row. This can fail on a full dropping queue.
   * @return true if the header was queued, false if it was disabled or dropped.
   */
  bool write_header()
  {
    _throw_if_closed("write_header()");

    if (_is_disabled())
    {
      return false;
    }

    return _logger->log_statement(&_header_metadata, TCsvSchema::header);
  }

  /**
   * @brief Removes the logger of this writer synchronously. The file is closed before this
   * function returns, unless something else still holds its sink, e.g. another writer of the
   * same file: the file is then closed when the last owner of the sink releases it.
   * @note This function must only be used while the backend worker is running.
   *
   * After calling close(), this CsvWriter instance must no longer be used.
   */
  void close()
  {
    frontend_t::remove_logger_blocking(_logger);
    _logger = nullptr;
  }

  /**
   * Sets this writer's logger level to None, so that append_row() and write_header() skip later
   * rows. Thread-safe with concurrent calls of both. Rows that already passed the level check may
   * finish. Queued rows are still delivered.
   * @throws QuillError if the writer is closed or FrontendOptions::check_runtime_log_level is false.
   */
  void disable()
  {
    _throw_if_closed("disable()");
    if constexpr (!TFrontendOptions::check_runtime_log_level)
    {
      QUILL_THROW(QuillError{
        "CsvWriter::disable() requires FrontendOptions::check_runtime_log_level = true"});
    }
    else
    {
      _logger->set_log_level(LogLevel::None);
    }
  }

  /**
   * @brief Blocks the calling thread until the rows it has written so far are flushed to the file.
   * @note Without a running backend it returns at once, and the rows stay queued until a backend
   * runs.
   */
  void flush()
  {
    _throw_if_closed("flush()");
    _logger->flush_log();
  }

private:
  /** The configuration of the file sink of a writer that is given an open mode instead of one */
  QUILL_NODISCARD static FileSinkConfig _make_file_sink_config(char open_mode, FilenameAppendOption filename_append)
  {
    FileSinkConfig sink_config;
    sink_config.set_open_mode(open_mode);
    sink_config.set_filename_append_option(filename_append);
    return sink_config;
  }

  /**
   * Creates the logger of a writer that is given a file name. The file sink writes the header
   * when it creates a file, so that it is also the first line of each file after a rotation.
   */
  template <typename TFileSink, typename TFilename, typename TFileSinkConfig>
  void _create_file_logger(TFilename const& filename, TFileSinkConfig& sink_config,
                           bool should_write_header, clock_source_t clock)
  {
    if (should_write_header)
    {
      sink_config.set_file_header(std::string{TCsvSchema::header} + "\n");
    }

    // Writers that are given the same file name share its sink
    std::shared_ptr<TFileSink> sink = frontend_t::template create_or_get_sink<TFileSink>(filename, sink_config);

    // Not operator!=: MSVC does not find it when a program uses this template through `import quill;`
    if (should_write_header && (sink->config().file_header().compare(sink_config.file_header()) != 0))
    {
      // The file has a sink already, which keeps the configuration that another writer or the
      // application created it with, whatever its type. A header that this writer logged would
      // start the file that is open and none that the sink opens later
      QUILL_THROW(QuillError{
        "The file sink of a CsvWriter that writes the header must be created by that writer, "
        "before the writers that share the file with should_write_header=false: " +
        detail::file_sink_name_string(filename)});
    }

    std::vector<std::shared_ptr<Sink>> sinks;
    sinks.push_back(std::move(sink));
    _create_logger(detail::file_sink_name_string(filename), std::move(sinks), clock);
  }

  /**
   * Logs the header of a writer that is given a sink. The destructor does not run for a
   * constructor that throws, e.g. for a header that is larger than a bounded queue, so the
   * logger is removed here
   */
  void _write_header_or_remove_logger()
  {
    QUILL_TRY { write_header(); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      frontend_t::remove_logger(_logger);
      throw;
    }
#endif
  }

  void _throw_if_closed(char const* api_name) const
  {
    if (QUILL_UNLIKELY(!_logger))
    {
      QUILL_THROW(QuillError{"CsvWriter::" + std::string{api_name} + " called after close()"});
    }
  }

  /***/
  QUILL_NODISCARD bool _is_disabled() const noexcept
  {
    if constexpr (TFrontendOptions::check_runtime_log_level)
    {
      return _logger->get_log_level() == LogLevel::None;
    }
    else
    {
      return false;
    }
  }

  static constexpr MacroMetadata _header_metadata{
    "", "", "{}", nullptr, LogLevel::Info, MacroMetadata::Event::Log};

  static constexpr MacroMetadata _line_metadata{
    "", "", TCsvSchema::format, nullptr, LogLevel::Info, MacroMetadata::Event::Log};

  void _create_logger(std::string const& base_name, std::vector<std::shared_ptr<Sink>> sinks, clock_source_t clock)
  {
    // Every CsvWriter specialization, in every shared library of the application, draws its id
    // from one counter, so writers with different schemas on the same file get different logger
    // names and closing one cannot remove the logger of another.
    // The prefix is a literal: a static std::string member of a class template is not yet
    // initialised when a writer at namespace scope is constructed. By this prefix the logger is
    // never the one that get_valid_logger() returns.
    // Each writer starts enabled, independently of the application's QUILL_LOG_LEVEL.
    auto& logger_manager = detail::LoggerManager::instance();
    uint64_t const logger_id = logger_manager.next_unique_logger_id();
    _logger =
      static_cast<typename frontend_t::logger_t*>(logger_manager.create_logger<typename frontend_t::logger_t>(
        "__csv__" + base_name + "_" + std::to_string(logger_id), std::move(sinks),
        PatternFormatterOptions{"%(message)", "", Timezone::GmtTime}, clock.source_type(),
        clock.get(), LogLevel::Info));
  }

  LoggerImpl<TFrontendOptions>* _logger{nullptr};
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
