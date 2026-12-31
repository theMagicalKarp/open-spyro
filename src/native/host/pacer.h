/* src/native/host/pacer.h — when to present frames (video.fps), and how far
 * between two game frames each one is (video.interpolate).
 *
 * The game's clock is the console's vblank count (59.94 Hz, VSync(-1)); a
 * blocking VSync waits for the next one. Presents run on their own clock,
 * every vblank_hz / present_hz vblanks, and the host shows the ones due
 * before each vblank while the game waits for it. Times here are in
 * vblanks.
 *
 * Kept free of SDL and the wasm module so it builds into the host unit tests
 * (native/tests). */

#ifndef OPEN_SPYRO_NATIVE_PACER_H
#define OPEN_SPYRO_NATIVE_PACER_H

typedef struct FramePacer {
  double step; /* vblanks from one present to the next */
  double next; /* when the next present is due */
} FramePacer;

/* Presents PRESENT_HZ times a second on a VBLANK_HZ vblank clock. */
void pacer_init(FramePacer *p, double vblank_hz, double present_hz);

/* The next present due before UNTIL, at NOW: 1 with its time in *AT, else
   0. A present more than a step behind NOW is dropped (the first one, or a
   stall), and the next is due at NOW. */
int pacer_next(FramePacer *p, double now, double until, double *at);

/* Whether presents come more often than a game drawing every FRAME_VBLANKS
   shows frames (more than 10% more), so some fall between two of its
   frames; otherwise each shows a whole game frame. */
int pacer_between_frames(const FramePacer *p, int frame_vblanks);

/* How far a present at AT is from the frame shown at ANCHOR to the one
   FRAME_VBLANKS later, in Q16 (0x10000 = the later frame), clamped to
   0..0x10000. */
int pacer_fraction(double at, int anchor, int frame_vblanks);

#endif
