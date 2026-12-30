/*************************************************
*      Perl-Compatible Regular Expressions       *
*************************************************/

/* PCRE is a library of functions to support regular expressions whose syntax
and semantics are as close as possible to those of the Perl 5 language.

                       Written by Philip Hazel
     Original API code Copyright (c) 1997-2012 University of Cambridge
          New API code Copyright (c) 2016-2024 University of Cambridge

-----------------------------------------------------------------------------
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.

    * Neither the name of the University of Cambridge nor the names of its
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
-----------------------------------------------------------------------------
*/


/* This module is a wrapper that provides a POSIX API to the underlying PCRE2
functions. The functions are called pcre2_regcomp(), pcre2_regexec(), etc.
pcre2posix.h defines the POSIX names as macros for the corresponding pcre2_xxx
functions, so any program that includes it and uses the POSIX names will call
the PCRE2 implementations instead. */


/* This module doesn't use pcre2_internal.h, because the pcre2posix dynamic
library has an "internal" view of some macros, but is an "external" client of
the pcre2-8 dynamic library. This is unusual, and justifies a (rare) direct
inclusion of config.h. */

#if defined HAVE_CONFIG_H && !defined PCRE2_CONFIG_H_IDEMPOTENT_GUARD
#define PCRE2_CONFIG_H_IDEMPOTENT_GUARD
#include "pcre2_config.h"
#endif



/* Ensure that the PCRE2POSIX_EXP_xxx macros are set appropriately for
compiling these functions. This must come before including pcre2posix.h, where
they are set for an application (using these functions) if they have not
previously been set. */

#if defined __cplusplus
#error This project uses C99. C++ is not supported.
#endif

#ifndef PCRE2POSIX_EXP_DECL
#if !defined(PCRE2POSIX_SHARED)
#define PCRE2POSIX_EXP_DECL extern
#elif defined(_WIN32)
#define PCRE2POSIX_EXP_DECL extern __declspec(dllexport)
#else
#define PCRE2POSIX_EXP_DECL extern PCRE2_EXPORT
#endif
#endif

#ifndef PCRE2POSIX_EXP_DEFN
#if !defined(PCRE2POSIX_SHARED)
#define PCRE2POSIX_EXP_DEFN extern
#elif defined(_WIN32)
#define PCRE2POSIX_EXP_DEFN extern __declspec(dllexport)
#else
#define PCRE2POSIX_EXP_DEFN extern PCRE2_EXPORT
#endif
#endif

/* Older versions of MSVC lack snprintf(). This define allows for
warning/error-free compilation and testing with MSVC compilers back to at least
MSVC 10/2010. Except for VC6 (which is missing some fundamentals and fails). */

#if defined(_MSC_VER) && (_MSC_VER < 1900)
#define snprintf _snprintf
#endif


/* Compile-time error numbers start at this value. It should probably never be
changed. This #define is a copy of the one in pcre2_internal.h. */

#define COMPILE_ERROR_BASE 100


/* Standard C headers */

#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* PCRE2 headers */

#include "pcre2.h"
#include "pcre2posix.h"
#include "pcre2_util.h"

/* For pcre2_tables.c */
#define PCRE2_PCRE2POSIX
/* Avoid collisions with pcre2test's tables when linking statically. */
#define PRIV(name) _pcre2posix_##name

#include "pcre2_tables.c"

/* Table to translate PCRE2 compile time error codes into POSIX error codes.
Only a few PCRE2 errors with a value greater than 23 turn into special POSIX
codes: most go to REG_BADPAT. The second table lists, in pairs, those that
don't, even though some of them cannot currently be provoked from within the
POSIX wrapper. */

