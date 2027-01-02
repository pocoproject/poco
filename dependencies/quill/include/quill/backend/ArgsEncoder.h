/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"

#include "quill/bundled/fmt/format.h"

#ifndef QUILL_MODULE
  #include <string_view>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

class DynamicFormatArgStore;
class MacroMetadata;

QUILL_END_EXPORT

namespace detail
{
/**
 * Encodes the arguments of a record for a sink that writes them instead of the message, see
 * LogRecord::encoded_args. The backend reaches it through the sink, so that a program without such
 * a sink compiles none of its code
 */
class ArgsEncoder
{
public:
  virtual ~ArgsEncoder() = default;

  /** @return true if encode() needs the format string of a statement with named arguments */
  QUILL_NODISCARD virtual bool needs_positional_format(DynamicFormatArgStore const& format_args_store) const noexcept = 0;

  /**
   * Appends the arguments to `out`
   * @param positional_format the format string without the names of its arguments. It is only read
   * when an argument has to be formatted, see needs_positional_format()
   * @return false if the record needs its message instead. `out` can then have a part of the
   * arguments, as after an exception
   */
  QUILL_NODISCARD virtual bool encode(fmtquill::detail::buffer<char>& out,
                                      MacroMetadata const& macro_metadata, std::string_view positional_format,
                                      DynamicFormatArgStore const& format_args_store) = 0;
};
} // namespace detail

QUILL_END_NAMESPACE
