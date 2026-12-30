![alt text][logo]

[![poco-ci](https://github.com/pocoproject/poco/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/pocoproject/poco/actions/workflows/ci.yml)
[![CII Best Practices](https://bestpractices.coreinfrastructure.org/projects/370/badge)](https://bestpractices.coreinfrastructure.org/projects/370)


### POCO (Portable Components) C++ Libraries are:

- A collection of C++ class libraries, conceptually similar to the Java Class Library or the .NET Framework.
- Focused on solutions to frequently-encountered practical problems.
- Focused on "internet-age" network-centric applications.
- Written in efficient, modern, 100% ANSI/ISO Standard C++.
- Based on and complementing the C++ Standard Library/STL.
- Highly portable and available on many different platforms, from embedded to server.
- Open Source, licensed under the [Boost Software License](https://spdx.org/licenses/BSL-1.0).

![alt text][overview]

To start using POCO, see the [Guided Tour](https://docs.pocoproject.org/current/00100-GuidedTour.html)
and [Getting Started](https://docs.pocoproject.org/current/00200-GettingStarted.html) documents.


## Quick Start (with CMake)

### Prerequisites

- CMake 3.26 or newer
- A C++20 compiler and standard library (Visual C++ 2022, GCC 12, Clang 16, Apple Clang 16, or newer). A build
  with an older language standard stops with an error. BSON and MongoDB need Visual C++ 19.51 (Visual Studio 2026
  18.6) or newer; CMake disables them with an older Visual C++.
- OpenSSL 1.1.1 or newer headers and libraries (optional, but recommended)
- MySQL, PostgreSQL, ODBC, and Apache/APR client libraries (optional)
- CMake 3.28 or later and Ninja (for C++ modules)

Most Unix/Linux systems already have OpenSSL preinstalled. If your system
does not have OpenSSL, please get it from <https://www.openssl.org> or
another source. You do not have to build OpenSSL yourself - a binary
distribution is fine. For example, via Debian APT:

```
$ sudo apt-get install openssl libssl-dev
```

On macOS, the easiest way to install OpenSSL is via [Homebrew](https://brew.sh):

```
$ brew install openssl
```

On Windows, the easiest way to install OpenSSL is via
[WinGet](https://learn.microsoft.com/en-us/windows/package-manager/winget/):
```
$ winget install --id -e ShiningLight.OpenSSL.Dev
```
One may use a binary (prebuilt) release, for example the one from Shining Light
Productions that comes with a
[Windows installer](https://www.slproweb.com/products/Win32OpenSSL.html).
OpenSSL can also be installed via the `vcpkg` package manager.

On Windows, POCO can also use the native Windows TLS APIs (SChannel).

### Installing All Dependencies (Linux, macOS, Windows)

All dependencies can be installed with the following commands:

#### Debian Linux (including Ubuntu and Raspbian)

```
$ sudo apt-get -y update && sudo apt-get -y install git g++ cmake libssl-dev libmysqlclient-dev libpq-dev
```

#### RedHat Linux

```
$ sudo dnf install -y git gcc-c++ cmake openssl-devel mysql-devel postgresql-devel
```

#### Arch Linux

```
$ sudo pacman -Syu --noconfirm git gcc make cmake openssl mariadb-libs postgresql-libs
```

#### macOS (with Homebrew)

```
$ brew install cmake openssl mysql-client libpq
```

#### Windows (with WinGet)

```
$ winget install --id -e Git.Git LLVM.LLVM Kitware.CMake ShiningLight.OpenSSL.Dev PostgreSQL.PostgreSQL Oracle.MySQL Microsoft.msodbcsql
```

### Building with CMake (Linux, macOS, Windows)

[CMake](https://cmake.org) (version 3.26 or newer) is the official build system for
building the POCO C++ Libraries.

```
$ git clone -b main https://github.com/pocoproject/poco.git
$ cd poco
$ mkdir cmake-build
$ cd cmake-build
$ cmake ..
$ cmake --build . --config Release
```

On macOS, it's necessary to tell CMake where to find the OpenSSL headers
and libraries by setting the `OPENSSL_ROOT_DIR` CMake variable.
For example, if OpenSSL has been installed with Homebrew,
the `cmake` invocation becomes:

```
$ cmake .. -DOPENSSL_ROOT_DIR=/opt/homebrew/opt/openssl@3
```

On Intel Macs, use `/usr/local/opt/openssl@3` instead.

Similarly, the locations of other external libraries can be specified:

```
$ cmake .. -DOPENSSL_ROOT_DIR=/opt/homebrew/opt/openssl@3 -DMYSQL_ROOT_DIR=/opt/homebrew/opt/mysql-client -DPostgreSQL_ROOT_DIR=/opt/homebrew/opt/libpq
```

Other common ways of building with CMake (e.g., `cmake-gui`) will also work.

There are also a number of project-specific CMake variables that can be changed.


#### Reducing Binary Size

The default build includes all components and features. For size-constrained
deployments, consider the following options:

  - **Build only needed components** (`-DPOCO_MINIMAL_BUILD=ON
    -DENABLE_<COMPONENT>=ON`): Only build the specific libraries you need.

  - **Disable FastLogger** (`-DENABLE_FASTLOGGER=OFF`): The Quill-based
    high-performance logger adds ~290 KB to Foundation. Disable it if
    you don't need sub-microsecond logging.

  - **Enable hidden visibility** (`-DCMAKE_CXX_VISIBILITY_PRESET=hidden
    -DCMAKE_VISIBILITY_INLINES_HIDDEN=ON`): Allows the linker to discard
    unreferenced internal symbols from shared libraries.

Example combining all options:

```
$ cmake .. -DPOCO_MINIMAL_BUILD=ON -DENABLE_FOUNDATION=ON -DENABLE_NET=ON \
  -DENABLE_UTIL=ON -DENABLE_FASTLOGGER=OFF \
  -DCMAKE_CXX_VISIBILITY_PRESET=hidden -DCMAKE_VISIBILITY_INLINES_HIDDEN=ON
```


#### Leaving Out Features

The following options leave single features out of Foundation and Util:

  - `-DPOCO_NO_FILECHANNEL=ON`, `-DPOCO_NO_SPLITTERCHANNEL=ON`,
    `-DPOCO_NO_SYSLOGCHANNEL=ON`: `LoggingFactory` does not register
    the file, splitter and syslog channels, so a logging configuration
    cannot create them by name.

  - `-DPOCO_NO_WSTRING=ON`: `Poco::UTF16String` and `Poco::UTF32String`
    without `wchar_t` and `std::wstring` (not supported on Windows).

  - `-DPOCO_NO_FPENVIRONMENT=ON`: `Poco::FPEnvironment` does not
    access the rounding mode and the floating-point exception flags.

  - `-DPOCO_NO_SHAREDMEMORY=ON`: `Poco::SharedMemory` maps no memory.

  - `-DPOCO_UTIL_NO_INIFILECONFIGURATION=ON`: Util without
    `IniFileConfiguration`.


#### Cross-Compiling

With a proper CMake toolchain file (specified via the `CMAKE_TOOLCHAIN_FILE` CMake variable),
the POCO C++ Libraries can be cross-compiled for embedded Linux systems:

```
$ cmake .. -DCMAKE_TOOLCHAIN_FILE=/path/to/mytoolchain.cmake -DCMAKE_INSTALL_PREFIX=/path/to/target
```


#### Installing

The POCO C++ Libraries headers and libraries can optionally be installed by building the `install` target.

```
$ sudo cmake --build . --target install
```

The default install location is `/usr/local/` on Linux and macOS and
`C:\Program Files\` on Windows and can be overridden by setting
the `CMAKE_INSTALL_PREFIX` CMake variable.


#### Building and Installing - Using vcpkg

You can download and install poco using the [vcpkg](https://github.com/Microsoft/vcpkg) dependency manager:

```
$ git clone https://github.com/Microsoft/vcpkg.git
$ cd vcpkg
$ ./bootstrap-vcpkg.sh
$ ./vcpkg integrate install
$ ./vcpkg install poco
```
The poco port in vcpkg is kept up to date by Microsoft team members and community contributors.
If the version is out of date, please [create an issue or pull request](https://github.com/Microsoft/vcpkg)
on the vcpkg repository.


#### Building and Installing - Using Conan

You can download and install poco using the [Conan](https://github.com/conan-io/conan)
package manager. It needs to be [installed](https://conan.io/downloads.html) first.

You can install Poco libraries from [Conan Center](https://conan.io/center.html):

```
$ conan install --requires=poco/1.15.4
```

Or, you can download Poco recipe and build locally:

```
$ conan install --requires=poco/1.15.4 --build=poco
```

The Poco recipe and packages in Conan Center are kept up to date by Conan team members and community contributors.
If the version is out of date, or you detect any wrong behavior, please [create an issue or pull request](https://github.com/conan-io/conan-center-index)
on the Conan Center Index repository.


### Building with the Top-Level Makefile

The `Makefile` in the root directory runs CMake, so CMake is required. `make` configures and builds,
`make test` also builds and runs the tests, and `make install` installs to `CMAKE_INSTALL_PREFIX`:

```
$ make CMAKE_OPTIONS='-DENABLE_TESTS=ON'
```

The variables `CMAKE_BUILD_DIR` (default `cmake-build`), `CMAKE_BUILD_TYPE` (default `RelWithDebInfo`),
`CMAKE_GENERATOR` (default Ninja if it is installed, otherwise Unix Makefiles), `CMAKE_BUILD_PARALLEL_LEVEL`
(default: the number of CPUs) and `CMAKE_OPTIONS` (further options for the configure step) select the build.
The defaults of `CMAKE_BUILD_TYPE` and `CMAKE_GENERATOR` apply only to a new build directory. A build type
given on the `make` command line also changes an existing build directory; a different generator needs a new one
(`make clean`).


### Getting POCO via a Package Manager

POCO can also be obtained via different [package managers](https://pocoproject.org/download.html).


## Community and Contributing

POCO has an active user and contributing community, please visit our [website](https://pocoproject.org) and [blog](https://pocoproject.org/blog).
Answers to POCO-related questions can also be found on [Stack Overflow](https://stackoverflow.com/questions/tagged/poco-libraries).

Please see [CONTRIBUTING](CONTRIBUTING.md) for submitting contributions, bug reports, feature requests or security issues.

### POCO vs. Boost

In regards to [Boost](https://www.boost.org/), in spite of some functional overlapping,
POCO is best thought of as a Boost complement (rather than replacement).
Side-by-side use of Boost and POCO is a very common occurrence.

[overview]: doc/images/overview.png "Poco Overview"
[logo]: doc/images/logo.png "Poco Logo"
