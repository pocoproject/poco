/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#include "quill/core/Attributes.h"
#include "quill/core/Codec.h"
#include "quill/std/detail/SequenceCodec.h"

#ifndef QUILL_MODULE
  #include <deque>
#endif

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

template <typename T, typename Allocator>
struct Codec<std::deque<T, Allocator>> : detail::SequenceCodec<std::deque, T, Allocator>
{
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
