/* src/native/wasm/interp_math.c — see interp_math.h. */

#include "interp_math.h"

int interp_lerp(int a, int b, int t) {
  return a + (int)(((long long)b - a) * t / INTERP_ONE);
}

int interp_angle_delta(int a, int b, int bits) {
  int turn = 1 << bits;
  int d = (b - a) & (turn - 1);

  return d >= turn / 2 ? d - turn : d;
}

int interp_lerp_angle(int a, int b, int t, int bits) {
  return a + (int)((long long)interp_angle_delta(a, b, bits) * t / INTERP_ONE);
}

int interp_time_t(unsigned int prev, unsigned int next, unsigned int now) {
  int span = (int)(next - prev);
  int at = (int)(now - prev);

  if (span <= 0 || at >= span) {
    return INTERP_ONE;
  }
  if (at <= 0) {
    return 0;
  }
  return (int)((long long)at * INTERP_ONE / span);
}

static int Abs(int v) { return v < 0 ? -v : v; }

/* u along a -> b, past its end onto b (a weight is below INTERP_KEY_ONE). */
static InterpKey Key(int a, int b, int u) {
  InterpKey k;

  k.a = u >= INTERP_KEY_ONE ? b : a;
  k.b = b;
  k.w = u >= INTERP_KEY_ONE ? 0 : u;
  return k;
}

int interp_key_blend(InterpKey p, InterpKey c, int t, int cut, InterpKey *out) {
  int pw = p.a == p.b ? INTERP_KEY_ONE : p.w; /* a hold is at its keyframe */
  int cw = c.a == c.b ? 0 : c.w;
  int u;

  if (p.a == c.a && p.b == c.b) {
    if (p.a == p.b || Abs(c.w - p.w) > cut) {
      return 0;
    }
    *out = Key(p.a, p.b, interp_lerp(p.w, c.w, t));
    return 1;
  }
  if (p.a == c.b && p.b == c.a && p.a != p.b) {
    /* the same pair played back: c's place on p's pair */
    cw = INTERP_KEY_ONE - c.w;
    if (Abs(cw - p.w) > cut) {
      return 0;
    }
    *out = Key(p.a, p.b, interp_lerp(p.w, cw, t));
    return 1;
  }
  if (p.b == c.a) {
    if (INTERP_KEY_ONE + cw - pw > cut || cw + INTERP_KEY_ONE < pw) {
      return 0;
    }
    u = interp_lerp(pw, INTERP_KEY_ONE + cw, t);
    *out = u < INTERP_KEY_ONE ? Key(p.a, p.b, u)
                              : Key(c.a, c.b, u - INTERP_KEY_ONE);
    return 1;
  }
  return 0;
}

int interp_anim_steps(const InterpAnim *a, const InterpAnim *b, int after) {
  if (a->fromAnim == b->fromAnim && a->fromFrame == b->fromFrame &&
      a->toAnim == b->toAnim && a->toFrame == b->toFrame) {
    return b->phase >= a->phase ? 0 : -1;
  }
  if (b->fromAnim != a->toAnim) {
    return -1;
  }
  if (b->fromFrame == a->toFrame) {
    return 1;
  }
  return after >= 0 && b->fromFrame == after ? 2 : -1;
}

InterpAnim interp_anim_at(const InterpAnim *a, const InterpAnim *b, int steps,
                          int t, int one) {
  InterpAnim o = *b;
  int p = interp_lerp(a->phase, b->phase + steps * one, t);
  int seg = p / one;

  if (seg > steps) {
    seg = steps;
  }
  o.phase = p - seg * one;
  if (seg == steps) {
    return o; /* b's pair */
  }
  if (seg == 0) {
    o.fromAnim = a->fromAnim;
    o.fromFrame = a->fromFrame;
    o.toAnim = a->toAnim;
    o.toFrame = a->toFrame;
  } else {
    o.fromAnim = a->toAnim;
    o.fromFrame = a->toFrame;
    o.toAnim = b->fromAnim;
    o.toFrame = b->fromFrame;
  }
  return o;
}

/* The frame a pair shows nearest: `from` below half a frame, else `to`. */
static void Shown(const InterpAnim *a, int one, int *anim, int *frame) {
  if (a->phase * 2 < one) {
    *anim = a->fromAnim;
    *frame = a->fromFrame;
  } else {
    *anim = a->toAnim;
    *frame = a->toFrame;
  }
}

InterpAnim interp_anim_crossfade(const InterpAnim *a, const InterpAnim *b,
                                 int t, int one) {
  InterpAnim o = *b;
  int anim, frame;

  Shown(a, one, &anim, &frame);
  if (anim == b->fromAnim && frame == b->fromFrame) {
    o.phase = interp_lerp(0, b->phase, t);
  } else if (anim == b->toAnim && frame == b->toFrame) {
    o.phase = interp_lerp(one, b->phase, t);
  } else {
    o.fromAnim = anim;
    o.fromFrame = frame;
    Shown(b, one, &o.toAnim, &o.toFrame);
    if (o.fromAnim != o.toAnim) {
      return *b; /* a pair of two animations the game did not pair: a cut */
    }
    o.phase = interp_lerp(0, one, t);
  }
  if (o.phase >= one) {
    o.phase = one - 1;
  }
  return o;
}
