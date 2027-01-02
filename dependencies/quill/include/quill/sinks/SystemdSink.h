/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/MacroMetadata.h" // IWYU pragma: export
#include "quill/core/QuillError.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/Sink.h" // IWYU pragma: export

#include <array>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <syslog.h>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @note IMPORTANT: Handling Macro Collisions between syslog.h and Quill
 *
 * SystemdSink includes syslog.h for the priorities of the journal, and syslog.h defines macros such
 * as LOG_INFO and others that conflict with Quill's LOG_ macros.
 *
 * To resolve this issue, consider one of the following solutions:
 *
 * 1. **Include SystemdSink in a .cpp file only:**
 *    Instantiate the SystemdSink in a source file rather than a header file. This ensures that
 *    syslog.h is only included in that specific translation unit, avoiding collisions in other
 *    files where you want to use the unprefixed Quill LOG_ macros.
 *
 * 2. **Define a preprocessor flag:** `QUILL_DISABLE_NON_PREFIXED_MACROS`.
 *    When this flag is defined, Quill will disable its unprefixed LOG_ macros. Instead, you must
 *    use the longer QUILL_LOG_ macros. This approach allows Quill and syslog.h to coexist in the
 *    same translation unit.
 *
 * Alternatively, you can combine both approaches if you include SystemdSink in a .cpp file where
 * you also intend to use the LOG_ macros.
 *
 * However, the first solution is generally preferable, as it lets you take advantage of the
 * more concise LOG_ macros without additional typing.
 */

/**
 * @brief Holds the configuration options for the SystemdSink.
 *
 * This configuration class allows you to set various parameters that determine how log messages are
 * mapped and sent to the systemd journal.
 */
class SystemdSinkConfig
{
public:
  /**
   * @brief Sets the SYSLOG_IDENTIFIER of every message, typically the program name. The name of
   * the logger is used when it is empty, which it is by default.
   * @param identifier The identifier string.
   */
  QUILL_ATTRIBUTE_COLD void set_identifier(std::string const& identifier)
  {
    _identifier = identifier;
  }

  /**
   * @brief Enables or disables message formatting.
   * If enabled, the log message will be formatted using the specified
   * PatternFormatter before being sent to systemd.
   * @param format_message Set to true to format the message; false otherwise.
   */
  QUILL_ATTRIBUTE_COLD void set_format_message(bool format_message)
  {
    _format_message = format_message;
  }

  /**
   * @brief Sets the mapping from quill log levels to systemd levels.
   * This mapping determines which systemd level is used for each quill log level.
   * @param mapping An array of LogLevelCount integers representing systemd levels, one per LogLevel value.
   */
  QUILL_ATTRIBUTE_COLD void set_log_level_mapping(std::array<int, LogLevelCount> mapping)
  {
    _log_level_mapping = mapping;
  }

  /** Getters **/
  QUILL_NODISCARD std::string const& identifier() const noexcept { return _identifier; }
  QUILL_NODISCARD bool should_format_message() const noexcept { return _format_message; }
  QUILL_NODISCARD int get_systemd_level(quill::LogLevel level) const
  {
    return _log_level_mapping[static_cast<size_t>(level)];
  }

private:
  std::string _identifier;
  std::array<int, LogLevelCount> _log_level_mapping = {
    // Mapping from quill log levels to systemd levels:
    /* "TRACE_L3" */ LOG_DEBUG,   /* "TRACE_L2" */ LOG_DEBUG,
    /* "TRACE_L1" */ LOG_DEBUG,   /* "DEBUG"    */ LOG_DEBUG,
    /* "INFO"     */ LOG_INFO,    /* "NOTICE"   */ LOG_NOTICE,
    /* "WARNING"  */ LOG_WARNING, /* "ERROR"    */ LOG_ERR,
    /* "CRITICAL" */ LOG_CRIT,    /* "BACKTRACE"*/ LOG_INFO,
    /* "NONE"     */ LOG_INFO};
  bool _format_message{false};
};

/**
 * @brief A sink that writes log messages to the systemd journal, on Linux.
 *
 * Each record is a datagram of the journal's native protocol, as sd_journal_send() of libsystemd
 * sends it, so the sink needs no libsystemd: the fields MESSAGE, PRIORITY, TID, SYSLOG_IDENTIFIER,
 * CODE_FILE, CODE_LINE and CODE_FUNC. As with sd_journal_send(), a value ends at its first NUL
 * byte and the spaces, tabs and new lines at its end are left out.
 *
 * A record larger than a datagram is passed to journald in a sealed memfd, which needs Linux 3.17.
 * Without journald, e.g. in a container, records are discarded without an error, as
 * sd_journal_send() discards them. Other failures, e.g. a journald that stopped, are reported
 * through BackendOptions::error_notifier. A send waits while the queue of journald is full.
 */
