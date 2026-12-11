/* src/native/wasm/interp_math.h — the arithmetic of video.interpolate's
 * intermediate frames (src/native/game/render/interp.c), kept free of game
 * and PsyZ headers so native/tests can test it (interp_math_test.c).
 *
 * A blend factor t is 4.12 fixed point: 0 is the previous game frame,
 * INTERP_ONE the current one. */

#ifndef OPEN_SPYRO_INTERP_MATH_H
#define OPEN_SPYRO_INTERP_MATH_H

#define INTERP_ONE 0x1000

/* a + (b - a) * t. */
int interp_lerp(int a, int b, int t);

/* The same for an angle of `bits` bits (12 for the camera, 8 for actors):
   blends the short way round, and keeps a's turns above the angle's range so
   a value the game never masks stays continuous. */
int interp_lerp_angle(int a, int b, int t, int bits);

/* The signed short-way difference b - a of two `bits`-bit angles. */
int interp_angle_delta(int a, int b, int bits);

/* The blend factor for a frame shown at `now`, between the previous real
   frame (shown at `prev`) and the current one (due at `next`); all three on
   one wrapping microsecond clock. Clamped to [0, INTERP_ONE]. */
int interp_time_t(unsigned int prev, unsigned int next, unsigned int now);

/* A keyframe blend as the world chunk animations hold one: keyframe a moved
   w / INTERP_KEY_ONE of the way to keyframe b. */
#define INTERP_KEY_ONE 0x100
typedef struct {
  int a, b, w;
} InterpKey;

/* The blend at t between p (the previous game frame) and c (the current
   one): along the same pair (either way round), or on into the pair that
   starts where p's ends. Returns 0, leaving out unset, when c is not p moved
   on by at most `cut` of a keyframe (a restart, or a jump to another
   sequence). A pair whose two keyframes are the same holds one keyframe. */
int interp_key_blend(InterpKey p, InterpKey c, int t, int cut, InterpKey *out);

/* A model's animation phase as the renderers blend it: from one frame
   (an animation and a frame of it) toward another, `phase` of the way in
   units of `one` per frame (Spyro's 4-bit sub-frame timer, an actor's 6-bit
   frameProgress). Each frame step moves `to` into `from`, and the next frame
   (of the same animation, or the first of the next one) into `to`. */
typedef struct {
  int fromAnim, fromFrame, toAnim, toFrame, phase;
} InterpAnim;

/* How many frame steps b is on from a: 0 on the same pair (its phase not
   gone back), 1 when b starts from a's `to`, 2 when it starts from the frame
   after that, `after` (the frame a.toAnim plays after a.toFrame, -1 when
   unknown). -1 when b is none of these (a restart, a jump). */
int interp_anim_steps(const InterpAnim *a, const InterpAnim *b, int after);

/* The pair and phase t of the way from a to b, `steps` frame steps on
   (interp_anim_steps, >= 0): a's pair, the one between (two steps on: from
   a's `to` to b's `from`), or b's. */
InterpAnim interp_anim_at(const InterpAnim *a, const InterpAnim *b, int steps,
                          int t, int one);

/* For a b that is not a played on (a switch that restarted the pair, a
   retarget): a cross-fade t of the way from the frame a shows (the nearer of
   its two) to b. Along b's own pair when that frame is one of b's, else to
   the frame b shows (the nearer of b's two) when both are of one animation;
   b unchanged (a cut) when they are of two. A renderer can only blend two
   animations the game pairs itself: Spyro's supercharge animation, which the
   game switches to without a blend, faults RasterizeSpyroModel blended with
   another. The phase stays below `one`. */
InterpAnim interp_anim_crossfade(const InterpAnim *a, const InterpAnim *b,
                                 int t, int one);

#endif
