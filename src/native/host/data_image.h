/* src/native/host/data_image.h — the game's data bytes, built into the
 * binary: main's .rodata and .data, and each overlay's leading .rodata and
 * trailing .data, at their PS1 addresses. Generated from asm/data and
 * asm/overlays/<ovl>/data by `open-spyro native data-image`
 * (build/native/data_image.c); CI checks them
 * against the matching build's EXE and overlays. .text is not included: native
 * code never reads it. */

#ifndef OPEN_SPYRO_DATA_IMAGE_H
#define OPEN_SPYRO_DATA_IMAGE_H

#include <stdint.h>

typedef struct DataRange {
  uint32_t vram;
  uint32_t size;
  const uint8_t *bytes;
} DataRange;

typedef struct DataImage {
  const char *name; /* "main" or the overlay's name (config/overlays.json) */
  int wad_slot;     /* the overlay's WAD.WAD slot; -1 for main */
  uint32_t vram;    /* where the image loads */
  uint32_t size; /* the whole image, .text included (overlays: its WAD size) */
  const DataRange *ranges;
  int nranges;
} DataImage;

extern const DataImage g_data_main;
extern const DataImage g_data_overlays[];
extern const int g_data_overlay_count;

#endif