static const int eint1[] = {
  // clang-format off
  0,           /* No error */
  REG_EESCAPE, /* \ at end of pattern */
  REG_EESCAPE, /* \c at end of pattern */
  REG_EESCAPE, /* unrecognized character follows \ */
  REG_BADBR,   /* numbers out of order in {} quantifier */
  /* 5 */
  REG_BADBR,   /* number too big in {} quantifier */
  REG_EBRACK,  /* missing terminating ] for character class */
  REG_ECTYPE,  /* invalid escape sequence in character class */
  REG_ERANGE,  /* range out of order in character class */
  REG_BADRPT,  /* nothing to repeat */
  /* 10 */
  REG_ASSERT,  /* internal error: unexpected repeat */
  REG_BADPAT,  /* unrecognized character after (? or (?- */
  REG_BADPAT,  /* POSIX named classes are supported only within a class */
  REG_BADPAT,  /* POSIX collating elements are not supported */
  REG_EPAREN,  /* missing ) */
  /* 15 */
  REG_ESUBREG, /* reference to non-existent subpattern */
  REG_INVARG,  /* pattern passed as NULL */
  REG_INVARG,  /* unknown compile-time option bit(s) */
  REG_EPAREN,  /* missing ) after (?# comment */
  REG_ESIZE,   /* parentheses nested too deeply */
  /* 20 */
  REG_ESIZE,   /* regular expression too large */
  REG_ESPACE,  /* failed to get memory */
  REG_EPAREN,  /* unmatched closing parenthesis */
  REG_ASSERT,  /* internal error: code overflow */
  // clang-format on
};

static const int eint2[] = {
  // clang-format off
   30, REG_ECTYPE,  /* unknown POSIX class name */
   32, REG_INVARG,  /* this version of PCRE2 does not have Unicode support */
   37, REG_EESCAPE, /* PCRE2 does not support \L, \l, \N{name}, \U, or \u */
   56, REG_INVARG,  /* internal error: unknown newline setting */
   92, REG_INVARG,  /* invalid option bits with PCRE2_LITERAL */
   98, REG_EESCAPE, /* missing digit after \0 in NO_BS0 mode */
   99, REG_EESCAPE, /* \K in lookaround */
  102, REG_EESCAPE, /* \ddd octal > \377 in PYTHON_OCTAL mode */
  // clang-format on
};

/* Table of texts corresponding to POSIX error codes */

static const char *const pstring[] = {
  // clang-format off
  "",                                /* Dummy for value 0 */
  "internal error",                  /* REG_ASSERT */
  "invalid repeat counts in {}",     /* BADBR      */
  "pattern error",                   /* BADPAT     */
  "? * + invalid",                   /* BADRPT     */
  "unbalanced {}",                   /* EBRACE     */
  "unbalanced []",                   /* EBRACK     */
  "collation error - not relevant",  /* ECOLLATE   */
  "bad class",                       /* ECTYPE     */
  "bad escape sequence",             /* EESCAPE    */
  "empty expression",                /* EMPTY      */
  "unbalanced ()",                   /* EPAREN     */
  "bad range inside []",             /* ERANGE     */
  "expression too big",              /* ESIZE      */
  "failed to get memory",            /* ESPACE     */
  "bad back reference",              /* ESUBREG    */
  "bad argument",                    /* INVARG     */
  "match failed",                    /* NOMATCH    */
  // clang-format on
};

/*************************************************
*          Translate error code to string        *
*************************************************/

/* Ensure that re_erroffset can be passed to snprintf() as %llu. */
STATIC_ASSERT(SIZE_MAX <= ULLONG_MAX, size_t_fits_in_unsigned_long_long);

