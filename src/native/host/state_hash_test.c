/* src/native/host/state_hash_test.c — unit tests for state_hash.c
 * (make native-test). */

#include "state_hash.h"

#include "test.h"

TEST(state_hash_sees_every_word) {
  uint64_t ram[64] = {0};
  uint64_t base = state_hash(STATE_HASH_SEED, ram, sizeof(ram));

  CHECK(base != STATE_HASH_SEED);
  CHECK(state_hash(STATE_HASH_SEED, ram, sizeof(ram)) == base);
  for (int i = 0; i < 64; i++) {
    ram[i] = 1;
    CHECK(state_hash(STATE_HASH_SEED, ram, sizeof(ram)) != base);
    ram[i] = 0;
  }
}

TEST(state_hash_chains) {
  uint64_t a[4] = {1, 2, 3, 4};

  CHECK(state_hash(state_hash(STATE_HASH_SEED, a, 16), a + 2, 16) ==
        state_hash(STATE_HASH_SEED, a, 32));
}
