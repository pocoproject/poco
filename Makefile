#
# Makefile
#
# CMake-forwarding Makefile for POCO
#

.DEFAULT_GOAL := all

# All goals use the same build directory.
.NOTPARALLEL:

CMAKE_BUILD_DIR ?= cmake-build
CMAKE_BUILD_TYPE ?= RelWithDebInfo
CMAKE_GENERATOR ?= $(shell command -v ninja >/dev/null 2>&1 && echo "Ninja" || echo "Unix Makefiles")
CMAKE_BUILD_PARALLEL_LEVEL ?= $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null)
CMAKE_OPTIONS ?=

# CMake applies CMAKE_GENERATOR and CMAKE_BUILD_TYPE from the environment only
# when it creates the build directory; given on the command line, they also
# change an existing one.
export CMAKE_GENERATOR CMAKE_BUILD_TYPE CMAKE_BUILD_PARALLEL_LEVEL

# An empty CMAKE_BUILD_PARALLEL_LEVEL makes cmake --build pass an unlimited -j
# to make.
ifeq ($(CMAKE_BUILD_PARALLEL_LEVEL),)
unexport CMAKE_BUILD_PARALLEL_LEVEL
endif

CMAKE_CONFIGURE = cmake -S . -B "$(CMAKE_BUILD_DIR)" \
	$(if $(filter command line,$(origin CMAKE_GENERATOR)),-G "$(CMAKE_GENERATOR)") \
	$(if $(filter command line,$(origin CMAKE_BUILD_TYPE)),-DCMAKE_BUILD_TYPE=$(CMAKE_BUILD_TYPE)) \
	$(CMAKE_OPTIONS)

# --config only for a multi-config build directory: in a single-config one,
# install would skip the export files of a different build type.
CMAKE_MULTI_CONFIG = $$(grep -q '^CMAKE_CONFIGURATION_TYPES:' "$(CMAKE_BUILD_DIR)/CMakeCache.txt" 2>/dev/null && echo $(1) $(CMAKE_BUILD_TYPE))

.PHONY: all test install clean distclean help

help:
	@echo "POCO C++ Libraries - CMake Build"
	@echo ""
	@echo "Usage: make [target] [CMAKE_OPTIONS='-DENABLE_FOO=ON ...']"
	@echo ""
	@echo "Targets:"
	@echo "  all        - Configure and build (default)"
	@echo "  test       - Build and run tests"
	@echo "  install    - Install to CMAKE_INSTALL_PREFIX"
	@echo "  clean      - Remove build directory"
	@echo ""
	@echo "Variables:"
	@echo "  CMAKE_BUILD_DIR            - Build directory (default: cmake-build)"
	@echo "  CMAKE_BUILD_TYPE           - Build type (default: RelWithDebInfo)"
	@echo "  CMAKE_GENERATOR            - Generator (default: Ninja if installed, otherwise Unix Makefiles)"
	@echo "  CMAKE_BUILD_PARALLEL_LEVEL - Parallel build jobs (default: number of CPUs)"
	@echo "  CMAKE_OPTIONS              - Further options for the configure step"

all:
	$(CMAKE_CONFIGURE)
	cmake --build "$(CMAKE_BUILD_DIR)" $(call CMAKE_MULTI_CONFIG,--config)

test:
	$(CMAKE_CONFIGURE) -DENABLE_TESTS=ON
	cmake --build "$(CMAKE_BUILD_DIR)" $(call CMAKE_MULTI_CONFIG,--config)
	ctest --test-dir "$(CMAKE_BUILD_DIR)" --output-on-failure --no-tests=error $(call CMAKE_MULTI_CONFIG,-C)

install: all
	cmake --install "$(CMAKE_BUILD_DIR)" $(call CMAKE_MULTI_CONFIG,--config)

clean:
	@test ! -e "$(CMAKE_BUILD_DIR)" || { test -f "$(CMAKE_BUILD_DIR)/CMakeCache.txt" && test ! -f "$(CMAKE_BUILD_DIR)/CMakeLists.txt"; } || { echo "$(CMAKE_BUILD_DIR) is not a CMake build directory; not removed"; exit 1; }
	rm -rf -- "$(CMAKE_BUILD_DIR)"

distclean: clean
