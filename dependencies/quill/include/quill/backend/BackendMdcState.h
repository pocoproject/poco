/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <map>
  #include <memory>
  #include <string>
  #include <string_view>
  #include <utility>
  #include <vector>
#endif

#include "quill/backend/BackendOptions.h"
#include "quill/core/Attributes.h"

QUILL_BEGIN_NAMESPACE

namespace detail
{
/** Records and backtraces retain the fields in effect when the backend read them. */
struct MdcSnapshot
{
  std::string formatted;
  std::vector<std::pair<std::string, std::string>> fields;
};

class BackendMdcState
{
public:
  void set(std::string_view key, std::string_view value)
  {
    _fields[std::string{key}] = std::string{value};
  }

  // C++17 std::map::erase requires an owning key here.
  void erase(std::string_view key) { _fields.erase(std::string{key}); }

  void push() { _scopes.push_back(_fields); }

  void pop()
  {
    _fields.swap(_scopes.back());
    _scopes.pop_back();
    _snapshot.reset(); // A failed rebuild must not leak fields from the scope that just ended.
  }

  void clear() { _fields.clear(); }

  QUILL_NODISCARD bool scoped() const noexcept { return !_scopes.empty(); }

  QUILL_NODISCARD std::shared_ptr<MdcSnapshot const> const& snapshot() const noexcept
  {
    return _snapshot;
  }

  QUILL_NODISCARD bool empty() const noexcept { return _fields.empty(); }

  void rebuild_formatted_mdc(MdcFormat const& format)
  {
    if (_fields.empty())
    {
      _snapshot.reset();
      return;
    }

    // Publish both representations together, once per update.
    auto next = std::make_shared<MdcSnapshot>();
    next->fields.reserve(_fields.size());
    next->formatted.append(format.prefix);

    for (auto const& [key, value] : _fields)
    {
      if (!next->fields.empty())
      {
        next->formatted.append(format.field_separator);
      }
      next->fields.emplace_back(key, value);
      next->formatted.append(key);
      next->formatted.append(format.key_value_separator);
      _append_value(next->formatted, value);
    }

    next->formatted.append(format.suffix);
    _snapshot = std::move(next);
  }

private:
  /** Writes line breaks as \n and \r: what follows one could pass for a record of its own */
  static void _append_value(std::string& out, std::string_view value)
  {
    for (size_t pos = value.find_first_of("\r\n"); pos != std::string_view::npos;
         pos = value.find_first_of("\r\n"))
    {
      out.append(value.substr(0, pos));
      out.append(value[pos] == '\n' ? "\\n" : "\\r");
      value.remove_prefix(pos + 1);
    }

    out.append(value);
  }

private:
  std::map<std::string, std::string> _fields;
  std::vector<decltype(_fields)> _scopes;
  std::shared_ptr<MdcSnapshot const> _snapshot;
};
} // namespace detail

QUILL_END_NAMESPACE
