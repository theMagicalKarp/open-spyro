/* src/native/host/pacer.c — present timing (pacer.h). */

#include "pacer.h"

void pacer_init(FramePacer *p, double vblank_hz, double present_hz) {
  p->step = vblank_hz / present_hz;
  p->next = 0;
}

int pacer_next(FramePacer *p, double now, double until, double *at) {
  if (p->next < now - p->step) {
    p->next = now;
  }
  if (p->next >= until) {
    return 0;
  }
  *at = p->next;
  p->next += p->step;
  return 1;
}

/* 30 Hz presents are one per 29.97 Hz game frame, not more: rates within
   10% of the game's count as its. */
int pacer_between_frames(const FramePacer *p, int frame_vblanks) {
  return p->step < frame_vblanks * 0.9;
}

int pacer_fraction(double at, int anchor, int frame_vblanks) {
  double f = (at - anchor) / frame_vblanks;

  return f <= 0 ? 0 : f >= 1 ? 0x10000 : (int)(f * 0x10000);
}
