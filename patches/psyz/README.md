# PsyZ patches

Fixes to [PsyZ](https://github.com/Xeeynamo/psyz) that open-spyro needs
before they land upstream. `external/psyz` stays an unmodified submodule:
`native/wasm/psyz_patches.cmake` applies every `*.patch` here, in name
order, to build-dir copies of the files it touches
(`build/native/wasm/psyz-patched/`) and compiles those copies instead.

These patches are temporary. The goal is to upstream every one of them, so
other projects built on PsyZ benefit from the fixes too, not to maintain a
fork. Each is contingent on upstream:
`0001-libcd-track-the-read-head.patch` (the CD read head, which music looping
and the CD read callback rely on) exists only until
[psyz#248](https://github.com/Xeeynamo/psyz/issues/248) is resolved. Once it
lands, bump `external/psyz` and delete the patch; if #248 is resolved
differently, the native audio/CD path must be reworked to match.
`0002-sdl3-gpu-drop-batch-without-device.patch` (a buffer overrun when no GPU
device could be created) and `0003-video-headless.patch`
(`Psyz_VideoSetHeadless`, behind `spyro --headless`) are not filed upstream
yet.

Patches apply to both halves of the native build: the wasm module's PsyZ
core (`native/wasm/CMakeLists.txt`) and the host-compiled platform layer
(`psyz_platform` in `native/CMakeLists.txt`).

Each patch is one upstreamable change: a description (the PR text), then a
`git diff` against the psyz repo root. A patch may add a file (a test, say),
but the native build only swaps in patched copies of sources it already
compiles: a new PsyZ source also needs adding to `native/wasm/CMakeLists.txt`
(the wasm-side core) or `native/CMakeLists.txt` (the SDL3 platform layer).
Both apply the patches. A patched header gets copies of the sources next to
it, so their `#include "..."` finds the patched one.

## Adding one

```sh
cd external/psyz
# edit, build (make native), test
git diff > ../../patches/psyz/NNNN-short-name.patch
git checkout .            # leave the submodule clean
cd ../..
make psyz-test            # PsyZ's own suite, with every patch applied
make native-test          # open-spyro's unit tests
```

`make psyz-test` copies `external/psyz` to `build/psyz-test/`, applies the
patches there and runs PsyZ's `make test`; CI runs it on every push. Add
tests for the fix to the patch itself (under `psyz/tests/`) so they go
upstream with it.

Then put the description above the diff and open the PR upstream.

## When PsyZ changes

On a submodule bump, configure fails if a patch no longer applies:

- **already upstream** (it applies in reverse): delete the patch.
- **conflicts**: apply it by hand in `external/psyz`, regenerate it, and
  `git checkout .` again.

## Current

| Patch | Fixes | Upstream |
| --- | --- | --- |
| `0001-libcd-track-the-read-head.patch` | Music stops instead of looping in 12 of 48 tracks; adds `CdlGetlocP`, `CdLastCom` and the `CdRead` callback, which the SDK shim used to fake | [psyz#248](https://github.com/Xeeynamo/psyz/issues/248) |
| `0004-video-present-rate.patch` | Presents only happen inside a blocking VSync at the console's rate; adds `Psyz_VideoPresent` and `Psyz_VideoSetPresentRate` so the host can show frames at `video.fps` | not yet filed |
