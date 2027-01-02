/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#include "quill/DeferredFormatCodec.h"
#include "quill/core/Attributes.h"
#include "quill/core/Codec.h"
#include "quill/core/Common.h"
#include "quill/core/DynamicFormatArgStore.h"
#include "quill/core/InlinedVector.h"
#include "quill/core/QuillError.h"

#include "quill/bundled/fmt/format.h"
#include "quill/bundled/fmt/std.h"

#ifndef QUILL_MODULE
  #include <array>
  #include <cstddef>
  #include <cstdint>
  #include <cstdlib>
  #include <functional>
  #include <optional>
  #include <type_traits>
  #include <utility>
  #include <variant>
#endif

QUILL_BEGIN_NAMESPACE

#if defined(_WIN32) && defined(_MSC_VER)
  // silence msvc warning C4702: unreachable code
  #pragma warning(push)
  #pragma warning(disable : 4702)
#endif

namespace detail
{
/**
 * decode_element() converts wide strings to UTF-8 on Windows, which the narrow variant formatter
 * needs. The cv qualifiers of an alternative are stripped, so that e.g. int const uses the codec
 * of int
 */
template <typename T>
struct DecodedVariantAlternative
{
  using type = remove_cvref_t<decltype(decode_element<remove_cvref_t<T>>(std::declval<std::byte*&>()))>;
};

template <typename T>
using decoded_variant_alternative_t = typename DecodedVariantAlternative<T>::type;

template <typename... Types>
struct DecodedVariant
{
  using variant_type = std::variant<Types...>;

  /** Single rvalue conversion so `element = decoded` is unambiguous, e.g. in the std::array codec. */
  operator variant_type() &&
  {
    if (QUILL_UNLIKELY(!value.has_value()))
    {
      // A valueless variant that cannot be copied is decoded without a value. When possible,
      // use its default state so decoding the rest of the record can continue.
      if constexpr (std::is_default_constructible_v<variant_type>)
      {
        return variant_type{};
      }
      else
      {
        QUILL_THROW(QuillError{"Decoded std::variant is valueless_by_exception"});
      }
    }

    return std::move(*value);
  }

  /**
   * Used by decode_members(). A variant decoded without a value leaves the member with the value
   * it was initialized with, which does not need a default constructible variant
   */
  void assign_to_member(variant_type& member) &&
  {
    if (QUILL_LIKELY(value.has_value()))
    {
      member = std::move(*value);
    }
  }

  /**
   * A decoded variant can be the key of a decoded map or set. It is ordered, compared and hashed
   * as a std::variant, where a variant without a value comes first
   */
  friend bool operator<(DecodedVariant const& lhs, DecodedVariant const& rhs)
  {
    return lhs.value < rhs.value;
  }

  friend bool operator>(DecodedVariant const& lhs, DecodedVariant const& rhs)
  {
    return lhs.value > rhs.value;
  }

  friend bool operator==(DecodedVariant const& lhs, DecodedVariant const& rhs)
  {
    return lhs.value == rhs.value;
  }

  std::optional<variant_type> value;
};

template <typename... Types>
inline constexpr bool assigns_decoded_member_v<DecodedVariant<Types...>, std::variant<Types...>>{true};

} // namespace detail

QUILL_BEGIN_EXPORT

template <>
struct Codec<std::monostate>
{
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, std::monostate const& arg) noexcept
  {
    (void)conditional_arg_size_cache;
    (void)arg;
    return 0;
  }

  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, std::monostate const& arg) noexcept
  {
    (void)buffer;
    (void)conditional_arg_size_cache;
    (void)conditional_arg_size_cache_index;
    (void)arg;
  }

  static std::monostate decode_arg(std::byte*& buffer)
  {
    (void)buffer;
    return std::monostate{};
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    (void)buffer;
    args_store->push_back(std::monostate{});
  }
};

template <typename... Types>
struct Codec<std::variant<Types...>>
{
private:
  using VariantType = std::variant<Types...>;

  // Templates, and deduced return types below, so that the codecs of the alternatives are looked
  // up only when a function uses them, after the application declared its codecs
  template <typename... Us>
  using DecodedVariantValueType = std::variant<detail::decoded_variant_alternative_t<Us>...>;

  template <typename... Us>
  using DecodedVariantType = detail::DecodedVariant<detail::decoded_variant_alternative_t<Us>...>;

  // The valueless state is kept by a copy of the variant
  template <typename... Us>
  static constexpr bool can_preserve_valueless_state =
    std::is_same_v<DecodedVariantValueType<Us...>, std::variant<Us...>> &&
    std::is_copy_constructible_v<std::variant<Us...>>;

  template <size_t Index>
  static auto decode_alternative(std::byte*& buffer)
  {
    using OriginalType = detail::remove_cvref_t<std::variant_alternative_t<Index, VariantType>>;
    auto decoded_value = detail::decode_element<OriginalType>(buffer);
    return DecodedVariantType<Types...>{std::optional<DecodedVariantValueType<Types...>>{
      std::in_place, std::in_place_index<Index>, detail::move_if_movable(decoded_value)}};
  }

