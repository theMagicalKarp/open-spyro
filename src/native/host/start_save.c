/* src/native/host/start_save.c — see start_save.h. */

#include "start_save.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

int start_save_read(const char *path, unsigned char *out) {
  FILE *f;
  unsigned sum = 0, stored = 0;
  size_t n;
  int more, i;

  if (path == NULL || out == NULL) {
    return -1;
  }
  f = fopen(path, "rb");
  if (f == NULL) {
    fprintf(stderr, "native: cannot read debug.start.save %s\n", path);
    return -1;
  }
  n = fread(out, 1, SAVE_IMAGE_BYTES, f);
  more = fgetc(f) != EOF;
  fclose(f);
  if (n != SAVE_IMAGE_BYTES || more) {
    fprintf(stderr, "native: debug.start.save %s is not a %d-byte save image\n",
            path, SAVE_IMAGE_BYTES);
    return -1;
  }
  for (i = 0; i < offsetof(SaveGameBuffer, checksum); i++) {
    sum += out[i];
  }
  memcpy(&stored, out + offsetof(SaveGameBuffer, checksum), sizeof(stored));
  if (sum != stored) {
    fprintf(stderr, "native: debug.start.save %s: checksum %u, not %u\n", path,
            stored, sum);
    return -1;
  }
  return 0;
}

int start_save_bad_combo(int run_stub, int start_level, int start_direct,
                         int has_save) {
  if (!has_save || run_stub) {
    return 0;
  }
  return start_level == 0 || !start_direct;
}
