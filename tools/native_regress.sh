#!/usr/bin/env bash
# tools/native_regress.sh — scripted regression runs of the native build.
#
# Each case is a headless --fast run that plays into a crash fixed earlier and
# must reach its last VSync and exit 0. A case runs with frame interpolation
# off (if that fails, the script itself has gone stale), then at 120 and
# 144 fps interpolated. Needs the disc, so it is local-only (CI has none).
#
#   tools/native_regress.sh             # make native-regress
#   tools/native_regress.sh night       # cases whose name contains "night"
#
# The disc is $DISC, else spyro.toml's `disc` (relative to the repo root).
# Logs go to build/native-regress/<case>-<mode>.log.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
SPYRO=$ROOT/build/native/spyro
OUT=$ROOT/build/native-regress
FILTER=${1:-}

if [ -z "${DISC:-}" ]; then
  DISC=$(sed -n 's/^disc *= *"\(.*\)".*/\1/p' "$ROOT/spyro.toml" 2>/dev/null || true)
  case $DISC in "" | /*) ;; *) DISC=$ROOT/$DISC ;; esac
fi
if [ -z "$DISC" ] || [ ! -f "$DISC" ]; then
  echo "native-regress: no disc (set DISC=path/to/game.cue, or disc in spyro.toml)" >&2
  exit 2
fi
test -x "$SPYRO" || { echo "native-regress: no $SPYRO (make native)" >&2; exit 2; }
mkdir -p "$OUT"

# The cases: name, then the run's flags. debug.start.level boots a fresh game
# into the level; it is in play by VSync ~450.
#
# supercharge: entering supercharge cut Spyro's run anim straight to anim 45;
# an in-between frame cross-faded the two and faulted RasterizeSpyroModel
# (interp_anim_crossfade). Tree Tops has a supercharge ramp, so its anims are
# loaded.
case_supercharge=(--set debug.start.level=43 --frames 900
  --spyro-state 600:supercharge --press 600:up:200)
# night-flight-quit: pause -> Quit -> "Try again? No" loads the homeworld; the
# stream overwrote the world-anim lists while an in-between frame still read
# them (CaptureChunkAnims). Ends back in Beast Makers.
case_night_flight_quit=(--set debug.start.level=25 --frames 2600
  --press 600:start --press 640:down --press 660:down --press 680:down
  --press 720:cross --press 780:cross --press 1420:down --press 1460:cross)
CASES=(supercharge night_flight_quit)

MODES=(off 120 144)
mode_flags() {
  case $1 in
  off) echo "--set video.interpolate=false" ;;
  *) echo "--set video.interpolate=true --set video.fps=$1" ;;
  esac
}

pass=0
fail=0
for c in "${CASES[@]}"; do
  name=${c//_/-}
  [[ -z $FILTER || $name == *"$FILTER"* ]] || continue
  eval "args=(\"\${case_$c[@]}\")"
  for m in "${MODES[@]}"; do
    log=$OUT/$name-$m.log
    # shellcheck disable=SC2046 # mode_flags is word-split on purpose
    if "$SPYRO" --no-config --disc "$DISC" --fast --memcard none \
      $(mode_flags "$m") "${args[@]}" >"$log" 2>&1; then
      echo "ok    $name ($m)"
      pass=$((pass + 1))
    else
      echo "FAIL  $name ($m): exit $?, see $log"
      fail=$((fail + 1))
    fi
  done
done
echo "native-regress: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
