# Third-Party Dependencies

The Poco C++ Libraries include third-party code in two forms:
1. **Bundled dependencies** in this `dependencies/` directory -- self-contained libraries that can be updated independently
2. **Embedded code** in the main source tree -- algorithms and small components integrated directly into Poco source files

When the CMake option `POCO_UNBUNDLED` is enabled, marked libraries
are replaced with system-installed versions via `find_package()`.

## Bundled Dependencies

| Library | Version | License | Used by | Unbundleable | Source |
|---------|---------|---------|---------|:------------:|--------|
| [zlib](zlib/) | 1.4 | Zlib | Foundation (compression/decompression streams) | Yes | https://github.com/madler/zlib |
| [pcre2](pcre2/) | 10.49 | BSD-3-Clause | Foundation (regular expressions) | Yes | https://github.com/PCRE2Project/pcre2 |
| [utf8proc](utf8proc/) | 2.12.0 | MIT | Foundation (Unicode normalization) | Yes | https://github.com/JuliaStrings/utf8proc |
| [expat](expat/) | 2.11.0 | MIT | XML (SAX/DOM parser) | Yes | https://github.com/libexpat/libexpat |
| [sqlite3](sqlite3/) | 3.55.0 | Public Domain | Data/SQLite (embedded database) | Yes | https://www.sqlite.org |
| [png](png/) | 1.6.59 | libpng License | PDF (PNG image support) | Yes | https://github.com/pnggroup/libpng |
| [v8_double_conversion](v8_double_conversion/) | 3.4.0 | BSD-3-Clause | Foundation (float-to-string conversion) | No | https://github.com/google/double-conversion |
| [pdjson](pdjson/) | git 57eb2c4 | Public Domain | JSON (streaming parser) | No | https://github.com/skeeto/pdjson |
| [tessil](tessil/) | 1.2.0 | MIT | Foundation (insertion-order-preserving hash containers) | No | https://github.com/Tessil/ordered-map |
| [hpdf](hpdf/) (libharu) | 2.4.6 | Zlib-like | PDF (PDF document generation) | No | https://github.com/libharu/libharu |
| [7zip](7zip/) (LZMA SDK) | 26.06 | Public Domain | SevenZip (7z archive support) | No | https://github.com/ip7z/7zip |
| [cpptrace](cpptrace/) | 1.0.4 | MIT | Foundation (stack trace support, optional) | No | https://github.com/jeremy-rifkin/cpptrace |
| [sqlite-vec](sqlite-vec/) | 0.1.9 | MIT OR Apache-2.0 | Data/SQLite (vector search, optional) | No | https://github.com/asg017/sqlite-vec |
| [quill](quill/) | 14.0.0 | MIT | Foundation (high-performance async logging, optional) | No | https://github.com/odygrd/quill |
| [wepoll](wepoll/) | 1.5.8 | BSD-2-Clause | Net (epoll emulation, Windows only) | No | https://github.com/piscisaureus/wepoll |

## Embedded Third-Party Code

The following third-party code is embedded directly in Poco source files. These are algorithm
implementations or minimal compatibility headers that are tightly integrated with Poco classes
and not practical to extract as separate libraries.

| Component | Files | License | Copyright | Notes |
|-----------|-------|---------|-----------|-------|
| Hyrise SQL Parser | `Data/SQLParser/` | MIT | Markus Dreseler, Hasso Plattner Institute | SQL query parsing (diverged fork) |
| CppUnit test framework | `CppUnit/` | CppUnit-old (permissive) | Michael Feathers | Poco's unit test framework |
| BSD random number generator | `Foundation/src/Random.cpp`, `Foundation/include/Poco/Random.h` | BSD-4-Clause | 1983-1993 The Regents of the University of California | FreeBSD libc `random()` algorithm |
| RSA MD4 algorithm | `Foundation/src/MD4Engine.cpp`, `Foundation/include/Poco/MD4Engine.h` | RSA-MD | 1991-1992 RSA Data Security, Inc. | RFC 1320 reference implementation |
| RSA MD5 algorithm | `Foundation/src/MD5Engine.cpp`, `Foundation/include/Poco/MD5Engine.h` | RSA-MD | 1991-1992 RSA Data Security, Inc. | RFC 1321 reference implementation |
| SHA-1 algorithm | `Foundation/src/SHA1Engine.cpp` | Public Domain | Peter C. Gutmann (1992), modified by Carl Ellison | Based on public domain implementation |
| SHA-2 algorithm | `Foundation/src/SHA2Engine.cpp` | Apache-2.0 | mbed TLS project (ARM) | FIPS 180-4 (SHA-224/256/384/512) |
| CMake C++20 compiler check | `cmake/CXX2x.cmake` | MIT | Nathan Osman (2013) | Based on his CMake module for compiler feature detection; the check itself is reimplemented as a compile test |
| PostgreSQL large object header | `Data/PostgreSQL/include/libpq/libpq-fs.h` | PostgreSQL License | PostgreSQL Global Development Group | Minimal header for large object definitions |
| NASA WorldWind geodesy | `Geo/include/Poco/Geo/Angle.h`, `Geo/src/Angle.cpp`, `Geo/include/Poco/Geo/LatLon.h`, `Geo/src/LatLon.cpp` | Apache-2.0 | United States Government, as represented by the Administrator of NASA | Angle and LatLon are based on the WorldWind Java classes of the same names |
| WGS84 cartesian conversion | `Geo/src/LatLon.cpp` | MIT | Christian Berger (2018) | LatLon::toCartesian(), from WGS84toCartesian.hpp |
| Rhumb line calculations | `Geo/src/LatLon.cpp` | MIT | Chris Veness (2002-2022) | LatLon::rhumbDistanceTo(), rhumbAzimuthTo() and rhumbEndPosition(), from movable-type.co.uk/scripts/latlong.html |