class SystemdSink : public quill::Sink
{
public:
  /**
   * @brief Constructs a SystemdSink with the given configuration. The socket to journald is
   * created with the first record, and a failure to create it is reported as a failed send.
   * @param config The configuration options for the SystemdSink. Defaults to a default-configured SystemdSinkConfig.
   */
  explicit SystemdSink(SystemdSinkConfig config = SystemdSinkConfig{})
    : SystemdSink(std::move(config), "/run/systemd/journal/socket")
  {
  }

  /***/
  ~SystemdSink() override
  {
    if (_socket >= 0)
    {
      ::close(_socket);
    }
  }

  /**
   * @brief Sends the record to the journal
   */
  void write_log(LogRecord const& record) override
  {
    // Choose between formatted log statement or raw log message
    std::string_view const message = _config.should_format_message() ? record.log_statement : record.log_message;
    std::string_view const identifier =
      _config.identifier().empty() ? record.logger_name : std::string_view{_config.identifier()};

    // Up to 11 characters of an int
    char priority[16];
    auto const priority_end =
      std::to_chars(priority, priority + sizeof(priority), _config.get_systemd_level(record.log_level))
        .ptr;

    _datagram.clear();
    _append_field("MESSAGE", message);
    _append_field("PRIORITY", std::string_view{priority, static_cast<size_t>(priority_end - priority)});
    _append_field("TID", record.thread_id);
    _append_field("SYSLOG_IDENTIFIER", identifier);
    _append_field("CODE_FILE", record.log_metadata->file_name());
    _append_field("CODE_LINE", record.log_metadata->line());
    _append_field("CODE_FUNC", record.log_metadata->caller_function());

    _send();
  }

  /***/
  void flush_sink(SinkFlushReason) noexcept override {}

protected:
  /**
   * @brief For a derived sink, e.g. of a test, that sends the records to the socket at
   * `socket_path` rather than to the one of journald
   * @throws QuillError if the path is too long for a socket
   */
  SystemdSink(SystemdSinkConfig config, std::string_view socket_path) : _config(std::move(config))
  {
    _address.sun_family = AF_UNIX;

    if (socket_path.size() >= sizeof(_address.sun_path))
    {
      QUILL_THROW(QuillError{"The socket path of SystemdSink is too long: " + std::string{socket_path}});
    }

    std::memcpy(_address.sun_path, socket_path.data(), socket_path.size());
  }

private:
  /**
   * Appends a field, `NAME=value` followed by a new line. A value with a new line is written as the
   * name, a new line, its size in 64-bit little endian, the value and a new line. As
   * sd_journal_send() formats a field with "NAME=%.*s" and strips it, the value ends at its first
   * NUL byte, without the spaces, tabs and new lines at its end.
   */
  void _append_field(std::string_view name, std::string_view value)
  {
    value = value.substr(0, value.find('\0'));
    value = value.substr(0, value.find_last_not_of(" \t\r\n") + 1);

    _datagram.append(name);

    if (value.find('\n') == std::string_view::npos)
    {
      _datagram += '=';
    }
    else
    {
      _datagram += '\n';

      uint64_t const size = value.size();
      for (uint32_t byte = 0; byte < sizeof(size); ++byte)
      {
        _datagram += static_cast<char>((size >> (8u * byte)) & 0xFFu);
      }
    }

    _datagram.append(value);
    _datagram += '\n';
  }

  /** Sends the datagram, or a memfd with it when it is too large for one */
  void _send()
  {
    if (_socket < 0)
    {
      // Created with the first record and kept, so that a failure is reported, and retried, as a
      // failed send is
      _socket = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);

      if (_socket < 0)
      {
        int const error = errno;
        QUILL_THROW_OR_RETURN(
          QuillError{"Failed to create a socket for the systemd journal, " + _error_message(error)});
      }

      // 8 MiB, as sd_journal_send() asks for, so that a large record fits in a datagram. The kernel
      // limits it to net.core.wmem_max, and a smaller buffer only passes more records in a memfd
      int const send_buffer_size{8 * 1024 * 1024};
      (void)::setsockopt(_socket, SOL_SOCKET, SO_SNDBUF, &send_buffer_size, sizeof(send_buffer_size));
    }

    ssize_t sent{0};
    do
    {
      sent = ::sendto(_socket, _datagram.data(), _datagram.size(), MSG_NOSIGNAL,
                      reinterpret_cast<sockaddr const*>(&_address), sizeof(_address));
    } while ((sent < 0) && (errno == EINTR));

