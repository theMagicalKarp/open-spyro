/* src/native/host/virtual_clock.c — debug.deterministic's kernel time
 * (virtual_clock.h). */

#include "virtual_clock.h"

uint32_t virtual_clock_now_us(VirtualClock *c, int vsyncs) {
  /* 1e6 / 59.94 us per VSync, exactly, in integers. */
  uint32_t at_vsync = (uint32_t)((uint64_t)vsyncs * 100000000u / 5994u);

  if (c->started && (int32_t)(at_vsync - c->last_us) <= 0) {
    at_vsync = c->last_us + 1;
  }
  c->last_us = at_vsync;
  c->started = 1;
  return at_vsync;
}
