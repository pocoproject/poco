/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

// IWYU pragma: always_keep

#if !defined(QUILL_MODULE) && (__cplusplus > 202002L || (defined(_MSVC_LANG) && _MSVC_LANG > 202002L))
  #if __has_include(<stacktrace>)
    #include <stacktrace>
  #endif
#endif

#if defined(__cpp_lib_stacktrace)
  #include "quill/HelperMacros.h"

// Format on the calling thread, not on the backend thread: the Microsoft library registers an exit
// handler when it formats a trace, which waits forever during the last drain, as that runs inside
// the exit handlers.
QUILL_LOGGABLE_DIRECT_FORMAT(std::stacktrace)
#endif
