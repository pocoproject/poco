/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#include "quill/core/Attributes.h"
#include "quill/core/Codec.h"
#include "quill/core/InlinedVector.h"
#include "quill/std/detail/SequenceCodec.h"

#include "quill/bundled/fmt/std.h"

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <deque>
  #include <memory>
  #include <type_traits>

  #if __has_include(<version>)
    #include <version>
  #endif

  #if defined(__cpp_lib_span)
    #include <span>
  #endif
#endif

#if defined(__cpp_lib_span)

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * Copies the elements, so that the span can refer to data that changes after the log statement.
 * They are decoded to a std::deque, because a std::vector converts to a span again, e.g. in an
 * array of spans, which then refers to the elements of a vector that no longer exists.
 */
template <typename T, size_t Extent>
struct Codec<std::span<T, Extent>>
  : detail::SequenceCodec<std::deque, std::remove_cv_t<T>, std::allocator<std::remove_cv_t<T>>>
{
private:
  using Element = std::remove_cv_t<T>;

  static constexpr bool is_copied_whole = std::is_arithmetic_v<Element> || std::is_same_v<Element, std::byte>;

public:
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, std::span<T, Extent> const& arg)
  {
    size_t total_size{sizeof(size_t)};

    if constexpr (is_copied_whole)
    {
      total_size += arg.size_bytes();
    }
    else
    {
      for (T const& elem : arg)
      {
        total_size += Codec<Element>::compute_encoded_size(conditional_arg_size_cache, elem);
      }
    }

    return total_size;
  }

  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, std::span<T, Extent> const& arg)
  {
    Codec<size_t>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, arg.size());

    if constexpr (is_copied_whole)
    {
      if (!arg.empty())
      {
        std::memcpy(buffer, arg.data(), arg.size_bytes());
      }

      buffer += arg.size_bytes();
    }
    else
    {
      // A temporary span does not own its elements, so they are copied and never moved
      for (T const& elem : arg)
      {
        Codec<Element>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, elem);
      }
    }
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE

#endif