PCRE2POSIX_EXP_DEFN size_t PCRE2_CALL_CONVENTION
pcre2_regerror(int errcode, const regex_t *preg, char *errbuf, size_t errbuf_size)
{
  const char *message;
  /* Ensure that offset_buf has enough space for a size_t decimal. This estimate
  of N characters in an N-bit build is a gross overestimate, but safe. */
  char offset_buf[sizeof(" at offset ") + sizeof(size_t) * CHAR_BIT];
  int snprintf_rc, have_offset = 0;
  PCRE2_SIZE i;

  message = (errcode <= 0 || errcode >= (int)(sizeof(pstring) / sizeof(char *)))
                ? "unknown error code"
                : pstring[errcode];

  if (preg != NULL &&
      preg->re_erroffset != SIZE_MAX
      // LCOV_EXCL_START - snprintf failures here are essentially unreachable
      && (snprintf_rc = snprintf(offset_buf, sizeof(offset_buf), " at offset %llu",
                                 (unsigned long long)preg->re_erroffset)) > 0 &&
      snprintf_rc < (int)sizeof(offset_buf)
      // LCOV_EXCL_STOP
  )
  {
    have_offset = 1;
    offset_buf[sizeof(offset_buf) - 1] = 0; // Paranoia for very old snprintf
  }

  for (i = 0; *message != 0; i++, message++)
    if (i + 1 < errbuf_size)
      errbuf[i] = *message;

  if (have_offset)
  {
    for (message = offset_buf; *message != 0; i++, message++)
      if (i + 1 < errbuf_size)
        errbuf[i] = *message;
  }

#if defined EBCDIC && 'a' != 0x81
  /* If compiling for EBCDIC, but the compiler's string literals are not EBCDIC,
  then we are in the "force EBCDIC 1047" mode. I have chosen to add a few lines
  here to translate the error strings on the fly, rather than require the string
  literals above to be written out arduously using the "STR_XYZ" macros. */
  for (PCRE2_SIZE j = 0; j < i && j + 1 < errbuf_size; ++j)
    errbuf[j] = PRIV(ascii_to_ebcdic_1047)[(uint8_t)errbuf[j]];
#endif

  /* Terminate message, even if truncated. */

  if (errbuf_size > 0)
    errbuf[(i < errbuf_size) ? i : errbuf_size - 1] = 0;
  i++;

  return i;
}



/*************************************************
*           Free store held by a regex           *
*************************************************/

PCRE2POSIX_EXP_DEFN void PCRE2_CALL_CONVENTION
pcre2_regfree(regex_t *preg)
{
  if (preg == NULL)
    return;
  pcre2_match_data_free(preg->re_match_data);
  preg->re_match_data = NULL;
  pcre2_code_free(preg->re_pcre2_code);
  preg->re_pcre2_code = NULL;
}



/*************************************************
*            Compile a regular expression        *
*************************************************/

/*
Arguments:
  preg        points to a structure for recording the compiled expression
  pattern     the pattern to compile
  cflags      compilation flags

Returns:      0 on success
              various non-zero codes on failure
*/