    if (sent >= 0)
    {
      return;
    }

    int const error = errno;

    if ((error == EMSGSIZE) || (error == ENOBUFS))
    {
      // Too large for a datagram
      _send_in_memfd();
      return;
    }

    // Without journald its socket does not exist, which is not an error, as for sd_journal_send()
    if (error != ENOENT)
    {
      QUILL_THROW_OR_RETURN(QuillError{"Failed to send to the systemd journal, " + _error_message(error)});
    }
  }

  /**
   * Writes the datagram to a memfd that is sealed, so that journald can map it, and sends the memfd
   * in an empty datagram
   */
  void _send_in_memfd()
  {
    // The flags of sd_journal_send() before systemd 254, as journald before 254 refuses a memfd of
    // MFD_NOEXEC_SEAL, which has one seal more. Linux 6.3 to 6.5 with vm.memfd_noexec=2 rejects
    // them with EINVAL, and the memfd is then created with MFD_NOEXEC_SEAL
    int memfd = _create_memfd(_memfd_flags);
    if ((memfd < 0) && (errno == EINVAL))
    {
      memfd = _create_memfd(_memfd_flags | _memfd_noexec_seal);
    }

    if (memfd < 0)
    {
      int const error = errno;
      QUILL_THROW_OR_RETURN(
        QuillError{"Failed to create a memfd for the systemd journal, " + _error_message(error)});
    }

    int const error = _write_and_send_memfd(memfd);
    ::close(memfd);

    if ((error != 0) && (error != ENOENT))
    {
      QUILL_THROW_OR_RETURN(
        QuillError{"Failed to send a memfd to the systemd journal, " + _error_message(error)});
    }
  }

  /** @return 0, or the errno of the call that failed */
  QUILL_NODISCARD int _write_and_send_memfd(int memfd) noexcept
  {
    size_t written{0};

    while (written < _datagram.size())
    {
      ssize_t const result = ::write(memfd, _datagram.data() + written, _datagram.size() - written);

      if (result < 0)
      {
        if (errno == EINTR)
        {
          continue;
        }

        return errno;
      }

      written += static_cast<size_t>(result);
    }

    if (::fcntl(memfd, _add_seals, _seals) != 0)
    {
      return errno;
    }

    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};

    msghdr message{};
    message.msg_name = &_address;
    message.msg_namelen = sizeof(_address);
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    cmsghdr* const header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(header), &memfd, sizeof(int));

    ssize_t sent{0};
    do
    {
      sent = ::sendmsg(_socket, &message, MSG_NOSIGNAL);
    } while ((sent < 0) && (errno == EINTR));

    return (sent < 0) ? errno : 0;
  }

  /**
   * @return a memfd created with `flags`, or -1 with errno set. It is created with syscall() rather
   * than with memfd_create(), which glibc has only since 2.27
   */
  QUILL_NODISCARD static int _create_memfd(QUILL_MAYBE_UNUSED unsigned int flags) noexcept
  {
#if defined(SYS_memfd_create)
    return static_cast<int>(::syscall(SYS_memfd_create, "quill-journal", flags));
#elif defined(__NR_memfd_create)
    return static_cast<int>(::syscall(__NR_memfd_create, "quill-journal", flags));
#else
    errno = ENOSYS;
    return -1;
#endif
  }

  QUILL_NODISCARD static std::string _error_message(int error)
  {
    return "errno: " + std::to_string(error) + " error: " + std::strerror(error);
  }

private:
  // The values of the Linux API, where the C library does not define them
#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING)
  static constexpr unsigned int _memfd_flags{MFD_CLOEXEC | MFD_ALLOW_SEALING};
#else
  static constexpr unsigned int _memfd_flags{0x0001U | 0x0002U};
#endif

#if defined(MFD_NOEXEC_SEAL)
  static constexpr unsigned int _memfd_noexec_seal{MFD_NOEXEC_SEAL};
#else
  static constexpr unsigned int _memfd_noexec_seal{0x0008U};
#endif

#if defined(F_ADD_SEALS) && defined(F_SEAL_SEAL) && defined(F_SEAL_SHRINK) &&                      \
  defined(F_SEAL_GROW) && defined(F_SEAL_WRITE)
  static constexpr int _add_seals{F_ADD_SEALS};
  static constexpr int _seals{F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL};
#else
  static constexpr int _add_seals{1033};
  static constexpr int _seals{0x0002 | 0x0004 | 0x0008 | 0x0001};
#endif

  sockaddr_un _address{};
  std::string _datagram;
  SystemdSinkConfig _config;
  int _socket{-1};
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
