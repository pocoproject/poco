/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Filesystem.h"
#include "quill/core/QuillError.h"
#include "quill/core/Spinlock.h"
#include "quill/core/ThreadPrimitives.h"

#ifndef QUILL_MODULE
  #include <algorithm>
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

/** Forward declarations **/
class FileSink;
class Sink;
class StreamSink;

QUILL_END_EXPORT

namespace detail
{
class SinkManager
{
private:
  friend class BackendWorker;

  // Returns the id of the file of a normalized path, and whether the path led to an existing file.
  // With an error string, a failure sets it and returns an empty id instead of throwing
  using FileSinkIdFunction = std::string (*)(fs::path const&, bool&, std::string*);

  // Windows file keys are UTF-8. Opaque sink names may use any encoding.
  struct SinkId
  {
    bool operator<(SinkId const& other) const noexcept
    {
      return (is_windows_file == other.is_windows_file) ? (value < other.value)
                                                        : (is_windows_file < other.is_windows_file);
    }

    bool operator==(SinkId const& other) const noexcept
    {
      return (is_windows_file == other.is_windows_file) && (value == other.value);
    }

    bool operator!=(SinkId const& other) const noexcept { return !(*this == other); }

    std::string value;
    bool is_windows_file{false};
  };

  struct SinkInfo
  {
    SinkInfo(SinkId sid, std::string name, std::weak_ptr<Sink> sptr, FileSinkIdFunction id_function)
      : sink_id(static_cast<SinkId&&>(sid)),
        sink_name(static_cast<std::string&&>(name)),
        sink_ptr(static_cast<std::weak_ptr<Sink>&&>(sptr)),
        file_sink_id(id_function)
    {
    }

    SinkId sink_id;
    std::string sink_name;
    std::weak_ptr<Sink> sink_ptr;
    FileSinkIdFunction file_sink_id{nullptr};
  };

public:
  SinkManager(SinkManager const&) = delete;
  SinkManager& operator=(SinkManager const&) = delete;

  /***/
  QUILL_EXPORT static inline SinkManager& instance() noexcept
  {
    static SinkManager instance;
    return instance;
  }

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD std::shared_ptr<Sink> get_sink(std::string const& sink_name) const
  {
    {
      LockGuard const lock{_spinlock};

      std::shared_ptr<Sink> sink = _find_sink({sink_name, false}, sink_name);
      if (sink)
      {
        return sink;
      }
    }

    // Only a file sink can be registered under a different spelling of the requested name.
    std::shared_ptr<Sink> sink = _find_file_sink(sink_name);

    if (QUILL_UNLIKELY(!sink))
    {
      QUILL_THROW(QuillError{"Sink with name \"" + sink_name + "\" does not exist"});
    }

    return sink;
  }

  /**
   * @brief get_sink() for a file sink given by path. On Windows a path can hold characters that
   * a narrow sink name, decoded with the active code page, cannot.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD std::shared_ptr<Sink> get_file_sink(fs::path const& file_path) const
  {
    std::shared_ptr<Sink> sink = _find_file_sink(file_path);

    if (QUILL_UNLIKELY(!sink))
    {
      QUILL_THROW(QuillError{"Sink with name \"" + detail::file_sink_path_string(file_path) + "\" does not exist"});
    }

    return sink;
  }

  /**
   * @brief Creates a new sink with the given name.
   * @throws QuillError if a sink with the same name already exists.
   */
  template <typename TSink, typename... Args>
  std::shared_ptr<TSink> create_sink(std::string const& sink_name, Args&&... args)
  {
    return _create_sink<ExistingSink::Reject, TSink>(
      sink_name, _normalized_file_path<TSink>(sink_name), static_cast<Args&&>(args)...);
  }

