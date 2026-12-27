#!/usr/bin/env bash
#
# One checkout can hold an Autotools build and a CMake build made at different
# revisions.  Each generates the test prototypes that CuTest.h includes, and
# neither may compile against the other's copy.  This script works on a copy of
# the tracked files and adds a test function before each switch of build
# system; a build that picks up stale declarations fails on
# -Werror=missing-prototypes.
#
# usage: check_mixed_test_builds.sh

set -euo pipefail

project_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/luminari-mixed-builds.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

git -C "$project_root" ls-files -z |
  tar -C "$project_root" --null --files-from=- -c | tar -C "$work" -x
cd "$work"
for header in campaign mud_options vnums; do
  cp "src/config/$header.example.h" "src/config/$header.h"
done

quietly() {
  "$@" >command.log 2>&1 || {
    cat command.log
    echo "failed: $*" >&2
    exit 1
  }
}

add_test() {
  printf '\nvoid Test_added_%s(CuTest *tc) { CuAssertTrue(tc, 1); }\n' "$1" \
    >>unittests/CuTest/test.helpers.c
}

quietly autoreconf -fi
quietly ./configure --enable-werror
quietly make unittests/CuTest/cutest-test.helpers.o

echo '==> CMake after Autotools'
add_test after_autotools
quietly cmake -S . -B build/mixed -G 'Unix Makefiles' -DBUILD_TESTS=ON -DLUMINARI_WERROR=ON
quietly make -C build/mixed unittests/CuTest/test.helpers.c.o

echo '==> Autotools after CMake'
add_test after_cmake
quietly make unittests/CuTest/cutest-test.helpers.o

echo '==> Mixed test builds passed'
