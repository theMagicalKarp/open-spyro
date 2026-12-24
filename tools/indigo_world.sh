#!/usr/bin/env bash
# tools/indigo_world.sh — play indigo's world disc in this build.
#
#   tools/indigo_world.sh                        every suite, headless, pass/fail
#   tools/indigo_world.sh --play LEVEL [OPT...]  the disc in a window, from a level
#   tools/indigo_world.sh --play SCENE [OPT...]  one of indigo's scenes by itself
#
# indigo (github.com/theMagicalKarp/indigo) makes a blank disc with a level for
# each of the game's 35 level ids: its own original assets, no game code. The
# native executable carries the game's code and its EXE and overlay data, so the
# disc runs as is. The suites boot into every level, play every portal, way back
# and balloon flight, the scenarios of the scenes in the levels, and the game
# itself a world at a time to both endings; each run is headless and
# deterministic, and checked by what is in RAM (indigo's docs/synthetic-disc.md).
#
# The disc, scripts and checks belong together, so they come from one checkout of
# indigo: INDIGO_DIR, or without it the tag or full commit SHA INDIGO_REF (default
# v0.0.3) of INDIGO_REPO, fetched into build/indigo/<ref> once. Needs uv, and
# `make native` first. Each run's log.txt and capture.bmp are in the checkout's
# build/world/<run>/; a failed run keeps its RAM dumps there too. --play reads the
# checkout's spyro.toml, which in a fetched one starts as a copy of this repo's
# spyro.example.toml.
set -euo pipefail

INDIGO_REPO="${INDIGO_REPO:-https://github.com/theMagicalKarp/indigo}"
INDIGO_REF="${INDIGO_REF:-v0.0.3}"
SPYRO="${SPYRO:-build/native/spyro}"

[[ -x "$SPYRO" ]] || { echo "indigo: no $SPYRO (make native)" >&2; exit 2; }
command -v uv >/dev/null || { echo "indigo: no uv (https://docs.astral.sh/uv)" >&2; exit 2; }

dir="${INDIGO_DIR:-}"
if [[ -z "$dir" ]]; then
  dir="build/indigo/$INDIGO_REF"
  if [[ ! -d "$dir" ]]; then
    rm -rf "$dir.tmp"
    git init -q "$dir.tmp"
    git -C "$dir.tmp" fetch -q --depth 1 "$INDIGO_REPO" "$INDIGO_REF"
    git -C "$dir.tmp" -c advice.detachedHead=false checkout -q FETCH_HEAD
    mv "$dir.tmp" "$dir"
  fi
  # --play's settings: this build's, as indigo's own example may set keys it lacks.
  [[ -f "$dir/spyro.toml" ]] || cp "$(dirname "$0")/../spyro.example.toml" "$dir/spyro.toml"
fi
[[ -f "$dir/pyproject.toml" ]] || { echo "indigo: no indigo checkout in $dir" >&2; exit 2; }

INDIGO_NATIVE="$(cd "$(dirname "$SPYRO")" && pwd)/$(basename "$SPYRO")"
export INDIGO_NATIVE
indigo=(uv run --project "$dir" --locked --no-dev indigo)

if [[ "${1:-}" == "--play" ]]; then
  what="${2:-}"
  [[ -n "$what" ]] || { echo "indigo: --play needs a level id or a scene's name" >&2; exit 2; }
  shift 2
  if [[ "$what" =~ ^[0-9]+$ ]]; then
    exec "${indigo[@]}" world play "$what" "$@"
  fi
  exec "${indigo[@]}" play "$what" "$@"
fi
exec "${indigo[@]}" world test
