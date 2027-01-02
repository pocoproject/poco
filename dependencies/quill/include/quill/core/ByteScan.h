/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"

#ifndef QUILL_MODULE
  #include <algorithm>
  #include <array>
  #include <cstddef>
  #include <cstdint>
  #include <cstring>
  #include <string_view>
  #if !defined(_M_ARM64EC) && (defined(__SSE2__) || defined(_M_X64))
    #include <emmintrin.h>
    #if defined(_MSC_VER) && !defined(__clang__)
      #include <intrin.h>
    #endif
  #endif
#endif

QUILL_BEGIN_NAMESPACE

namespace detail
{
inline constexpr uint64_t byte_ones{0x0101010101010101ull};
inline constexpr uint64_t byte_high_bits{0x8080808080808080ull};

template <typename T>
QUILL_NODISCARD inline T load_unaligned(char const* data) noexcept
{
  T value;
  std::memcpy(&value, data, sizeof(value));
  return value;
}

/**
 * Loads the last eight bytes, or packs the first and last four bytes of a shorter input.
 * Requires size >= 4. The loads may overlap, so the result is only used to test for a match.
 */
QUILL_NODISCARD inline uint64_t load_byte_scan_tail(char const* data, size_t size) noexcept
{
  if (size >= sizeof(uint64_t))
  {
    return load_unaligned<uint64_t>(data + size - sizeof(uint64_t));
  }

  uint32_t const first = load_unaligned<uint32_t>(data);
  uint32_t const last = load_unaligned<uint32_t>(data + size - sizeof(uint32_t));
  return (static_cast<uint64_t>(last) << 32u) | first;
}

template <typename TMatches>
QUILL_NODISCARD inline size_t find_byte_if(char const* data, size_t pos, size_t size, TMatches matches) noexcept
{
  for (; pos < size; ++pos)
  {
    if (matches(static_cast<unsigned char>(data[pos])))
    {
      break;
    }
  }
  return pos;
}

#if !defined(_M_ARM64EC) && (defined(__SSE2__) || defined(_M_X64))
/** @return the position of the lowest set bit of a nonzero mask */
QUILL_NODISCARD inline size_t lowest_set_bit(int mask) noexcept
{
  #if defined(_MSC_VER) && !defined(__clang__)
  unsigned long index;
  _BitScanForward(&index, static_cast<unsigned long>(mask));
  return index;
  #else
  return static_cast<size_t>(__builtin_ctz(static_cast<unsigned>(mask)));
  #endif
}

/** Matches bytes <= Last, equal to A or B, or with their high bit set in extra. */
template <unsigned char Last, unsigned char A, unsigned char B>
QUILL_NODISCARD inline int byte_match_mask(__m128i bytes, __m128i extra) noexcept
{
  __m128i const last = _mm_cmpeq_epi8(_mm_min_epu8(bytes, _mm_set1_epi8(static_cast<char>(Last))), bytes);
  __m128i const a = _mm_cmpeq_epi8(bytes, _mm_set1_epi8(static_cast<char>(A)));
  __m128i const b = _mm_cmpeq_epi8(bytes, _mm_set1_epi8(static_cast<char>(B)));
  return _mm_movemask_epi8(_mm_or_si128(_mm_or_si128(last, a), _mm_or_si128(b, extra)));
}

// Checking 16 bytes per mask and using overlapping loads for short fields reduced JSON backend
// cycles in mixed-call-site benchmarks compared with the portable eight-byte scan.
template <typename TMask, typename TMatches>
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline size_t find_byte_sse2(char const* data, size_t pos, size_t size,
                                                                 TMask mask, TMatches matches) noexcept
{
  size_t const left = size - pos;
  if (left >= 16)
  {
    size_t const last = size - 16;
    for (;;)
    {
      int const found = mask(load_unaligned<__m128i>(data + pos));
      if (found != 0)
      {
        return pos + lowest_set_bit(found);
      }
      if (pos == last)
      {
        return size;
      }
      pos += (std::min)(size_t{16}, last - pos);
    }
  }

  // Pack two possibly overlapping loads. The mask can rule out a match, but its lane numbers
  // need not be offsets in the input.
  if (left >= 8)
  {
    __m128i first = _mm_setzero_si128();
    __m128i last = _mm_setzero_si128();
    std::memcpy(&first, data + pos, 8);
    std::memcpy(&last, data + size - 8, 8);
    if (mask(_mm_unpacklo_epi64(first, last)) == 0)
    {
      return size;
    }
  }
  else if (left >= 4)
  {
    __m128i const first = _mm_cvtsi32_si128(load_unaligned<int>(data + pos));
    __m128i const last = _mm_cvtsi32_si128(load_unaligned<int>(data + size - 4));
    if ((mask(_mm_unpacklo_epi32(first, last)) & 0xff) == 0)
    {
      return size;
    }
  }

  return find_byte_if(data, pos, size, matches);
}
#endif

/**
 * Finds the first match in [pos, size) eight bytes at a time. `has_candidate` tells whether a word
 * may hold a match, and `matches` tells whether a byte is one
 */
template <typename THasCandidate, typename TMatches>
QUILL_NODISCARD inline size_t find_byte_by_word(char const* data, size_t pos, size_t size,
                                                THasCandidate has_candidate, TMatches matches) noexcept
{
  for (; size - pos >= sizeof(uint64_t); pos += sizeof(uint64_t))
  {
    if (has_candidate(load_unaligned<uint64_t>(data + pos)))
    {
      // Share the scalar loop with the tail so the JSON writer can inline this scan.
      break;
    }
  }

  // A candidate before pos in the overlapping tail only triggers the scalar check.
  size_t const remaining = size - pos;
  if ((remaining != 0) && (remaining < sizeof(uint64_t)) && (size >= sizeof(uint32_t)) &&
      !has_candidate(load_byte_scan_tail(data, size)))
  {
    return size;
  }
  return find_byte_if(data, pos, size, matches);
}

/**
 * The XORs turn quotes and backslashes into zero bytes, which subtracting one flags in their high
 * bits. A borrow can also flag an adjacent byte, so the scalar scan locates the exact match. The
 * logfmt scan works the same way.
 */
QUILL_NODISCARD inline bool has_json_escape_candidate(uint64_t word) noexcept
{
  uint64_t const quote = word ^ (byte_ones * '"');
  uint64_t const backslash = word ^ (byte_ones * '\\');
  uint64_t const candidates = (word - (byte_ones * 0x20u)) | word | ((quote - byte_ones) & ~quote) |
    ((backslash - byte_ones) & ~backslash);
  return (candidates & byte_high_bits) != 0;
}

/**
 * @return the position of the first byte below 0x20, quote, backslash or non-ASCII byte in
 * [pos, size), or size if there is none.
 * A non-ASCII byte starts a possible UTF-8 sequence for the JSON writer to check.
 */
QUILL_NODISCARD inline size_t find_json_escape_candidate(char const* data, size_t pos, size_t size) noexcept
{
  auto const matches = [](unsigned char c)
  { return (c < 0x20) || (c == '"') || (c == '\\') || (c >= 0x80); };
#if !defined(_M_ARM64EC) && (defined(__SSE2__) || defined(_M_X64))
  // The original high bits of the bytes select non-ASCII.
  auto const mask = [](__m128i bytes) { return byte_match_mask<0x1f, '"', '\\'>(bytes, bytes); };
  return find_byte_sse2(data, pos, size, mask, matches);
#else
  return find_byte_by_word(data, pos, size, has_json_escape_candidate, matches);
#endif
}

/** @return the position of the first byte <= Last or equal to A, B or C in [pos, size), or size */
template <unsigned char Last, unsigned char A, unsigned char B, unsigned char C>
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline size_t find_logfmt_byte(char const* data, size_t pos, size_t size) noexcept
{
  auto const matches = [](unsigned char c)
  { return (c <= Last) || (c == A) || (c == B) || (c == C); };
#if !defined(_M_ARM64EC) && (defined(__SSE2__) || defined(_M_X64))
  auto const mask = [](__m128i bytes)
  {
    return byte_match_mask<Last, A, B>(bytes, _mm_cmpeq_epi8(bytes, _mm_set1_epi8(static_cast<char>(C))));
  };
  return find_byte_sse2(data, pos, size, mask, matches);
#else
  auto const has_candidate = [](uint64_t word)
  {
    uint64_t const a = word ^ (byte_ones * A);
    uint64_t const b = word ^ (byte_ones * B);
    uint64_t const c = word ^ (byte_ones * C);
    uint64_t const candidates = ((word - (byte_ones * (Last + 1u))) & ~word) |
      ((a - byte_ones) & ~a) | ((b - byte_ones) & ~b) | ((c - byte_ones) & ~c);
    return (candidates & byte_high_bits) != 0;
  };
  return find_byte_by_word(data, pos, size, has_candidate, matches);
#endif
}

/** @return the position of the first byte forbidden in a logfmt key or an unquoted value, or size */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline size_t find_logfmt_quoted_byte(char const* data, size_t pos,
                                                                          size_t size) noexcept
{
  return find_logfmt_byte<0x20, '=', '"', 0x7f>(data, pos, size);
}

/** @return the position of the first byte to escape inside a quoted logfmt value, or size */
QUILL_NODISCARD QUILL_ATTRIBUTE_HOT inline size_t find_logfmt_escape_byte(char const* data, size_t pos,
                                                                          size_t size) noexcept
{
  return find_logfmt_byte<0x1f, '"', '\\', 0x7f>(data, pos, size);
}

/** @return true if a byte of word is outside ' ' to '~'. Only such a byte can cause a carry or borrow. */
QUILL_NODISCARD inline bool has_byte_outside_printable_ascii(uint64_t word) noexcept
{
  uint64_t const outside = ((word - (byte_ones * ' ')) & ~word) | (word + byte_ones) | word;
  return (outside & byte_high_bits) != 0;
}

/** The backend's printable-character predicate evaluated once for each byte value. */
struct PrintableChars
{
  /**
   * @return how many bytes of text to escape at pos, 0 when the byte is printable. A C1 control
   * character is two bytes in UTF-8, 0xC2 and one from 0x80 to 0x9F. The second one can be the
   * first byte of the next argument, so a 0xC2 at the end of text is not printable
   */
  QUILL_NODISCARD size_t escape_size(std::string_view text, size_t pos) const noexcept
  {
    if (printable[static_cast<unsigned char>(text[pos])])
    {
      return 0;
    }

    if (!escapes_c1_controls || (text[pos] != '\xC2') || (pos + 1 == text.size()))
    {
      return 1;
    }

    return ((static_cast<unsigned char>(text[pos + 1]) & 0xE0u) == 0x80u) ? 2 : 0;
  }

