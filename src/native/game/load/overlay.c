/* Overlays from the binary (include/native_overlay.h). */

#include "../../wasm/host_imports.h"
#include "native_overlay.h"

/* Game C is built -nostdinc; the module libc (src/native/wasm/libc.c). */
int printf(const char *fmt, ...);
void abort(void);

void NativeReadOverlay(int slot, void *dst) {
  if (host_overlay_image(slot, dst) != 0) {
    printf("native: WAD slot %d read into 0x%08x: no built-in overlay image "
           "for it\n",
           slot, (unsigned)dst);
    abort();
  }
}