  template <size_t... Indices>
  static auto decode_by_index(std::byte*& buffer, size_t active_index, std::index_sequence<Indices...>)
  {
    using DecodeFn = DecodedVariantType<Types...> (*)(std::byte*&);
    static constexpr std::array<DecodeFn, sizeof...(Types)> decode_fns{{&decode_alternative<Indices>...}};
    return decode_fns[active_index](buffer);
  }

public:
  static size_t compute_encoded_size(SizeCacheVector& conditional_arg_size_cache, VariantType const& arg)
  {
    size_t total_size{sizeof(size_t)};

    if (arg.valueless_by_exception())
    {
      if constexpr (can_preserve_valueless_state<Types...>)
      {
        total_size += DeferredFormatCodec<VariantType>::compute_encoded_size(conditional_arg_size_cache, arg);
      }

      return total_size;
    }

    std::visit(
      [&conditional_arg_size_cache, &total_size](auto const& elem)
      {
        total_size +=
          Codec<std::decay_t<decltype(elem)>>::compute_encoded_size(conditional_arg_size_cache, elem);
      },
      arg);

    return total_size;
  }

  template <typename Arg>
  static void encode(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                     uint32_t& conditional_arg_size_cache_index, Arg&& arg)
  {
    if (arg.valueless_by_exception())
    {
      Codec<size_t>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, std::variant_npos);

      if constexpr (can_preserve_valueless_state<Types...>)
      {
        DeferredFormatCodec<VariantType>::encode(
          buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, std::forward<Arg>(arg));
      }

      return;
    }

    Codec<size_t>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, arg.index());

#if defined(__GNUC__) && !defined(__clang__)
  #pragma GCC diagnostic push
  #pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
    if constexpr (std::is_rvalue_reference_v<Arg&&>)
    {
      std::visit(
        [&buffer, &conditional_arg_size_cache, &conditional_arg_size_cache_index](auto&& elem)
        {
          Codec<std::decay_t<decltype(elem)>>::encode(
            buffer, conditional_arg_size_cache, conditional_arg_size_cache_index, std::move(elem));
        },
        std::move(arg));
    }
    else
    {
      std::visit(
        [&buffer, &conditional_arg_size_cache, &conditional_arg_size_cache_index](auto const& elem)
        {
          Codec<std::decay_t<decltype(elem)>>::encode(buffer, conditional_arg_size_cache,
                                                      conditional_arg_size_cache_index, elem);
        },
        arg);
    }
#if defined(__GNUC__) && !defined(__clang__)
  #pragma GCC diagnostic pop
#endif
  }

  static auto decode_arg(std::byte*& buffer)
  {
    size_t const active_index = Codec<size_t>::decode_arg(buffer);

    if (active_index == std::variant_npos)
    {
      if constexpr (can_preserve_valueless_state<Types...>)
      {
        return DecodedVariantType<Types...>{std::optional<DecodedVariantValueType<Types...>>{
          DeferredFormatCodec<VariantType>::decode_arg(buffer)}};
      }
      else
      {
        return DecodedVariantType<Types...>{};
      }
    }

    if (active_index >= sizeof...(Types))
    {
      QUILL_ASSERT(false,
                   "Codec<std::variant<Types...>>::decode_arg() decoded an invalid variant index");
      std::abort();
    }

    return decode_by_index(buffer, active_index, std::index_sequence_for<Types...>{});
  }

  static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    // The check lives here rather than at class scope so that decode-only nested use of this
    // codec, e.g. for a member of a type with a formatter of its own, does not require a
    // formatter for every alternative.
    static_assert(
      fmtquill::detail::is_variant_formattable<DecodedVariantValueType<Types...>, char>::value,
      "Codec<std::variant<Types...>> requires the decoded variant type to be formattable "
      "by bundled fmt.");

    args_store->push_back(decode_arg(buffer));
  }
};
QUILL_END_EXPORT

QUILL_END_NAMESPACE

template <typename... Types, typename Char>
struct fmtquill::formatter<quill::detail::DecodedVariant<Types...>, Char>
{
private:
  fmtquill::formatter<std::variant<Types...>, Char> _underlying;

public:
  constexpr auto parse(fmtquill::parse_context<Char>& ctx) -> Char const*
  {
    return _underlying.parse(ctx);
  }

  template <typename FormatContext>
  auto format(quill::detail::DecodedVariant<Types...> const& decoded_variant, FormatContext& ctx) const
    -> decltype(ctx.out())
  {
    if (!decoded_variant.value.has_value())
    {
      return fmtquill::detail::write<Char>(ctx.out(), "variant(valueless by exception)");
    }

    return _underlying.format(*decoded_variant.value, ctx);
  }
};

/** Hashes a decoded variant, the key of a decoded unordered map or set, as a std::variant */
template <typename... Types>
struct std::hash<quill::detail::DecodedVariant<Types...>>
{
  size_t operator()(quill::detail::DecodedVariant<Types...> const& decoded_variant) const
  {
    return std::hash<std::optional<std::variant<Types...>>>{}(decoded_variant.value);
  }
};

#if defined(_WIN32) && defined(_MSC_VER)
  #pragma warning(pop)
#endif
