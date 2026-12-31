/* src/native/host/present.c — the game's VSync, and when frames are shown.
 *
 * The game keeps the console's clock: VSync(-1) counts 59.94 Hz vblanks and
 * a blocking VSync returns at the next one. Frames are presented at
 * video.fps instead of once per vblank:
 *
 * - Interpolating (video.interpolate, above the game's 30 fps): the game's
 *   frame loop presents (include/native_interp.h): in-between frames before
 *   each real one, then the real one as soon as it is drawn. A blocking VSync
 *   there only waits. Outside the frame loop (a load, the boot fades) the
 *   game's VSyncs present as below.
 * - Otherwise each blocking VSync shows the presents due before its vblank,
 *   on a clock of their own (pacer.h): at 30 fps one per game frame, at 60
 *   each game frame twice. */

#include <math.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "native_host.h"
#include "pacer.h"

/* PsyZ (sdl3_common.h, patches/psyz/0004-video-present-rate.patch). */
int Psyz_VideoPresent(void);
int Psyz_VideoSetPresentRate(double fps);
void Draw_DisplayEnable(unsigned int on);

/* The console's vblank rate: PsyZ's VSYNC_NTSC, which its VSync(-1) counts
   in (end_skip_intro carries the count on from it). */
#define VBLANK_HZ 59.94
/* GamestateDraw shows a frame every 2 vblanks at best. */
#define GAME_FRAME_VBLANKS 2
/* Interpolating, the game is in its frame loop while it has asked
   host_interpolating within this many vblanks: it does each frame, and a
   frame takes at most 4 (g_nFrameStep <= 4). */
#define FRAME_LOOP_VBLANKS 4

static FramePacer pacer;
static double present_hz; /* the rate frames are presented at */
static double fps_hz;     /* video.fps, or 0 for "auto" (the display's) */
static int interpolate;   /* video.interpolate */
/* When the game's frame loop last asked host_interpolating, in vblanks. */
static double last_frame_loop = -FRAME_LOOP_VBLANKS - 1;
/* Interpolating: the last vblank a blocking VSync was taken for. */
static double vblank_taken;
/* When the last blocking VSync returned (SDL_GetTicksNS), for VSync(1). */
static Uint64 last_vsync_ns;
/* The game's window, once it exists (update_display_rate). */
static SDL_Window *window;

/* A shown frame, and --dump-presents. */
static void present(void) {
  Psyz_VideoPresent();
  native_present_dump();
}

/* The presents fall between game frames, so in-between frames are drawn. */
static int interpolating_rate(void) {
  return interpolate && pacer_between_frames(&pacer, GAME_FRAME_VBLANKS);
}

/* Not while the start-level skip hides frames: its presents would undo the
   hiding (only native_present_vsync forces the display off), and it is run
   fast, where each game frame would draw extra ones. Nor under
   debug.deterministic: the frame loop's VSyncs would follow the wall clock. */
int native_interpolating(void) {
  return !native_hiding_frames() && !native_deterministic() &&
         interpolating_rate();
}

static void set_present_rate(double hz) {
  if (hz == present_hz) {
    return;
  }
  present_hz = hz;
  pacer_init(&pacer, VBLANK_HZ, hz);
  Psyz_VideoSetPresentRate(hz);
  printf("native: presenting at %g Hz%s\n", hz,
         interpolating_rate() ? ", interpolated" : "");
}

void native_present_init(int fps, int interp) {
  interpolate = interp;
  fps_hz = fps;
  if (fps == 0) {
    /* The console's rate until the window shows which display it is on
       (update_display_rate). */
    present_hz = VBLANK_HZ;
    pacer_init(&pacer, VBLANK_HZ, VBLANK_HZ);
  } else {
    set_present_rate(fps);
  }
}

/* The rate frames are presented at, from the refresh rate of the display
   the window is on: that rate for video.fps = "auto", and at most that rate
   otherwise. Frames presented faster than the display refreshes are never
   seen, and each present then waits on the display (~8 ms for 144 fps on a
   120 Hz one), which makes real frames miss their deadline. Not under
   --fast, where the rate sets how many in-between frames a run draws. */
static void update_display_rate(void) {
  const SDL_DisplayMode *mode;

  if (window == NULL) {
    int count;
    SDL_Window **windows = SDL_GetWindows(&count);

    if (windows != NULL && count > 0) {
      window = windows[0];
    }
    SDL_free(windows);
    if (window == NULL) {
      return;
    }
  }
  mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
  if (mode == NULL || mode->refresh_rate <= 0) {
    return;
  }
  if (fps_hz == 0 || fps_hz > mode->refresh_rate) {
    set_present_rate(mode->refresh_rate);
  } else {
    set_present_rate(fps_hz);
  }
}

