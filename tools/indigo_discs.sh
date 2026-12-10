#!/usr/bin/env bash
# tools/indigo_discs.sh — play indigo's released scenario discs in this build.
#
#   tools/indigo_discs.sh [DISCS_DIR]
#   tools/indigo_discs.sh --play NAME [DISCS_DIR]
#
# indigo (github.com/theMagicalKarp/indigo) publishes each scenario as a zip of
# a blank disc (synthetic.cue/.bin: indigo's original assets, no game code) and
# its scenario.json (level_id). The native executable carries the game's code
# and its EXE and overlay data, so each disc runs as is: this boots it straight
# into its level, headless and deterministic, and passes when the level is in
# play and the run ends cleanly after FRAMES VSyncs.
#
# DISCS_DIR holds the unzipped scenarios (<name>/scenario.json); without it the
# release INDIGO_REF (default v0.0.2) is downloaded into build/indigo with gh.
# Needs `make native` first. Each run's log is DISCS_DIR/<name>/log.txt.
#
# --play NAME opens the window on scenario NAME instead, in its level, for a
# person to play (no frame limit, no pass/fail); extra options for the
# executable come from SPYRO_ARGS.
set -euo pipefail

play=""
if [[ "${1:-}" == "--play" ]]; then
  play="${2:-}"
  [[ -n "$play" ]] || { echo "indigo: --play needs a scenario name" >&2; exit 2; }
  shift 2
fi

INDIGO_REPO="${INDIGO_REPO:-theMagicalKarp/indigo}"
INDIGO_REF="${INDIGO_REF:-v0.0.2}"
SPYRO="${SPYRO:-build/native/spyro}"
FRAMES="${FRAMES:-600}"

[[ -x "$SPYRO" ]] || { echo "indigo: no $SPYRO (make native)" >&2; exit 2; }

discs="${1:-}"
if [[ -z "$discs" ]]; then
  discs="build/indigo/$INDIGO_REF"
  if [[ ! -d "$discs" ]]; then
    rm -rf "$discs.tmp"
    mkdir -p "$discs.tmp"
    gh release download "$INDIGO_REF" --repo "$INDIGO_REPO" --pattern '*.zip' --dir "$discs.tmp"
    for zip in "$discs.tmp"/*.zip; do
      unzip -q -o "$zip" -d "$discs.tmp"
      rm "$zip"
    done
    mv "$discs.tmp" "$discs"
  fi
fi

if ! compgen -G "$discs/*/scenario.json" >/dev/null; then
  echo "indigo: no scenarios in $discs" >&2
  exit 2
fi

level_of() {
  python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["level_id"])' "$1"
}

if [[ -n "$play" ]]; then
  if [[ ! -f "$discs/$play/scenario.json" ]]; then
    echo "indigo: no scenario '$play' in $discs; have:" >&2
    for meta in "$discs"/*/scenario.json; do
      echo "  $(basename "$(dirname "$meta")")" >&2
    done
    exit 2
  fi
  level="$(level_of "$discs/$play/scenario.json")"
  # shellcheck disable=SC2086
  exec "$SPYRO" --no-config --disc "$discs/$play/synthetic.cue" \
    --set debug.start.direct=true --set debug.start.level="$level" ${SPYRO_ARGS:-}
fi

failed=()
for meta in "$discs"/*/scenario.json; do
  dir="$(dirname "$meta")"
  name="$(basename "$dir")"
  level="$(level_of "$meta")"
  set +e
  "$SPYRO" --no-config --disc "$dir/synthetic.cue" --headless --fast --deterministic \
    --set debug.start.direct=true --set debug.start.level="$level" \
    --frames "$FRAMES" --capture "$dir/capture.bmp" >"$dir/log.txt" 2>&1
  status=$?
  set -e
  if [[ $status -eq 0 ]] && grep -q "^native: level $level in play" "$dir/log.txt"; then
    echo "== $name: PASS (level $level)"
  else
    echo "== $name: FAIL (level $level, exit $status)"
    grep -E "native:|rror" "$dir/log.txt" | tail -12 | sed 's/^/   | /'
    failed+=("$name")
  fi
done
if [[ ${#failed[@]} -gt 0 ]]; then
  echo "indigo: ${#failed[@]} scenario(s) FAILED: ${failed[*]}" >&2
  exit 1
fi
