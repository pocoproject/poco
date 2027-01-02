/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/Filesystem.h"
#include "quill/core/QuillError.h"
#include "quill/core/TimeUtilities.h"
#include "quill/sinks/BinaryRecord.h"
#include "quill/sinks/FileSink.h" // IWYU pragma: export
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/StreamSink.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <cerrno>
  #include <chrono>
  #include <cstddef>
  #include <cstdint>
  #include <ctime>
  #include <filesystem>
  #include <iterator>
  #include <limits>
  #include <string>
  #include <string_view>
  #include <system_error>
  #include <type_traits>
  #include <utility>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @brief The configuration options for the RotatingSink
 */
class RotatingFileSinkConfig : public FileSinkConfig
{
public:
  /**
   * @brief The frequency of log file rotation
   */
  enum class RotationFrequency : uint8_t
  {
    Disabled,
    Daily,
    Hourly,
    Minutely
  };

  /**
   * @brief The naming scheme for rotated log files
   */
  enum class RotationNamingScheme : uint8_t
  {
    Index,
    Date,
    DateAndTime
  };

  /**
   * @brief Constructs a new RotatingFileSinkConfig object.
   */
  RotatingFileSinkConfig() = default;

  /**
   * @brief Sets the maximum file size for rotation.
   * @param value The maximum file size in bytes per file
   */
  QUILL_ATTRIBUTE_COLD void set_rotation_max_file_size(size_t value)
  {
    if (value < 512)
    {
      QUILL_THROW(QuillError{"rotation_max_file_size must be greater than or equal to 512 bytes"});
    }

    _rotation_max_file_size = value;
  }

  /**
   * @brief Sets the frequency and interval of file rotation.
   * In append mode, a missed rotation is done in the next run, as for set_rotation_time_daily().
   * An interval of several minutes or hours counts from the minute or hour of the last write, so an
   * application that runs briefly but more often than the interval may never rotate the file.
   * @param frequency The frequency of file rotation ('M' for minutes, 'H' for hours)
   * @param interval The rotation interval
   */
  QUILL_ATTRIBUTE_COLD void set_rotation_frequency_and_interval(char frequency, uint32_t interval)
  {
    RotationFrequency rotation_frequency;
    uint64_t interval_unit_ns;

    if (frequency == 'M' || frequency == 'm')
    {
      rotation_frequency = RotationFrequency::Minutely;
      interval_unit_ns = 60ull * 1'000'000'000ull;
    }
    else if (frequency == 'H' || frequency == 'h')
    {
      rotation_frequency = RotationFrequency::Hourly;
      interval_unit_ns = 60ull * 60ull * 1'000'000'000ull;
    }
    else
    {
      QUILL_THROW(QuillError{
        "Invalid frequency. Valid values are 'M' or 'm' for minutes or 'H' or 'h' for hours"});
    }

    if (interval == 0)
    {
      QUILL_THROW(QuillError{"interval must be set to a value greater than 0"});
    }

    if (static_cast<uint64_t>(interval) >
        (static_cast<uint64_t>((std::numeric_limits<int64_t>::max)()) / interval_unit_ns))
    {
      QUILL_THROW(QuillError{"rotation interval is too large to represent in nanoseconds"});
    }

    _rotation_frequency = rotation_frequency;
    _rotation_interval = interval;
    _daily_rotation_time = {};
  }

  /**
   * @brief Sets the time of day for daily log file rotation.
   * In append mode, a daily rotation that was missed because the application was not running is
   * done before the first record of the next run. The file's last write time decides whether a
   * rotation was missed, and dates the backup.
   * @param daily_rotation_time_str The time of day for rotation (format: "HH:MM")
   */
  QUILL_ATTRIBUTE_COLD void set_rotation_time_daily(std::string const& daily_rotation_time_str)
  {
    _daily_rotation_time = _parse_daily_rotation_time(daily_rotation_time_str);
    _rotation_frequency = RotationFrequency::Daily;
    _rotation_interval = 0;
  }

  /**
   * @brief Sets the maximum number of rotated files to keep, without the current file.
   * When the sink starts in append mode, rotated files left behind by previous runs are also
   * counted towards this limit and the oldest ones are removed on startup, unless
   * set_overwrite_rolled_files() is set to false. A failed removal is retried on the next rotation.
   * @param value The maximum number of rotated files
   */
  QUILL_ATTRIBUTE_COLD void set_max_backup_files(uint32_t value) { _max_backup_files = value; }

  /**
   * @brief Sets whether the oldest rolled logs should be overwritten when the maximum backup count
   * is reached. If set to false, the oldest logs will not be overwritten when the maximum backup
   * count is reached, and log file rotation will stop until a backup file is removed. The default
   * value is true.
   * When set to false, a rotation also does not rename a file over a backup that the sink does
   * not track, e.g. one that an earlier run with open mode "w" and set_remove_old_files(false)
   * left. The sink keeps writing to its current file until that backup is removed.
   * @param value True to overwrite the oldest logs, false otherwise.
   */
  QUILL_ATTRIBUTE_COLD void set_overwrite_rolled_files(bool value)
  {
    _overwrite_rolled_files = value;
  }

  /**
   * @brief Sets whether previous rotated log files should be removed on process start up: all of
   * them with RotationNamingScheme::Index, those of the current date with Date, none with DateAndTime.
   * @note This option works only when using the mode="w"
   * This is useful to avoid conflicting file names when the process restarts and
   * FilenameAppendOption::StartDateTime was not set. The default value is true.
   * @param value True to remove old log files, false otherwise.
   */
  QUILL_ATTRIBUTE_COLD void set_remove_old_files(bool value) { _remove_old_files = value; }

  /**
   * @brief Sets the naming scheme for the rotated files.
   * The default value is 'Index'.
   * @param value The naming scheme to set.
   */
  QUILL_ATTRIBUTE_COLD void set_rotation_naming_scheme(RotationNamingScheme value)
  {
    _rotation_naming_scheme = value;
  }

  /**
   * @brief Sets whether to force rotation on file sink creation/startup.
   * When enabled, if a log file with the same name exists on startup, it will be rotated
   * according to the RotationNamingScheme before starting to write new logs.
   * This allows creating a new log file for every program run. The default value is false.
   * If that rotation fails, e.g. while another process holds the file open on Windows, the sink
   * appends to the existing file and does not try it again.
   * @param value True to force rotation on creation, false otherwise.
   */
  QUILL_ATTRIBUTE_COLD void set_rotation_on_creation(bool value) { _rotation_on_creation = value; }