PCRE2POSIX_EXP_DEFN int PCRE2_CALL_CONVENTION
pcre2_regcomp(regex_t *preg, const char *pattern, int cflags)
{
  PCRE2_SIZE erroffset;
  PCRE2_SIZE patlen;
  int errorcode;
  pcre2_code *re_pcre2_code;
  pcre2_match_data *re_match_data;
  uint32_t options = 0;
  uint32_t re_nsub = 0;

  if (preg == NULL)
    return REG_INVARG;

  preg->re_match_data = NULL;
  preg->re_pcre2_code = NULL;
  preg->re_nsub = 0;
  preg->re_erroffset = SIZE_MAX;
  preg->re_cflags = 0;

  if (pattern == NULL)
    return REG_INVARG;

  if ((cflags & REG_PEND) != 0)
  {
    if (preg->re_endp == NULL || (uintptr_t)preg->re_endp < (uintptr_t)pattern)
      return REG_INVARG;
    patlen = (PCRE2_SIZE)(preg->re_endp - pattern);
  }
  else
  {
    preg->re_endp = NULL;
    patlen = PCRE2_ZERO_TERMINATED;
  }

  if ((cflags & ~(REG_ICASE | REG_NEWLINE | REG_DOTALL | REG_NOSUB | REG_UTF | REG_UCP |
                  REG_UNGREEDY | REG_PEND | REG_NOSPEC)) != 0)
    return REG_INVARG;

  if ((cflags & REG_ICASE) != 0)
    options |= PCRE2_CASELESS;
  if ((cflags & REG_NEWLINE) != 0)
    options |= PCRE2_MULTILINE;
  if ((cflags & REG_DOTALL) != 0)
    options |= PCRE2_DOTALL;
  if ((cflags & REG_NOSPEC) != 0)
    options |= PCRE2_LITERAL;
  if ((cflags & REG_UTF) != 0)
    options |= PCRE2_UTF;
  if ((cflags & REG_UCP) != 0)
    options |= PCRE2_UCP;
  if ((cflags & REG_UNGREEDY) != 0)
    options |= PCRE2_UNGREEDY;

  re_pcre2_code = pcre2_compile((PCRE2_SPTR)pattern, patlen, options, &errorcode, &erroffset, NULL);

  if (re_pcre2_code == NULL)
  {
    unsigned int i;

    preg->re_erroffset = erroffset;

    /* A negative value is a UTF error; otherwise all error codes are greater
    than COMPILE_ERROR_BASE, but check, just in case. */

    if (errorcode < COMPILE_ERROR_BASE)
      return REG_BADPAT;
    errorcode -= COMPILE_ERROR_BASE;

    if (errorcode < (int)(sizeof(eint1) / sizeof(const int)))
      return eint1[errorcode];
    for (i = 0; i < sizeof(eint2) / sizeof(const int); i += 2)
      if (errorcode == eint2[i])
        return eint2[i + 1];
    return REG_BADPAT;
  }

  (void)pcre2_pattern_info(re_pcre2_code, PCRE2_INFO_CAPTURECOUNT, &re_nsub);
  re_match_data = pcre2_match_data_create(re_nsub + 1, NULL);

  if (re_match_data == NULL)
  {
    /* There is no facility for passing a custom allocator to the POSIX API, so
    our test code cannot force a malloc failure here. If there were an API to
    customize the default (global) PCRE2 allocator, we could test it. Since the
    code is nonetheless reachable, I prefer not to exclude it from coverage
    reporting. */
    pcre2_code_free(re_pcre2_code);
    return REG_ESPACE;
  }

  preg->re_pcre2_code = re_pcre2_code;
  preg->re_match_data = re_match_data;
  preg->re_nsub = (size_t)re_nsub;
  preg->re_cflags = cflags;

  return 0;
}



/*************************************************
*              Match a regular expression        *
*************************************************/

/* A match_data block was obtained when the pattern was compiled, to save having
to allocate and free it for each match. If REG_NOSUB was specified at compile
time, the nmatch and pmatch arguments are ignored except as input for
REG_STARTEND, and the only result is yes/no/error. */

