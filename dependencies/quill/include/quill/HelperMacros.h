/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#ifndef QUILL_USE_MODULE
  #include "quill/DeferredFormatCodec.h"
  #include "quill/DirectFormatCodec.h"
  #include "quill/bundled/fmt/format.h"
  #include "quill/bundled/fmt/ostream.h"
#endif

/**
 * Convenient macro to define a formatter for a user defined type.
 * This macro will define a formatter for the type and a codec for the type.
 * The formatter will use the fmt::ostream_formatter and the codec will use the DeferredFormatCodec.
 * The type can contain commas, e.g. QUILL_LOGGABLE_DEFERRED_FORMAT(ns::Pair<int, int>).
 */
#define QUILL_LOGGABLE_DEFERRED_FORMAT(...)                                                        \
  template <>                                                                                      \
  struct fmtquill::formatter<__VA_ARGS__> : fmtquill::ostream_formatter                            \
  {                                                                                                \
  };                                                                                               \
                                                                                                   \
  template <>                                                                                      \
  struct quill::Codec<__VA_ARGS__> : quill::DeferredFormatCodec<__VA_ARGS__>                       \
  {                                                                                                \
  };

/**
 * Convenient macro to define a formatter for a user defined type.
 * This macro will define a formatter for the type and a codec for the type.
 * The formatter will use the fmt::ostream_formatter and the codec will use the DirectFormatCodec.
 * The type can contain commas, e.g. QUILL_LOGGABLE_DIRECT_FORMAT(ns::Pair<int, int>).
 */
#define QUILL_LOGGABLE_DIRECT_FORMAT(...)                                                          \
  template <>                                                                                      \
  struct fmtquill::formatter<__VA_ARGS__> : fmtquill::ostream_formatter                            \
  {                                                                                                \
  };                                                                                               \
                                                                                                   \
  template <>                                                                                      \
  struct quill::Codec<__VA_ARGS__> : quill::DirectFormatCodec<__VA_ARGS__>                         \
  {                                                                                                \
  };