  /** Getter methods **/
  QUILL_NODISCARD size_t rotation_max_file_size() const noexcept { return _rotation_max_file_size; }
  QUILL_NODISCARD uint32_t max_backup_files() const noexcept { return _max_backup_files; }
  QUILL_NODISCARD bool overwrite_rolled_files() const noexcept { return _overwrite_rolled_files; }
  QUILL_NODISCARD bool remove_old_files() const noexcept { return _remove_old_files; }
  QUILL_NODISCARD RotationFrequency rotation_frequency() const noexcept
  {
    return _rotation_frequency;
  }
  QUILL_NODISCARD uint32_t rotation_interval() const noexcept { return _rotation_interval; }
  QUILL_NODISCARD std::pair<std::chrono::hours, std::chrono::minutes> daily_rotation_time() const noexcept
  {
    return _daily_rotation_time;
  }
  QUILL_NODISCARD RotationNamingScheme rotation_naming_scheme() const noexcept
  {
    return _rotation_naming_scheme;
  }
  QUILL_NODISCARD bool rotation_on_creation() const noexcept { return _rotation_on_creation; }

private:
  /***/
  static std::pair<std::chrono::hours, std::chrono::minutes> _parse_daily_rotation_time(std::string const& daily_rotation_time_str)
  {
    if ((daily_rotation_time_str.size() != 5) || (daily_rotation_time_str[2] != ':'))
    {
      QUILL_THROW(
        QuillError{"Invalid daily_rotation_time_str value format. The format should be `HH:MM`."});
    }

    std::chrono::hours const hours{_parse_two_digit_time_component(daily_rotation_time_str, 0)};
    std::chrono::minutes const minutes{_parse_two_digit_time_component(daily_rotation_time_str, 3)};

    if ((hours > std::chrono::hours{23}) || (minutes > std::chrono::minutes{59}))
    {
      QUILL_THROW(
        QuillError("Invalid rotation values. The hour value should be between 00 and 23, and the "
                   "minute value should be between 00 and 59."));
    }

    return std::make_pair(hours, minutes);
  }

  /** Parses the two digits at `pos` */
  static uint32_t _parse_two_digit_time_component(std::string const& time_str, size_t pos)
  {
    char const tens = time_str[pos];
    char const ones = time_str[pos + 1];

    if ((tens < '0') || (tens > '9') || (ones < '0') || (ones > '9'))
    {
      QUILL_THROW(QuillError{
        "Invalid daily_rotation_time_str value format. Each component of the time (HH and MM) "
        "should be two digits."});
    }

    return (static_cast<uint32_t>(tens - '0') * 10u) + static_cast<uint32_t>(ones - '0');
  }

private:
  std::pair<std::chrono::hours, std::chrono::minutes> _daily_rotation_time{}; // used only by Daily rotation
  size_t _rotation_max_file_size{0};                                          // 0 means disabled
  uint32_t _max_backup_files{(std::numeric_limits<uint32_t>::max)()};         // max means disabled
  uint32_t _rotation_interval{0};                                             // 0 means disabled
  RotationFrequency _rotation_frequency{RotationFrequency::Disabled};
  RotationNamingScheme _rotation_naming_scheme{RotationNamingScheme::Index};
  bool _overwrite_rolled_files{true};
  bool _remove_old_files{true};
  bool _rotation_on_creation{false};
};

namespace detail
{
/**
 * Limits how often something that failed is tried again. It is not a part of RotatingSink because
 * MSVC compiles a template in the program that imports the module, and does not find the operators
 * of std::chrono there
 */
class RetryTimer
{
public:
  using TimePoint = std::chrono::steady_clock::time_point;

  QUILL_NODISCARD bool is_waiting(TimePoint now) const noexcept { return now < _next_attempt; }

  void start(TimePoint now) noexcept { _next_attempt = now + std::chrono::seconds{1}; }

  void reset() noexcept { _next_attempt = TimePoint{}; }

private:
  TimePoint _next_attempt{};
};

/**
 * Not a part of RotatingSink for the same reason
 * @param directory the directory
 * @param name_prefix how the file names start, as the directory can have many files of others
 * @param ec set if the directory cannot be listed in full
 * @return the entries of the directory with such a name
 */
QUILL_NODISCARD QUILL_ATTRIBUTE_COLD QUILL_MODULE_INLINE std::vector<fs::directory_entry> list_directory(
  fs::path const& directory, fs::path::string_type const& name_prefix, std::error_code& ec)
{
  std::vector<fs::directory_entry> entries;

  // Iterate with the non-throwing overloads: under QUILL_NO_EXCEPTIONS a filesystem_error
  // thrown from construction or increment would be uncatchable and terminate at startup
  for (fs::directory_iterator dir_it{directory, ec}, dir_end; !ec && (dir_it != dir_end); dir_it.increment(ec))
  {
    if (dir_it->path().filename().native().compare(0, name_prefix.size(), name_prefix) == 0)
    {
      entries.push_back(*dir_it);
    }
  }

  return entries;
}
} // namespace detail

/**
 * @brief Adds rotation to TBase, a FileSink or a class derived from it. Such a class must not declare
 * its flush_sink() final or noexcept, as this one overrides it and reports a failed rotation there.
 */
template <typename TBase>
class RotatingSink : public TBase
{
public:
  using base_type = TBase;