  /**
   * @brief Creates a new sink or returns an existing one with the given name.
   * @note If a compatible sink with the specified name already exists, it is returned and the
   *       provided constructor arguments are ignored.
   * @throws QuillError if an incompatible sink exists and RTTI is enabled.
   * @warning Without RTTI the type mismatch cannot be diagnosed; callers must keep sink names and
   *          requested types compatible.
   */
  template <typename TSink, typename... Args>
  std::shared_ptr<TSink> create_or_get_sink(std::string const& sink_name, Args&&... args)
  {
    return _create_sink<ExistingSink::Return, TSink>(
      sink_name, _normalized_file_path<TSink>(sink_name), static_cast<Args&&>(args)...);
  }

  /**
   * @brief create_sink() for a file sink given by path. On Windows a path can hold characters
   * that a narrow sink name, decoded with the active code page, cannot.
   */
  template <typename TSink, typename... Args>
  std::shared_ptr<TSink> create_file_sink(fs::path const& file_path, Args&&... args)
  {
    static_assert(_is_file_sink<TSink>, "TSink must derive from FileSink");

    fs::path const path = detail::normalize_file_sink_path(file_path);
    return _create_sink<ExistingSink::Reject, TSink>(detail::file_sink_path_string(path), path,
                                                     static_cast<Args&&>(args)...);
  }

  /**
   * @brief create_or_get_sink() for a file sink given by path. On Windows a path can hold
   * characters that a narrow sink name, decoded with the active code page, cannot.
   */
  template <typename TSink, typename... Args>
  std::shared_ptr<TSink> create_or_get_file_sink(fs::path const& file_path, Args&&... args)
  {
    static_assert(_is_file_sink<TSink>, "TSink must derive from FileSink");

    fs::path const path = detail::normalize_file_sink_path(file_path);
    return _create_sink<ExistingSink::Return, TSink>(detail::file_sink_path_string(path), path,
                                                     static_cast<Args&&>(args)...);
  }

  /***/
  QUILL_ATTRIBUTE_COLD uint32_t cleanup_unused_sinks()
  {
    // this needs to take a lock each time. The backend logging thread should be carefully call
    // it only when needed
    LockGuard const lock{_spinlock};

    uint32_t cnt{0};
    for (auto it = _sinks.begin(); it != _sinks.end();)
    {
      if (it->sink_ptr.expired())
      {
        it = _sinks.erase(it);
        ++cnt;
      }
      else
      {
        ++it;
      }
    }

    return cnt;
  }

private:
  /**
   * @param requested_name the name or the path of a file
   * @return the file sink that is registered for the file, or nullptr
   */
  template <typename TName>
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD QUILL_NOINLINE std::shared_ptr<Sink> _find_file_sink(TName const& requested_name) const
  {
    // Keep a file sink alive while using its normalization code, including across DLL boundaries.
    std::shared_ptr<Sink> file_sink;
    FileSinkIdFunction file_sink_id{nullptr};
    {
      LockGuard const lock{_spinlock};

      for (auto const& entry : _sinks)
      {
        if (!entry.file_sink_id)
        {
          continue;
        }

        file_sink = entry.sink_ptr.lock();
        if (file_sink)
        {
          file_sink_id = entry.file_sink_id;
          break;
        }
      }
    }

    if (!file_sink_id)
    {
      return nullptr;
    }

    // Normalize outside the lock to avoid blocking filesystem calls under the spinlock, and
    // without throwing: a name that is not a usable path simply does not match a file sink.
    fs::path const requested_path{requested_name};

    if (_use_separate_file_ids() && requested_path.is_absolute())
    {
      // Preserve exact-name lookups of a Windows file sink while its path cannot be
      // normalized, e.g. because its directory is temporarily inaccessible
      std::string const name = detail::file_sink_path_string(requested_path);
      LockGuard const lock{_spinlock};
      std::shared_ptr<Sink> sink = _find_sink_by_name(name, true);
      if (sink)
      {
        return sink;
      }
    }

    std::string error;
    fs::path const path = detail::try_normalize_file_sink_path(requested_path, false, error);

    // A path that cannot be normalized, e.g. its directory was renamed, or whose file id cannot be
    // queried, is looked up as spelled
    bool resolved{false};
    SinkId id{detail::file_sink_path_string(requested_path), _use_separate_file_ids()};
    bool has_file_id{false};

    if (error.empty() && !path.empty())
    {
      std::string file_id = file_sink_id(path, resolved, &error);
      has_file_id = error.empty();

      if (has_file_id)
      {
        id.value = static_cast<std::string&&>(file_id);
      }
    }

    LockGuard const lock{_spinlock};

    // A path that leads to an existing file only finds its sink. A Windows file and an opaque
    // sink with the same name use separate ids.
    std::shared_ptr<Sink> sink = _find_sink_by_id(id, true);
    bool const id_only = std::is_same_v<TName, fs::path> ? resolved : id.is_windows_file;
    if (sink || (has_file_id && id_only))
    {
      return sink;
    }

    // A dangling link can now point to a different missing target. Fall back to the normalized
    // path the sink was created with even though the target supplied its lookup id.
    if (has_file_id && !resolved)
    {
      id.value = detail::file_sink_path_string(path);
    }
    return _find_sink_by_name(id.value, id.is_windows_file, true);
  }

