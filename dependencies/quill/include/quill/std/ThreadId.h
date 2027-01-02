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

#include "quill/bundled/fmt/std.h"

#ifndef QUILL_MODULE
  #include <thread>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/** std::thread::id is copied whole and the backend prints it as operator<< does */
template <>
struct Codec<std::thread::id> : DeferredFormatCodec<std::thread::id>
{
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
