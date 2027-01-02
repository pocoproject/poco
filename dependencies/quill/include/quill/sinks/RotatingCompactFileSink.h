/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/sinks/CompactFileSink.h" // IWYU pragma: export
#include "quill/sinks/RotatingSink.h"    // IWYU pragma: export

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

using RotatingCompactFileSink = RotatingSink<CompactFileSink>;

QUILL_END_EXPORT

QUILL_END_NAMESPACE