  /**
   * @brief Constructor.
   *
   * Creates a new instance of the RotatingSink class.
   *
   * @param filename The base file name to be used for logs.
   * @param config The sink configuration.
   * @param file_event_notifier file event notifier
   * @param start_time start time
   * @throws QuillError if the directory of the file cannot be listed. The sink finds the backups
   * of previous runs there, and without them a rotation could overwrite one. Also if rotation is
   * configured and the file name of `filename` is a symbolic link.
   */
  QUILL_ATTRIBUTE_COLD RotatingSink(fs::path const& filename, RotatingFileSinkConfig const& config,
                                    FileEventNotifier file_event_notifier = FileEventNotifier{},
                                    std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : base_type(filename, static_cast<FileSinkConfig const&>(config),
                std::move(file_event_notifier), false, start_time),
      _config(config)
  {
    _open_first_file(start_time);
  }

  /**
   * @brief Constructor for a base sink that takes a configuration of its own after its
   * FileSinkConfig, e.g. `RotatingSink<JsonFileSink>` with a JsonSinkConfig.
   *
   * @param filename The base file name to be used for logs.
   * @param config The sink configuration.
   * @param base_config The configuration of the base sink.
   * @param file_event_notifier file event notifier
   * @param start_time start time
   * @throws QuillError as the constructor above, or as the constructor of the base sink
   */
  template <typename TBaseConfig,
            typename = std::enable_if_t<std::is_constructible_v<TBase, fs::path const&, FileSinkConfig const&, TBaseConfig const&, FileEventNotifier,
                                                                bool, std::chrono::system_clock::time_point>>>
  QUILL_ATTRIBUTE_COLD RotatingSink(fs::path const& filename, RotatingFileSinkConfig const& config,
                                    TBaseConfig const& base_config,
                                    FileEventNotifier file_event_notifier = FileEventNotifier{},
                                    std::chrono::system_clock::time_point start_time = std::chrono::system_clock::now())
    : base_type(filename, static_cast<FileSinkConfig const&>(config), base_config,
                std::move(file_event_notifier), false, start_time),
      _config(config)
  {
    _open_first_file(start_time);
  }

  ~RotatingSink() override = default;

  /**
   * @brief Writes a log record, rotating the file first if needed.
   * @param record the log record
   */
  QUILL_ATTRIBUTE_HOT void write_log(LogRecord const& record) override
  {
    if (this->is_null())
    {
      base_type::write_log(record);
      return;
    }

    if (_rotate_before_write(record.log_timestamp,
                             [this, &record]() { return this->estimate_write_size(record); }))
    {
      base_type::write_log(record);
    }
  }

  /**
   * @brief Writes the bytes of a binary record, rotating the file first if needed.
   * @param record the binary record
   */
  QUILL_ATTRIBUTE_HOT void write_binary(BinaryRecord const& record) override
  {
    if (this->is_null())
    {
      base_type::write_binary(record);
      return;
    }

    // A record without bytes still goes through the time and size checks:
    // FileEventNotifier::before_write can turn it into some
    if (_rotate_before_write(record.timestamp,
                             [this, &record]() { return base_type::binary_write_size(record); }))
    {
      base_type::write_binary(record);
    }
  }

  /** @brief Flushes the file, then reports a rotation that failed */
  QUILL_ATTRIBUTE_HOT void flush_sink(SinkFlushReason flush_reason) override
  {
    base_type::flush_sink(flush_reason);

    if (QUILL_UNLIKELY(static_cast<bool>(_rotation_error)))
    {
      // Not where it fails: that would lose the record that is due for the rotation
      _report_rotation_error(this->_filename, std::exchange(_rotation_error, std::error_code{}));
    }
  }

protected:
  /**
   * Used in regression tests
   */
  virtual bool rename_file(fs::path const& previous_file, fs::path const& new_file) noexcept
  {
    return _rename_file(previous_file, new_file);
  }

private:
  QUILL_ATTRIBUTE_COLD void _check_rotation_path() const
  {
    bool const rotates = (_config.rotation_max_file_size() != 0) ||
      (_config.rotation_frequency() != RotatingFileSinkConfig::RotationFrequency::Disabled) ||
      _config.rotation_on_creation();

    std::error_code ec;
    if (rotates && !this->is_null() && fs::is_symlink(fs::symlink_status(this->_filename, ec)))
    {
      // A rotation renames the link and not its file, which the sink registry knows the sink by.
      // Requesting the same sink again would then open a second sink on the path
      QUILL_THROW(QuillError{"A rotating sink cannot rotate the symbolic link \"" +
                             detail::file_sink_path_string(this->_filename) +
                             "\". Use the path of the file it points to"});
    }
  }

  /** Opens the file of a new sink, after rotating or recovering the files of earlier runs */
  QUILL_ATTRIBUTE_COLD void _open_first_file(std::chrono::system_clock::time_point start_time)
  {
#if defined(_WIN32)
    // Windows has no /dev/null device. FileSink discards the output without opening a file, so
    // there is nothing to rotate. POSIX opens the real device below and only skips its rotation.
    if (this->is_null())
    {
      return;
    }
#endif

    _check_rotation_path();

    uint64_t const start_time_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(start_time.time_since_epoch()).count());

    _clean_and_recover_files(this->_filename, _config.open_mode(), start_time_ns);

    if (_config.rotation_frequency() != RotatingFileSinkConfig::RotationFrequency::Disabled)
    {
      // Calculate next rotation time
      _next_rotation_time = _calculate_initial_rotation_tp(start_time_ns, _config);
    }

    _open_file_timestamp = start_time_ns;
    _recover_missed_rotation(start_time_ns);
    _created_files.emplace(_created_files.begin(), this->_filename, 0, std::string{});

    // Rotate an existing startup file before the initial open so mode='w' does not truncate it.
    bool const rotation_on_creation_requested =
      _config.rotation_on_creation() && !this->is_null() && (_get_file_size(this->_filename) > 0);
    bool const can_rotate_on_creation = rotation_on_creation_requested &&
      ((_created_files.size() <= _config.max_backup_files()) || _config.overwrite_rolled_files());

    if (can_rotate_on_creation)
    {
      _rotate_closed_file(start_time_ns);
    }
    else
    {
      // If startup rotation was requested but cannot proceed, preserve the existing file and
      // continue without truncating it.
      std::string const open_mode = rotation_on_creation_requested
        ? _reopen_mode_after_failed_rotation(_config.open_mode())
        : _config.open_mode();
      this->open_file(this->_filename, open_mode);
    }

    if (!this->is_null())
    {
      this->_file_size = _get_file_size(this->_filename);
    }
  }

  /**
   * Makes the time rotation due that was missed since an earlier run last wrote to the file, so
   * that the first record rotates it. The rotations after it keep the schedule of this run. An
   * application that never runs at a rotation time would otherwise append to the same file forever.
   */
  QUILL_ATTRIBUTE_COLD void _recover_missed_rotation(uint64_t start_time_ns)
  {
    if ((_config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Disabled) ||
        (_config.open_mode().find('a') == std::string::npos) || _config.rotation_on_creation() ||
        (_get_file_size(this->_filename) == 0))
    {
      return;
    }

    uint64_t const last_write_time_ns = _get_last_write_time(this->_filename);
    if ((last_write_time_ns == 0) || (last_write_time_ns >= start_time_ns))
    {
      return;
    }

    uint64_t const missed_rotation_time = _calculate_initial_rotation_tp(last_write_time_ns, _config);
    if (missed_rotation_time <= start_time_ns)
    {
      // Due now. The next hourly or minutely rotation counts whole intervals from this time
      _next_rotation_time = (_config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Daily)
        ? missed_rotation_time
        : _next_rotation_time - _rotation_interval_ns(_config);
      _open_file_timestamp = last_write_time_ns;
    }
  }

  /**
   * @return true if the open file has records when it has this size. What the sink wrote when it
   * created the file is not a record: its header, see FileSinkConfig::set_file_header(), and the
   * bytes of FileEventNotifier::after_open. A file that the sink opened with content started
   * without those, whatever its size.
   */
  QUILL_NODISCARD bool _holds_records(uint64_t file_size) const noexcept
  {
    return file_size > this->_initial_file_size;
  }

  /**
   * Rotates the file when the record that is written next is due for a time or size rotation
   * @param record_timestamp_ns the timestamp of the record
   * @param estimate_write_size returns the size of the record in the file. Only called when size
   * rotation is configured, as estimating it can be expensive
   * @return false when the file is closed and the record is not written. Writing it would let
   * FileSink reopen the file after the rotation checks of this record ran against the closed one
   */
  template <typename TEstimateWriteSize>
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT bool _rotate_before_write(uint64_t record_timestamp_ns,
                                                                TEstimateWriteSize estimate_write_size)
  {
    if (QUILL_UNLIKELY(!this->is_open()))
    {
      // A failed reopen left no active file. Recover now, through the throttled retry in
      // _rotate_files(), rather than only when a record reaches a rotation threshold: records
      // written to the closed file are lost and never count towards it.
      _rotate_files(record_timestamp_ns);

      if (!this->is_open())
      {
        return false;
      }
    }

    bool time_rotation = false;

    if (_config.rotation_frequency() != RotatingFileSinkConfig::RotationFrequency::Disabled)
    {
      // Check if we need to rotate based on time
      time_rotation = _time_rotation(record_timestamp_ns);
    }

    if (!time_rotation && _config.rotation_max_file_size() != 0)
    {
      size_t const write_size = estimate_write_size();

      // Check if we need to rotate based on size
      QUILL_TRY { _size_rotation(write_size, record_timestamp_ns); }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        // The estimate may have cached state for this record (e.g. JsonSink caches the built
        // json message). The write is abandoned, so discard it before propagating, otherwise a
        // later record could consume the stale cached state
        base_type::discard_write_estimate();
        throw;
      }
#endif
    }

    if (QUILL_UNLIKELY(!this->is_open()))
    {
      // A rotation closed the file and could not open the new one. The record is not written, and
      // its cached estimate is discarded
      base_type::discard_write_estimate();
      return false;
    }

    if (QUILL_UNLIKELY(!_holds_records(this->_file_size)))
    {
      // The file holds no records yet, so name its backup after this record, as rotation does for
      // every later file, rather than after when the sink was created. A sparse logger's first
      // record can arrive days later.
      _open_file_timestamp = record_timestamp_ns;
    }

