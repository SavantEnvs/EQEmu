#!/usr/bin/env bash
# mayhem/build.sh — build EQEmu's `common` library (ASan+UBSan, fuzzer-instrumented) with upstream's
# own CMake, link the fuzz harnesses against it, and build upstream's cppunit `tests` suite with
# normal flags for mayhem/test.sh.
#
# Dependencies come from Debian -dev packages plus cereal 1.3.2 (with its bundled rapidjson, which
# Debian strips) under /opt/toolchains/deps. Upstream's CMakeLists asks for vcpkg-only CONFIG
# package names; mayhem/cmake-shims maps them onto the Debian libraries, and an empty toolchain
# file keeps it from defaulting to the (absent) vcpkg submodule. Nothing is fetched here.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export CC CXX

cd "$SRC"
M="$SRC/mayhem"
CEREAL=/opt/toolchains/deps/cereal-1.3.2
# Upstream relies on <cstring>/<cstdint>/<string> arriving transitively through vcpkg's newer
# headers; Debian's don't pull them in, so force-include them rather than edit upstream sources.
COMPAT="-include cstring -include cstdint -include string"
# UBSan alignment checks are relaxed: the UDP layer reads its CRC/opcode fields with unaligned
# int16/int32 loads (reliable_stream_connection.cpp ValidateCRC), which fire on every odd-length
# datagram and are benign on x86. ASan and every other UBSan check stay on and halting.
RELAX="-fno-sanitize=alignment"
[ -n "$SANITIZER_FLAGS" ] || RELAX=""
FUZZ_COVERAGE="-fsanitize=fuzzer-no-link"
[ -n "$SANITIZER_FLAGS" ] || FUZZ_COVERAGE=""

common_cmake_args=(
  -G Ninja
  -DCMAKE_TOOLCHAIN_FILE="$M/cmake-shims/toolchain.cmake"
  -DCMAKE_PREFIX_PATH="$CEREAL;$M/cmake-shims"
  -DEQEMU_BUILD_SERVER=OFF -DEQEMU_BUILD_LOGIN=OFF -DEQEMU_BUILD_CLIENT_FILES=OFF
  -DEQEMU_BUILD_TESTS=ON -DEQEMU_BUILD_LUA=OFF -DEQEMU_BUILD_PERL=OFF -DEQEMU_BUILD_PCH=OFF
)

# 1) Sanitized + coverage-instrumented `common` (the fuzzed code).
cmake -S "$SRC" -B "$M/build-fuzz" "${common_cmake_args[@]}" -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $RELAX $FUZZ_COVERAGE $DEBUG_FLAGS $COMPAT"
cmake --build "$M/build-fuzz" -j"$MAYHEM_JOBS" --target common
LIBCOMMON="$M/build-fuzz/bin/libcommon.a"

# 2) Harnesses: libFuzzer binary + standalone reproducer each.
HFLAGS="$SANITIZER_FLAGS $RELAX $DEBUG_FLAGS $COMPAT -std=c++20 -I$SRC -isystem $CEREAL/include -I/usr/include/mariadb"
LIBS="$LIBCOMMON -lfmt -lmariadb -luv -lssl -lcrypto -lz -lsodium -luuid -ldl -lpthread"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$M/lsan_off.cc" -o "$M/build-fuzz/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$M/build-fuzz/standalone_main.o"
for h in fuzz_patch_decode fuzz_reliable_stream fuzz_servertalk fuzz_strings; do
  $CXX $HFLAGS -c "$M/harnesses/$h.cpp" -o "$M/build-fuzz/$h.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$M/build-fuzz/$h.o" "$M/build-fuzz/lsan_off.o" \
    $LIBS -o "$SRC/$h"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$M/build-fuzz/$h.o" "$M/build-fuzz/standalone_main.o" \
    "$M/build-fuzz/lsan_off.o" $LIBS -o "$SRC/$h-standalone"
done

# 3) Upstream's cppunit suite with normal flags (a separate, unsanitized build).
cmake -S "$SRC" -B "$M/build-tests" "${common_cmake_args[@]}" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS="$COMPAT $COVERAGE_FLAGS" -DCMAKE_EXE_LINKER_FLAGS="$COVERAGE_FLAGS"
cmake --build "$M/build-tests" -j"$MAYHEM_JOBS" --target tests
