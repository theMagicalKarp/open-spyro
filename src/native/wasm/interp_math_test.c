/* src/native/wasm/interp_math_test.c — unit tests for interp_math.c (make
 * native-test). */

#include "interp_math.h"
#include "test.h"

#define HALF (INTERP_ONE / 2)
#define QUARTER (INTERP_ONE / 4)

TEST(interp_lerp_ends_and_middle) {
  CHECK_INT(interp_lerp(100, 300, 0), 100);
  CHECK_INT(interp_lerp(100, 300, INTERP_ONE), 300);
  CHECK_INT(interp_lerp(100, 300, HALF), 200);
  CHECK_INT(interp_lerp(300, 100, QUARTER), 250);
  CHECK_INT(interp_lerp(-0x10000, 0x10000, HALF), 0);
}

TEST(interp_lerp_no_overflow_on_wide_spans) {
  CHECK_INT(interp_lerp(-0x7FFFFFFF, 0x7FFFFFFF, HALF), 0);
}

TEST(interp_angle_delta_takes_the_short_way) {
  CHECK_INT(interp_angle_delta(0x10, 0x20, 8), 0x10);
  CHECK_INT(interp_angle_delta(0xF0, 0x10, 8), 0x20);
  CHECK_INT(interp_angle_delta(0x10, 0xF0, 8), -0x20);
  CHECK_INT(interp_angle_delta(0xFF0, 0x010, 12), 0x20);
  CHECK_INT(interp_angle_delta(0x000, 0x800, 12), -0x800);
}

TEST(interp_lerp_angle_wraps_across_zero) {
  CHECK_INT(interp_lerp_angle(0xFF0, 0x010, HALF, 12), 0x1000);
  CHECK_INT(interp_lerp_angle(0x010, 0xFF0, HALF, 12), 0);
  CHECK_INT(interp_lerp_angle(0xF8, 0x08, QUARTER, 8), 0xFC);
}

TEST(interp_lerp_angle_keeps_unmasked_turns) {
  /* an angle the game lets run past one turn stays continuous */
  CHECK_INT(interp_lerp_angle(0x1FF0, 0x2010, HALF, 12), 0x2000);
  CHECK_INT(interp_lerp_angle(-0x10, 0x10, HALF, 12), 0);
}

TEST(interp_time_t_clamps_and_scales) {
  CHECK_INT(interp_time_t(1000, 2000, 1500), HALF);
  CHECK_INT(interp_time_t(1000, 2000, 1250), QUARTER);
  CHECK_INT(interp_time_t(1000, 2000, 900), 0);
  CHECK_INT(interp_time_t(1000, 2000, 2500), INTERP_ONE);
  CHECK_INT(interp_time_t(1000, 1000, 1000), INTERP_ONE);
}

TEST(interp_time_t_across_clock_wrap) {
  CHECK_INT(interp_time_t(0xFFFFFE00u, 0x00000200u, 0), HALF);
}

static InterpKey K(int a, int b, int w) {
  InterpKey k;

  k.a = a;
  k.b = b;
  k.w = w;
  return k;
}

#define CHECK_KEY(k, ea, eb, ew)                                               \
  do {                                                                         \
    CHECK_INT((k).a, ea);                                                      \
    CHECK_INT((k).b, eb);                                                      \
    CHECK_INT((k).w, ew);                                                      \
  } while (0)

TEST(interp_key_blend_same_pair) {
  InterpKey o;

  CHECK_INT(interp_key_blend(K(0, 1, 0x40), K(0, 1, 0x48), HALF, 0x80, &o), 1);
  CHECK_KEY(o, 0, 1, 0x44);
  /* backwards along the pair */
  CHECK_INT(interp_key_blend(K(0, 1, 0x48), K(0, 1, 0x40), HALF, 0x80, &o), 1);
  CHECK_KEY(o, 0, 1, 0x44);
}

TEST(interp_key_blend_into_the_next_pair) {
  InterpKey o;

  CHECK_INT(interp_key_blend(K(0, 1, 0xF8), K(1, 2, 0x08), QUARTER, 0x80, &o),
            1);
  CHECK_KEY(o, 0, 1, 0xFC);
  CHECK_INT(interp_key_blend(K(0, 1, 0xF8), K(1, 2, 0x08), HALF, 0x80, &o), 1);
  CHECK_KEY(o, 1, 2, 0);
  CHECK_INT(
      interp_key_blend(K(0, 1, 0xF8), K(1, 2, 0x08), 3 * QUARTER, 0x80, &o), 1);
  CHECK_KEY(o, 1, 2, 0x04);
}

