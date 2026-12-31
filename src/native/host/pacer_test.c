/* src/native/host/pacer_test.c — unit tests for pacer.c (make native-test). */

#include "pacer.h"
#include "test.h"

/* The presents due in vblank [k, k + 1), as a fast run asks for them. */
static int presents_in(FramePacer *p, int k, double *at, int max) {
  int n = 0;

  while (n < max && pacer_next(p, k, k + 1, &at[n])) {
    n++;
  }
  return n;
}

TEST(pacer_twice_a_vblank) {
  FramePacer p;
  double at[4];

  pacer_init(&p, 60, 120);
  CHECK_INT(presents_in(&p, 0, at, 4), 2);
  CHECK(at[0] == 0 && at[1] == 0.5);
  CHECK_INT(presents_in(&p, 1, at, 4), 2);
  CHECK(at[0] == 1 && at[1] == 1.5);
}

TEST(pacer_every_other_vblank) {
  FramePacer p;
  double at[4];

  pacer_init(&p, 60, 30);
  CHECK_INT(presents_in(&p, 0, at, 4), 1);
  CHECK_INT(presents_in(&p, 1, at, 4), 0);
  CHECK_INT(presents_in(&p, 2, at, 4), 1);
  CHECK(at[0] == 2);
}

TEST(pacer_drops_presents_it_fell_behind_on) {
  FramePacer p;
  double at;

  pacer_init(&p, 60, 120);
  CHECK(pacer_next(&p, 0, 1, &at) && at == 0);
  /* a stall to vblank 10: the presents missed are not caught up */
  CHECK(pacer_next(&p, 10.25, 11, &at) && at == 10.25);
  CHECK(pacer_next(&p, 10.5, 11, &at) && at == 10.75);
  CHECK(!pacer_next(&p, 10.9, 11, &at));
}

TEST(pacer_between_frames) {
  FramePacer p;

  pacer_init(&p, 59.94, 60);
  CHECK(pacer_between_frames(&p, 2));
  pacer_init(&p, 59.94, 30);
  CHECK(!pacer_between_frames(&p, 2));
  pacer_init(&p, 59.94, 120);
  CHECK(pacer_between_frames(&p, 2));
}

TEST(pacer_fraction) {
  CHECK_INT(pacer_fraction(100, 100, 2), 0);
  CHECK_INT(pacer_fraction(100.5, 100, 2), 0x4000);
  CHECK_INT(pacer_fraction(101, 100, 2), 0x8000);
  CHECK_INT(pacer_fraction(101.5, 100, 2), 0xC000);
  CHECK_INT(pacer_fraction(102, 100, 2), 0x10000);
  CHECK_INT(pacer_fraction(105, 100, 2), 0x10000);
  CHECK_INT(pacer_fraction(99, 100, 2), 0);
}
