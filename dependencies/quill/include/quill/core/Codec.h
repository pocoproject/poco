/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/bundled/fmt/base.h"

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/DynamicFormatArgStore.h" // IWYU pragma: export
#include "quill/core/InlinedVector.h"         // IWYU pragma: export

#ifndef QUILL_MODULE
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <string>
  #include <string_view>
  #include <type_traits>
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{

#if defined(_WIN32)
  #if defined(__MINGW32__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wredundant-decls"
  #endif

// The backend also supplies the definitions for a ManualBackendWorker used from another
// translation unit.
/** We forward declare these to avoid including Utf8Conv.h **/
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED extern std::string utf8_encode(std::wstring_view str);
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED extern std::string utf8_encode(std::byte const* data,
                                                                                 size_t wide_str_len);

  #if defined(__MINGW32__)
    #pragma GCC diagnostic pop
  #endif
#endif

/**
 * C++14 implementation of C++20's remove_cvref
 */
template <class T>
struct remove_cvref
{
  typedef std::remove_cv_t<std::remove_reference_t<T>> type;
};

template <class T>
using remove_cvref_t = typename remove_cvref<T>::type;

template <class>
constexpr bool always_false_v = false;

template <typename Arg>
void codec_not_found_for_type()
{
  static_assert(
    always_false_v<Arg>,
    "\n"
    "+------------------------------------------------------------------------------+\n"
    "|                       Missing Codec for Type 'Arg'                           |\n"
    "+------------------------------------------------------------------------------+\n"
    "\n"
    "The compiler shows the type as 'Arg', e.g. [with Arg = int*]. If it is:\n"
    "1. An STL type: include its header, e.g. quill/std/Vector.h, and those of the types in it.\n"
    "   A wide string on Windows, also a wchar_t pointer: include quill/std/WideString.h.\n"
    "   A wchar_t array or a literal such as L\"abc\": also log it as a std::wstring_view.\n"
    "2. A pointer: log *pointer, or static_cast<void const*>(pointer) for the address.\n"
    "   A smart pointer: log *pointer, or static_cast<void const*>(pointer.get()).\n"
    "3. A type of your own: derive its quill::Codec from quill::DeferredFormatCodec or\n"
    "   quill::DirectFormatCodec, or convert the value to a string.\n"
    "\n"
    "For more information see https://quillcpp.readthedocs.io/en/latest/recipes.html\n");
}

/***/
QUILL_NODISCARD inline size_t safe_strnlen(char const* str, size_t maxlen) noexcept
{
  if (!str)
  {
    return 0;
  }

#if defined(__GNUC__) && !defined(__clang__)
  // Suppress false positive in GCC - memchr safely stops at null terminator
  #pragma GCC diagnostic push
  #if __GNUC__ >= 13
    #pragma GCC diagnostic ignored "-Wstringop-overread"
  #endif

#endif

  auto end = static_cast<char const*>(std::memchr(str, '\0', maxlen));

#if defined(__GNUC__) && !defined(__clang__)
  #pragma GCC diagnostic pop
#endif

  return end ? static_cast<size_t>(end - str) : maxlen;
}

/***/
QUILL_NODISCARD inline size_t safe_strnlen(char const* str) noexcept
{
  if (!str)
  {
    return 0;
  }

  // Raw char pointers are c strings and must be null-terminated. Fixed char arrays use the bounded
  // overload above; use std::string_view when the input is a buffer with an explicit length.
  return std::strlen(str);
}

/***/
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline uint32_t clamp_encoded_string_length(size_t len) noexcept
{
  // Clamp to max() - 1 so that callers adding +1 for a null terminator cannot overflow to 0
  constexpr uint32_t max_val = UINT32_MAX - 1u;
  return (len > max_val) ? max_val : static_cast<uint32_t>(len);
}

// MSVC keeps the copy out of line so it can inline the surrounding argument encoders.
#if defined(_MSC_VER) && !defined(__clang__)
inline constexpr bool outline_string_copy = true;
#else
inline constexpr bool outline_string_copy = false;
#endif

/**
 * Copies the bytes of a string argument into the queue.
 *
 * For up to 64 bytes, use overlapping fixed-size copies to avoid a call to the C library
 * memcpy. GCC and Clang inline the copies into the log statement. On MSVC, keep one copy
 * of this function so that the compiler can still inline the surrounding argument encoders.
 * The copies are at most 16 bytes: with AVX, a 32-byte copy can make GCC realign the stack of every
 * function that inlines a string log statement, also on the calls that do not log.
 */
#if defined(_MSC_VER) && !defined(__clang__)
QUILL_NOINLINE
#endif
QUILL_ATTRIBUTE_HOT inline void copy_string_bytes(std::byte* dst, char const* src, size_t len) noexcept
{
#if defined(__GNUC__) && !defined(__clang__)
  // When this is inlined with a source of known size, e.g. a short string literal, GCC checks the
  // copies of the branches for longer strings against it and reports -Warray-bounds, although
  // those branches are not taken. Hiding where the pointer comes from costs no instruction
  __asm__("" : "+r"(src));
#endif

  if (len > 32u)
  {
    if (QUILL_LIKELY(len <= 64u))
    {
      std::memcpy(dst, src, 16u);
      std::memcpy(dst + 16u, src + 16u, 16u);
      std::memcpy(dst + len - 32u, src + len - 32u, 16u);
      std::memcpy(dst + len - 16u, src + len - 16u, 16u);
    }
    else
    {
      std::memcpy(dst, src, len);
    }
  }
  else if (len > 16u)
  {
    std::memcpy(dst, src, 16u);
    std::memcpy(dst + len - 16u, src + len - 16u, 16u);
  }
  else if (len >= 8u)
  {
    std::memcpy(dst, src, 8u);
    std::memcpy(dst + len - 8u, src + len - 8u, 8u);
  }
  else if (len >= 4u)
  {
    std::memcpy(dst, src, 4u);
    std::memcpy(dst + len - 4u, src + len - 4u, 4u);
  }
  else if (len != 0u)
  {
    // 1 to 3 bytes: the first, the middle and the last byte cover them
    dst[0] = static_cast<std::byte>(src[0]);
    dst[len / 2u] = static_cast<std::byte>(src[len / 2u]);
    dst[len - 1u] = static_cast<std::byte>(src[len - 1u]);
  }
}

/**
 * Stores a string snapshot in the size cache: its length followed by its bytes.
 * For values that must be formatted or read exactly once, during sizing, and copied unchanged
 * by encode_cached_string().
 * @return the encoded size, the length field included
 */
inline size_t cache_string(SizeCacheVector& conditional_arg_size_cache, std::string_view str)
{
  uint32_t const len = clamp_encoded_string_length(str.size());
  conditional_arg_size_cache.push_back(len);
  conditional_arg_size_cache.append_bytes(str.data(), len);
  return sizeof(uint32_t) + len;
}

/**
 * Encodes a string stored by cache_string() in the same layout as Codec<std::string>.
 */
inline void encode_cached_string(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                                 uint32_t& conditional_arg_size_cache_index)
{
  uint32_t const len = conditional_arg_size_cache[conditional_arg_size_cache_index++];
  std::memcpy(buffer, &len, sizeof(len));
  buffer += sizeof(len);

  if (len != 0)
  {
    std::memcpy(buffer, conditional_arg_size_cache.data() + conditional_arg_size_cache_index, len);
  }

  buffer += len;
  conditional_arg_size_cache_index += static_cast<uint32_t>((len + sizeof(uint32_t) - 1u) / sizeof(uint32_t));
}

/**
 * A char array of at most this many bytes is encoded whole, with a terminator after it, instead of
 * measuring its string. A string literal argument then gives a record of a fixed size, and the copy
 * of a short array costs less than measuring it. Keep the frontend's encoding of such an array free
 * of strnlen and of the size cache: its copy is then a few fixed-size stores
 */
inline constexpr size_t max_whole_char_array_size{32};

/** std string detection, ignoring the Allocator type **/
template <typename T>
struct is_std_string : std::false_type
{
};

template <typename Allocator>
struct is_std_string<std::basic_string<char, std::char_traits<char>, Allocator>> : std::true_type
{
};

/**
 * Two buffers that are encoded as the bytes of one string, the second after the first, e.g. the
 * header of a binary record and its data. See Logger::log_binary()
 */
struct BinaryBuffers
{
  void const* first;
  void const* second;
  uint32_t first_size;
  uint32_t second_size;
};
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Codec exception contract:
 *
 *   - compute_encoded_size() may throw safely because it runs before queue reservation.
 *   - encode() must not throw. A failed record is not committed and does not block the queue, but
 *     an earlier non-trivial DeferredFormatCodec argument in that record is not destroyed.
 *   - decode_arg() and decode_and_store_arg() should not throw. If decoding a record throws, e.g.
 *     a custom decoder or a failed allocation, the backend reports the error through
 *     BackendOptions::error_notifier and skips the record. The objects of the record that were not
 *     decoded yet, such as DeferredFormatCodec arguments, are not destroyed and leak. This is by
 *     design and is not handled.
 *   - Specialize the whole Codec<T> for a user type. Replacing a built-in codec, or one of its
 *     member functions, is unsupported: the backend calls a built-in decoder again to skip a record.
 *
 * DeferredFormatCodec therefore requires non-throwing selected constructors/destructors.
 * DirectFormatCodec formats while computing the size, so its formatter may throw. Custom decoders
 * should catch recoverable errors and store a fallback value when possible.
 */

/** typename = void for specializations with enable_if **/
template <typename Arg, typename = void>
struct Codec
{
  /** Marks the built-in codec, see detail::framed_record_v */
  using quill_builtin_codec = Codec;

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static size_t compute_encoded_size(QUILL_MAYBE_UNUSED SizeCacheVector& conditional_arg_size_cache,
                                                                         QUILL_MAYBE_UNUSED Arg const& arg)
  {
    if constexpr (std::disjunction_v<std::is_arithmetic<Arg>, std::is_enum<Arg>,
                                     std::is_same<Arg, void const*>, std::is_same<Arg, void*>>)
    {
      return sizeof(Arg);
    }
    else if constexpr (std::conjunction_v<std::is_array<Arg>, std::is_same<detail::remove_cvref_t<std::remove_extent_t<Arg>>, char>>)
    {
      size_t constexpr N = std::extent_v<Arg>;

      if constexpr (N == 0)
      {
        // An array of unknown bound, e.g. a flexible array member, is a C string
        return Codec<char const*>::compute_encoded_size(conditional_arg_size_cache, arg);
      }
      else if constexpr (N <= detail::max_whole_char_array_size)
      {
        // A short array, e.g. a string literal, is copied whole with a terminator: its size is
        // known without measuring the string
        return N + 1u;
      }
      else
      {
        // The encoder needs a known array bound, and encoded lengths are limited to 32 bits.
        uint32_t const len = detail::clamp_encoded_string_length(detail::safe_strnlen(arg, N) + 1u);
        return conditional_arg_size_cache.push_back(len);
      }
    }
    else if constexpr (std::disjunction_v<std::is_same<Arg, char*>, std::is_same<Arg, char const*>>)
    {
      // for c strings we do an additional check for nullptr
      // include one extra for the zero termination
      uint32_t const len = detail::clamp_encoded_string_length(detail::safe_strnlen(arg) + 1u);
      return conditional_arg_size_cache.push_back(len);
    }
    else if constexpr (std::disjunction_v<detail::is_std_string<Arg>, std::is_same<Arg, std::string_view>>)
    {
      // for std::string we also need to store the size in order to correctly retrieve it
      // the reason for this is that if we create e.g:
      // std::string msg = fmtquill::format("{} {} {} {} {}", (char)0, (char)0, (char)0, (char)0,
      // "sssssssssssssssssssssss"); then strlen(msg.data()) = 0 but msg.size() = 31
      return sizeof(uint32_t) + detail::clamp_encoded_string_length(arg.length());
    }
    else
    {
      detail::codec_not_found_for_type<Arg>();
      return 0;
    }
  }

  /***/
  QUILL_ATTRIBUTE_HOT static void encode(std::byte*& buffer,
                                         QUILL_MAYBE_UNUSED SizeCacheVector const& conditional_arg_size_cache,
                                         QUILL_MAYBE_UNUSED uint32_t& conditional_arg_size_cache_index,
                                         Arg const& arg) noexcept
  {
    if constexpr (std::disjunction_v<std::is_arithmetic<Arg>, std::is_enum<Arg>,
                                     std::is_same<Arg, void const*>, std::is_same<Arg, void*>>)
    {
      std::memcpy(buffer, &arg, sizeof(Arg));
      buffer += sizeof(Arg);
    }
    else if constexpr (std::conjunction_v<std::is_array<Arg>, std::is_same<detail::remove_cvref_t<std::remove_extent_t<Arg>>, char>>)
    {
      size_t constexpr N = std::extent_v<Arg>;

      // Local copy improves generated code (avoids aliasing penalties)
      std::byte* buf_ptr = buffer;

      if constexpr (N == 0)
      {
        Codec<char const*>::encode(buf_ptr, conditional_arg_size_cache, conditional_arg_size_cache_index, arg);
        buffer = buf_ptr;
      }
      else if constexpr (N <= detail::max_whole_char_array_size)
      {
        // The whole array and a terminator, which the backend needs when the array has none
        std::memcpy(buf_ptr, arg, N);
        buf_ptr[N] = std::byte{'\0'};
        buffer = buf_ptr + N + 1u;
      }
      else
      {
        uint32_t const len = conditional_arg_size_cache[conditional_arg_size_cache_index++];

        if (QUILL_UNLIKELY(len > N))
        {
          // no '\0' in c array
          QUILL_ASSERT(len == N + 1,
                       "Invalid length for c array in Codec::encode(), expected N + 1");
          std::memcpy(buf_ptr, arg, N);
          buf_ptr[N] = std::byte{'\0'};
        }
        else
        {
          std::memcpy(buf_ptr, arg, len);
        }

        buffer = buf_ptr + len;
      }
    }
    else if constexpr (std::disjunction_v<std::is_same<Arg, char*>, std::is_same<Arg, char const*>>)
    {
      // null terminator is included in the len for c style strings
      uint32_t const len = conditional_arg_size_cache[conditional_arg_size_cache_index++];

      // Local copy improves generated code (avoids aliasing penalties)
      std::byte* buf_ptr = buffer;

      // A nullptr is encoded as an empty string, len is 1, so nothing is read from it
      detail::copy_string_bytes(buf_ptr, arg, len - 1);

      buf_ptr[len - 1] = std::byte{'\0'};
      buffer = buf_ptr + len;
    }
    else if constexpr (std::disjunction_v<detail::is_std_string<Arg>, std::is_same<Arg, std::string_view>>)
    {
      // for std::string we store the size first, in order to correctly retrieve it
      // Copy the length first and then the actual string
      uint32_t const len = detail::clamp_encoded_string_length(arg.length());

      // Local copy improves generated code (avoids aliasing penalties)
      std::byte* buf_ptr = buffer;
      std::memcpy(buf_ptr, &len, sizeof(len));
      buf_ptr += sizeof(len);

      // An empty view may have a null data pointer. Keep it on the zero-length-safe path.
      if (detail::outline_string_copy && len > 64u)
      {
        std::memcpy(buf_ptr, arg.data(), len);
      }
      else
      {
        detail::copy_string_bytes(buf_ptr, arg.data(), len);
      }

      buffer = buf_ptr + len;
    }
    else
    {
      detail::codec_not_found_for_type<Arg>();
    }
  }

  // We use two separate functions, decode_arg and decode_and_store_arg, because there are
  // scenarios where we need to decode an argument without storing it in args_store, such as when
  // dealing with nested types. Storing the argument requires a fmtquill formatter, so having
  // two distinct functions allows us to avoid this requirement in cases where only decoding is needed.

  /***/
  static auto decode_arg(std::byte*& buffer)
  {
    if constexpr (std::disjunction_v<std::is_arithmetic<Arg>, std::is_enum<Arg>,
                                     std::is_same<Arg, void const*>, std::is_same<Arg, void*>>)
    {
      // A const key of a map, e.g. std::map<int const, int>, is decoded into writable storage
      std::remove_const_t<Arg> arg;
      std::memcpy(&arg, buffer, sizeof(Arg));
      buffer += sizeof(Arg);
      return arg;
    }
    else if constexpr (std::disjunction_v<std::is_same<Arg, char*>, std::is_same<Arg, char const*>,
                                          std::conjunction<std::is_array<Arg>, std::is_same<detail::remove_cvref_t<std::remove_extent_t<Arg>>, char>>>)
    {
      // c strings or char array
      auto arg = reinterpret_cast<char const*>(buffer);

      if constexpr (std::is_array_v<Arg> && (std::extent_v<Arg> != 0) &&
                    (std::extent_v<Arg> <= detail::max_whole_char_array_size))
      {
        // A char array encoded whole, with a terminator after the array
        buffer += std::extent_v<Arg> + 1u;
      }
      else
      {
        // for c_strings we add +1 to the length as we also want to copy the null terminated char
        buffer += detail::safe_strnlen(arg) + 1u;
      }

      return arg;
    }
    else if constexpr (std::disjunction_v<detail::is_std_string<Arg>, std::is_same<Arg, std::string_view>>)
    {
      // for std::string we first need to retrieve the length
      uint32_t len;
      std::memcpy(&len, buffer, sizeof(len));
      buffer += sizeof(len);
      auto const arg = std::string_view{reinterpret_cast<char const*>(buffer), len};
      buffer += len;
      return arg;
    }
    else
    {
      detail::codec_not_found_for_type<Arg>();
      return 0;
    }
  }

  /**
   * Runs only on the backend, but every file that logs compiles it, because each record stores the
   * address of its signature's decoder. Not inlined, so that the decoders of all signatures in a
   * file call one copy per argument type: inlining it multiplied the code and the compile time
   */
  QUILL_NOINLINE static void decode_and_store_arg(std::byte*& buffer, DynamicFormatArgStore* args_store)
  {
    if constexpr (std::disjunction_v<std::is_arithmetic<Arg>, std::is_enum<Arg>,
                                     std::is_same<Arg, void const*>, std::is_same<Arg, void*>>)
    {
      auto const arg = decode_arg(buffer);

      if (QUILL_LIKELY(args_store != nullptr))
      {
        args_store->push_back(arg);
      }
    }
    else if constexpr (std::disjunction_v<std::is_same<Arg, char*>, std::is_same<Arg, char const*>,
                                          std::conjunction<std::is_array<Arg>, std::is_same<detail::remove_cvref_t<std::remove_extent_t<Arg>>, char>>>)
    {
      // c strings or char array
      char const* arg = decode_arg(buffer);

      // A char array encoded whole may hold a shorter string. Otherwise decode_arg() measured the
      // string to step over it, and the buffer is now past its terminator, so the string is not
      // measured a second time
      size_t const length = (std::is_array_v<Arg> && (std::extent_v<Arg> != 0) &&
                             (std::extent_v<Arg> <= detail::max_whole_char_array_size))
        ? detail::safe_strnlen(arg, std::extent_v<Arg>)
        : static_cast<size_t>(reinterpret_cast<char const*>(buffer) - arg) - 1u;

      // Store a view of the decoded bytes instead of copying them into an owned string
      if (QUILL_LIKELY(args_store != nullptr))
      {
        args_store->push_back(fmtquill::string_view{arg, length});
      }
    }
    else if constexpr (std::disjunction_v<detail::is_std_string<Arg>, std::is_same<Arg, std::string_view>>)
    {
      std::string_view arg = decode_arg(buffer);

      // Store a view of the decoded bytes instead of copying them into an owned string
      if (QUILL_LIKELY(args_store != nullptr))
      {
        args_store->push_back(fmtquill::string_view{arg.data(), arg.size()});
      }
    }
    else
    {
      detail::codec_not_found_for_type<Arg>();
    }
  }
};

/**
 * Encodes the two buffers as a std::string_view of their bytes is encoded, and decodes that view.
 * Inherits the view's decoding: forwarding functions would not be templates in this full
 * specialisation, so every file that includes this header would instantiate the string decoder
 */
template <>
struct Codec<detail::BinaryBuffers> : Codec<std::string_view>
{
  /** Marks the built-in codec: the inherited marker names Codec<std::string_view> */
  using quill_builtin_codec = Codec;

  /***/
  QUILL_NODISCARD QUILL_ATTRIBUTE_HOT static size_t compute_encoded_size(SizeCacheVector& /* conditional_arg_size_cache */,
                                                                         detail::BinaryBuffers const& arg) noexcept
  {
    return sizeof(uint32_t) + arg.first_size + arg.second_size;
  }

  /***/
  QUILL_ATTRIBUTE_HOT static void encode(std::byte*& buffer,
                                         SizeCacheVector const& /* conditional_arg_size_cache */,
                                         uint32_t& /* conditional_arg_size_cache_index */,
                                         detail::BinaryBuffers const& arg) noexcept
  {
    // Local copy improves generated code (avoids aliasing penalties)
    std::byte* buf_ptr = buffer;

    uint32_t const len = arg.first_size + arg.second_size;
    std::memcpy(buf_ptr, &len, sizeof(len));
    buf_ptr += sizeof(len);

    // Only copy if length > 0 to avoid UBSAN with nullptr in memcpy
    if (arg.first_size != 0)
    {
      std::memcpy(buf_ptr, arg.first, arg.first_size);
      buf_ptr += arg.first_size;
    }

    if (arg.second_size != 0)
    {
      std::memcpy(buf_ptr, arg.second, arg.second_size);
      buf_ptr += arg.second_size;
    }

    buffer = buf_ptr;
  }
};

namespace detail
{
/**
 * True on Windows for the wide string types encoded by quill/std/WideString.h. Always false on
 * other platforms, where Quill has no wide string codec and containers decode as their own type.
 */
template <typename T>
constexpr bool is_wide_string_v =
#if defined(_WIN32)
  std::disjunction_v<std::is_same<T, wchar_t*>, std::is_same<T, wchar_t const*>,
                     std::is_same<T, std::wstring>, std::is_same<T, std::wstring_view>>;
#else
  false;
#endif

/**
 * Decodes one element of a container or wrapper type for formatting, e.g. a std::vector element,
 * a std::pair member or the value of a std::optional. Used by the codecs in quill/std/.
 *
 * Codec<T>::decode_arg() returns the decoded value as encoded, e.g. std::wstring_view for a
 * std::wstring, so that decode_members() can assign it back to a member of type T. A container
 * of such values is formatted with a narrow format string, which cannot format wide strings, so
 * on Windows this converts wide strings to UTF-8 std::string. Every other type is forwarded to
 * Codec<T>::decode_arg() unchanged, including a reference it returns.
 */
template <typename T>
QUILL_NODISCARD decltype(auto) decode_element(std::byte*& buffer)
{
#if defined(_WIN32)
  if constexpr (is_wide_string_v<T>)
  {
    return utf8_encode(Codec<T>::decode_arg(buffer));
  }
  else
#endif
  {
    return Codec<T>::decode_arg(buffer);
  }
}

/** Opts a Quill decoded type and its matching member type into custom assignment */
template <typename TDecoded, typename TMember>
inline constexpr bool assigns_decoded_member_v{false};

/**
 * Assigns a value that decode_members() decoded to its member. A decoded value can assign itself,
 * e.g. a valueless std::variant that was encoded without a value leaves its member as it is.
 */
template <typename TMember>
void decode_member(std::byte*& buffer, TMember& member)
{
  using MemberCodec = Codec<remove_cvref_t<TMember>>;
  using Decoded = remove_cvref_t<decltype(MemberCodec::decode_arg(buffer))>;
  if constexpr (assigns_decoded_member_v<Decoded, TMember>)
  {
    MemberCodec::decode_arg(buffer).assign_to_member(member);
  }
  else if constexpr (std::is_assignable_v<TMember&, decltype(MemberCodec::decode_arg(buffer))> ||
                     !std::is_move_constructible_v<Decoded>)
  {
    // std::is_assignable_v is false for a value that cannot be moved, although an
    // operator=(TMember) can take it
    member = MemberCodec::decode_arg(buffer);
  }
  else
  {
    static_assert(
      always_false_v<TMember>,
      "The Codec of this member decodes a value that cannot be assigned to it, e.g. a "
      "std::vector<std::string_view> for a std::vector<std::string>. Write a Codec that "
      "converts the decoded value, or use DeferredFormatCodec for the whole type.");
  }
}

/**
 * @return std::move(value) when T can be moved, otherwise value, so that a decoded value whose
 * move constructor is deleted is copied, e.g. into its container
 */
template <typename T>
QUILL_NODISCARD constexpr std::conditional_t<std::is_move_constructible_v<T>, T&&, T&> move_if_movable(T& value) noexcept
{
  return static_cast<std::conditional_t<std::is_move_constructible_v<T>, T&&, T&>>(value);
}

/**
 * False for the types whose Codec does not use the SizeCacheVector: arithmetic types, void
 * pointers, std::string and std::string_view
 */
// Arithmetic codec specializations must use exactly sizeof(T) bytes without a size cache.
template <typename T>
inline constexpr bool may_use_size_cache_v =
  !(std::is_arithmetic_v<T> || std::is_same_v<T, void const*> || std::is_same_v<T, void*> ||
    is_std_string<T>::value || std::is_same_v<T, std::string_view>);

/** A char array that is encoded whole needs no cached length, see max_whole_char_array_size */
template <size_t N>
inline constexpr bool may_use_size_cache_v<char[N]> = (N > max_whole_char_array_size);

template <typename T, typename = void>
inline constexpr bool builtin_codec_v = false;

/**
 * Each built-in codec names itself as its marker, so a codec derived from a built-in one, even
 * another specialization for the same type, is not built-in: it can replace the decoder
 */
template <typename T>
inline constexpr bool builtin_codec_v<T, std::void_t<typename Codec<T>::quill_builtin_codec>> =
  std::is_same_v<Codec<T>, typename Codec<T>::quill_builtin_codec>;

/**
 * True when a record of these arguments stores the size of its encoded arguments before them, so
 * that the backend can step over them to drop the record when decoding it throws, see
 * decode_and_store_args(). A record of only built-in arguments needs no size: their decoders step
 * over the arguments when they are given a null store. Builds without exceptions store it too, so
 * that every file and library sharing a backend writes the same layout.
 */
template <typename... Args>
inline constexpr bool framed_record_v = !(builtin_codec_v<remove_cvref_t<Args>> && ...);

/** The bytes of the size that a record of these arguments stores before them */
template <typename... Args>
inline constexpr size_t args_size_prefix_v = framed_record_v<Args...> ? sizeof(size_t) : 0u;

/**
 * Stores the size of the encoded arguments that follow, in a record of framed_record_v arguments
 * @tparam Framed framed_record_v of the arguments, rather than the arguments, so that all records
 * of built-in arguments share one instantiation
 * @param buffer where the arguments are encoded next
 * @param record_end the end of the record, which ends with the arguments
 */
template <bool Framed>
QUILL_ATTRIBUTE_HOT void encode_args_size(std::byte*& buffer, QUILL_MAYBE_UNUSED std::byte const* record_end) noexcept
{
  if constexpr (Framed)
  {
    size_t const args_size = static_cast<size_t>(record_end - buffer) - sizeof(size_t);
    std::memcpy(buffer, &args_size, sizeof(args_size));
    buffer += sizeof(args_size);
  }
}

/**
 * @brief Calculates the total size required to encode the provided arguments

 * @param conditional_arg_size_cache Storage to avoid repeating calculations eg. cache strlen
 * @param args The arguments to be encoded.
 * @return The total size required to encode the arguments.
 */
template <typename... Args>
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT size_t compute_encoded_size_and_cache_string_lengths(
  QUILL_MAYBE_UNUSED SizeCacheVector& conditional_arg_size_cache, Args const&... args)
{
  if constexpr ((may_use_size_cache_v<remove_cvref_t<Args>> || ...))
  {
    conditional_arg_size_cache.clear();
  }

  size_t total_sum{0};
  // Avoid using a fold expression with '+ ...' because we require a guaranteed evaluation
  // order to ensure that each argument is processed in sequence. This is essential for
  // correctly populating the conditional_arg_size_cache
  ((total_sum += Codec<remove_cvref_t<Args>>::compute_encoded_size(conditional_arg_size_cache, args)), ...);
  return total_sum;
}

/**
 * @brief Encodes multiple arguments into a buffer.
 * @param buffer Pointer to the buffer for encoding.
 * @param conditional_arg_size_cache Storage to avoid repeating calculations eg. cache strlen
 * @param args The arguments to be encoded.
 */
template <typename... Args>
QUILL_ATTRIBUTE_HOT void encode(std::byte*& buffer,
                                SizeCacheVector const& conditional_arg_size_cache, Args&&... args)
{
  QUILL_MAYBE_UNUSED uint32_t conditional_arg_size_cache_index{0};
  (Codec<remove_cvref_t<Args>>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index,
                                       static_cast<decltype(args)&&>(args)),
   ...);
}

/**
 * encode() continuing from an index of the size cache, for arguments whose sizes were computed in
 * one call together with the arguments encoded before them
 */
template <typename... Args>
QUILL_ATTRIBUTE_HOT void encode_from_cache_index(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                                                 uint32_t& conditional_arg_size_cache_index, Args&&... args)
{
  (Codec<remove_cvref_t<Args>>::encode(buffer, conditional_arg_size_cache, conditional_arg_size_cache_index,
                                       static_cast<decltype(args)&&>(args)),
   ...);
}

/**
 * Decode functions
 */
using FormatArgsDecoder = void (*)(std::byte*& data, DynamicFormatArgStore* args_store);

/**
 * Decodes the arguments of a record into args_store, or steps over them when args_store is
 * nullptr, which the backend does to drop a record whose decoding threw.
 * Folds here: an inner function template for the fold is one more instantiation per signature
 */
template <typename... Args>
void decode_and_store_args(std::byte*& buffer, DynamicFormatArgStore* args_store)
{
  if constexpr (framed_record_v<Args...>)
  {
    size_t args_size;
    std::memcpy(&args_size, buffer, sizeof(args_size));
    buffer += sizeof(args_size);

    if (QUILL_UNLIKELY(args_store == nullptr))
    {
      buffer += args_size;
      return;
    }
  }

  // The decoders of built-in arguments step over them when args_store is nullptr
  (Codec<Args>::decode_and_store_arg(buffer, args_store), ...);
}

template <typename... Args>
inline constexpr FormatArgsDecoder decoder_ptr = &decode_and_store_args<remove_cvref_t<Args>...>;
} // namespace detail

/** Codec helpers for user defined types convenience **/
/***/
template <typename... TMembers>
size_t compute_total_encoded_size(SizeCacheVector& conditional_arg_size_cache, TMembers const&... members)
{
  size_t total_size{0};
  ((total_size += Codec<detail::remove_cvref_t<TMembers>>::compute_encoded_size(conditional_arg_size_cache, members)),
   ...);
  return total_size;
}

/***/
template <typename... TMembers>
void encode_members(std::byte*& buffer, SizeCacheVector const& conditional_arg_size_cache,
                    uint32_t& conditional_arg_size_cache_index, TMembers const&... members)
{
  ((Codec<detail::remove_cvref_t<TMembers>>::encode(buffer, conditional_arg_size_cache,
                                                    conditional_arg_size_cache_index, members)),
   ...);
}

/***/
template <typename T, typename... TMembers>
void decode_members(std::byte*& buffer, T&, TMembers&... members)
{
  // T& arg is not used but if we remove it, it will crash all users who are passing the extra argument without a compile time error
  (detail::decode_member(buffer, members), ...);
}

QUILL_END_EXPORT

QUILL_END_NAMESPACE