TEST(interp_key_blend_reversed_pair) {
  InterpKey o;

  /* 0 -> 1 at 0xF0, then 1 -> 0 at 0x08 (0xF8 of the way to 1) */
  CHECK_INT(interp_key_blend(K(0, 1, 0xF0), K(1, 0, 0x08), HALF, 0x80, &o), 1);
  CHECK_KEY(o, 0, 1, 0xF4);
}

TEST(interp_key_blend_holds) {
  InterpKey o;

  /* leaving a hold on keyframe 1 */
  CHECK_INT(interp_key_blend(K(1, 1, 0), K(1, 2, 0x10), HALF, 0x80, &o), 1);
  CHECK_KEY(o, 1, 2, 0x08);
  /* still holding: nothing to blend */
  CHECK_INT(interp_key_blend(K(1, 1, 0), K(1, 1, 0), HALF, 0x80, &o), 0);
}

TEST(interp_key_blend_snaps_on_cuts) {
  InterpKey o;

  /* a loop restarting on the same pair */
  CHECK_INT(interp_key_blend(K(0, 1, 0xFC), K(0, 1, 0x00), HALF, 0x80, &o), 0);
  /* a jump to another sequence */
  CHECK_INT(interp_key_blend(K(0, 1, 0x40), K(5, 6, 0x40), HALF, 0x80, &o), 0);
  /* too far into the next pair */
  CHECK_INT(interp_key_blend(K(0, 1, 0x10), K(1, 2, 0x10), HALF, 0x80, &o), 0);
}

static InterpAnim Anim(int fa, int ff, int ta, int tf, int phase) {
  InterpAnim a;

  a.fromAnim = fa;
  a.fromFrame = ff;
  a.toAnim = ta;
  a.toFrame = tf;
  a.phase = phase;
  return a;
}

#define CHECK_ANIM(o, fa, ff, ta, tf, ph)                                      \
  do {                                                                         \
    CHECK_INT((o).fromAnim, fa);                                               \
    CHECK_INT((o).fromFrame, ff);                                              \
    CHECK_INT((o).toAnim, ta);                                                 \
    CHECK_INT((o).toFrame, tf);                                                \
    CHECK_INT((o).phase, ph);                                                  \
  } while (0)

TEST(interp_anim_steps_counts_frame_steps) {
  InterpAnim a = Anim(3, 4, 3, 5, 0x20);
  InterpAnim same = Anim(3, 4, 3, 5, 0x30);
  InterpAnim back = Anim(3, 4, 3, 5, 0x10);
  InterpAnim one = Anim(3, 5, 3, 6, 0x08);
  InterpAnim two = Anim(3, 6, 3, 7, 0x08);
  InterpAnim jump = Anim(9, 0, 9, 1, 0);

  CHECK_INT(interp_anim_steps(&a, &same, -1), 0);
  CHECK_INT(interp_anim_steps(&a, &back, -1), -1);
  CHECK_INT(interp_anim_steps(&a, &one, -1), 1);
  CHECK_INT(interp_anim_steps(&a, &two, 6), 2);
  CHECK_INT(interp_anim_steps(&a, &two, -1), -1);
  CHECK_INT(interp_anim_steps(&a, &jump, 6), -1);
}

TEST(interp_anim_steps_follows_a_switch) {
  /* a blends into animation 7's frame 0; b starts from it */
  InterpAnim a = Anim(3, 9, 7, 0, 0x30);
  InterpAnim b = Anim(7, 0, 7, 1, 0x10);

  CHECK_INT(interp_anim_steps(&a, &b, -1), 1);
}

TEST(interp_anim_at_same_pair) {
  InterpAnim a = Anim(3, 4, 3, 5, 0x20);
  InterpAnim b = Anim(3, 4, 3, 5, 0x30);

  CHECK_ANIM(interp_anim_at(&a, &b, 0, HALF, 0x40), 3, 4, 3, 5, 0x28);
}