  static constexpr bool _use_separate_file_ids() noexcept
  {
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
  }

  /** FileSink and the sinks derived from it are registered by their file */
  template <typename TSink>
  static constexpr bool _is_file_sink{std::is_base_of_v<FileSink, TSink>};

  template <typename TSink>
  static SinkId _make_sink_id(std::string id)
  {
    return {static_cast<std::string&&>(id), _use_separate_file_ids() && _is_file_sink<TSink>};
  }

  template <typename TSink, typename TFileSink = FileSink>
  static FileSinkIdFunction _file_sink_id_function()
  {
    if constexpr (_is_file_sink<TSink>)
    {
#if defined(_WIN32)
      return &TFileSink::_file_sink_id;
#else
      return &_canonical_file_sink_id;
#endif
    }
    else
    {
      return nullptr;
    }
  }

  static std::string _canonical_file_sink_id(fs::path const& path, bool& resolved, std::string* /* error */)
  {
    // Resolve existing file aliases for lookup without changing the configured I/O path.
    resolved = false;

    if (!path.is_absolute())
    {
      return path.string();
    }

    fs::path const target = detail::file_sink_target(path, &resolved);
    return (target.empty() ? path : target).string();
  }

  /**
   * The id of a sink, and whether it was resolved from an existing file. Both come from the same
   * filesystem lookup: a separate existence check could see a file another caller created after
   * this id was computed for the missing file, and then miss that caller's sink.
   * On Windows the id does not depend on whether the file exists, so it is never resolved.
   */
  template <typename TSink>
  static std::string _sink_id(fs::path const& path, std::string const& normalized_name, bool& resolved)
  {
    resolved = false;
    auto const file_sink_id = _file_sink_id_function<TSink>();

    return file_sink_id ? file_sink_id(path, resolved, nullptr) : normalized_name;
  }

  template <typename TSink>
  static fs::path _normalized_file_path(std::string const& sink_name)
  {
    if constexpr (_is_file_sink<TSink>)
    {
      return detail::normalize_file_sink_path(fs::path{sink_name});
    }
    else
    {
      return {};
    }
  }

  SinkManager() = default;
  ~SinkManager() = default;

  enum class ExistingSink
  {
    Reject,
    Return
  };

