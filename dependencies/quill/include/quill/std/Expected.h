/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#include "quill/core/Attributes.h"
#include "quill/core/Codec.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/InlinedVector.h"

#include "quill/bundled/fmt/format.h"
#include "quill/bundled/fmt/std.h"

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <type_traits>
  #include <utility>

  #if __has_include(<version>)
    #include <version>
  #endif

  #if defined(__cpp_lib_expected)
    #include <expected>
  #endif
#endif

#if defined(__cpp_lib_expected)

  // GCC takes the error of a constant with a value, and the value of one with an error, for uninitialized
  #if defined(__GNUC__) && !defined(__clang__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
  #endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

template <typename T, typename E>
struct Codec<std::expected<T, E>>
{
private:
  // Strip cv qualifiers so that e.g. std::expected<int const, E> uses the codec of int
  using Value = detail::remove_cvref_t<T>;

public:
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, std::expected<T, E> const& arg)
  {
    size_t total_size{sizeof(bool)};

    if (!arg.has_value())
    {
      total_size += Codec<E>::compute_encoded_size(conditional_arg_size_cache, arg.error());
    }
    else if constexpr (!std::is_void_v<T>)
    {
      total_size += Codec<Value>::compute_encoded_size(conditional_arg_size_cache, *arg);
    }

    return total_size;
  }

  template <typename Arg>
  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, Arg&& arg)
  {
    Codec<bool>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, arg.has_value());

    if (!arg.has_value())
    {
      Codec<E>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index,
                       std::forward<Arg>(arg).error());
    }
    else if constexpr (!std::is_void_v<T>)
    {
      Codec<Value>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index,
                           *std::forward<Arg>(arg));
    }
  }

  static auto decode_arg(std::byte*& buffer)
  {
    using DecodedError = detail::remove_cvref_t<decltype(detail::decode_element<E>(buffer))>;
    bool const has_value = Codec<bool>::decode_arg(buffer);

    if constexpr (std::is_void_v<T>)
    {
      using Decoded = std::expected<void, DecodedError>;
      return has_value ? Decoded{} : _decode_error<Decoded>(buffer);
    }
    else
    {
      using DecodedValue = detail::remove_cvref_t<decltype(detail::decode_element<Value>(buffer))>;
      using Decoded = std::expected<DecodedValue, DecodedError>;

      if (has_value)
      {
        auto value = detail::decode_element<Value>(buffer);
        return Decoded{std::in_place, detail::move_if_movable(value)};
      }

      return _decode_error<Decoded>(buffer);
    }
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    args_store->push_back(decode_arg(buffer));
  }

private:
  template <typename TDecoded>
  static TDecoded _decode_error(std::byte*& buffer)
  {
    auto error = detail::decode_element<E>(buffer);
    return TDecoded{std::unexpect, detail::move_if_movable(error)};
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE

  #if defined(__GNUC__) && !defined(__clang__)
    #pragma GCC diagnostic pop
  #endif

#endif