TEST(interp_anim_at_one_step) {
  InterpAnim a = Anim(3, 4, 3, 5, 0x30);
  InterpAnim b = Anim(3, 5, 3, 6, 0x10);

  /* 0x30 -> 0x50: a's pair below 0x40, b's above */
  CHECK_ANIM(interp_anim_at(&a, &b, 1, QUARTER, 0x40), 3, 4, 3, 5, 0x38);
  CHECK_ANIM(interp_anim_at(&a, &b, 1, HALF + QUARTER, 0x40), 3, 5, 3, 6, 0x08);
  CHECK_ANIM(interp_anim_at(&a, &b, 1, INTERP_ONE, 0x40), 3, 5, 3, 6, 0x10);
}

TEST(interp_anim_at_two_steps_passes_the_pair_between) {
  InterpAnim a = Anim(1, 2, 1, 3, 0x8);
  InterpAnim b = Anim(1, 4, 1, 5, 0x8);

  /* 0x08 -> 0x28 at 0x10 a frame: a's, then (3 -> 4), then b's */
  CHECK_ANIM(interp_anim_at(&a, &b, 2, 0, 0x10), 1, 2, 1, 3, 0x8);
  CHECK_ANIM(interp_anim_at(&a, &b, 2, HALF, 0x10), 1, 3, 1, 4, 0x8);
  CHECK_ANIM(interp_anim_at(&a, &b, 2, INTERP_ONE, 0x10), 1, 4, 1, 5, 0x8);
}

TEST(interp_anim_crossfade_from_a_restarted_pair) {
  /* a shows 3/5; b restarted animation 3 at its frame 0 */
  InterpAnim a = Anim(3, 5, 3, 6, 0);
  InterpAnim b = Anim(3, 0, 3, 1, 0);

  CHECK_ANIM(interp_anim_crossfade(&a, &b, 0, 0x10), 3, 5, 3, 0, 0);
  CHECK_ANIM(interp_anim_crossfade(&a, &b, HALF, 0x10), 3, 5, 3, 0, 0x8);
  /* the phase stays below a frame */
  CHECK_ANIM(interp_anim_crossfade(&a, &b, INTERP_ONE, 0x10), 3, 5, 3, 0, 0xF);
}

TEST(interp_anim_crossfade_into_another_animation_cuts) {
  /* b switched to animation 1 without a blend: b as it is */
  InterpAnim a = Anim(3, 5, 3, 6, 0);
  InterpAnim b = Anim(1, 0, 1, 1, 0x4);

  CHECK_ANIM(interp_anim_crossfade(&a, &b, HALF, 0x10), 1, 0, 1, 1, 0x4);
}

TEST(interp_anim_crossfade_into_supercharge_cuts) {
  /* The supercharge crash: Spyro's run (anim 0) shows frame 12, then the game
     cuts straight to SPYRO_ANIMID_SUPERCHARGE (45) frame 0. A 0/12 -> 45/0
     pair faulted RasterizeSpyroModel; b must be drawn as it is. */
  InterpAnim a = Anim(0, 11, 0, 12, 0xC);
  InterpAnim b = Anim(45, 0, 45, 1, 0x2);

  CHECK_ANIM(interp_anim_crossfade(&a, &b, QUARTER, 0x10), 45, 0, 45, 1, 0x2);
  CHECK_ANIM(interp_anim_crossfade(&a, &b, HALF, 0x10), 45, 0, 45, 1, 0x2);
}

TEST(interp_anim_crossfade_along_a_retargeted_pair) {
  /* b keeps a's `from` but heads elsewhere, its phase gone back */
  InterpAnim a = Anim(3, 4, 3, 5, 0x4);
  InterpAnim b = Anim(3, 4, 0, 0, 0x8);

  CHECK_ANIM(interp_anim_crossfade(&a, &b, HALF, 0x10), 3, 4, 0, 0, 0x4);
  /* a nearer its `to`, which is b's `to`: from b's end back to b's phase */
  a = Anim(2, 1, 0, 0, 0xC);
  CHECK_ANIM(interp_anim_crossfade(&a, &b, HALF, 0x10), 3, 4, 0, 0, 0xC);
}

TEST(interp_anim_crossfade_to_the_frame_b_shows) {
  InterpAnim a = Anim(3, 4, 3, 5, 0xC); /* shows 3/5 */
  InterpAnim b = Anim(3, 0, 3, 1, 0xA); /* shows 3/1 */

  CHECK_ANIM(interp_anim_crossfade(&a, &b, QUARTER, 0x10), 3, 5, 3, 1, 0x4);
}