  /**
   * Creates a sink. `path` is the normalized path of a file sink and empty for any other sink.
   * `sink_name` names the sink in errors. An existing sink is returned only with
   * ExistingSink::Return, so that create_sink() does not need RTTI to downcast it.
   */
  template <ExistingSink existing, typename TSink, typename... Args>
  QUILL_ATTRIBUTE_COLD std::shared_ptr<TSink> _create_sink(std::string const& sink_name,
                                                           fs::path const& path, Args&&... args)
  {
    static_assert(std::is_base_of_v<Sink, TSink>, "TSink must derive from Sink");

    SinkId const name_id =
      _make_sink_id<TSink>(path.empty() ? sink_name : detail::file_sink_path_string(path));
    bool id_only{false};
    SinkId const sink_id = _make_sink_id<TSink>(_sink_id<TSink>(path, name_id.value, id_only));

    std::shared_ptr<Sink> sink = _reserve_sink_id_for_creation(sink_name, sink_id, name_id, id_only,
                                                               existing == ExistingSink::Return);

    if constexpr (existing == ExistingSink::Return)
    {
      if (sink)
      {
#if QUILL_USE_RTTI
        if (QUILL_UNLIKELY(dynamic_cast<TSink*>(sink.get()) == nullptr))
        {
          // Callers cast the returned sink to the requested type, so returning a sink of an
          // incompatible type would be undefined behaviour
          QUILL_THROW(QuillError{"A sink named \"" + sink_name + "\" already exists with an incompatible type"});
        }
#endif

        return _downcast_sink<TSink>(static_cast<std::shared_ptr<Sink>&&>(sink));
      }
    }

    return _create_reserved_sink<TSink>(sink_id, name_id, path, static_cast<Args&&>(args)...);
  }

  /**
   * A file sink id depends on whether its file exists: a missing file is keyed by its normalized
   * path, or by the one its dangling symlink leads to. Reserve both the id and the configured name,
   * so the same path cannot get a second sink while the first is constructed, and publish under the
   * id recomputed after the file is opened.
   */
  QUILL_NODISCARD QUILL_ATTRIBUTE_COLD QUILL_NOINLINE std::shared_ptr<Sink> _reserve_sink_id_for_creation(
    std::string const& sink_name, SinkId const& sink_id, SinkId const& name_id, bool id_only, bool return_existing)
  {
    uint32_t attempt{0};
    while (true)
    {
      QUILL_TRY
      {
        LockGuard const lock{_spinlock};

        // An existing file is found by its id only: the configured name may belong to the sink of
        // another file, e.g. one a symlink pointed to before it was retargeted or replaced. A path
        // that does not resolve yet also matches the configured name of a sink created through it.
        std::shared_ptr<Sink> sink =
          id_only ? _find_sink_by_id(sink_id) : _find_sink(sink_id, name_id.value);

        if (sink)
        {
          if (return_existing)
          {
            return sink;
          }

          QUILL_THROW(
            QuillError{"Sink with name \"" + sink_name +
                       "\" already exists. "
                       "Use create_or_get_sink() if you want to retrieve the existing sink, "
                       "or choose a different name."});
        }

        // Reserve the id, then construct outside the lock because file sinks can run user callbacks.
        if (_try_mark_sink_pending(sink_id, name_id))
        {
          return nullptr;
        }
      }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        // Release the lock before an uncaught rethrow can invoke terminate().
        throw;
      }
#endif

      // Another thread constructs the sink, which can take long, e.g. to open a file on a share
      detail::backoff_wait(attempt, 100);
    }
  }

  /** True when Sink can be downcast to TSink with static_cast, i.e. not through a virtual base */
  template <typename TSink, typename = void>
  struct is_static_downcastable : std::false_type
  {
  };

  template <typename TSink>
  struct is_static_downcastable<TSink, std::void_t<decltype(static_cast<TSink*>(std::declval<Sink*>()))>>
    : std::true_type
  {
  };

  /** Returns an existing sink as TSink. Its type was checked by the caller when RTTI is available */
  template <typename TSink>
  QUILL_NODISCARD static std::shared_ptr<TSink> _downcast_sink(std::shared_ptr<Sink> sink)
  {
    if constexpr (is_static_downcastable<TSink>::value)
    {
      return std::static_pointer_cast<TSink>(static_cast<std::shared_ptr<Sink>&&>(sink));
    }
    else
    {
#if QUILL_USE_RTTI
      // A sink that inherits Sink virtually can only be downcast with dynamic_cast
      return std::dynamic_pointer_cast<TSink>(static_cast<std::shared_ptr<Sink>&&>(sink));
#else
      static_assert(
        is_static_downcastable<TSink>::value,
        "create_or_get_sink() needs RTTI for a sink that inherits quill::Sink virtually");
      return nullptr;
#endif
    }
  }

