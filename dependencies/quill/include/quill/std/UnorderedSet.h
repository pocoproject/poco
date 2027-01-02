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
  #include <type_traits>
  #include <unordered_set>
  #include <vector>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/**
 * @note compute_encoded_size() and encode() iterate the container twice in immediate succession
 *       on the frontend hot path, and their traversals must visit the same elements in the same
 *       order. The iteration order of std::unordered_set / std::unordered_multiset is stable
 *       across both passes because no insert, erase, or rehash happens between them.
 */
template <template <typename...> class UnorderedSetType, typename Key, typename Hash, typename KeyEqual, typename Allocator>
struct Codec<UnorderedSetType<Key, Hash, KeyEqual, Allocator>,
             std::enable_if_t<std::disjunction_v<
               std::is_same<UnorderedSetType<Key, Hash, KeyEqual, Allocator>, std::unordered_set<Key, Hash, KeyEqual, Allocator>>,
               std::is_same<UnorderedSetType<Key, Hash, KeyEqual, Allocator>, std::unordered_multiset<Key, Hash, KeyEqual, Allocator>>>>>
{
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache,
                                     UnorderedSetType<Key, Hash, KeyEqual, Allocator> const& arg)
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
      // Any nested codec sizes pushed into conditional_arg_size_cache are consumed in encode()
      // by iterating this same container instance again without mutation.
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

    // This traversal must mirror compute_encoded_size(). For unordered containers that relies on
    // iterating the same container instance without mutation or rehashing between the two passes.
    // std::unordered_set elements are always const (key is the value), so moving is not possible.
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
      using ReboundHash =
        std::conditional_t<std::is_same_v<Hash, std::hash<Key>>, std::hash<ReturnType>, Hash>;
      using ReboundKeyEqual =
        std::conditional_t<std::is_same_v<KeyEqual, std::equal_to<Key>>, std::equal_to<ReturnType>, KeyEqual>;
      using ReboundAllocator = typename std::allocator_traits<Allocator>::template rebind_alloc<ReturnType>;
      // Rebuild for container formatting with default hash, equality and allocator objects.
      // The decoded keys must preserve the frontend's key equivalence.
      UnorderedSetType<ReturnType, ReboundHash, ReboundKeyEqual, ReboundAllocator> arg;

      // Read the size of the set
      size_t const number_of_elements = Codec<size_t>::decode_arg(buffer);
      arg.reserve(number_of_elements);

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