  QUILL_NODISCARD bool contains_non_printable(std::string_view text) const noexcept
  {
    char const* const data = text.data();
    size_t const size = text.size();

    // Only words with a byte outside ' ' to '~' need table lookups. The table can accept
    // those bytes too, e.g. newlines or bytes of UTF-8.
    auto const is_printable_word = [this, data](size_t first)
    {
      if (QUILL_LIKELY(!has_byte_outside_printable_ascii(load_unaligned<uint64_t>(data + first))))
      {
        return true;
      }

      for (size_t i = first; i < first + sizeof(uint64_t); ++i)
      {
        if (!printable[static_cast<unsigned char>(data[i])])
        {
          return false;
        }
      }
      return true;
    };

    size_t pos{0};
    if (printable_ascii)
    {
      size_t const word_end = size - (size % sizeof(uint64_t));
      while ((pos != word_end) && is_printable_word(pos))
      {
        pos += sizeof(uint64_t);
      }

      if ((pos == word_end) && (size >= sizeof(uint32_t)) &&
          !has_byte_outside_printable_ascii(load_byte_scan_tail(data, size)))
      {
        return false;
      }
    }

    // The table also rejects the 0xC2 of a printable character, so this looks at the rest too
    for (; pos != size; ++pos)
    {
      if (escape_size(text, pos) != 0)
      {
        return true;
      }
    }
    return false;
  }

