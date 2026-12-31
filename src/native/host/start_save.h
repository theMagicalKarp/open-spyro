/* src/native/host/start_save.h — the debug.start.save image: reading and
 * checking the 0x600-byte save a direct boot starts with. Free of wasm2c and
 * SDL so native/tests can test it (start_save_test.c). Its layout is
 * include/save_game.h's, never a copy of its numbers here. */

#ifndef OPEN_SPYRO_HOST_START_SAVE_H
#define OPEN_SPYRO_HOST_START_SAVE_H

#include "../../../include/save_game.h"

/* Reads the save image at `path` into `out` (SAVE_IMAGE_BYTES bytes): 0 when
 * it is exactly that size and its checksum — the byte sum of all that goes
 * before it, as the game stores it — matches, else -1 (and why, on stderr).
 * The game takes a bad image as it is (its menus check the checksum
 * themselves), so it is checked here. */
int start_save_read(const char *path, unsigned char *out);

/* Whether a start save must be refused: one is set, this is not the stub run
 * (which ignores the disc and the start settings alike), and the level or the
 * direct boot it needs is missing. */
int start_save_bad_combo(int run_stub, int start_level, int start_direct,
                         int has_save);

#endif
