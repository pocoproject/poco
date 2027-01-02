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
#include "quill/bundled/fmt/ranges.h"

#ifndef QUILL_MODULE
  #include <array>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <iterator>
  #include <type_traits>
  #include <utility>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
/** Shared by built-in arrays and std::array. A raw char array uses the string codec instead. */
template <typename Array, typename Element, size_t N>
struct ArrayCodec
{
private:
  // Rebuild the declared type when possible, e.g. std::string from std::string_view, so
  // decode_members() can assign the array. Defer codec lookup until the application uses it.
  template <typename U>
  using DecodedElement =
    detail::remove_cvref_t<decltype(detail::decode_element<U>(std::declval<std::byte*&>()))>;

  // An array of immovable objects (e.g. std::atomic) cannot enter the argument
  // store. Keep each decoded value instead.
  template <typename U>
  using ArrayElement =
    std::conditional_t<std::is_constructible_v<U, DecodedElement<U>> && (std::is_move_constructible_v<U> || std::is_copy_constructible_v<U>),
                       U, DecodedElement<U>>;

  template <size_t... Indices>
  static auto decode_array_impl(std::byte*& buffer, std::index_sequence<Indices...>)
  {
    // The outer braced list preserves left-to-right evaluation of the decode calls. Construct each
    // element with parentheses so an initializer_list constructor cannot wrap the decoded value.
    return std::array<ArrayElement<Element>, N>{
      {((void)Indices, ArrayElement<Element>(detail::decode_element<Element>(buffer)))...}};
  }

public:
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, Array const& arg)
  {
    if constexpr (std::is_arithmetic_v<Element>)
    {
      // Built-in arithmetic types don't require iteration.
      // Note: Enums are excluded as they may have custom Codecs (e.g., DirectFormatCodec)
      return sizeof(Element) * N;
    }
    else
    {
      // For other complex types it's essential to determine the exact size of each element.
      // For instance, in the case of a collection of std::string, we need to know the exact size
      // of each string as we will be copying them directly to our queue buffer.
      size_t total_size{0};

      for (auto const& elem : arg)
      {
        total_size += Codec<Element>::compute_encoded_size(conditional_arg_size_cache, elem);
      }

      return total_size;
    }
  }

  template <typename Arg>
  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, Arg&& arg)
  {
    if constexpr (std::is_arithmetic_v<Element>)
    {
      // Built-in arithmetic types don't require iteration.
      // Note: Enums are excluded as they may have custom Codecs (e.g., DirectFormatCodec)
      if constexpr (N > 0)
      {
        // std::array<T, 0>::data() can return nullptr and memcpy with a null pointer is
        // undefined behaviour even for a zero length
        std::memcpy(buffer, std::data(arg), sizeof(Element) * N);
        buffer += sizeof(Element) * N;
      }
    }
    else
    {
      for (auto& elem : arg)
      {
        if constexpr (std::is_rvalue_reference_v<Arg&&>)
        {
          Codec<Element>::encode(buffer, conditional_arg_size_cache,
                                 conditional_arg_size_cache_index, std::move(elem));
        }
        else if constexpr (std::is_array_v<Array>)
        {
          // Raw arrays pass through the element's original cv-qualification.
          Codec<Element>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, elem);
        }
        else
        {
          Codec<Element>::encode(buffer, conditional_arg_size_cache,
                                 conditional_arg_size_cache_index, std::as_const(elem));
        }
      }
    }
  }

  static auto decode_arg(std::byte*& buffer)
  {
    if constexpr (std::is_arithmetic_v<Element>)
    {
      // Copy in one go: decoding element by element through a pack expansion makes compile time
      // and memory grow steeply with N
      // Arithmetic arrays copy raw bytes and bypass the element codec.
      if constexpr (N == 0)
      {
        // std::array<T, 0>::data() can return nullptr, see encode()
        return std::array<Element, 0>{};
      }
      else
      {
        std::array<Element, N> arg;
        std::memcpy(arg.data(), buffer, sizeof(Element) * N);
        buffer += sizeof(Element) * N;
        return arg;
      }
    }
    else
    {
      return decode_array_impl(buffer, std::make_index_sequence<N>{});
    }
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    args_store->push_back(decode_arg(buffer));
  }
};

} // namespace detail

QUILL_BEGIN_EXPORT

template <typename T, size_t N>
struct Codec<T[N], std::enable_if_t<!std::is_same_v<T, char>>> : detail::ArrayCodec<T[N], T, N>
{
};

template <typename T, size_t N>
struct Codec<std::array<T, N>> : detail::ArrayCodec<std::array<T, N>, detail::remove_cvref_t<T>, N>
{
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
