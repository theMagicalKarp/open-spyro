#!/usr/bin/env bash
# tools/psyz_test.sh — run PsyZ's own test suite with patches/psyz applied.
#
# The native build compiles patched copies of PsyZ files (native/wasm/
# psyz_patches.cmake) but never runs PsyZ's tests, so a patch could break
# PsyZ behaviour no open-spyro test covers. This copies external/psyz into
# build/psyz-test/ (the submodule stays clean), applies every
# patches/psyz/*.patch in name order, and runs PsyZ's `make test` (the native
# host runner, ztest) there. Each run re-syncs the copy, so patch edits and
# submodule bumps are picked up; PsyZ's test build dir is kept between runs.
#
#   tools/psyz_test.sh                       # make psyz-test
#   RUNNER_ARGS="--filter='libcd::*'" tools/psyz_test.sh
#
# Needs cmake, python3, rsync, patch and PsyZ's SDL submodule (initialised
# here).

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/external/psyz
COPY=$ROOT/build/psyz-test

test -f "$SRC/psyz/CMakeLists.txt" || git -C "$ROOT" submodule update --init external/psyz
test -f "$SRC/external/SDL/CMakeLists.txt" ||
  git -C "$SRC" submodule update --init --depth 1 external/SDL

mkdir -p "$COPY"
# Excluded paths survive --delete: the test build dir stays for incremental
# rebuilds; the rest are PsyZ submodules its native tests do not use.
rsync -a --delete \
  --exclude .git --exclude /psyz/tests/build --exclude /psyz/build \
  --exclude /decomp/tools --exclude /nugget --exclude /external/cimgui \
  "$SRC/" "$COPY/"

shopt -s nullglob
for p in "$ROOT"/patches/psyz/*.patch; do
  echo "psyz-test: applying $(basename "$p")"
  patch -p1 -N -t -s -d "$COPY" -i "$p"
done

# PsyZ defaults to Ninja; fall back to Makefiles where it is not installed.
gen=Ninja
command -v ninja >/dev/null || gen="Unix Makefiles"
make -C "$COPY/psyz" test CMAKE_GEN="$gen" ${RUNNER_ARGS:+RUNNER_ARGS="$RUNNER_ARGS"}
