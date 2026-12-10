/* src/native/host/state_hash.h — `spyro --state-hash`: a per-VSync hash of
 * the game's state (main RAM and the scratchpad), so two runs can be
 * compared frame by frame (`open-spyro native determinism`). */
#ifndef OPEN_SPYRO_STATE_HASH_H
#define OPEN_SPYRO_STATE_HASH_H

#include <stddef.h>
#include <stdint.h>

#define STATE_HASH_SEED 0xcbf29ce484222325ull

/* FNV-1a over 64-bit little-endian words, continuing from `h`. `len` is a
   multiple of 8. */
uint64_t state_hash(uint64_t h, const void *data, size_t len);

#endif
