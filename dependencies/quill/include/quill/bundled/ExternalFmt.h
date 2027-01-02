/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

/**
 * With QUILL_FMT_EXTERNAL defined, each header in quill/bundled/fmt includes this file and the
 * header of the same name of your {fmt}, in place of the bundled code. Define it for every file of
 * the program, and link the {fmt} library or define FMT_HEADER_ONLY.
 */
#include <fmt/base.h> // IWYU pragma: export

#if FMT_VERSION / 10000 != 12
  #error "QUILL_FMT_EXTERNAL needs {fmt} 12. Without it, Quill uses its bundled {fmt}"
#endif

namespace fmtquill = fmt;
