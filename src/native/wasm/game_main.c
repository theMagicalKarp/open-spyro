/* src/native/wasm/game_main.c — the native entry point.
 *
 * Does what the PS1 BIOS does before the game runs, except loading the EXE:
 * the host has already put main's .rodata and .data at their PS1 addresses
 * (src/native/host/data_image.h), where the game C reaches them through the
 * GOT. The game's code is this module, so the disc's SCUS_942.28 is never
 * read. Overlays come from the binary too: each WAD.WAD overlay read is
 * NativeReadOverlay (include/native_overlay.h).
 *
 * Opens the disc, then calls the game's main(), which never returns. */

#include <stdio.h>

#include <psyz.h>
#include <libcd.h>

#define EXPORT(name) __attribute__((export_name(#name)))

int main(void);
int Psyz_CdSetDiskPath(const char *diskPath);
void Psyz_SpuInit(void);

static char arg_buffer[1024];

EXPORT(native_arg_buffer) char *native_arg_buffer(void) { return arg_buffer; }

/* arg_buffer holds the .cue path (the host copies it in). */
EXPORT(native_main) int native_main(void) {
  if (Psyz_CdSetDiskPath(arg_buffer) < 0) {
    printf("native: cannot open disc image %s\n", arg_buffer);
    return 1;
  }
  /* The SPU emulation zeroes its RAM on its first init. PsyZ starts it from
     libcd only when the game first selects CD-DA / XA audio, by which time
     the boot has uploaded the title's sample bank (menu sounds); start it
     now, as the PS1's SPU is up before the game runs. */
  Psyz_SpuInit();
  CdInit();
  main();
  return 0;
}