/* The vblank clock, fractional: VSync(-1) is its whole part. */
static double vblank_now(void) {
  if (native_fast()) {
    return native_frames_run();
  }
  return (double)SDL_GetTicksNS() * VBLANK_HZ / 1e9 + native_vsync_offset();
}

/* debug.deterministic: game time follows the VSync count, while presents
   keep to the wall clock. */
u32 native_vsync_count(void) {
  return native_deterministic() ? (u32)native_frames_run()
                                : (u32)floor(vblank_now());
}

/* The same clock in microseconds, wrapping (the game compares differences). */
static u32 vblank_clock_us(void) {
  return (u32)(long long)(vblank_now() * (1e6 / VBLANK_HZ));
}

static void sleep_until(double vblank) {
  double ns = (vblank - native_vsync_offset()) * 1e9 / VBLANK_HZ;
  Uint64 now = SDL_GetTicksNS();

  if (ns > (double)now) {
    SDL_DelayPrecise((Uint64)ns - now);
  }
}

u32 native_vsync_lines(void) {
  return (unsigned short)((SDL_GetTicksNS() - last_vsync_ns) / 1000 >> 6);
}

static void present_vsync(void);

void native_present_vsync(void) {
  present_vsync();
  last_vsync_ns = SDL_GetTicksNS();
}

static void present_vsync(void) {
  double now, until, at;

  if (native_hiding_frames()) {
    /* Still presented, so PsyZ submits the frame's GPU work and polls
       events, but with the display off it shows black (the game's own GP1
       display writes can turn it back on, so it is forced off each time). */
    Draw_DisplayEnable(0);
    Psyz_VideoPresent();
    return;
  }
  if (!native_fast()) {
    update_display_rate();
  }
  now = vblank_now();
  if (native_interpolating() && now - last_frame_loop <= FRAME_LOOP_VBLANKS) {
    if (native_fast()) {
      return;
    }
    /* The in-between frames keep the game busy across vblanks, and on a PS1
       each vblank's interrupt runs its callback (the pad substep ring) even
       so. Each vblank that passed with no VSync taken for it is taken now,
       one per VSync without waiting, up to a game frame's worth (a frame
       that ran over a vblank takes both); a longer gap (a load) is not made
       up. */
    if (vblank_taken < floor(now) &&
        vblank_taken >= floor(now) - GAME_FRAME_VBLANKS) {
      vblank_taken += 1;
      return;
    }
    sleep_until(floor(now) + 1);
    vblank_taken = floor(now) + 1;
    return;
  }
  if (native_fast()) {
    /* No waits: this VSync ends vblank frames_run (the frame hook has
       counted it), and shows the presents due in it. */
    until = native_frames_run();
    while (pacer_next(&pacer, until - 1, until, &at)) {
      present();
    }
    return;
  }
  until = floor(now) + 1;
  while (pacer_next(&pacer, now, until, &at)) {
    sleep_until(at);
    present();
    now = vblank_now();
  }
  sleep_until(until);
  vblank_taken = until;
}

/* --- host: the frame loop's presents (include/native_interp.h) -----------
 */

u32 w2c_host_interpolating(struct w2c_host *h) {
  (void)h;
  last_frame_loop = vblank_now();
  return (u32)native_interpolating();
}

void w2c_host_present(struct w2c_host *h) {
  (void)h;
  present();
}

u32 w2c_host_vblank_clock_us(struct w2c_host *h) {
  (void)h;
  return vblank_clock_us();
}

u32 w2c_host_present_period_us(struct w2c_host *h) {
  (void)h;
  return (u32)lround(1e6 / present_hz);
}

void w2c_host_sleep_until_us(struct w2c_host *h, u32 us) {
  int wait = (int)(us - vblank_clock_us());

  (void)h;
  if (wait > 0 && !native_fast()) {
    SDL_DelayPrecise((Uint64)wait * 1000);
  }
}

u32 w2c_host_fast_intermediates(struct w2c_host *h) {
  long n = lround(present_hz * GAME_FRAME_VBLANKS / VBLANK_HZ) - 1;

  (void)h;
  return native_fast() ? (u32)(n < 0 ? 0 : n) : 0;
}
