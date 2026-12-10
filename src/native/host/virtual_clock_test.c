/* src/native/host/virtual_clock_test.c — unit tests for virtual_clock.c
 * (make native-test). */

#include "virtual_clock.h"

#include "test.h"

TEST(virtual_clock_follows_vsyncs) {
  VirtualClock c = {0};

  CHECK_INT(virtual_clock_now_us(&c, 0), 0);
  CHECK_INT(virtual_clock_now_us(&c, 1), 16683);
  CHECK_INT(virtual_clock_now_us(&c, 60), 1001001);
  /* 59.94 VSyncs a second: 5994 of them are exactly 100 s. */
  CHECK_INT(virtual_clock_now_us(&c, 5994), 100000000);
}

TEST(virtual_clock_moves_between_vsyncs) {
  VirtualClock c = {0};

  CHECK_INT(virtual_clock_now_us(&c, 2), 33366);
  CHECK_INT(virtual_clock_now_us(&c, 2), 33367);
  CHECK_INT(virtual_clock_now_us(&c, 2), 33368);
  /* The next VSync's time once it is ahead of the reads. */
  CHECK_INT(virtual_clock_now_us(&c, 3), 50050);
}

TEST(virtual_clock_never_goes_back) {
  VirtualClock c = {0};

  for (int i = 0; i < 20000; i++) {
    virtual_clock_now_us(&c, 1);
  }
  /* 20000 reads in VSync 1 ran past VSync 2's time: it carries on. */
  CHECK_INT(virtual_clock_now_us(&c, 2), 16683 + 20000);
}