PCRE2POSIX_EXP_DEFN int PCRE2_CALL_CONVENTION
pcre2_regexec(const regex_t *preg, const char *string, size_t nmatch, regmatch_t pmatch[],
              int eflags)
{
  int rc;
  PCRE2_SIZE so, eo;
  uint32_t options = 0;
  pcre2_match_data *md;

  if (preg == NULL || preg->re_pcre2_code == NULL || preg->re_match_data == NULL || string == NULL)
    return REG_INVARG;

  if ((eflags & ~(REG_NOTBOL | REG_NOTEOL | REG_NOTEMPTY | REG_STARTEND)) != 0)
    return REG_INVARG;

  md = (pcre2_match_data *)preg->re_match_data;

  if ((eflags & REG_NOTBOL) != 0)
    options |= PCRE2_NOTBOL;
  if ((eflags & REG_NOTEOL) != 0)
    options |= PCRE2_NOTEOL;
  if ((eflags & REG_NOTEMPTY) != 0)
    options |= PCRE2_NOTEMPTY;

  /* When REG_NOSUB was specified, or if no vector has been passed in which to
  put captured strings, ensure that nmatch is zero. This will stop any attempt to
  write to pmatch. */

  if ((preg->re_cflags & REG_NOSUB) != 0 || pmatch == NULL)
    nmatch = 0;

  /* REG_STARTEND is a BSD extension, to allow for non-NUL-terminated strings.
  The man page from OS X says "REG_STARTEND affects only the location of the
  string, not how it is matched". That is why the "so" value is used to bump the
  start location rather than being passed as a PCRE2 "starting offset". */

  if ((eflags & REG_STARTEND) != 0)
  {
    if (pmatch == NULL)
      return REG_INVARG;
    if (pmatch[0].rm_so < 0 || pmatch[0].rm_eo < 0 || pmatch[0].rm_so > pmatch[0].rm_eo)
      return REG_INVARG;
    so = (PCRE2_SIZE)pmatch[0].rm_so;
    eo = (PCRE2_SIZE)pmatch[0].rm_eo;
  }
  else
  {
    so = 0;
    eo = strlen(string);
  }

  rc = pcre2_match((const pcre2_code *)preg->re_pcre2_code, (PCRE2_SPTR)string + so, (eo - so), 0,
                   options, md, NULL);

  /* Successful match */

  if (rc >= 0)
  {
    size_t i;
    size_t count = rc == 0 ? pcre2_get_ovector_count(md) : (size_t)rc;
    PCRE2_SIZE *ovector = pcre2_get_ovector_pointer(md);
    if (count > nmatch)
      count = nmatch;
    for (i = 0; i < count; i++)
    {
      if (ovector[i * 2] == PCRE2_UNSET || ovector[i * 2] + so > (PCRE2_SIZE)INT_MAX ||
          ovector[i * 2 + 1] == PCRE2_UNSET || ovector[i * 2 + 1] + so > (PCRE2_SIZE)INT_MAX)
      {
        pmatch[i].rm_so = -1;
        pmatch[i].rm_eo = -1;
      }
      else
      {
        pmatch[i].rm_so = (int)(ovector[i * 2] + so);
        pmatch[i].rm_eo = (int)(ovector[i * 2 + 1] + so);
      }
    }

    for (; i < nmatch; i++)
      pmatch[i].rm_so = pmatch[i].rm_eo = -1;
    return 0;
  }

  /* Unsuccessful match */

  if (rc <= PCRE2_ERROR_UTF8_ERR1 && rc >= PCRE2_ERROR_UTF8_ERR21)
    return REG_INVARG;

  /* Most of these are events that won't occur during testing, so exclude them
  from coverage. */

  switch (rc)
  {
  case PCRE2_ERROR_BAD_BACKSLASH_K:
    return REG_BADPAT;
  case PCRE2_ERROR_DEPTHLIMIT:
    return REG_ESPACE;
  case PCRE2_ERROR_HEAPLIMIT:
    return REG_ESPACE;
  case PCRE2_ERROR_MATCHLIMIT:
    return REG_ESPACE;
  case PCRE2_ERROR_NOMATCH:
    return REG_NOMATCH;
  case PCRE2_ERROR_RECURSELOOP:
    return REG_BADPAT;

    /* LCOV_EXCL_START */
  case PCRE2_ERROR_BADMODE:
    return REG_INVARG;
  case PCRE2_ERROR_BADMAGIC:
    return REG_INVARG;
  case PCRE2_ERROR_BADOFFSET:
    return REG_INVARG;
  case PCRE2_ERROR_BADOFFSETLIMIT:
    return REG_INVARG;
  case PCRE2_ERROR_BADOPTION:
    return REG_INVARG;
  case PCRE2_ERROR_BADUTFOFFSET:
    return REG_INVARG;
  case PCRE2_ERROR_JIT_STACKLIMIT:
    return REG_ESPACE;
  case PCRE2_ERROR_NOMEMORY:
    return REG_ESPACE;
  case PCRE2_ERROR_NULL:
    return REG_INVARG;
  default:
    return REG_ASSERT;
    /* LCOV_EXCL_STOP */
  }
}

/* End of pcre2posix.c */