    return true;
  }

  /***/
  QUILL_NODISCARD bool _time_rotation(uint64_t record_timestamp_ns)
  {
    if (record_timestamp_ns >= _next_rotation_time)
    {
      // A failed rotation stays due, so it is retried after the interval of RetryTimer instead of
      // at the next scheduled rotation
      if (_rotate_files(record_timestamp_ns))
      {
        _next_rotation_time = _calculate_rotation_tp(_next_rotation_time, record_timestamp_ns, _config);
      }

      return true;
    }

    return false;
  }

  /***/
  void _size_rotation(size_t log_msg_size, uint64_t record_timestamp_ns)
  {
    uint64_t const max_file_size = _config.rotation_max_file_size();
    if ((this->_file_size > max_file_size) || (log_msg_size > (max_file_size - this->_file_size)))
    {
      _rotate_files(record_timestamp_ns);
    }
  }

  /**
   * @return false if the file was not rotated and the rotation should be retried, e.g. a rename
   * failed or a failed rotation waits for its retry interval
   */
  bool _rotate_files(uint64_t record_timestamp_ns)
  {
    // A failed rotation is retried once per interval rather than for every record, because each
    // attempt flushes, closes and reopens the file.
    auto const now = std::chrono::steady_clock::now();
    if (_rotation_retry.is_waiting(now))
    {
      return false;
    }

    if (!this->is_open())
    {
      if (this->_has_pending_replacement())
      {
        // Open the replaced file again before the rotation checks of this record, which then see
        // the new file: it is not rotated while it holds no records, and its backup is named
        // after this record
        if (this->_try_reopen_before_write())
        {
          _open_file_timestamp = record_timestamp_ns;
        }
        return false;
      }

      // A previous rotation left the sink without an open file (e.g. the disk was full when
      // reopen was attempted). Try to recover by reopening before doing anything else, so we
      // do not flush/fsync a null handle and re-enter this path again on the next write.
      _rotation_retry.start(now);
      if (!this->open_file(this->_filename, _reopen_mode_after_failed_rotation(_config.open_mode())))
      {
        // Without exceptions an open that fails returns. It is tried again after the interval
        return false;
      }

      this->_file_size = _get_file_size(this->_filename);

      if (_retry_rotation_after_close_failure)
      {
        // Keep the original backup timestamp, and the rotation due even if the failed flush left
        // the file below its size limit. The close can fail again, e.g. on a full disk, so the
        // rotation is retried after the interval rather than for every record
        this->_file_size =
          std::max<uint64_t>(this->_file_size, _config.rotation_max_file_size() + uint64_t{1});
        _retry_rotation_after_close_failure = false;
      }
      else
      {
        _rotation_retry.reset();
        _open_file_timestamp = record_timestamp_ns;
      }

      return false;
    }

    // Checked after the recovery above: a sink that may not create another backup must still
    // reopen its active file
    if ((_created_files.size() > _config.max_backup_files()) && !_config.overwrite_rolled_files())
    {
      // We have reached the max number of backup files, and we are not allowed to overwrite the
      // oldest file. Rotate again only once a backup was removed outside Quill. That check touches
      // the disk, so run it at most once per retry interval rather than for every record.
      if (_backup_limit_retry.is_waiting(now))
      {
        return true;
      }

      _backup_limit_retry.start(now);
      _forget_missing_backups();

      if (_created_files.size() > _config.max_backup_files())
      {
        return true;
      }
    }

    // The flush of the base sink, which can have records of its own to write to the file first
    QUILL_TRY { base_type::flush_sink(SinkFlushReason::Periodic); }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      if (this->_sync_failed)
      {
        // A sync that fails, e.g. on a failing disk, fails again for the next record, so the
        // rotation is retried after the interval. From the failure: a slow sync, e.g. on a
        // network file system, would take up the interval otherwise
        _delay_rotation_retry();
      }

      // The next record rotates the file
      _drop_records_after_failed_flush();
      throw;
    }
#endif

    if (QUILL_UNLIKELY(this->_sync_failed))
    {
      // Without exceptions a sync that fails returns. The rotation is retried after the interval
      _delay_rotation_retry();
      return false;
    }

    if (QUILL_UNLIKELY(!this->is_open()))
    {
      // Without exceptions a flush that fails returns. One that found the file removed has
      // closed it, and could not open it again when its directory is gone: there is no file to
      // rotate, and the next record tries to open it
      return false;
    }

    if (QUILL_UNLIKELY(this->_flush_failed) && !_drop_records_after_failed_flush())
    {
      // Without exceptions a flush that fails returns. The file holds no records, and its write
      // buffer keeps the ones it did not take: the rotation stays due. A file that holds records
      // is rotated now, without the ones it did not take
      return false;
    }

    // The rotated file is closed next, so fsync it now regardless of minimum_fsync_interval. A
    // sync that fails is retried after the interval, as above
    if (_config.fsync_enabled())
    {
      bool synced{false};

      QUILL_TRY { synced = base_type::fsync_file(true); }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        _delay_rotation_retry();
        throw;
      }
#endif

      if (!synced)
      {
        _delay_rotation_retry();
        return false;
      }
    }

    // The size is taken from the open file, which, unlike the path, needs no fsync to be current
    if (!_holds_records(this->_opened_file_size(this->_opened_file())))
    {
      // Also check the file has more than its header to better deal with full disk. The file holds
      // no records yet, so date the next backup from now rather than from when it was opened.
      _open_file_timestamp = record_timestamp_ns;
      return true;
    }

#if !defined(_WIN32)
    if (!this->_can_open_again())
    {
      // Closing the file would lose every later record. It is not rotated, and keeps growing
      _rotation_error = std::error_code{errno, std::generic_category()};
      _delay_rotation_retry();
      return false;
    }
