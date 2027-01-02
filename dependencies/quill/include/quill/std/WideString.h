/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#if defined(_WIN32)
  #include "quill/core/Attributes.h"
  #include "quill/core/Codec.h"
  #include "quill/core/Common.h"
  #include "quill/core/DynamicFormatArgStore.h"
  #include "quill/core/InlinedVector.h"

  #include "quill/bundled/fmt/format.h"

  #ifndef QUILL_MODULE
    #include <cstddef>
    #include <cstdint>
    #include <cstring>
    #include <cwchar>
    #include <limits>
    #include <string>
    #include <string_view>
    #include <type_traits>
  #endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/** Specialization for wide strings, decoded on the backend as UTF-8 **/
template <typename T>
struct Codec<T, std::enable_if_t<detail::is_wide_string_v<T>>>
{
  /** Marks the built-in codec, see detail::framed_record_v */
  using quill_builtin_codec = Codec;

  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, T const& arg)
  {
    size_t len;

    if constexpr (std::disjunction_v<std::is_same<T, wchar_t*>, std::is_same<T, wchar_t const*>>)
    {
      // Match the narrow-string codec behavior and treat nullptr as an empty string.
      len = arg ? wcslen(arg) : 0;
    }
    else
    {
      len = arg.size();
    }

    // The length is stored as uint32_t on the wire. Clamp before casting so a release
    // build cannot truncate-then-overflow when given a pathologically large string.
    constexpr size_t max_len = (std::numeric_limits<uint32_t>::max)();
    QUILL_ASSERT(
      len <= max_len,
      "Wide string length exceeds uint32_t max in Codec<std::wstring>::compute_encoded_size()");
    if (QUILL_UNLIKELY(len > max_len))
    {
      len = max_len;
    }

    uint32_t const len_u32 = static_cast<uint32_t>(len);
    conditional_arg_size_cache.push_back(len_u32);

    // also include the size of the string in the buffer as a separate variable
    // we can retrieve it when we decode. We do not store the null terminator in the buffer.
    // sizeof(wchar_t) is at most 4, so len_u32 * sizeof(wchar_t) fits in size_t on every
    // platform we support after the clamp above.
    return sizeof(uint32_t) + (static_cast<size_t>(len_u32) * sizeof(wchar_t));
  }

  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, T const& arg) noexcept
  {
    // The wide string size in bytes
    uint32_t const len = conditional_arg_size_cache[conditional_arg_size_cache_index++];
    std::memcpy(buffer, &len, sizeof(len));
    buffer += sizeof(len);

    size_t const size_in_bytes = len * sizeof(wchar_t);
    wchar_t const* data;

    if constexpr (std::disjunction_v<std::is_same<T, wchar_t*>, std::is_same<T, wchar_t const*>>)
    {
      data = arg;
    }
    else
    {
      data = arg.data();
    }

    // A null pointer has length 0. Checking the pointer and not the length avoids GCC's -Wnonnull
    if (data != nullptr)
    {
      // copy the string, no need to zero terminate it as we got the length and e.g a wstring_view
      // might not always be zero terminated
      std::memcpy(buffer, data, size_in_bytes);
    }

    buffer += size_in_bytes;
  }

  static std::wstring_view decode_arg(std::byte*& buffer)
  {
    uint32_t len;
    std::memcpy(&len, buffer, sizeof(len));
    buffer += sizeof(len);
    // This view may be unaligned. utf8_encode copies the bytes to aligned storage before reading.
    auto arg = std::wstring_view{reinterpret_cast<wchar_t const*>(buffer), len};
    buffer += len * sizeof(wchar_t);
    return arg;
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    std::wstring_view const arg = decode_arg(buffer);

    if (QUILL_LIKELY(args_store != nullptr))
    {
      args_store->push_back(detail::utf8_encode(reinterpret_cast<std::byte const*>(arg.data()), arg.size()));
    }
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE

#endif
