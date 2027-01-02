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
  #include <cstddef>
  #include <cstdint>
  #include <functional>
  #include <memory>
  #include <set>
  #include <type_traits>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

template <template <typename...> class SetType, typename Key, typename Compare, typename Allocator>
struct Codec<SetType<Key, Compare, Allocator>,
             std::enable_if_t<std::disjunction_v<std::is_same<SetType<Key, Compare, Allocator>, std::set<Key, Compare, Allocator>>,
                                                 std::is_same<SetType<Key, Compare, Allocator>, std::multiset<Key, Compare, Allocator>>>>>
{
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache,
                                     SetType<Key, Compare, Allocator> const& arg)
  {
    // We need to store the size of the set in the buffer, so we reserve space for it.
    // We add sizeof(size_t) bytes to accommodate the size information.
    size_t total_size{sizeof(size_t)};

    if constexpr (std::is_arithmetic_v<Key>)
    {
      // Built-in arithmetic types don't require iteration.
      // Note: Enums are excluded as they may have custom Codecs (e.g., DirectFormatCodec)
      total_size += sizeof(Key) * arg.size();
    }
    else
    {
      // For other complex types it's essential to determine the exact size of each element.
      // For instance, in the case of a collection of std::string, we need to know the exact size
      // of each string as we will be copying them directly to our queue buffer.
      for (auto const& elem : arg)
      {
        total_size += Codec<Key>::compute_encoded_size(conditional_arg_size_cache, elem);
      }
    }

    return total_size;
  }

  template <typename Arg>
  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, Arg&& arg)
  {
    Codec<size_t>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, arg.size());

    // std::set elements are always const (key is the value), so moving is not possible.
    // We always encode by const reference regardless of the container's value category.
    for (auto const& elem : arg)
    {
      Codec<Key>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, elem);
    }
  }

  static auto decode_arg(std::byte*& buffer)
  {
    if constexpr (detail::is_wide_string_v<Key>)
    {
      // Wide strings decode to UTF-8 std::string. Collect them in a vector to keep the frontend
      // iteration order, which a container keyed by the converted strings could change.
      size_t const number_of_elements = Codec<size_t>::decode_arg(buffer);
      std::vector<decltype(detail::decode_element<Key>(buffer))> decoded;
      decoded.reserve(number_of_elements);

      for (size_t i = 0; i < number_of_elements; ++i)
      {
        decoded.push_back(detail::decode_element<Key>(buffer));
      }

      return decoded;
    }
    else
    {
      using ReturnType = decltype(Codec<Key>::decode_arg(buffer));
      using ReboundAllocator = typename std::allocator_traits<Allocator>::template rebind_alloc<ReturnType>;

      // The keys can be decoded as another type, e.g. std::string_view for std::string, which
      // the two standard comparators of the key type follow. Any other comparator is kept
      using ReboundCompare =
        std::conditional_t<std::is_same_v<Compare, std::less<Key>>, std::less<ReturnType>,
                           std::conditional_t<std::is_same_v<Compare, std::greater<Key>>, std::greater<ReturnType>, Compare>>;

      // Rebuild for container formatting with a default comparator and allocator.
      // The decoded keys must preserve the frontend's ordering and equivalence.
      SetType<ReturnType, ReboundCompare, ReboundAllocator> arg;

      size_t const number_of_elements = Codec<size_t>::decode_arg(buffer);

      for (size_t i = 0; i < number_of_elements; ++i)
      {
        auto elem = Codec<Key>::decode_arg(buffer);
        arg.emplace(detail::move_if_movable(elem));
      }

      return arg;
    }
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    args_store->push_back(decode_arg(buffer));
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