  template <typename TSink, typename TStreamSink = StreamSink, typename... Args>
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE std::shared_ptr<TSink> _create_reserved_sink(
    SinkId const& reserved_id, SinkId const& name_id, fs::path const& path, Args&&... args)
  {
    std::shared_ptr<TSink> sink;
    SinkId published_id;
    SinkId opened_file_id;
    std::string opened_file_name;
    QUILL_TRY
    {
      sink = _create_sink_instance<TSink>(path, static_cast<Args&&>(args)...);

      // Opening the file may have created a symlink's target, so recompute the id now.
      bool resolved{false};
      published_id = _make_sink_id<TSink>(_sink_id<TSink>(path, name_id.value, resolved));

      if constexpr (_is_file_sink<TSink>)
      {
        // The sink can open another file than its path, e.g. with a date suffix. That file is
        // published too, so that a lookup or a creation by its path finds the sink. The getter is
        // called through the base class, as a get_filename() overload of the sink hides it
        fs::path const& opened_path = static_cast<TStreamSink const&>(*sink).get_filename();

        if (opened_path != path)
        {
          opened_file_name = detail::file_sink_path_string(opened_path);
          opened_file_id = _make_sink_id<TSink>(_sink_id<TSink>(opened_path, opened_file_name, resolved));
        }
      }
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      _remove_pending_sink(reserved_id, name_id);
      throw;
    }
#endif

    _publish_created_sink(reserved_id, published_id, name_id, opened_file_id, opened_file_name,
                          sink, _file_sink_id_function<TSink>());
    return sink;
  }

  template <typename TSink, typename... Args>
  QUILL_ATTRIBUTE_COLD static std::shared_ptr<TSink> _create_sink_instance(QUILL_MAYBE_UNUSED fs::path const& path,
                                                                           Args&&... args)
  {
    if constexpr (_is_file_sink<TSink>)
    {
      if constexpr (std::is_constructible_v<TSink, fs::path const&, Args...>)
      {
        return std::make_shared<TSink>(path, static_cast<Args&&>(args)...);
      }
      else
      {
        // Preserve support for custom file sinks with narrow-string constructors. Pass an lvalue,
        // since such a constructor may take std::string const& and delete the rvalue overload.
        std::string const name = path.string();
        return std::make_shared<TSink>(name, static_cast<Args&&>(args)...);
      }
    }
    else
    {
      return std::make_shared<TSink>(static_cast<Args&&>(args)...);
    }
  }

  /** `opened_file_id` is empty unless the sink opened another file than its configured path */
  QUILL_ATTRIBUTE_COLD QUILL_NOINLINE void _publish_created_sink(
    SinkId const& reserved_id, SinkId const& sink_id, SinkId const& name_id, SinkId const& opened_file_id,
    std::string const& opened_file_name, std::shared_ptr<Sink> const& sink, FileSinkIdFunction file_sink_id)
  {
    QUILL_TRY
    {
      LockGuard const lock{_spinlock};
      _insert_sink(sink_id, name_id.value, sink, file_sink_id);

      if (!opened_file_id.value.empty() && (opened_file_id != sink_id))
      {
        _insert_sink(opened_file_id, opened_file_name, sink, file_sink_id);
      }

      _erase_pending_sink(reserved_id);
      _erase_pending_sink(name_id);
    }
#if !defined(QUILL_NO_EXCEPTIONS)
    QUILL_CATCH_ALL()
    {
      _remove_pending_sink(reserved_id, name_id);
      throw;
    }
#endif
  }

  void _remove_pending_sink(SinkId const& reserved_id, SinkId const& name_id) noexcept
  {
    LockGuard const lock{_spinlock};
    _erase_pending_sink(reserved_id);
    _erase_pending_sink(name_id);
  }