## Additional Notes
* `sqlite-vec` maps `__builtin_popcountl` to the MSVC intrinsic `__popcnt64`, which does not exist on 32-bit x86; `sqlite-vec/popcnt64_win32.c` supplies the symbol there so the bundled source stays unmodified.
* `sqlite-vec` is bundled from the upstream release *amalgamation* archive (`sqlite-vec-<ver>-amalgamation.tar.gz`), which does not include license files; `LICENSE-MIT` and `LICENSE-APACHE` are copied from the upstream repository tag. The extension is always compiled from the bundled sources, also when SQLite itself is unbundled (`POCO_SQLITE_UNBUNDLED`); an unbundled SQLite must be version 3.37 or newer. NEON SIMD kernels are enabled only under Clang (GCC rejects the upstream intrinsic conversions). sqlite-vec is pre-v1; expect breaking upstream changes when updating.
* `sqlite-vec` is compiled with `-Wno-pointer-bool-conversion` under Clang: with `SQLITE_CORE`, its checks such as `if (sqlite3_mutex_enter)` test the address of a function, which is always true, and Clang warns about each of them.
* `tessil/ordered-map` is modified so that `tsl::detail_ordered_hash::numeric_cast()` and `tsl::detail_ordered_hash::deserialize_value()` have external linkage. These functions originally have internal linkage (marked `static`), which prevented the `Poco` module from being built as all exported symbols require external linkage. This should remain until [Tessil/ordered-map#54](https://github.com/Tessil/ordered-map/pull/54) is merged.
* `hpdf` (libharu) is modified so that the libpng read callback `PngReadFunc()` in `src/hpdf_image_png.c` takes the `size_t` length of `png_rw_ptr` instead of `png_uint_32`, and is passed to `png_set_read_fn()` without a cast. Calling it through the mismatched function pointer is undefined behavior, which UBSan reports (`-fsanitize=function`). This should remain until [libharu/libharu#379](https://github.com/libharu/libharu/pull/379) is merged.
* `pcre2` is modified so that `src/pcre2_internal.h` and `src/pcre2posix.c` include `pcre2_config.h` instead of `config.h`, and the `#error` for C++ compilation in `src/pcre2_internal.h` is commented out, because `Foundation/src/Unicode.cpp` includes that header for the Unicode tables. `src/pcre2_config.h` is upstream `src/config.h.generic` with a block of POCO settings at the top, `src/pcre2.h` is upstream `src/pcre2.h.generic` and `src/pcre2_chartables.c` is upstream `src/pcre2_chartables.c.dist`; `update-bundled-dep.sh` does not update these three files, so they are updated by hand.
* `png/src/pnglibconf.h` is upstream `scripts/pnglibconf.h.prebuilt`, which `update-bundled-dep.sh` does not update.
* `7zip` is built with `Z7_PPMD_SUPPORT` (`7zip/CMakeLists.txt`), which enables the PPMd decoder of `7zDec.c`.
* `7zip` is compiled with `-fno-sanitize=alignment` when `POCO_SANITIZEFLAGS` contains `undefined` or `alignment` (`7zip/CMakeLists.txt`). On CPUs that allow unaligned access (`MY_CPU_LE_UNALIGN` in `src/CpuArch.h`, for example x86-64 and ARM64), the SDK accesses 16-, 32- and 64-bit integers at unaligned addresses through pointer casts, such as the fields of the 7z header. That is undefined behavior, which UBSan reports. The option applies to the bundled SDK only, and its source is unmodified. This should remain until a 7-Zip release fixes the unaligned access, as proposed in [ip7z/7zip#314](https://github.com/ip7z/7zip/pull/314).
* `quill` only supports specific OS and CPU architecture combinations. `ENABLE_FASTLOGGER` is auto-disabled on unsupported platforms via a whitelist in the top-level `CMakeLists.txt` (derived from `ThreadUtilities.h`, `BackendWorkerLock.h`, and `Rdtsc.h`). When updating quill from upstream, re-assess the whitelist against the new version's platform support.
* The WorldWind Java sources are `gov/nasa/worldwind/geom/Angle.java` and `gov/nasa/worldwind/geom/LatLon.java` in [NASAWorldWind/WorldWindJava](https://github.com/NASAWorldWind/WorldWindJava), with release v2.2.0 and later under Apache-2.0. The `Poco::Geo` classes are an independent C++ implementation of the same formulas, so there is nothing to synchronise mechanically when the Java sources change.
* [chrberger/WGS84toCartesian](https://github.com/chrberger/WGS84toCartesian) is the single-header origin of the forward projection, which `Poco::Geo::LatLon::toCartesian()` transcribes. The inverse, `LatLon::fromCartesian()`, is Poco's own: it solves that forward projection numerically and carries no third-party code.
* The rhumb line formulas are documented at [movable-type.co.uk/scripts/latlong.html](https://www.movable-type.co.uk/scripts/latlong.html), whose MIT terms ask that the copyright notice and a link to the page be retained; both are in `Geo/src/LatLon.cpp`. The page's own implementation is JavaScript, so there is nothing to bundle.
* The great-circle and meridional arc formulas in `Geo/src/LatLon.cpp` cite Snyder, *Map Projections - A Working Manual* (USGS Professional Paper 1395), a work of the United States Government and in the public domain. The citations are kept for reference; a formula is not itself subject to copyright.
* `Poco::Geo::PolygonalGeofence` implements the even-odd rule from its published description rather than from any particular implementation, so it carries no third-party code.
