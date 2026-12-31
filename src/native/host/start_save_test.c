/* src/native/host/start_save_test.c — unit tests for start_save.c (make
 * native-test). */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "start_save.h"
#include "test.h"

#define SAVE_A TEST_TMPDIR "/start_save_a.sav"
#define SAVE_B TEST_TMPDIR "/start_save_b.sav"

static unsigned char image[SAVE_IMAGE_BYTES];
static unsigned char got[SAVE_IMAGE_BYTES];

/* A valid save image in `path`: a byte pattern with its checksum stored as
 * the game stores it. `bytes` may be short or long, to be refused. */
static void make_save(const char *path, size_t bytes, int bad_checksum) {
  FILE *f = fopen(path, "wb");
  unsigned sum = 0, stored;
  int i;

  for (i = 0; i < offsetof(SaveGameBuffer, checksum); i++) {
    image[i] = (unsigned char)(i * 7 + 3);
    sum += image[i];
  }
  for (; i < SAVE_IMAGE_BYTES; i++) {
    image[i] = 0xA5;
  }
  stored = bad_checksum ? sum + 1 : sum;
  memcpy(image + offsetof(SaveGameBuffer, checksum), &stored, sizeof(stored));
  fwrite(image, 1, bytes, f);
  fclose(f);
}

TEST(start_save_reads_a_valid_image) {
  make_save(SAVE_A, SAVE_IMAGE_BYTES, 0);
  memset(got, 0, sizeof(got));
  CHECK_INT(start_save_read(SAVE_A, got), 0);
  CHECK(memcmp(got, image, SAVE_IMAGE_BYTES) == 0);
}

TEST(start_save_rejects_a_missing_file) {
  CHECK_INT(start_save_read(TEST_TMPDIR "/start_save_missing.sav", got), -1);
}

TEST(start_save_rejects_wrong_sizes) {
  make_save(SAVE_A, 0, 0);
  CHECK_INT(start_save_read(SAVE_A, got), -1);
  make_save(SAVE_A, SAVE_IMAGE_BYTES - 1, 0);
  CHECK_INT(start_save_read(SAVE_A, got), -1);
  make_save(SAVE_B, SAVE_IMAGE_BYTES, 0);
  {
    FILE *f = fopen(SAVE_B, "ab");
    fputc(0, f);
    fclose(f);
  }
  CHECK_INT(start_save_read(SAVE_B, got), -1);
}

TEST(start_save_rejects_a_bad_checksum) {
  make_save(SAVE_A, SAVE_IMAGE_BYTES, 1);
  CHECK_INT(start_save_read(SAVE_A, got), -1);
  /* Corrupting covered bytes is caught too, not only the stored sum. */
  make_save(SAVE_A, SAVE_IMAGE_BYTES, 0);
  image[0]++;
  {
    FILE *f = fopen(SAVE_A, "r+b");
    fseek(f, 0, SEEK_SET);
    fputc(image[0], f);
    fclose(f);
  }
  CHECK_INT(start_save_read(SAVE_A, got), -1);
}

TEST(start_save_rejects_null_arguments) {
  CHECK_INT(start_save_read(NULL, got), -1);
  CHECK_INT(start_save_read(SAVE_A, NULL), -1);
}

TEST(start_save_bad_combo) {
  /* A save needs both a boot level and the direct boot. */
  CHECK_INT(start_save_bad_combo(0, 0, 1, 1), 1);
  CHECK_INT(start_save_bad_combo(0, 10, 0, 1), 1);
  CHECK_INT(start_save_bad_combo(0, 0, 0, 1), 1);
  CHECK_INT(start_save_bad_combo(0, 10, 1, 1), 0);
  /* No save, nothing to refuse; the stub run ignores the start settings. */
  CHECK_INT(start_save_bad_combo(0, 0, 0, 0), 0);
  CHECK_INT(start_save_bad_combo(1, 0, 0, 1), 0);
  CHECK_INT(start_save_bad_combo(1, 10, 1, 1), 0);
}
