#!/bin/bash
# Builds the review tools against a POCO source tree and its build directory.
#
#   build.sh <source-dir> <build-dir> <suffix> [extra compiler flags...]
#       bench.cpp and difftest.cpp against <source-dir>/Foundation/include and the
#       Foundation library in <build-dir>/lib -> bin/bench-<suffix>, bin/difftest-<suffix>.
#       Pass -DNO_MEM_API for a library without the in-memory encode() and decode().
#   build.sh --ref
#       bench_ref.cpp against Botan 3 and OpenSSL -> bin/bench-ref
set -euo pipefail

tools=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$tools/bin"

common=(-std=c++20 -O2 -g -Wall -Wextra)

if [ "${1:-}" = "--ref" ]; then
	# shellcheck disable=SC2046 # pkg-config output must split into words
	g++ "${common[@]}" -o "$tools/bin/bench-ref" "$tools/bench_ref.cpp" \
		$(pkg-config --cflags --libs botan-3) -lcrypto
	echo "built $tools/bin/bench-ref"
	exit 0
fi

if [ $# -lt 3 ]; then
	echo "usage: $0 <source-dir> <build-dir> <suffix> [extra compiler flags...] | $0 --ref" >&2
	exit 2
fi

source=$(cd "$1" && pwd)
build=$(cd "$2" && pwd)
suffix=$3
shift 3

include="$source/Foundation/include"
libdir="$build/lib"
if [ -e "$libdir/libPocoFoundation.so" ]; then
	lib=PocoFoundation
elif [ -e "$libdir/libPocoFoundationd.so" ]; then
	lib=PocoFoundationd
else
	echo "no libPocoFoundation.so or libPocoFoundationd.so in $libdir" >&2
	exit 1
fi

for tool in bench difftest; do
	g++ "${common[@]}" "$@" -I"$include" -o "$tools/bin/$tool-$suffix" "$tools/$tool.cpp" \
		-L"$libdir" -Wl,-rpath,"$libdir" -l"$lib"
	echo "built $tools/bin/$tool-$suffix ($lib from $libdir)"
done