  /**
   * Sinks that opened the same file, e.g. a second one through a date suffix, are kept in creation
   * order under one id, so that lookups find the first one that is still alive.
   */
  void _insert_sink(SinkId const& sink_id, std::string const& sink_name,
                    std::shared_ptr<Sink> const& sink, FileSinkIdFunction file_sink_id)
  {
    auto const first =
      std::lower_bound(_sinks.begin(), _sinks.end(), sink_id,
                       [](SinkInfo const& elem, SinkId const& b) { return elem.sink_id < b; });

    auto last = first;
    while (last != _sinks.end() && last->sink_id == sink_id)
    {
      ++last;
    }

    // Drop the expired entries of the id, so that recreating a sink keeps one entry
    auto const expired_begin =
      std::remove_if(first, last, [](SinkInfo const& elem) { return elem.sink_ptr.expired(); });
    auto const insert_it = _sinks.erase(expired_begin, last);

    _sinks.insert(insert_it, SinkInfo{sink_id, sink_name, sink, file_sink_id});
  }

  QUILL_NODISCARD bool _is_sink_pending(SinkId const& key) const noexcept
  {
    auto const search_it = std::lower_bound(_pending_sink_ids.begin(), _pending_sink_ids.end(), key);
    return (search_it != _pending_sink_ids.end()) && (*search_it == key);
  }

  QUILL_NODISCARD bool _try_mark_sink_pending(SinkId const& sink_id, SinkId const& name_id)
  {
    if (_is_sink_pending(sink_id) || _is_sink_pending(name_id))
    {
      return false;
    }

    _pending_sink_ids.insert(
      std::lower_bound(_pending_sink_ids.begin(), _pending_sink_ids.end(), sink_id), sink_id);

    if (name_id != sink_id)
    {
      QUILL_TRY
      {
        _pending_sink_ids.insert(
          std::lower_bound(_pending_sink_ids.begin(), _pending_sink_ids.end(), name_id), name_id);
      }
#if !defined(QUILL_NO_EXCEPTIONS)
      QUILL_CATCH_ALL()
      {
        _erase_pending_sink(sink_id);
        throw;
      }
#endif
    }

    return true;
  }

  void _erase_pending_sink(SinkId const& id) noexcept
  {
    auto search_it = std::lower_bound(_pending_sink_ids.begin(), _pending_sink_ids.end(), id);

    if (search_it != _pending_sink_ids.end() && *search_it == id)
    {
      _pending_sink_ids.erase(search_it);
    }
  }

  /** @param file_sinks_only true to find the sink only if it is registered as the sink of a file */
  QUILL_NODISCARD std::shared_ptr<Sink> _find_sink_by_id(SinkId const& sink_id,
                                                         bool file_sinks_only = false) const noexcept
  {
    for (auto search_it =
           std::lower_bound(_sinks.begin(), _sinks.end(), sink_id,
                            [](SinkInfo const& elem, SinkId const& b) { return elem.sink_id < b; });
         (search_it != _sinks.end()) && (search_it->sink_id == sink_id); ++search_it)
    {
      if (file_sinks_only && !search_it->file_sink_id)
      {
        continue;
      }

      std::shared_ptr<Sink> sink = search_it->sink_ptr.lock();
      if (sink)
      {
        return sink;
      }
    }

    return nullptr;
  }

  /***/
  QUILL_NODISCARD std::shared_ptr<Sink> _find_sink(SinkId const& id, std::string const& name) const noexcept
  {
    std::shared_ptr<Sink> sink = _find_sink_by_id(id);

    return sink ? sink : _find_sink_by_name(name, id.is_windows_file);
  }

  QUILL_NODISCARD std::shared_ptr<Sink> _find_sink_by_name(std::string const& name, bool is_windows_file,
                                                           bool file_sinks_only = false) const noexcept
  {
    for (auto const& entry : _sinks)
    {
      if (entry.sink_id.is_windows_file == is_windows_file && entry.sink_name == name &&
          (!file_sinks_only || entry.file_sink_id))
      {
        if (auto sink = entry.sink_ptr.lock())
        {
          return sink;
        }
      }
    }

    return nullptr;
  }

private:
  std::vector<SinkInfo> _sinks;
  std::vector<SinkId> _pending_sink_ids;
  mutable Spinlock _spinlock;
};
} // namespace detail

QUILL_END_NAMESPACE