#endif

    _retry_rotation_after_close_failure = true;

    if (!this->close_file())
    {
      // Without exceptions a close that fails returns. The file lacks a part of what was written
      // to it, e.g. what before_close wrote, so it does not take the place of a backup. The
      // rotation stays due, and the next record opens the file again
      return false;
    }

    _retry_rotation_after_close_failure = false;
    return _rotate_closed_file(record_timestamp_ns);
  }

  /**
   * The write buffer keeps the records that cannot be written to the file, e.g. the file has
   * reached the maximum size of a file or the disk is full, so every later flush would fail in
   * the same way and the file would never be rotated. They are dropped from a file that holds
   * records, as stdio dropped them: rotating the file gives the records that follow a new file
   * and, when it removes the oldest backup, room
   * @return true if the file holds records. It is rotated then, without the ones it did not take
   */
  bool _drop_records_after_failed_flush() noexcept
  {
    if (!this->is_open() || !_holds_records(this->_opened_file_size(this->_opened_file())))
    {
      return false;
    }

    this->_drop_buffered();

    // The file can end with a part of a record now. It counts as over its size limit, so that a
    // size rotation stays due for the next record whatever its size, also one without bytes, as
    // a time rotation does
    this->_file_size = std::max<uint64_t>(this->_file_size, _config.rotation_max_file_size() + uint64_t{1});

    return true;
  }

  /** A failed rotation is attempted again after the interval of RetryTimer */
  void _delay_rotation_retry() { _rotation_retry.start(std::chrono::steady_clock::now()); }

  /**
   * Opens the file of the sink after a rotation has closed it. Without exceptions an open that
   * fails returns: the sink is left without a file, which _rotate_files() opens after the
   * retry interval
   * @return false if the file was not opened
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD bool _open_file_after_rotation(std::string const& open_mode)
  {
    if (this->open_file(this->_filename, open_mode))
    {
      return true;
    }

    _delay_rotation_retry();
    this->_file_size = 0;
    return false;
  }

  /**
   * Renames a file after checking for a pending deletion at its destination. With
   * set_overwrite_rolled_files(false), also preserve untracked backups, e.g. those named with
   * another spelling of the file name on a filesystem that ignores case.
   * @return false if the file was not renamed
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD bool _rename_for_rotation(fs::path const& existing_file,
                                                                 fs::path const& renamed_file)
  {
    // A later retry of the deletion must not remove the file being moved here.
    bool is_taken = _is_pending_removal(renamed_file);

    if (!_config.overwrite_rolled_files())
    {
      // The status of the name itself: a link that leads nowhere is also a file that is there
      std::error_code ec;
      is_taken = is_taken || fs::exists(fs::symlink_status(renamed_file, ec));
    }

    if (is_taken)
    {
      _rotation_error = std::make_error_code(std::errc::file_exists);
      return false;
    }

    return rename_file(existing_file, renamed_file);
  }

  /**
   * @return false if a rename failed and the file was reopened without rotating, or if the file
   * could not be opened again, which is only returned without exceptions
   */
  QUILL_ATTRIBUTE_COLD bool _rotate_closed_file(uint64_t record_timestamp_ns)
  {
    // Retry failed deletions before looking for existing backups or reusing their names.
    _pending_removals.erase(std::remove_if(_pending_removals.begin(), _pending_removals.end(), _remove_file),
                            _pending_removals.end());

    bool rotation_succeeded = true;
    _rotation_error.clear();

    // datetime_suffix will be empty if we are using the default naming scheme
    std::string datetime_suffix;
    if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Date)
    {
      datetime_suffix =
        detail::format_datetime_string(_open_file_timestamp, _config.timezone(), "%Y%m%d");
    }
    else if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::DateAndTime)
    {
      datetime_suffix =
        detail::format_datetime_string(_open_file_timestamp, _config.timezone(), "%Y%m%d_%H%M%S");
    }

    // Renaming a missing backup would fail and abort this and every later rotation. Without a
    // backup limit the number of tracked backups is unbounded, and a rotation that names backups
    // by date only renames those with its own suffix, so only those are checked on disk.
    bool const checks_own_suffix_only =
      (_config.rotation_naming_scheme() != RotatingFileSinkConfig::RotationNamingScheme::Index) &&
      (_config.max_backup_files() == (std::numeric_limits<uint32_t>::max)());

    _forget_missing_backups(checks_own_suffix_only ? &datetime_suffix : nullptr);

    if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::DateAndTime)
    {
      _track_backups_with_date_time(datetime_suffix);

      if ((_created_files.size() > _config.max_backup_files()) && !_config.overwrite_rolled_files())
      {
        // The backups just tracked reach the backup limit, and rotating would remove the oldest of
        // them. Keep writing to the current file, as rotation does at the limit.
        if (!_open_file_after_rotation(_reopen_mode_after_failed_rotation(_config.open_mode())))
        {
          return false;
        }

        this->_file_size = _get_file_size(this->_filename);
        return true;
      }
    }

    // Track completed renames so we can undo them if a later rename fails.
    std::vector<RenameRecord> completed_renames;

    for (auto it = _created_files.rbegin(); it != _created_files.rend(); ++it)
    {
      // Index rotation increments the index of every file, date rotation only of the files with
      // the same date_time suffix. The latest file, which has no date_time suffix yet, keeps its
      // index and takes the suffix. Files of earlier dates keep their names.
      bool const increments_index =
        (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Index) ||
        (it->date_time == datetime_suffix);

      if (!increments_index && !it->date_time.empty())
      {
        continue;
      }

      uint32_t const new_index = it->index + (increments_index ? 1u : 0u);
      fs::path const existing_file = _get_filename(it->base_filename, it->index, it->date_time);
      fs::path const renamed_file = _get_filename(it->base_filename, new_index, datetime_suffix);

      if (!_rename_for_rotation(existing_file, renamed_file))
      {
        rotation_succeeded = false;
        break;
      }

      size_t const idx = static_cast<size_t>(std::distance(_created_files.begin(), it.base()) - 1);
      completed_renames.push_back({existing_file, renamed_file, idx, new_index});
    }

    if (!rotation_succeeded)
    {
      // If a reader prevents an undo, the next undo could overwrite the backup left there.
      while (!completed_renames.empty())
      {
        auto const& rec = completed_renames.back();
        if (!rename_file(rec.renamed, rec.original))
        {
          break;
        }
        completed_renames.pop_back();
      }
    }

    // Track all the renames still on disk, including those we could not undo.
    for (auto const& rec : completed_renames)
    {
      _created_files[rec.created_files_idx].index = rec.new_index;
      _created_files[rec.created_files_idx].date_time = datetime_suffix;
    }

    if (!rotation_succeeded)
    {
      _delay_rotation_retry();
      this->open_file(this->_filename, _reopen_mode_after_failed_rotation(_config.open_mode()));
      this->_file_size = _get_file_size(this->_filename);
      return false;
    }

    _prune_backups();

    // add the current file back to the list with index 0
    _created_files.emplace(_created_files.begin(), this->_filename, 0, std::string{});

    // Open file for logging. The new file holds what it was created with: its header, if one is
    // configured, and what after_open wrote
    if (!_open_file_after_rotation(_config.open_mode()))
    {
      return false;
    }

    _open_file_timestamp = record_timestamp_ns;
    this->_file_size = this->_initial_file_size;
    return true;
  }

  /**
   * Removes or recovers the backups of previous runs, as the open mode asks for
   * @throws QuillError if the directory of the file cannot be listed. Rotation without the
   * backups that are in it could overwrite them
   */
  QUILL_ATTRIBUTE_COLD void _clean_and_recover_files(fs::path const& filename, std::string const& open_mode,
                                                     uint64_t today_timestamp_ns)
  {
    // The normalized filename is absolute in practice, so resolving against the current working
    // directory only matters for relative paths. fs::current_path() can throw when the working
    // directory has been deleted, so use the non-throwing overload.
    fs::path parent_dir = filename.parent_path();

    if (parent_dir.is_relative())
    {
      std::error_code current_path_ec;
      parent_dir = fs::current_path(current_path_ec) / parent_dir;

      if (current_path_ec)
      {
        _throw_directory_not_listed(parent_dir, current_path_ec);
      }
    }

    {
      std::error_code ec;
      bool const parent_exists = fs::exists(parent_dir, ec);
      if (ec)
      {
        _throw_directory_not_listed(parent_dir, ec);
      }

      if (!parent_exists)
      {
        // Nothing to clean or recover
        return;
      }
    }

    // if we are starting in "w" mode, then we also should clean all previous log files of the previous run
    if (_config.remove_old_files() && (open_mode.find('w') != std::string::npos))
    {
      if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::DateAndTime)
      {
        // DateAndTime backups of previous runs are kept. A run that started in the same second
        // produces the same names, which _track_backups_with_date_time() handles on rotation
        return;
      }

      // Index removes every backup, Date only the backups that are named with the date of today
      std::string const today_date =
        (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Date)
        ? detail::format_datetime_string(today_timestamp_ns, _config.timezone(), "%Y%m%d")
        : std::string{};

      // _for_each_backup_name calls us after the directory scan has finished.
      _for_each_backup_name(
        parent_dir, filename,
        [this, &today_date](fs::directory_entry const& entry, ParsedRotatedFileInfo const& parsed_file_info)
        {
          if ((_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Index) ||
              (parsed_file_info.date_time == today_date))
          {
            _remove_file(entry.path());
          }
        });
    }
    else if (open_mode.find('a') != std::string::npos)
    {
      // we need to recover the rotated files of the previous runs, so that rotation continues
      // with the correct index and max_backup_files also counts files already on disk
      std::vector<FileInfo> recovered_files;

      _for_each_backup_name(
        parent_dir, filename,
        [&filename, &recovered_files](fs::directory_entry const& entry, ParsedRotatedFileInfo const& parsed_file_info)
        {
          // Only a file is a backup: a directory with the name of one must not be renamed. Checked
          // after the name, so that the unrelated entries of the directory are not looked up
          std::error_code status_ec;
          fs::file_status const entry_status = entry.status(status_ec);

          // One whose status cannot be read, e.g. on a network drive, is tracked too, so that a
          // rotation does not overwrite it
          if (fs::status_known(entry_status) && !fs::is_regular_file(entry_status))
          {
            return;
          }

          recovered_files.emplace_back(filename, parsed_file_info.index, parsed_file_info.date_time);
        });

      // sort the recovered files with the newest first; within the same date_time suffix a
      // greater index means an older file
      std::sort(recovered_files.begin(), recovered_files.end(),
                [](FileInfo const& a, FileInfo const& b)
                {
                  if (a.date_time != b.date_time)
                  {
                    return a.date_time.compare(b.date_time) > 0;
                  }
                  return a.index < b.index;
                });

      _created_files = std::move(recovered_files);
      if (_config.overwrite_rolled_files())
      {
        _prune_backups();
      }
    }
  }

  /** Called before adding the active file. Expired backups no longer participate in rotation. */
  QUILL_ATTRIBUTE_COLD void _prune_backups()
  {
    while (_created_files.size() > _config.max_backup_files())
    {
      FileInfo const& oldest = _created_files.back();
      fs::path filename = _get_filename(oldest.base_filename, oldest.index, oldest.date_time);
      if (!_remove_file(filename))
      {
        _pending_removals.push_back(std::move(filename));
      }

      _created_files.pop_back();
    }
  }

  QUILL_NODISCARD bool _is_pending_removal(fs::path const& filename) const
  {
    return std::find(_pending_removals.begin(), _pending_removals.end(), filename) !=
      _pending_removals.end();
  }

  /**
   * Calls fn for each entry of the directory that is named as a backup of filename
   * @throws QuillError if the directory cannot be listed in full. A partial listing cannot safely
   * drive the removal of old files, index rotation or backup retention
   */
  template <typename TFunction>
  QUILL_ATTRIBUTE_COLD void _for_each_backup_name(fs::path const& parent_dir,
                                                  fs::path const& filename, TFunction fn) const
  {
    // A listing can fail when another process creates or removes files in the directory at the
    // same time, e.g. NetBSD's readdir() returns EINVAL. The listing is then restarted, and fn
    // runs only for a complete one
    std::vector<std::pair<fs::directory_entry, ParsedRotatedFileInfo>> backups;
    std::error_code dir_ec;

    for (uint32_t attempt = 0; attempt < 3; ++attempt)
    {
      backups.clear();
      dir_ec.clear();

      for (fs::directory_entry const& entry :
           detail::list_directory(parent_dir, filename.stem().native(), dir_ec))
      {
        ParsedRotatedFileInfo parsed_file_info;
        if (_try_parse_rotated_file(filename, entry.path(), parsed_file_info))
        {
          backups.emplace_back(entry, std::move(parsed_file_info));
        }
      }

      if (!dir_ec)
      {
        break;
      }
    }

    if (dir_ec)
    {
      _throw_directory_not_listed(parent_dir, dir_ec);
    }

    // Not a structured binding: MSVC compiles this in the program that imports the module, where
    // std::tuple_element is not declared
    for (auto const& backup : backups)
    {
      fn(backup.first, backup.second);
    }
  }

  /***/
  QUILL_ATTRIBUTE_COLD static void _throw_directory_not_listed(fs::path const& directory,
                                                               std::error_code const& ec)
  {
    QUILL_THROW(
      QuillError{"Cannot list the directory of the rotating sink, where the backups of "
                 "previous runs are, path: " +
                 detail::file_sink_path_string(directory) + " error: " + ec.message()});
  }

  /***/
  QUILL_ATTRIBUTE_COLD static void _report_rotation_error(fs::path const& filename, std::error_code const& ec)
  {
    QUILL_THROW_OR_RETURN(
      QuillError{"Cannot rotate \"" + detail::file_sink_path_string(filename) + "\": " + ec.message()});
  }

  /**
   * Forgets backups that were removed or compressed outside Quill
   * @param date_time when not nullptr, only the backups named with this date and time are checked
   */
  QUILL_ATTRIBUTE_COLD void _forget_missing_backups(std::string const* date_time = nullptr)
  {
    _created_files.erase(
      std::remove_if(_created_files.begin(), _created_files.end(),
                     [date_time](FileInfo const& file_info)
                     {
                       if ((file_info.index == 0) && file_info.date_time.empty())
                       {
                         // the file being rotated
                         return false;
                       }

                       if (date_time && (file_info.date_time != *date_time))
                       {
                         return false;
                       }

                       std::error_code ec;
                       bool const exists = fs::exists(
                         _get_filename(file_info.base_filename, file_info.index, file_info.date_time), ec);
                       return !ec && !exists;
                     }),
      _created_files.end());
  }

  /***/
  QUILL_NODISCARD static uint64_t _get_file_size(fs::path const& filename)
  {
    std::error_code ec;
    uint64_t const size = fs::file_size(filename, ec);
    return ec ? 0 : size;
  }

  /** @return the last write time in nanoseconds since the epoch, or 0 if it is not available */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD static uint64_t _get_last_write_time(fs::path const& filename)
  {
    std::error_code ec;
    fs::file_time_type const last_write_time = fs::last_write_time(filename, ec);
    if (ec)
    {
      return 0;
    }

    // C++17 has no conversion between the file clock and the system clock, so use the file's age
    auto const age =
      std::chrono::duration_cast<std::chrono::nanoseconds>(fs::file_time_type::clock::now() - last_write_time);
    auto const now = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::system_clock::now().time_since_epoch());

    return (now.count() > age.count()) ? static_cast<uint64_t>(now.count() - age.count()) : 0;
  }

  struct ParsedRotatedFileInfo
  {
    uint32_t index{0};
    std::string date_time;
  };

  using NativeFilenameView = std::basic_string_view<fs::path::value_type>;

  /**
   * The greatest index of a backup that is recovered from an earlier run. Each rotation adds one
   * to the index of a backup, and from half of the range it cannot wrap to zero, which names the
   * active file.
   */
  static constexpr uint32_t max_backup_index{(std::numeric_limits<uint32_t>::max)() / 2u};

  // Date suffixes contain only validated ASCII digits and an optional underscore.
  static void _assign_date_suffix(std::string& result, NativeFilenameView suffix)
  {
    result.resize(suffix.size());
    std::transform(suffix.begin(), suffix.end(), result.begin(),
                   [](auto c) { return static_cast<char>(c); });
  }

  QUILL_NODISCARD static bool _parse_uint32(NativeFilenameView value, uint32_t& parsed_value) noexcept
  {
    if (value.empty())
    {
      return false;
    }

    uint64_t parsed{0};
    for (auto const c : value)
    {
      if ((c < '0') || (c > '9'))
      {
        return false;
      }

      parsed = (parsed * 10u) + static_cast<uint32_t>(c - '0');
      if (parsed > (std::numeric_limits<uint32_t>::max)())
      {
        return false;
      }
    }

    parsed_value = static_cast<uint32_t>(parsed);
    return true;
  }

  /**
   * Parses the index of a backup filename as the sink writes it: a number from 1 to
   * max_backup_index, without leading zeros. "app.0.log" and "app.01.log" are not backups of
   * "app.log".
   */
  QUILL_NODISCARD static bool _parse_index(NativeFilenameView value, uint32_t& parsed_value) noexcept
  {
    if (value.empty() || (value.front() == '0'))
    {
      return false;
    }

    return _parse_uint32(value, parsed_value) && (parsed_value <= max_backup_index);
  }

  /**
   * @return true if value is a date suffix of the naming scheme, as the sink writes it: %Y%m%d
   * for Date and %Y%m%d_%H%M%S for DateAndTime
   */
  QUILL_NODISCARD bool _is_date_suffix(NativeFilenameView value) const noexcept
  {
    auto const is_digits = [](NativeFilenameView digits)
    {
      return std::all_of(digits.begin(), digits.end(),
                         [](auto c) { return (c >= '0') && (c <= '9'); });
    };

    if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Date)
    {
      return (value.size() == 8u) && is_digits(value);
    }

    if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::DateAndTime)
    {
      return (value.size() == 15u) && (value[8] == '_') && is_digits(value.substr(0, 8)) &&
        is_digits(value.substr(9));
    }

    return false;
  }

  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD bool _try_parse_rotated_file(fs::path const& base_filename,
                                                                    fs::path const& candidate_filename,
                                                                    ParsedRotatedFileInfo& parsed_file_info) const
  {
    fs::path::string_type const base_extension = base_filename.extension().native();
    fs::path::string_type const base_stem = base_filename.stem().native();
    fs::path::string_type const candidate_name = candidate_filename.filename().native();

    // Match "<stem>.<suffix><extension>", e.g. "app.1.log", spelled as the sink writes it. The
    // index/date is parsed below.
    NativeFilenameView candidate_stem{candidate_name};

    if (!base_extension.empty())
    {
      if ((candidate_name.size() <= base_extension.size()) ||
          (candidate_name.compare(candidate_name.size() - base_extension.size(),
                                  base_extension.size(), base_extension) != 0))
      {
        return false;
      }

      candidate_stem =
        NativeFilenameView{candidate_name.data(), candidate_name.size() - base_extension.size()};
    }

    if ((candidate_stem.size() <= (base_stem.size() + 1)) ||
        (candidate_stem.compare(0, base_stem.size(), base_stem) != 0) ||
        (candidate_stem[base_stem.size()] != '.'))
    {
      return false;
    }

    NativeFilenameView const suffix{candidate_stem.data() + base_stem.size() + 1,
                                    candidate_stem.size() - base_stem.size() - 1};

    if (_config.rotation_naming_scheme() == RotatingFileSinkConfig::RotationNamingScheme::Index)
    {
      parsed_file_info.date_time.clear();
      return _parse_index(suffix, parsed_file_info.index);
    }

    // Date and DateAndTime: "<date>", or with an index "<date>.<index>". An extensionless base
    // filename puts the index first, "<index>.<date>", as the date is the extension that the
    // index is added to
    size_t const separator_pos = suffix.find('.');

    if (separator_pos == NativeFilenameView::npos)
    {
      if (!_is_date_suffix(suffix))
      {
        return false;
      }

      _assign_date_suffix(parsed_file_info.date_time, suffix);
      parsed_file_info.index = 0;
      return true;
    }

    if (suffix.find('.', separator_pos + 1) != NativeFilenameView::npos)
    {
      return false;
    }

    NativeFilenameView const first_part = suffix.substr(0, separator_pos);
    NativeFilenameView const second_part = suffix.substr(separator_pos + 1);

    if (base_extension.empty() && _is_date_suffix(first_part))
    {
      // "<date>.<index>" is the spelling of a base filename with an extension
      return false;
    }

    NativeFilenameView const date_part = base_extension.empty() ? second_part : first_part;
    NativeFilenameView const index_part = base_extension.empty() ? first_part : second_part;

    if (!_is_date_suffix(date_part) || !_parse_index(index_part, parsed_file_info.index))
    {
      return false;
    }

    _assign_date_suffix(parsed_file_info.date_time, date_part);
    return true;
  }

  /** True when there is no longer a regular file to remove. */
  static bool _remove_file(fs::path const& filename) noexcept
  {
    std::error_code ec;
    fs::file_status const status = fs::status(filename, ec);

    if (fs::is_regular_file(status))
    {
      fs::remove(filename, ec);
    }

    return !ec || (status.type() == fs::file_type::not_found);
  }

  /***/
  QUILL_NODISCARD static std::string _reopen_mode_after_failed_rotation(std::string const& open_mode)
  {
    std::string reopen_mode = open_mode;

    if (!reopen_mode.empty() && reopen_mode[0] == 'w')
    {
      reopen_mode[0] = 'a';
    }

    return reopen_mode;
  }

  /***/
  bool _rename_file(fs::path const& previous_file, fs::path const& new_file) noexcept
  {
    std::error_code ec;
    fs::rename(previous_file, new_file, ec);

    if (ec)
    {
      _rotation_error = ec;
    }

    return !ec;
  }

  /***/
  QUILL_NODISCARD static fs::path _append_index_to_filename(fs::path const& filename, uint32_t index)
  {
    if (index == 0u)
    {
      return filename;
    }

    return _append_string_to_filename(filename, std::to_string(index));
  }

  /***/
  QUILL_NODISCARD static fs::path _append_string_to_filename(fs::path const& filename, std::string const& text)
  {
    if (text.empty())
    {
      return filename;
    }

    fs::path result = filename.parent_path() / filename.stem();
    result += ".";
    result += text;
    result += filename.extension();
    return result;
  }

  /***/
  QUILL_NODISCARD static time_t _timestamp_ns_to_time_t(uint64_t timestamp_ns)
  {
    uint64_t constexpr nanoseconds_per_second{1'000'000'000u};
    uint64_t const seconds_since_epoch{timestamp_ns / nanoseconds_per_second};

    if (QUILL_UNLIKELY(seconds_since_epoch > static_cast<uint64_t>((std::numeric_limits<time_t>::max)())))
    {
      QUILL_THROW(QuillError{"timestamp is too large to represent as time_t"});
    }

    return static_cast<time_t>(seconds_since_epoch);
  }

  /***/
  QUILL_NODISCARD static uint64_t _seconds_to_nanoseconds_saturated(uint64_t seconds) noexcept
  {
    uint64_t constexpr nanoseconds_per_second{1'000'000'000u};
    uint64_t constexpr max_timestamp_ns{(std::numeric_limits<uint64_t>::max)()};

    if (QUILL_UNLIKELY(seconds > (max_timestamp_ns / nanoseconds_per_second)))
    {
      return max_timestamp_ns;
    }

    return seconds * nanoseconds_per_second;
  }

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD static uint64_t _calculate_next_daily_rotation_tp(
    time_t reference_time, RotatingFileSinkConfig const& config)
  {
    tm date;

    if (config.timezone() == Timezone::GmtTime)
    {
      detail::gmtime_rs(&reference_time, &date);
    }
    else
    {
      detail::localtime_rs(&reference_time, &date);
    }

    date.tm_hour = static_cast<decltype(date.tm_hour)>(config.daily_rotation_time().first.count());
    date.tm_min = static_cast<decltype(date.tm_min)>(config.daily_rotation_time().second.count());
    date.tm_sec = 0;

    auto to_timestamp = [&config](tm& rotation_time_tm)
    {
      if (config.timezone() == Timezone::LocalTime)
      {
        // Let mktime resolve the correct DST state for the configured wall-clock time.
        rotation_time_tm.tm_isdst = -1;
        return detail::mktime(&rotation_time_tm);
      }

      return detail::timegm(&rotation_time_tm);
    };

    time_t rotation_time = to_timestamp(date);

    if (rotation_time <= reference_time)
    {
      date.tm_mday += 1;
      // mktime may have normalized a nonexistent local time on the previous day.
      date.tm_hour = static_cast<decltype(date.tm_hour)>(config.daily_rotation_time().first.count());
      date.tm_min = static_cast<decltype(date.tm_min)>(config.daily_rotation_time().second.count());
      date.tm_sec = 0;
      rotation_time = to_timestamp(date);
    }

    return _seconds_to_nanoseconds_saturated(static_cast<uint64_t>(rotation_time));
  }

  /**
   * @return the first rotation after the given time: the next daily one, or one interval after the
   * start of the current minute or hour
   */
  QUILL_ATTRIBUTE_COLD static uint64_t _calculate_initial_rotation_tp(uint64_t start_time_ns,
                                                                      RotatingFileSinkConfig const& config)
  {
    time_t const time_now = _timestamp_ns_to_time_t(start_time_ns);

    if (config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Daily)
    {
      return _calculate_next_daily_rotation_tp(time_now, config);
    }

    tm date;

    if (config.timezone() == Timezone::GmtTime)
    {
      detail::gmtime_rs(&time_now, &date);
    }
    else
    {
      detail::localtime_rs(&time_now, &date);
    }

    // Count in seconds, because mktime() can fail for a local time that a clock change skips
    uint64_t elapsed_seconds = static_cast<uint64_t>(date.tm_sec);

    if (config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Hourly)
    {
      elapsed_seconds += static_cast<uint64_t>(date.tm_min) * 60u;
    }

    uint64_t const interval_seconds = _rotation_interval_ns(config) / 1'000'000'000u;

    return _seconds_to_nanoseconds_saturated(static_cast<uint64_t>(time_now) + interval_seconds - elapsed_seconds);
  }

  /** @return the interval of an hourly or minutely rotation */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD static uint64_t _rotation_interval_ns(RotatingFileSinkConfig const& config)
  {
    std::chrono::nanoseconds const interval =
      (config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Minutely)
      ? std::chrono::nanoseconds{std::chrono::minutes{config.rotation_interval()}}
      : std::chrono::nanoseconds{std::chrono::hours{config.rotation_interval()}};

    return static_cast<uint64_t>(interval.count());
  }

  /***/
  QUILL_ATTRIBUTE_COLD static uint64_t _calculate_rotation_tp(uint64_t previous_rotation_tp,
                                                              uint64_t record_timestamp_ns,
                                                              RotatingFileSinkConfig const& config)
  {
    if ((config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Minutely) ||
        (config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Hourly))
    {
      uint64_t const interval_ns = _rotation_interval_ns(config);

      // Advance from the previous boundary in whole intervals so that a late-triggered rotation
      // (e.g. sparse logging past a missed boundary) does not permanently shift the following
      // boundaries away from the wall-clock alignment of the initial rotation time point
      uint64_t const intervals_elapsed = (record_timestamp_ns - previous_rotation_tp) / interval_ns;
      uint64_t const intervals_to_next_rotation = intervals_elapsed + 1u;
      uint64_t const remaining_timestamp_range = (std::numeric_limits<uint64_t>::max)() - previous_rotation_tp;

      if (QUILL_UNLIKELY(intervals_to_next_rotation > (remaining_timestamp_range / interval_ns)))
      {
        return (std::numeric_limits<uint64_t>::max)();
      }

      return previous_rotation_tp + (intervals_to_next_rotation * interval_ns);
    }

    if (config.rotation_frequency() == RotatingFileSinkConfig::RotationFrequency::Daily)
    {
      return _calculate_next_daily_rotation_tp(_timestamp_ns_to_time_t(record_timestamp_ns), config);
    }

    QUILL_THROW(QuillError{"Invalid rotation frequency"});
  }

  /**
   * Tracks the DateAndTime backups named with `date_time` that the sink does not know about.
   * Startup in "w" mode keeps the backups of previous runs without tracking them, and a run that
   * started within the same second gives its backups the same names. Once tracked, rotation shifts
   * them to a greater index like the sink's own backups instead of renaming over them, so index 0
   * stays the newest backup, as append-mode recovery and backup retention expect.
   */
  QUILL_ATTRIBUTE_COLD void _track_backups_with_date_time(std::string const& date_time)
  {
    for (uint32_t index = 0;; ++index)
    {
      // Only a file is a backup: a directory with the name of one must not be renamed
      std::error_code ec;
      fs::path const filename = _get_filename(this->_filename, index, date_time);
      fs::file_status const status = fs::status(filename, ec);

      if (ec || (status.type() != fs::file_type::regular))
      {
        return;
      }

      // The list follows rotation order, which is not date_time order once local time repeats at
      // the end of daylight saving time or the clock steps back, so look for the entry everywhere
      bool const already_tracked = std::any_of(
        _created_files.begin(), _created_files.end(), [&date_time, index](FileInfo const& file_info)
        { return (file_info.date_time == date_time) && (file_info.index == index); });

      if (already_tracked || _is_pending_removal(filename))
      {
        continue;
      }

      // _created_files is ordered newest first, and within one date_time a greater index is older
      auto const position =
        std::find_if(_created_files.begin(), _created_files.end(),
                     [&date_time, index](FileInfo const& file_info)
                     {
                       return !file_info.date_time.empty() &&
                         ((file_info.date_time.compare(date_time) < 0) ||
                          ((file_info.date_time == date_time) && (file_info.index >= index)));
                     });

      _created_files.insert(position, FileInfo{this->_filename, index, date_time});
    }
  }

  /***/
  static fs::path _get_filename(fs::path filename, uint32_t index, std::string const& date_time)
  {
    if (!date_time.empty())
    {
      filename = _append_string_to_filename(filename, date_time);
    }

    if (index > 0)
    {
      filename = _append_index_to_filename(filename, index);
    }

    return filename;
  }

protected:
  struct FileInfo
  {
    FileInfo(fs::path file_base_filename, uint32_t file_index, std::string file_date_time)
      : base_filename{std::move(file_base_filename)}, date_time{std::move(file_date_time)}, index{file_index}
    {
    }

    fs::path base_filename;
    std::string date_time;
    uint32_t index;
  };

  struct RenameRecord
  {
    fs::path original;
    fs::path renamed;
    size_t created_files_idx;
    uint32_t new_index;
  };

  detail::RetryTimer _rotation_retry;     /**< After a failed rotation */
  detail::RetryTimer _backup_limit_retry; /**< Of the check for removed backups at their limit */
  /**
   * The files this sink created or recovered on startup, newest first. A std::vector, not a
   * std::deque that compiles much more code: it only changes on a rotation or a recovery
   */
  std::vector<FileInfo> _created_files;
  std::vector<fs::path> _pending_removals;
  std::error_code _rotation_error;  /**< Of the last rotation, until a flush reports it */
  uint64_t _next_rotation_time{0};  /**< The next rotation time point */
  uint64_t _open_file_timestamp{0}; /**< The timestamp of the currently open file */
  RotatingFileSinkConfig _config;
  bool _retry_rotation_after_close_failure{false};
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