  std::array<bool, 256> printable{};
  bool printable_ascii{false}; /**< every byte from ' ' to '~' is printable */

  /** printable[0xC2] is then false, and the byte after a 0xC2 decides, see escape_size() */
  bool escapes_c1_controls{false};
};

/**
 * Takes the first tag off `tags`, the text of the tags of a log statement, e.g. "#net #tls " for
 * TAGS("net", "tls")
 * @return the name of the tag, e.g. "net"
 */
QUILL_NODISCARD inline std::string_view take_tag(std::string_view& tags) noexcept
{
  std::string_view tag = tags.substr(0, tags.find(" #"));
  tags.remove_prefix((std::min)(tag.size() + 1, tags.size()));

  tag.remove_prefix((tag.substr(0, 1) == "#") ? 1 : 0);
  return tag.substr(0, tag.find_last_not_of(' ') + 1);
}

/** @return true if every byte is in [0x00, 0x7f] */
QUILL_NODISCARD inline bool is_ascii(std::string_view text) noexcept
{
  char const* const data = text.data();
  size_t const size = text.size();
  uint64_t bits{0};

  if (size >= sizeof(uint64_t))
  {
    for (size_t pos = 0; size - pos > sizeof(uint64_t); pos += sizeof(uint64_t))
    {
      bits |= load_unaligned<uint64_t>(data + pos);
    }
    // One possibly overlapping load covers the tail, including an exact last word.
    bits |= load_unaligned<uint64_t>(data + size - sizeof(uint64_t));
  }
  else if (size >= sizeof(uint32_t))
  {
    bits = load_unaligned<uint32_t>(data) | load_unaligned<uint32_t>(data + size - sizeof(uint32_t));
  }
  else if (size != 0)
  {
    bits = static_cast<unsigned char>(data[0]) | static_cast<unsigned char>(data[size / 2]) |
      static_cast<unsigned char>(data[size - 1]);
  }

  return (bits & byte_high_bits) == 0;
}
} // namespace detail

QUILL_END_NAMESPACE
