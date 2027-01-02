/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#if defined(_WIN32)
  #if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
  #endif

  #if !defined(NOMINMAX)
    // Mingw already defines this, so no need to redefine
    #define NOMINMAX
  #endif

  #include "quill/core/Attributes.h"

  #ifndef QUILL_MODULE
    #include <cstddef>
    #include <cstring>
    #include <limits>
    #include <memory>
    #include <string>
    #include <string_view>
  #endif
  #include <windows.h>

QUILL_BEGIN_NAMESPACE

namespace detail
{
/**
 * @brief Convert a wide Unicode string to a UTF-8 encoded string.
 *
 * @param data Pointer to the wide string data.
 * @param wide_str_len Length of the wide string.
 * @return The UTF-8 encoded string.
 *
 * @remarks If the input string is empty or the conversion fails, an empty string is returned.
 */
QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED inline std::string utf8_encode(std::byte const* data, size_t wide_str_len)
{
  // WideCharToMultiByte takes an int length. That limit also keeps the byte counts below within
  // size_t, since a wchar_t is two bytes on Windows.
  if ((wide_str_len == 0) || (wide_str_len > static_cast<size_t>((std::numeric_limits<int>::max)())))
  {
    return std::string{};
  }

  // The queue packs arguments without padding. Copy to aligned storage before conversion.
  // Three UTF-8 bytes per UTF-16 code unit suffice, including replacement characters.
  constexpr size_t short_wide_len{64};
  if (wide_str_len <= short_wide_len)
  {
    wchar_t wide_buffer[short_wide_len];
    char utf8_buffer[short_wide_len * 3];
    std::memcpy(wide_buffer, data, wide_str_len * sizeof(wchar_t));
    int const len = ::WideCharToMultiByte(CP_UTF8, 0, wide_buffer, static_cast<int>(wide_str_len),
                                          utf8_buffer, sizeof(utf8_buffer), nullptr, nullptr);
    return std::string{utf8_buffer, static_cast<size_t>(len)};
  }

  std::unique_ptr<wchar_t[]> wide_buffer{new wchar_t[wide_str_len]};
  std::memcpy(wide_buffer.get(), data, wide_str_len * sizeof(wchar_t));

  // Calculate the size needed for the UTF-8 string
  int const size_needed = WideCharToMultiByte(
    CP_UTF8, 0, wide_buffer.get(), static_cast<int>(wide_str_len), nullptr, 0, nullptr, nullptr);

  // Check for conversion failure
  if (size_needed == 0)
  {
    return std::string{};
  }

  // Create a buffer to hold the UTF-8 string
  std::string ret_val(static_cast<size_t>(size_needed), 0);

  // Convert the wide string to UTF-8
  if (WideCharToMultiByte(CP_UTF8, 0, wide_buffer.get(), static_cast<int>(wide_str_len),
                          &ret_val[0], size_needed, nullptr, nullptr) == 0)
  {
    // conversion failure
    return std::string{};
  }

  return ret_val;
}

QUILL_NODISCARD QUILL_EXPORT QUILL_ATTRIBUTE_USED inline std::string utf8_encode(std::wstring_view str)
{
  return utf8_encode(reinterpret_cast<std::byte const*>(str.data()), str.size());
}

/**
 * @brief Convert a UTF-8 encoded string to a wide Unicode string.
 *
 * @param str The UTF-8 encoded string.
 * @return The wide string, empty if the input is empty or the conversion fails.
 */
QUILL_NODISCARD inline std::wstring utf8_decode(std::string_view str)
{
  // There are never more UTF-16 units than bytes. Thread names and log messages fit in an int
  int const max_size = static_cast<int>(str.size());
  std::wstring ret_val(str.size(), 0);
  ret_val.resize(
    static_cast<size_t>(::MultiByteToWideChar(CP_UTF8, 0, str.data(), max_size, &ret_val[0], max_size)));
  return ret_val;
}
} // namespace detail

QUILL_END_NAMESPACE

#endif
