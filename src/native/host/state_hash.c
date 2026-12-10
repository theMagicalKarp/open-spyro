/* src/native/host/state_hash.c — per-VSync state hashes (state_hash.h). */

#include "state_hash.h"

#include <string.h>

uint64_t state_hash(uint64_t h, const void *data, size_t len) {
  const unsigned char *p = data;

  for (size_t i = 0; i + 8 <= len; i += 8) {
    uint64_t w;

    memcpy(&w, p + i, 8);
    h ^= w;
    h *= 0x100000001b3ull;
  }
  return h;
}
