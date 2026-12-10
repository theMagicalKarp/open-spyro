/* src/native/host/virtual_clock.h — debug.deterministic's kernel time.
 *
 * Under a deterministic run PsyZ's kernel time (host_now_us: root counters,
 * timer deadlines) follows the VSync count instead of the wall clock: each
 * VSync is 1e6 / 59.94 us. Code that busy-waits on that time between VSyncs
 * (PsyZ's single-threaded kernel polls its timers) still sees it move: every
 * read is at least 1 us after the previous one. The same sequence of reads
 * and VSyncs then gives the same times on every run and machine. */
#ifndef OPEN_SPYRO_VIRTUAL_CLOCK_H
#define OPEN_SPYRO_VIRTUAL_CLOCK_H

#include <stdint.h>

typedef struct VirtualClock {
  uint32_t last_us; /* the last time read */
  int started;      /* last_us has been read */
} VirtualClock;

/* The time at VSync count `vsyncs`, as read now. */
uint32_t virtual_clock_now_us(VirtualClock *c, int vsyncs);

#endif
