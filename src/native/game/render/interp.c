/* Frame interpolation (include/native_interp.h): in-between frames drawn
 * between an update and its real draw. Not in the original game.
 *
 * Each in-between frame draws the state just updated, with what moves blended
 * back toward where the previous game frame had it: the camera, Spyro (place,
 * turn, both animation layers and superflame glow), the flame breath, the
 * actors, the emit list's particles, the motion trails, the world sparkles,
 * the world's keyframed geometry and colours, the HUD's icons and gem wave,
 * the screen fade, the credits' glyphs, the inventory's page slide, Spyro's
 * drop shadow, the dragon rescue's aura star and timers, the level-entry gem
 * tally, and what the draw itself advances by one step (the letterbox bars,
 * the portal sky's spin and the portal flight's sky tilt, the item glints).
 * Everything else (which actors exist) is the current frame's, as the real
 * frame about to be shown has it. Main RAM, the scratchpad and the GTE are
 * saved before the frame and restored after it, and its VSyncs return at once
 * (sdk_shim.c), so the real draw runs on exactly the state it would have had.
 */

#include "actor.h"
#include "cd_stream.h"
#include "credits.h"
#include "credits_mode.h"
#include "emit_record.h"
#include "frame_db.h"
#include "funcs.h"
#include "gamestate.h"
#include "gem_tally.h"
#include "globals.h"
#include "native_interp.h"
#include "rot_billboard.h"
#include "spyro_block.h"
#include "spyro_state.h"
#include "title_state.h"

#include "../../wasm/host_imports.h"
#include "../../wasm/interp_math.h"

unsigned int Psyz_GteDataRead(unsigned reg);
void Psyz_GteDataWrite(unsigned reg, unsigned int value);
unsigned int Psyz_GteCtrlRead(unsigned reg);
void Psyz_GteCtrlWrite(unsigned reg, unsigned int value);
unsigned int ha_gte_read(unsigned reg);
void ha_gte_write(unsigned reg, unsigned int v);

#define RAM_BASE ((unsigned char *)0x80000000)
#define RAM_BYTES 0x200000
#define SCRATCH_BASE ((unsigned char *)0x1F800000)
#define SCRATCH_BYTES 0x400

/* NTSC vertical blank, in microseconds (59.94 Hz), the clock VSync(-1)
   counts. */
#define VBLANK_US (1000000.0 / 59.94)
/* Kept free before the real frame's deadline beyond the measured draw. */
#define DEADLINE_MARGIN_US 1500

int g_nNativeInterpDrawing;

static unsigned char ram_save[RAM_BYTES];
static unsigned char scratch_save[SCRATCH_BYTES];
static unsigned int gte_data_save[32], gte_ctrl_save[32], lzcs_save;

/* What an in-between frame blends between the previous game frame and the
   current one. */
typedef struct {
  Actor *actor;
  short type;
  unsigned char mode;
  unsigned char rot[3];
  int pos[3];
  unsigned char anim[4]; /* anim, nextAnim, frame, nextFrame */
  unsigned char frameProgress;
  unsigned char scale;
  unsigned char tint[3];
} ActorSnap;

/* The actor pool runs to an ACTOR_MODE_END record; levels hold a few hundred
   actors. A longer pool blends only its first MAX_ACTORS. */
#define MAX_ACTORS 1024

/* The emit list (particles, g_pEmitListBase) runs to an EMIT_CLASS_END
   record; records are copied whole. */
#define MAX_EMITS 1024
#define EMIT_BYTES 0x20

/* The world chunk animations RenderWorldChunks applies (the far and near
   meshes' vertex and colour keyframes, TickWorldChunkAnimations): each
   entry's current step. A level holds a few dozen at most. */
#define CHUNK_ANIM_TABLES 4
#define MAX_CHUNK_ANIMS 256

typedef struct {
  void *list;
  int n;
  unsigned char step[MAX_CHUNK_ANIMS];
} ChunkAnimSnap;

/* The HUD's icon records (g_aHudIconActorRecords: the counters' digits and
   icons, hud.h), drawn from the sprite queue (EnqueueHudSprites). */
#define HUD_ICONS 12

typedef struct {
  int pos[3];
  unsigned char rot[3];
} HudSnap;

/* The world sparkles (g_abWorldSparkleParticleTable, level_update_actors.h's
   FxNode; DrawWorldSparkleParticles): glows drawn around an anchor point
   (Sparx's position, which the actors' blend already moves), growing a step
   a frame. */
#define SPARKLES 16
#define SPARKLE_BYTES 0x24
#define SPARKLE_POINTS 0 /* ints: 0 = free */
#define SPARKLE_ANCHOR 2
#define SPARKLE_SIZE 4

typedef struct {
  int points, anchor, size;
} SparkleSnap;

/* The credits' text (the credits overlay's glyph pool, credits.h): each
   glyph drifts and cycles its colour a step per game frame. */
#define CREDIT_GLYPHS 100
#define CREDIT_GLYPH_BYTES 0x1C
/* A glyph that moved further than this in a frame was placed, not moved. */
#define CREDIT_CUT_DIST 0x200

extern int g_nCreditsGlyphCount;
extern char *g_pCreditsGlyphPool;

typedef struct {
  short line, glyph, pos[3];
  unsigned char state, rgb[3];
} CreditSnap;

/* The motion-trail ribbons queued this frame (DrawMotionTrailRibbons). */
#define MAX_TRAILS 3

/* A level-entry tally gem (GemTallyParticle): its place on the arc and its
   spin. */
typedef struct {
  short x, y;
  unsigned char live, phase, spin;
} TallySnap;

typedef struct {
  int camPos[3];
  short camPitch, camYaw, camRoll;
  int spyroPos[3];
  unsigned char spyroEuler[3];
  unsigned char spyroSwing[3];
  int spyroShadow[3];
  /* Spyro's rotation: RasterizeSpyroModel turns him by the body matrix the
     update builds from the euler bytes (packed: 9 shorts in 5 words) */
  int spyroBodyMtx[5];
  int spyroComposedMtx[5];
  /* Spyro's animation block (SPYRO_ANIM, 16 bytes) */
  unsigned char spyroAnim[16];
  int flameAnchor[3];
  unsigned char spyroTint[4];
  unsigned char flameAge[8];
  int screenFade;
  int returningHomePhase;
  int gemWaveTimer;
  int menuScroll;
  int rescueSubstate, rescueTimer, rescueBannerTimer;
  int rescueFlash, auraEnabled, auraRadius;
  unsigned char auraSpin, auraColor;
  int tallyActive, tallyPhase;
  TallySnap tally[GEM_TALLY_ICONS_MAX];
  HudSnap hud[HUD_ICONS];
  SparkleSnap sparkle[SPARKLES];
  int nTrails;
  void *trail[MAX_TRAILS];
  int trailCount[MAX_TRAILS];
  ChunkAnimSnap chunkAnims[CHUNK_ANIM_TABLES];
  int nCredits;
  CreditSnap credits[CREDIT_GLYPHS];
  int nActors;
  ActorSnap actors[MAX_ACTORS];
  int nEmits;
  unsigned char emits[MAX_EMITS][EMIT_BYTES];
} Snapshot;

/* A camera that moved or turned further than this in one game frame cut to
   a new shot: it is not blended. */
#define CAM_CUT_DIST 0x1000
#define CAM_CUT_ANGLE 0x300
/* A cut to a nearer shot: a move further than CAM_JUMP_MIN that is more than
   CAM_JUMP_RATIO times the last frame's (a cutscene's shot change out of a
   still camera). The fastest camera in play (flight levels) moves under
   0x160 a frame, and steadily. */
#define CAM_JUMP_MIN 0x200
#define CAM_JUMP_RATIO 4
/* The same for Spyro and actors: further than this was a teleport (respawn,
   a portal, a reused actor slot). Angles are 8-bit. */
#define OBJ_CUT_DIST 0x1000
#define OBJ_CUT_ANGLE8 0x60
/* frameProgress: a 6-bit phase between frame and nextFrame; a carry out
   advances frame to nextFrame (TickActorAnims). */
#define FRAME_PROGRESS_ONE 0x40
/* Spyro's animation block at 0x80078a70: two layers (the body, and the head
   the flame and horn animations play on), each blending the frame pair
   (anim prev, frame prev) -> (anim, frame) by its sub-frame timer
   (RasterizeSpyroModel weights by timer << 8). */
#define SPYRO_ANIM ((unsigned char *)&g_bSpyroAnimPrev)
#define SA_ANIM_PREV(l) (2 * (l))
#define SA_ANIM(l) (2 * (l) + 1)
#define SA_FRAME_PREV(l) (6 + 2 * (l))
#define SA_FRAME(l) (7 + 2 * (l))
#define SA_TIMER(l) (0xC + (l))
#define SPYRO_ANIMS (sizeof(g_abSpyroAnimDescTable) / 4)
/* the matrix ApplyEulerRotation builds from g_abSpyroSwingByteEuler
   (UpdateSpyroStateBehavior) */
#define SPYRO_COMPOSED_MTX                                                     \
  ((int *)(g_abSpyroPersistentEuler + EULER_TO_COMPOSED_MTX))
/* Spyro's matrices are blended element-wise, which stays a rotation for the
   turns of one game frame; one that turned further than this (8-bit euler)
   is not blended. His model is drawn from the euler bytes, not these
   (RasterizeSpyroModel), and those blend up to OBJ_CUT_ANGLE8. */
#define MTX_BLEND_ANGLE8 0x20
/* An emit record that moved further than this in a frame is not blended. */
#define EMIT_CUT_DIST 0x800
/* g_bSpyroSubFrameTimer: the same as FRAME_PROGRESS_ONE for Spyro, 4 bits
   (AdvanceSpyroAnimFrame). */
#define SPYRO_SUBFRAME_ONE 0x10
/* A superflame's glow pulses g_abSpyroTintRgba's alpha; a change further
   than this (or of the colour: the hurt flash) is not blended. */
#define TINT_CUT 0x40
/* g_nScreenFadeLevel (0..0x10) moves a frame step per game frame; a fade
   that jumped further was set at once. */
#define FADE_CUT 4
/* DrawCinematicLetterbox slides the bars a frame step per draw, up to this
   height. */
#define LETTERBOX_MAX 0x16
/* DrawPortalsAndSky turns the portal sky this far per draw (12-bit). */
#define PORTAL_SKY_STEP 2

/* A world chunk-anim entry (TickWorldChunkAnimations): its current step,
   the world chunk it animates (an index into g_pWorldChunkArray), and from
   +0xC its 8-byte steps, each a keyframe blend RenderWorldChunks applies to
   the chunk: frame A moved weight / 0x100 of the way to frame B. A chunk's
   byte 0x18 + table names the entry whose step is due to be applied (bit 7
   set: none); the tick sets it when the step changes. */
#define CA_STEP 2
#define CA_CHUNK(e) (*(unsigned short *)((e) + 4))
#define CA_STEP_REC(e, s) ((e) + 0xC + (s) * 8)
#define CS_WEIGHT 4
#define CS_FRAME_A 5
#define CS_FRAME_B 6
#define CHUNK_PENDING_ANIM 0x18
/* A chunk animation that moved on further than this (of a keyframe) in one
   game frame restarted or jumped (a door's sequence switched): not blended.
   Water and lava move a few hundredths of a keyframe per frame. */
#define CHUNK_ANIM_CUT 0x80

/* Spyro's flame breath (DrawSpyroFlameTrails): 8 slots, each a puff that
   walks its own row of the arc paths (g_anSpyroFlameArcPathsShort for slots
   0..3, ...Long for 4..7) as its age counts up a frame step per game frame.
   An age picks a word of the age table (g_anSpyroFlameAgeConfigShort /
   ...Long): the top byte is the path entry of the head, and
   the ribbon steps back from it two entries at a time. A path entry is 4
   shorts: x, y, z and a spin angle (8-bit). */
#define FLAME_SLOTS 8
#define FLAME_SHORT_ROW_BYTES 0xC0
#define FLAME_LONG_ROW_BYTES 0x100
#define FLAME_PATH_ENTRY 4 /* shorts */
#define FLAME_HEAD(cfg) (((unsigned int)(cfg) >> 24) & 0xFF)
#define FLAME_RIBBON_STEP 2 /* entries */
/* A slot's age moved on by more than this in one game frame restarted. */
#define FLAME_AGE_CUT 4

/* A motion-trail slice (DrawMotionTrailRibbons' TrailSlice): world position
   at +0 (3 ints), age at +0x18, counted up a frame step per game frame. */
#define TRAIL_SLICE_BYTES 0x1C
#define TRAIL_SLICE_AGE 6 /* ints */

/* The rotating billboards (g_aRotBillboards, DrawWorldRotatingBillboards):
   the draw counts each one's life down and turns its spin by its speed, a
   frame step at a time. */
#define ROT_BILLBOARDS 8

/* The inventory's pages slide this far a frame (SubMenu_Update); one
   that slides off one side comes back in from the other (+-MENU_PAGE_WRAP)
   as the next page. */
#define MENU_SCROLL_STEP 0x40
#define MENU_PAGE_WRAP 0x1C0

/* Spyro's shadow sits on the ground under him: a change of ground height
   further than this in a frame (a ledge) keeps the new height. */
#define SHADOW_Z_CUT 0x100
/* The dragon rescue's and the gem tally's timers count up by the frame step
   (at most 4); a timer that went back or further than this restarted. */
#define TIMER_CUT 8
/* The dragon rescue's white flash steps at most 0x40 a frame (the sweep's
   fade); further was a new flash. */
#define RESCUE_FLASH_CUT 0x80
/* LevelTransition_Draw eases the portal sky's tilt this far per draw. */
#define TRANSITION_SKY_STEP 2

/* A HUD icon that moved further than this in a frame was placed, not rolled
   (the roll tables step a few units a frame). */
#define HUD_CUT_DIST 0x40

static Snapshot snaps[2];
static Snapshot *prev_snap = &snaps[0];
/* The in-between frame being drawn: its two snapshots and time. */
static const Snapshot *apply_a, *apply_b;
static int apply_t;
static int have_prev_snap;
static unsigned int prev_deadline;
static int prev_gamestate = -1;
/* When the last frame was presented, on host_vblank_clock_us's clock. */
static unsigned int last_present_us;
/* How long an in-between frame takes (its state saved and restored, its
   draw and present), in microseconds (a present can wait on the display's
   refresh; the real frame costs about as much): the recent worst case (jumping
   up to a longer sample, easing down over a few frames) that the schedule is
   planned with, since a real frame that misses its deadline costs the game a
   vertical blank. */
static int draw_max = 3000;

static int Worst(int worst, int sample) {
  return sample > worst ? sample : worst - (worst - sample) / 8;
}

static void Checkpoint(void) {
  unsigned r;

  memcpy(ram_save, RAM_BASE, RAM_BYTES);
  memcpy(scratch_save, SCRATCH_BASE, SCRATCH_BYTES);
  for (r = 0; r < 32; r++) {
    gte_data_save[r] = Psyz_GteDataRead(r);
    gte_ctrl_save[r] = Psyz_GteCtrlRead(r);
  }
  lzcs_save = ha_gte_read(30);
}

static void Restore(void) {
  unsigned r;

  memcpy(RAM_BASE, ram_save, RAM_BYTES);
  memcpy(SCRATCH_BASE, scratch_save, SCRATCH_BYTES);
  for (r = 0; r < 32; r++) {
    Psyz_GteCtrlWrite(r, gte_ctrl_save[r]);
    /* 28 (IRGB) would overwrite IR1..IR3; 29 (ORGB), 30 (LZCS, kept by the
       hand-asm runtime) and 31 (LZCR) are views of other state. */
    if (r < 28) {
      Psyz_GteDataWrite(r, gte_data_save[r]);
    }
  }
  ha_gte_write(30, lzcs_save);
}

static void CaptureActor(ActorSnap *s, Actor *a) {
  s->actor = a;
  s->type = a->type;
  s->mode = a->mode;
  s->rot[0] = a->rotX;
  s->rot[1] = a->rotY;
  s->rot[2] = a->rotZ;
  s->pos[0] = a->posX;
  s->pos[1] = a->posY;
  s->pos[2] = a->posZ;
  s->anim[0] = a->anim;
  s->anim[1] = a->nextAnim;
  s->anim[2] = a->frame;
  s->anim[3] = a->nextFrame;
  s->frameProgress = a->frameProgress;
  s->scale = a->scale;
  s->tint[0] = a->tint0;
  s->tint[1] = a->tint1;
  s->tint[2] = a->tint2;
}

static void CaptureEmits(Snapshot *s) {
  const unsigned char *rec = (const unsigned char *)g_pEmitListBase;

  s->nEmits = 0;
  if (rec == 0) {
    return;
  }
  for (; rec[1] != EMIT_CLASS_END && s->nEmits < MAX_EMITS; rec += EMIT_BYTES) {
    memcpy(s->emits[s->nEmits++], rec, EMIT_BYTES);
  }
}

static void *const *const chunk_anim_lists[CHUNK_ANIM_TABLES] = {
    &g_pWorldAnimLodVertsList, &g_pWorldAnimLodColorsList,
    &g_pWorldAnimDetailVertsList, &g_pWorldAnimDetailColorsList};
static const int *const chunk_anim_counts[CHUNK_ANIM_TABLES] = {
    &g_nWorldAnimLodVertsCount, &g_nWorldAnimLodColorsCount,
    &g_nWorldAnimDetailVertsCount, &g_nWorldAnimDetailColorsCount};

/* The level stream reads the next level's bundle over the lists (their
   entries are raw offsets until LSTREAM_FINALIZE relocates them). It also
   runs outside GS_LEVEL_LOAD: an actor cutscene's stream wait, the GAME
   OVER screen, the story intro. The cutscene stream shares the state
   variable, but runs to completion in one tick and leaves CSTREAM_DONE
   (10) set through GS_CUTSCENE. */
static int LevelBundleStreaming(void) {
  return g_nGamestate != GS_CUTSCENE &&
         g_nCdStreamState >= LSTREAM_READ_BUNDLE &&
         g_nCdStreamState <= LSTREAM_FINALIZE;
}

static void CaptureChunkAnims(Snapshot *s) {
  ChunkAnimSnap *c;
  unsigned char **list;
  int tb, e;

  for (tb = 0; tb < CHUNK_ANIM_TABLES; tb++) {
    c = &s->chunkAnims[tb];
    c->list = *chunk_anim_lists[tb];
    c->n = *chunk_anim_counts[tb];
    /* The portal flight draws no world (LevelTransition_Draw). */
    if (c->list == 0 || c->n < 0 || g_nGamestate == GS_LEVEL_LOAD ||
        LevelBundleStreaming()) {
      c->list = 0;
      c->n = 0;
    }
    if (c->n > MAX_CHUNK_ANIMS) {
      c->n = MAX_CHUNK_ANIMS;
    }
    list = (unsigned char **)c->list;
    for (e = 0; e < c->n; e++) {
      c->step[e] = list[e][CA_STEP];
    }
  }
}

/* The credits' glyphs, while the credits overlay runs. */
static int CreditsRunning(void) {
  return g_nGamestate == GS_CREDITS && g_nCreditsMode >= 0 &&
         g_nCreditsMode < CREDITS_MODE_RETURN_HOME;
}

static void CaptureCredits(Snapshot *s) {
  const CredGlyph *g;
  CreditSnap *c;
  int i;

  s->nCredits = 0;
  if (!CreditsRunning() || g_pCreditsGlyphPool == 0) {
    return;
  }
  s->nCredits = g_nCreditsGlyphCount < CREDIT_GLYPHS ? g_nCreditsGlyphCount
                                                     : CREDIT_GLYPHS;
  for (i = 0; i < s->nCredits; i++) {
    g = (const CredGlyph *)(g_pCreditsGlyphPool + i * CREDIT_GLYPH_BYTES);
    c = &s->credits[i];
    c->state = g->state;
    c->line = g->line;
    c->glyph = g->glyph;
    c->pos[0] = g->x;
    c->pos[1] = g->y;
    c->pos[2] = g->z;
    c->rgb[0] = g->r;
    c->rgb[1] = g->g;
    c->rgb[2] = g->b;
  }
}

/* The level-entry gem tally, while it runs (its pool is borrowed scratch). */
static void CaptureTally(Snapshot *s) {
  int i;

  s->tallyActive =
      g_nLevelTransitionTallyActive != 0 && g_pGemTallyParticleRecords != 0;
  s->tallyPhase = g_nLevelTransitionPhase;
  if (!s->tallyActive) {
    return;
  }
  for (i = 0; i < GEM_TALLY_ICONS_MAX; i++) {
    s->tally[i].x = PARTICLES[i].x;
    s->tally[i].y = PARTICLES[i].y;
    s->tally[i].live = PARTICLES[i].live;
    s->tally[i].phase = PARTICLES[i].phase;
    s->tally[i].spin = PARTICLES[i].spin;
  }
}

static void Capture(Snapshot *s) {
  Actor *a;
  int i;

  for (i = 0; i < 3; i++) {
    s->camPos[i] = g_anCameraPos[i];
    s->spyroPos[i] = g_anSpyroWorldPos[i];
    s->spyroEuler[i] = g_abSpyroPersistentEuler[i];
    s->spyroSwing[i] = g_abSpyroSwingByteEuler[i];
    s->flameAnchor[i] = g_anSpyroFlameAnchorPos[i];
    s->spyroShadow[i] = g_anSpyroShadowPos[i];
  }
  s->camPitch = g_anCameraEulerPitchBlock[0];
  s->camYaw = g_nCameraEulerYaw;
  s->camRoll = g_nCameraEulerRoll;
  memcpy(s->spyroAnim, SPYRO_ANIM, sizeof(s->spyroAnim));
  memcpy(s->spyroBodyMtx, g_anSpyroBodyMtx, sizeof(s->spyroBodyMtx));
  memcpy(s->spyroComposedMtx, SPYRO_COMPOSED_MTX, sizeof(s->spyroComposedMtx));
  memcpy(s->spyroTint, g_abSpyroTintRgba, sizeof(s->spyroTint));
  memcpy(s->flameAge, g_abSpyroFlameSlotAge, sizeof(s->flameAge));
  s->screenFade = g_nScreenFadeLevel;
  s->returningHomePhase = g_nReturningHomePhase;
  s->gemWaveTimer = g_nHudLevelGemHoldTimer;
  s->menuScroll = g_nSubMenuScrollOffset;
  s->rescueSubstate = g_nDragonRescueSubstate;
  s->rescueTimer = g_nDragonRescueTimer;
  s->rescueBannerTimer = g_nDragonRescueSecondaryTimer;
  s->rescueFlash = g_nDragonRescueFullscreenTintLevel;
  s->auraEnabled = g_nDragonRescueAuraStarEnabled;
  s->auraRadius = g_nDragonRescueAuraStarRadius;
  s->auraSpin = g_abDragonRescueAuraStarEuler[2];
  s->auraColor = g_bDragonRescueAuraStarColor;
  CaptureTally(s);
  s->nTrails = g_nMotionTrailRibbonCount;
  if (s->nTrails < 0 || s->nTrails > MAX_TRAILS) {
    s->nTrails = 0;
  }
  for (i = 0; i < s->nTrails; i++) {
    s->trail[i] = g_apMotionTrailSlices[i];
    s->trailCount[i] = g_anMotionTrailSliceCounts[i];
  }
  for (i = 0; i < SPARKLES; i++) {
    const int *w =
        (const int *)(g_abWorldSparkleParticleTable + i * SPARKLE_BYTES);

    s->sparkle[i].points = w[SPARKLE_POINTS];
    s->sparkle[i].anchor = w[SPARKLE_ANCHOR];
    s->sparkle[i].size = w[SPARKLE_SIZE];
  }
  for (i = 0; i < HUD_ICONS; i++) {
    Actor *h = (Actor *)(g_aHudIconActorRecords + i * ACTOR_SIZE);

    s->hud[i].pos[0] = h->posX;
    s->hud[i].pos[1] = h->posY;
    s->hud[i].pos[2] = h->posZ;
    s->hud[i].rot[0] = h->rotX;
    s->hud[i].rot[1] = h->rotY;
    s->hud[i].rot[2] = h->rotZ;
  }
  CaptureEmits(s);
  CaptureChunkAnims(s);
  CaptureCredits(s);
  s->nActors = 0;
  a = g_pActorListBase;
  if (a == 0) {
    return;
  }
  for (; a->mode != ACTOR_MODE_END && s->nActors < MAX_ACTORS; a++) {
    CaptureActor(&s->actors[s->nActors++], a);
  }
}

static int Abs(int v) { return v < 0 ? -v : v; }

static int Moved(const int *a, const int *b, int limit) {
  int i;

  for (i = 0; i < 3; i++) {
    if (Abs(b[i] - a[i]) > limit) {
      return 1;
    }
  }
  return 0;
}

/* Blends 8-bit euler angles; one turned too far in a frame is left as is. */
static void LerpEuler8(unsigned char *out, const unsigned char *a,
                       const unsigned char *b, int t) {
  int i;

  for (i = 0; i < 3; i++) {
    if (Abs(interp_angle_delta(a[i], b[i], 8)) <= OBJ_CUT_ANGLE8) {
      out[i] = (unsigned char)interp_lerp_angle(a[i], b[i], t, 8);
    }
  }
}

static void LerpPos(int *out, const int *a, const int *b, int t) {
  int i;

  for (i = 0; i < 3; i++) {
    out[i] = interp_lerp(a[i], b[i], t);
  }
}

/* An actor's animation phase between the two snapshots: on the same frame
   pair, or a frame step further (along the animation, or into the one it
   switched to: TickActorAnims); anything else cross-fades. */
static InterpAnim ActorAnim(const ActorSnap *s) {
  InterpAnim a;

  a.fromAnim = s->anim[0];
  a.fromFrame = s->anim[2];
  a.toAnim = s->anim[1];
  a.toFrame = s->anim[3];
  a.phase = s->frameProgress;
  return a;
}

static void ApplyActorAnim(Actor *act, const ActorSnap *a, const ActorSnap *b,
                           int t) {
  InterpAnim pa = ActorAnim(a), pb = ActorAnim(b), o;
  int k = interp_anim_steps(&pa, &pb, -1);

  o = k < 0 ? interp_anim_crossfade(&pa, &pb, t, FRAME_PROGRESS_ONE)
            : interp_anim_at(&pa, &pb, k, t, FRAME_PROGRESS_ONE);
  act->anim = (unsigned char)o.fromAnim;
  act->frame = (unsigned char)o.fromFrame;
  act->nextAnim = (unsigned char)o.toAnim;
  act->nextFrame = (unsigned char)o.toFrame;
  act->frameProgress = (unsigned char)o.phase;
}

/* A short point at +off of two emit records: blended unless it jumped. */
static void LerpEmitPoint(unsigned char *out, const unsigned char *a,
                          const unsigned char *b, int off, int t) {
  const short *pa = (const short *)(a + off);
  const short *pb = (const short *)(b + off);
  short *po = (short *)(out + off);
  int i;

  for (i = 0; i < 3; i++) {
    if (Abs((short)(pb[i] - pa[i])) > EMIT_CUT_DIST) {
      return;
    }
  }
  for (i = 0; i < 3; i++) {
    po[i] = (short)(pa[i] + interp_lerp(0, (short)(pb[i] - pa[i]), t));
  }
}

/* Particles: a record that is the same effect one or more frames older is
   the same particle. Its position (and a line's head, or a quad's spin) is
   blended; a new or reused record is drawn where it is. */
static void ApplyEmits(const Snapshot *a, const Snapshot *b, int t) {
  int n = a->nEmits < b->nEmits ? a->nEmits : b->nEmits;
  unsigned char *rec = (unsigned char *)g_pEmitListBase;
  const unsigned char *ea, *eb;
  int i;

  if (rec == 0) {
    return;
  }
  for (i = 0; i < n; i++, rec += EMIT_BYTES) {
    ea = a->emits[i];
    eb = b->emits[i];
    if (ea[0] != eb[0] || ea[1] != eb[1] || eb[2] <= ea[2]) {
      continue;
    }
    LerpEmitPoint(rec, ea, eb, 0x04, t);
    if (eb[1] == EMIT_CLASS_LINE || eb[1] == EMIT_CLASS_LINE_ABS) {
      LerpEmitPoint(rec, ea, eb, 0x0A, t);
    } else if (eb[1] != EMIT_CLASS_DOT) {
      rec[0x0B] = (unsigned char)interp_lerp_angle(ea[0x0B], eb[0x0B], t, 8);
    }
  }
}

/* The frame after f in Spyro's animation `anim` (AdvanceSpyroAnimFrame). */
static int NextSpyroFrame(int anim, int f) {
  const unsigned char *d = &g_abSpyroAnimDescTable[anim * 4];

  return f + 1 >= d[SPYRO_ANIM_DESC_LOOP_END] ? d[SPYRO_ANIM_DESC_LOOP_START]
                                              : f + 1;
}

/* Layer l of Spyro's animation block as a phase. */
static InterpAnim SpyroLayer(const unsigned char *b, int l) {
  InterpAnim a;

  a.fromAnim = b[SA_ANIM_PREV(l)];
  a.fromFrame = b[SA_FRAME_PREV(l)];
  a.toAnim = b[SA_ANIM(l)];
  a.toFrame = b[SA_FRAME(l)];
  a.phase = b[SA_TIMER(l)];
  return a;
}

/* Layer l's phase at t: on a's pair, a frame or two further, or b's; a
   switch that restarted the pair, or a retarget, cross-fades. */
static void ApplySpyroLayer(const unsigned char *a, const unsigned char *b,
                            int l, int t) {
  unsigned char *out = SPYRO_ANIM;
  InterpAnim pa = SpyroLayer(a, l), pb = SpyroLayer(b, l), o;
  int after =
      pa.toAnim < (int)SPYRO_ANIMS ? NextSpyroFrame(pa.toAnim, pa.toFrame) : -1;
  int k = interp_anim_steps(&pa, &pb, after);

  o = k < 0 ? interp_anim_crossfade(&pa, &pb, t, SPYRO_SUBFRAME_ONE)
            : interp_anim_at(&pa, &pb, k, t, SPYRO_SUBFRAME_ONE);
  out[SA_ANIM_PREV(l)] = (unsigned char)o.fromAnim;
  out[SA_FRAME_PREV(l)] = (unsigned char)o.fromFrame;
  out[SA_ANIM(l)] = (unsigned char)o.toAnim;
  out[SA_FRAME(l)] = (unsigned char)o.toFrame;
  out[SA_TIMER(l)] = (unsigned char)o.phase;
}

static int Euler8Within(const unsigned char *a, const unsigned char *b,
                        int limit) {
  int i;

  for (i = 0; i < 3; i++) {
    if (Abs(interp_angle_delta(a[i], b[i], 8)) > limit) {
      return 0;
    }
  }
  return 1;
}

/* A packed 3x3 rotation (9 shorts in 5 words), element by element. */
static void LerpPackedMtx(int *out, const int *a, const int *b, int t) {
  const short *sa = (const short *)a;
  const short *sb = (const short *)b;
  short *so = (short *)out;
  int i;

  for (i = 0; i < 9; i++) {
    so[i] = (short)interp_lerp(sa[i], sb[i], t);
  }
}

static void ApplyActors(const Snapshot *a, const Snapshot *b, int t) {
  int n = a->nActors < b->nActors ? a->nActors : b->nActors;
  const ActorSnap *pa, *pb;
  Actor *act;
  unsigned char rot[3];
  int pos[3];
  int i;

  for (i = 0; i < n; i++) {
    pa = &a->actors[i];
    pb = &b->actors[i];
    act = pb->actor;
    if (pa->actor != act || pa->type != pb->type ||
        pa->mode >= ACTOR_MODE_DORMANT || pb->mode >= ACTOR_MODE_DORMANT ||
        Moved(pa->pos, pb->pos, OBJ_CUT_DIST)) {
      continue;
    }
    LerpPos(pos, pa->pos, pb->pos, t);
    act->posX = pos[0];
    act->posY = pos[1];
    act->posZ = pos[2];
    rot[0] = pb->rot[0];
    rot[1] = pb->rot[1];
    rot[2] = pb->rot[2];
    LerpEuler8(rot, pa->rot, pb->rot, t);
    act->rotX = rot[0];
    act->rotY = rot[1];
    act->rotZ = rot[2];
    if (pa->scale != 0 && pb->scale != 0) { /* grow / shrink tweens */
      act->scale = (unsigned char)interp_lerp(pa->scale, pb->scale, t);
    }
    /* the flame glow (TickActorFlameGlow); a zero tint picks a preset */
    if (pa->tint[0] == pb->tint[0] && pa->tint[1] == pb->tint[1] &&
        pa->tint[2] != 0 && pb->tint[2] != 0) {
      act->tint2 = (unsigned char)interp_lerp(pa->tint[2], pb->tint[2], t);
    }
    ApplyActorAnim(act, pa, pb, t);
  }
}

/* The keyframed world geometry and colours (water, lava, moving level
   geometry): an entry whose step changed this game frame has its current
   step record rewritten to the blend between the two steps' keyframes, and
   is marked due on its chunk, so RenderWorldChunks applies it. */
static void ApplyChunkAnims(const Snapshot *a, const Snapshot *b, int t) {
  const ChunkAnimSnap *ca, *cb;
  unsigned char *entry, *ra, *rb, *chunk;
  InterpKey p, c, o;
  int tb, e;

  for (tb = 0; tb < CHUNK_ANIM_TABLES; tb++) {
    ca = &a->chunkAnims[tb];
    cb = &b->chunkAnims[tb];
    if (ca->list != cb->list || ca->n != cb->n) {
      continue; /* another level */
    }
    for (e = 0; e < cb->n; e++) {
      if (ca->step[e] == cb->step[e]) {
        continue;
      }
      entry = ((unsigned char **)cb->list)[e];
      ra = CA_STEP_REC(entry, ca->step[e]);
      rb = CA_STEP_REC(entry, cb->step[e]);
      p.a = ra[CS_FRAME_A];
      p.b = ra[CS_FRAME_B];
      p.w = ra[CS_WEIGHT];
      c.a = rb[CS_FRAME_A];
      c.b = rb[CS_FRAME_B];
      c.w = rb[CS_WEIGHT];
      if (!interp_key_blend(p, c, t, CHUNK_ANIM_CUT, &o)) {
        continue;
      }
      rb[CS_FRAME_A] = (unsigned char)o.a;
      rb[CS_FRAME_B] = (unsigned char)o.b;
      rb[CS_WEIGHT] = (unsigned char)o.w;
      chunk = ((unsigned char **)g_pWorldChunkArray)[CA_CHUNK(entry)];
      chunk[CHUNK_PENDING_ANIM + tb] = (unsigned char)e;
    }
  }
}

/* Spyro's flame breath: each puff's age set back to where it was t of the
   way through the game frame. Between two ages, the head and the ribbon
   behind it are drawn from entries blended between the two ages' entries
   (the slot's own row, rewritten from a copy). */
static void ApplyFlame(const Snapshot *a, const Snapshot *b, int t) {
  short row[FLAME_LONG_ROW_BYTES / 2];
  short *path;
  const int *ages;
  int i, d, q, age, f, n, hi, hn, k, e, en, c;

  for (i = 0; i < FLAME_SLOTS; i++) {
    d = b->flameAge[i] - a->flameAge[i];
    if (a->flameAge[i] == 0 || d <= 0 || d > FLAME_AGE_CUT) {
      continue;
    }
    q = a->flameAge[i] * INTERP_ONE + d * t;
    age = q / INTERP_ONE;
    f = q % INTERP_ONE;
    g_abSpyroFlameSlotAge[i] = (unsigned char)age;
    if (f == 0) {
      continue;
    }
    if (i < 4) {
      path = (short *)((char *)g_anSpyroFlameArcPathsShort +
                       i * FLAME_SHORT_ROW_BYTES);
      n = FLAME_SHORT_ROW_BYTES / 8;
      ages = g_anSpyroFlameAgeConfigShort;
    } else {
      path = (short *)((char *)g_anSpyroFlameArcPathsLong +
                       (i - 4) * FLAME_LONG_ROW_BYTES);
      n = FLAME_LONG_ROW_BYTES / 8;
      ages = g_anSpyroFlameAgeConfigLong;
    }
    hi = FLAME_HEAD(ages[age - 1]);
    hn = FLAME_HEAD(ages[age]);
    if (hn < hi || hn - hi > FLAME_RIBBON_STEP || hi >= n || hn >= n) {
      continue;
    }
    memcpy(row, path, n * 8);
    for (k = 0; hi - k >= 0 && hn - k >= 0; k += FLAME_RIBBON_STEP) {
      e = (hi - k) * FLAME_PATH_ENTRY;
      en = (hn - k) * FLAME_PATH_ENTRY;
      for (c = 0; c < 3; c++) {
        path[e + c] = (short)interp_lerp(row[e + c], row[en + c], f);
      }
      path[e + 3] = (short)interp_lerp_angle(row[e + 3], row[en + 3], f, 8);
    }
  }
}

/* The motion trails: a ribbon that grew a slice this game frame has its
   newest slices slid out, and every slice's age is set back (the colour
   fades with it). */
static void ApplyTrails(const Snapshot *a, const Snapshot *b, int t) {
  unsigned char *s;
  int *head, *prev;
  int i, j, k, n, step, age;

  for (i = 0; i < b->nTrails; i++) {
    for (j = 0; j < a->nTrails && a->trail[j] != b->trail[i]; j++) {
    }
    if (j == a->nTrails) {
      continue; /* a new ribbon */
    }
    s = (unsigned char *)b->trail[i];
    step = g_nFrameStep;
    for (k = 0; k < a->trailCount[j] && k < b->trailCount[i]; k++) {
      int *w = (int *)(s + k * TRAIL_SLICE_BYTES);

      age = w[TRAIL_SLICE_AGE] - step + interp_lerp(0, step, t);
      w[TRAIL_SLICE_AGE] = age < 0 ? 0 : age;
    }
    /* The ribbon is drawn up to its last-but-one slice, the last giving
       its direction (DrawMotionTrailRibbons), so both slide out from the
       slice before them, the last first. */
    n = b->trailCount[i];
    if (n == a->trailCount[j] + 1 && n >= 3) {
      for (k = n - 1; k >= n - 2; k--) {
        head = (int *)(s + k * TRAIL_SLICE_BYTES);
        prev = (int *)(s + (k - 1) * TRAIL_SLICE_BYTES);
        if (!Moved(prev, head, OBJ_CUT_DIST)) {
          LerpPos(head, prev, head, t);
        }
      }
    }
  }
}

/* The world sparkles' growth (a slot that was freed or retaken is left). */
static void ApplySparkles(const Snapshot *a, const Snapshot *b, int t) {
  int i;

  for (i = 0; i < SPARKLES; i++) {
    const SparkleSnap *pa = &a->sparkle[i], *pb = &b->sparkle[i];
    int *w = (int *)(g_abWorldSparkleParticleTable + i * SPARKLE_BYTES);

    if (pa->points != 0 && pb->points != 0 && pa->anchor == pb->anchor) {
      w[SPARKLE_SIZE] = interp_lerp(pa->size, pb->size, t);
    }
  }
}

/* The HUD's icons: a digit's roll and turn, the gem icon's spin and tilt,
   a counter rolling in or out. */
static void ApplyHud(const Snapshot *a, const Snapshot *b, int t) {
  const HudSnap *pa, *pb;
  unsigned char rot[3];
  int pos[3];
  int i;

  for (i = 0; i < HUD_ICONS; i++) {
    Actor *h = (Actor *)(g_aHudIconActorRecords + i * ACTOR_SIZE);

    pa = &a->hud[i];
    pb = &b->hud[i];
    if (!Moved(pa->pos, pb->pos, HUD_CUT_DIST)) {
      LerpPos(pos, pa->pos, pb->pos, t);
      h->posX = pos[0];
      h->posY = pos[1];
      h->posZ = pos[2];
    }
    memcpy(rot, pb->rot, sizeof(rot));
    LerpEuler8(rot, pa->rot, pb->rot, t);
    h->rotX = rot[0];
    h->rotY = rot[1];
    h->rotZ = rot[2];
  }
}

/* A timer that counts up by the frame step, set back t of the way to the
   last frame's; one that restarted is left. */
static void LerpTimer(int *out, int a, int b, int t) {
  if (b > a && b - a <= TIMER_CUT) {
    *out = interp_lerp(a, b, t);
  }
}

/* The dragon rescue (DragonRescue_Draw): the white flash, the aura star's
   growth, colour and spin, and the timers the draw reads (the statue's light-up
   scale, the "RESCUED" banner's wave). */
static void ApplyRescue(const Snapshot *a, const Snapshot *b, int t) {
  if (g_nGamestate != GS_DRAGON_RESCUE ||
      a->rescueSubstate != b->rescueSubstate) {
    return;
  }
  LerpTimer(&g_nDragonRescueTimer, a->rescueTimer, b->rescueTimer, t);
  LerpTimer(&g_nDragonRescueSecondaryTimer, a->rescueBannerTimer,
            b->rescueBannerTimer, t);
  if (Abs(b->rescueFlash - a->rescueFlash) <= RESCUE_FLASH_CUT) {
    g_nDragonRescueFullscreenTintLevel =
        interp_lerp(a->rescueFlash, b->rescueFlash, t);
  }
  if (a->auraEnabled != 0 && b->auraEnabled != 0) {
    g_nDragonRescueAuraStarRadius =
        interp_lerp(a->auraRadius, b->auraRadius, t);
    g_bDragonRescueAuraStarColor =
        (unsigned char)interp_lerp(a->auraColor, b->auraColor, t);
    g_abDragonRescueAuraStarEuler[2] =
        (unsigned char)interp_lerp_angle(a->auraSpin, b->auraSpin, t, 8);
  }
}

/* The level-entry gem tally (DrawLevelTransitionOverlay): its timeline (the
   banner and panel slides, the glyph wave, the count-up) and each gem still
   on its arc. */
static void ApplyTally(const Snapshot *a, const Snapshot *b, int t) {
  int i;

  if (!a->tallyActive || !b->tallyActive || b->tallyPhase <= a->tallyPhase ||
      b->tallyPhase - a->tallyPhase > TIMER_CUT) {
    return;
  }
  g_nLevelTransitionPhase = interp_lerp(a->tallyPhase, b->tallyPhase, t);
  for (i = 0; i < GEM_TALLY_ICONS_MAX; i++) {
    const TallySnap *pa = &a->tally[i], *pb = &b->tally[i];

    if (pa->live == 0 || pb->live == 0 || pb->phase <= pa->phase ||
        pb->phase - pa->phase > TIMER_CUT) {
      continue;
    }
    PARTICLES[i].x = (short)interp_lerp(pa->x, pb->x, t);
    PARTICLES[i].y = (short)interp_lerp(pa->y, pb->y, t);
    PARTICLES[i].spin =
        (unsigned char)interp_lerp_angle(pa->spin, pb->spin, t, 8);
  }
}

/* The credits' glyphs: a glyph still on the same letter (flying in,
   settled, or falling out) has its place and colour blended; the colour
   bytes wrap as they cycle. */
static void ApplyCredits(const Snapshot *a, const Snapshot *b, int t) {
  int n = a->nCredits < b->nCredits ? a->nCredits : b->nCredits;
  const CreditSnap *pa, *pb;
  CredGlyph *g;
  int i, k;

  for (i = 0; i < n; i++) {
    pa = &a->credits[i];
    pb = &b->credits[i];
    if (pa->state == CRED_GLYPH_FREE || pb->state == CRED_GLYPH_FREE ||
        pa->line != pb->line || pa->glyph != pb->glyph) {
      continue;
    }
    for (k = 0; k < 3; k++) {
      if (Abs(pb->pos[k] - pa->pos[k]) > CREDIT_CUT_DIST) {
        break;
      }
    }
    if (k < 3) {
      continue;
    }
    g = (CredGlyph *)(g_pCreditsGlyphPool + i * CREDIT_GLYPH_BYTES);
    g->x = (short)interp_lerp(pa->pos[0], pb->pos[0], t);
    g->y = (short)interp_lerp(pa->pos[1], pb->pos[1], t);
    g->z = (short)interp_lerp(pa->pos[2], pb->pos[2], t);
    g->r = (unsigned char)interp_lerp_angle(pa->rgb[0], pb->rgb[0], t, 8);
    g->g = (unsigned char)interp_lerp_angle(pa->rgb[1], pb->rgb[1], t, 8);
    g->b = (unsigned char)interp_lerp_angle(pa->rgb[2], pb->rgb[2], t, 8);
  }
}

/* The inventory's page slide, set back from the current page's place (a
   page that wrapped is the next page sliding in). */
static void ApplyMenuScroll(const Snapshot *a, const Snapshot *b, int t) {
  int d = b->menuScroll - a->menuScroll;

  if (d > MENU_PAGE_WRAP) {
    d -= 2 * MENU_PAGE_WRAP;
  } else if (d < -MENU_PAGE_WRAP) {
    d += 2 * MENU_PAGE_WRAP;
  }
  if (d != 0 && Abs(d) <= MENU_SCROLL_STEP) {
    g_nSubMenuScrollOffset = b->menuScroll - d + interp_lerp(0, d, t);
  }
}

/* What the draw advances by one step itself: set back so that its step
   lands t of the way. The letterbox bars (DrawCinematicLetterbox) slide a
   frame step toward open or closed, the portal sky (DrawPortalsAndSky)
   spins and tilts up to its limit. */
static void ApplyDrawSteps(int t) {
  int h = g_nLetterboxBarHeight;
  int step = g_nFrameStep;
  int next, tilt, i;

  if (g_nCinematicActive != 0) {
    next = h < LETTERBOX_MAX ? h + step : h;
    if (next > LETTERBOX_MAX) {
      next = LETTERBOX_MAX;
    }
    g_nLetterboxBarHeight = interp_lerp(h, next, t) - step;
  } else if (h > 0) {
    next = h - step < 0 ? 0 : h - step;
    g_nLetterboxBarHeight = interp_lerp(h, next, t) + step;
  }

  g_nPortalSkyYawSpin = (g_nPortalSkyYawSpin +
                         interp_lerp(0, PORTAL_SKY_STEP, t) - PORTAL_SKY_STEP) &
                        0xfff;
  tilt = (g_nPortalSkyPitchTilt + PORTAL_SKY_STEP) & 0xfff;
  if (tilt >= 0x801) {
    tilt -= 0x1000;
  }
  if (tilt >= 0x81) {
    tilt = 0x80;
  }
  g_nPortalSkyPitchTilt =
      interp_lerp(g_nPortalSkyPitchTilt, tilt, t) - PORTAL_SKY_STEP;

  /* the portal flight eases the sky level from the portal's tilt */
  if ((g_nGamestate == GS_LEVEL_LOAD || g_nGamestate == GS_ARRIVAL_CAMERA) &&
      g_nSkyChunkCount != 0 && g_nTransitionSkyPitchTilt > 0) {
    h = g_nTransitionSkyPitchTilt;
    next = h - TRANSITION_SKY_STEP < 0 ? 0 : h - TRANSITION_SKY_STEP;
    g_nTransitionSkyPitchTilt = interp_lerp(h, next, t) + TRANSITION_SKY_STEP;
  }

  /* the rotating billboards: life counts down from twice lifePeak (the
     size grows to lifePeak and back to 0: SpawnActorRotBillboard), the
     spin turns; one the draw would free is left to it */
  for (i = 0; i < ROT_BILLBOARDS; i++) {
    RotBillboard *rb = &((RotBillboard *)g_aRotBillboards)[i];
    int life = rb->life + step - interp_lerp(0, step, t);
    int spin = rb->angVel * step;

    if (rb->life <= step) {
      continue;
    }
    rb->life =
        (unsigned char)(life > 2 * rb->lifePeak ? 2 * rb->lifePeak : life);
    rb->angle = (unsigned char)(rb->angle + interp_lerp(0, spin, t) - spin);
  }
}

/* How far the camera moved between two frames (its furthest axis). */
static int CameraMove(const Snapshot *a, const Snapshot *b) {
  int i, d, m = 0;

  for (i = 0; i < 3; i++) {
    d = Abs(b->camPos[i] - a->camPos[i]);
    if (d > m) {
      m = d;
    }
  }
  return m;
}

/* The camera move of the frame before the one being blended. */
static int cam_move_last;

static int CameraCut(const Snapshot *a, const Snapshot *b) {
  int m = CameraMove(a, b);

  if (m > CAM_CUT_DIST ||
      (m > CAM_JUMP_MIN && m > CAM_JUMP_RATIO * cam_move_last)) {
    return 1;
  }
  return Abs(interp_angle_delta(a->camPitch, b->camPitch, 12)) >
             CAM_CUT_ANGLE ||
         Abs(interp_angle_delta(a->camYaw, b->camYaw, 12)) > CAM_CUT_ANGLE ||
         Abs(interp_angle_delta(a->camRoll, b->camRoll, 12)) > CAM_CUT_ANGLE;
}

/* Writes the blend of a and b at t into the game's state (the restore after
   the in-between frame puts the real values back). The draw builds the view
   matrices from these (BuildCameraViewMatrix). */
static void Apply(const Snapshot *a, const Snapshot *b, int t) {
  int i;

  apply_a = a;
  apply_b = b;
  apply_t = t;
  if (!CameraCut(a, b)) {
    for (i = 0; i < 3; i++) {
      g_anCameraPos[i] = interp_lerp(a->camPos[i], b->camPos[i], t);
    }
    g_anCameraEulerPitchBlock[0] =
        interp_lerp_angle(a->camPitch, b->camPitch, t, 12);
    g_nCameraEulerYaw = interp_lerp_angle(a->camYaw, b->camYaw, t, 12);
    g_nCameraEulerRoll = interp_lerp_angle(a->camRoll, b->camRoll, t, 12);
  }
  if (!Moved(a->spyroPos, b->spyroPos, OBJ_CUT_DIST)) {
    LerpPos(g_anSpyroWorldPos, a->spyroPos, b->spyroPos, t);
    LerpEuler8(g_abSpyroPersistentEuler, a->spyroEuler, b->spyroEuler, t);
    LerpEuler8(g_abSpyroSwingByteEuler, a->spyroSwing, b->spyroSwing, t);
    if (Euler8Within(a->spyroEuler, b->spyroEuler, MTX_BLEND_ANGLE8)) {
      LerpPackedMtx(g_anSpyroBodyMtx, a->spyroBodyMtx, b->spyroBodyMtx, t);
    }
    if (Euler8Within(a->spyroSwing, b->spyroSwing, MTX_BLEND_ANGLE8)) {
      LerpPackedMtx(SPYRO_COMPOSED_MTX, a->spyroComposedMtx,
                    b->spyroComposedMtx, t);
    }
    ApplySpyroLayer(a->spyroAnim, b->spyroAnim, 0, t);
    ApplySpyroLayer(a->spyroAnim, b->spyroAnim, 1, t);
  }
  /* the superflame glow's pulse */
  if (a->spyroTint[0] == b->spyroTint[0] &&
      a->spyroTint[1] == b->spyroTint[1] &&
      a->spyroTint[2] == b->spyroTint[2] && a->spyroTint[3] != 0 &&
      b->spyroTint[3] != 0 &&
      Abs(b->spyroTint[3] - a->spyroTint[3]) <= TINT_CUT) {
    g_abSpyroTintRgba[3] =
        (unsigned char)interp_lerp(a->spyroTint[3], b->spyroTint[3], t);
  }
  if (Abs(b->screenFade - a->screenFade) <= FADE_CUT) {
    g_nScreenFadeLevel = interp_lerp(a->screenFade, b->screenFade, t);
  }
  /* the "returning home" caption's wave */
  if (Abs(b->returningHomePhase - a->returningHomePhase) <= FADE_CUT) {
    g_nReturningHomePhase =
        interp_lerp(a->returningHomePhase, b->returningHomePhase, t);
  }
  /* Spyro's drop shadow: on the ground under him */
  if (!Moved(a->spyroShadow, b->spyroShadow, OBJ_CUT_DIST)) {
    g_anSpyroShadowPos[0] =
        interp_lerp(a->spyroShadow[0], b->spyroShadow[0], t);
    g_anSpyroShadowPos[1] =
        interp_lerp(a->spyroShadow[1], b->spyroShadow[1], t);
    if (Abs(b->spyroShadow[2] - a->spyroShadow[2]) <= SHADOW_Z_CUT) {
      g_anSpyroShadowPos[2] =
          interp_lerp(a->spyroShadow[2], b->spyroShadow[2], t);
    }
  }
  if (!Moved(a->flameAnchor, b->flameAnchor, OBJ_CUT_DIST)) {
    LerpPos(g_anSpyroFlameAnchorPos, a->flameAnchor, b->flameAnchor, t);
  }
  ApplyEmits(a, b, t);
  ApplyActors(a, b, t);
  ApplyChunkAnims(a, b, t);
  ApplyFlame(a, b, t);
  ApplyTrails(a, b, t);
  ApplyHud(a, b, t);
  ApplySparkles(a, b, t);
  ApplyCredits(a, b, t);
  ApplyRescue(a, b, t);
  ApplyTally(a, b, t);
  ApplyMenuScroll(a, b, t);
  ApplyDrawSteps(t);
}

/* The all-gems text wave: its hold timer counts a step per game frame
   (UpdateHudCounters), turning the wave 4 entries of the cosine table. */
int NativeHudGemWaveIndex(int timer) {
  if (g_nNativeInterpDrawing && apply_b != 0 &&
      apply_b->gemWaveTimer == apply_a->gemWaveTimer + 1) {
    return timer * 4 - 4 + interp_lerp(0, 4, apply_t);
  }
  return timer * 4;
}

/* The rescue timer an in-between frame is drawn at, in units of
   INTERP_ONE: between the last frame's and this one's (ApplyRescue). */
static int RescueTimerAt(int timer) {
  int a, b;

  if (!g_nNativeInterpDrawing || apply_b == 0 ||
      g_nGamestate != GS_DRAGON_RESCUE ||
      apply_a->rescueSubstate != apply_b->rescueSubstate) {
    return timer * INTERP_ONE;
  }
  a = apply_a->rescueTimer;
  b = apply_b->rescueTimer;
  if (b <= a || b - a > TIMER_CUT) {
    return timer * INTERP_ONE;
  }
  return a * INTERP_ONE + (b - a) * apply_t;
}

/* The statue's light-up scale curve, read at the timer and blended between
   its two neighbouring entries. */
int NativeRescueScaleCurve(const short *curve, int timer) {
  int at = RescueTimerAt(timer);
  int i = at / INTERP_ONE, f = at % INTERP_ONE;

  return f == 0 ? curve[i] : interp_lerp(curve[i], curve[i + 1], f);
}

/* Its cosine pulse, LookupCosine((timer - 8) * 42), at the timer. */
int NativeRescueScaleCosine(int timer) {
  return LookupCosine((RescueTimerAt(timer) - 8 * INTERP_ONE) * 42 /
                      INTERP_ONE);
}

/* RespawnOrGameOver_Draw's GAME OVER screen (g_nRespawnOrGameOverMode). */
#define RESPAWN_MODE_GAME_OVER 1

/* The gamestates that draw a game frame per vertical blank, ending their
   draw with one VSync(0) instead of the pacing loop: the story intro and the
   game-over screen (RespawnOrGameOver_Draw's mode 1). */
static int OneVblankFrames(int gs) {
  return (gs == GS_TITLE && g_nTitleMode == TITLE_MODE_STORY_INTRO) ||
         ((gs == GS_RESPAWN || gs == GS_GAME_OVER) &&
          g_nRespawnOrGameOverMode == RESPAWN_MODE_GAME_OVER);
}

/* The gamestates whose frames are interpolated: those that draw a moving
   scene, writing nothing to VRAM, and end their draw with the 2-vblank
   pacing loop on g_nVsyncFramePaceAnchor or with one VSync
   (OneVblankFrames). The menu transition uploads to VRAM each frame, and
   the pause menu, inventory and flight results on their first; the credits
   hold a still frame by copying it in
   VRAM (MoveImage) while they build; the death fade darkens a frozen frame
   in VRAM a step per frame. */
static int Interpolated(int gs) {
  if (OneVblankFrames(gs)) {
    return 1;
  }
  switch (gs) {
  case GS_GAMEPLAY:
  case GS_LEVEL_LOAD:
  case GS_DRAGON_RESCUE:
  case GS_ARRIVAL_CAMERA:
  case GS_ACTOR_CUTSCENE:
  case GS_CUTSCENE:
  case GS_TITLE:
  case GS_SAVE_MENU:
    return 1;
  case GS_PAUSE_MENU:
  case GS_INVENTORY:
  case GS_FLIGHT_RESULTS:
    /* not the first frame, which snapshots the scene into VRAM for the
       backdrop (PauseMenu_Draw, the flight levels' results draw) */
    return g_nMenuDrawFrames != 0;
  case GS_CREDITS:
    /* not the still frame (CREDITS_MODE_BUILD) Credits_Draw holds by
       copying it to the other buffer (MoveImage) */
    return g_nCreditsMode != CREDITS_MODE_BUILD;
  }
  return 0;
}

static void Present(void) {
  host_present();
  last_present_us = host_vblank_clock_us();
}

/* The drawing environment last put (sdk_shim.c). */
extern void *g_pNativeDrawEnv;

/* The frame record whose buffer the last frame was drawn into: the one last
   put. The pause menu and inventory leave the previous frame's in place
   after their first frame (PauseMenu_Draw puts none), so they draw into the
   buffer the game shows, not the active record's. */
static DRAWENV *DrawnEnv(void) {
  if (g_pNativeDrawEnv == &g_FrameDrawEnv0 ||
      g_pNativeDrawEnv == &g_FrameDrawEnv1) {
    return (DRAWENV *)g_pNativeDrawEnv;
  }
  return g_pActiveFrameDrawEnv;
}

/* Shows the frame just drawn into DRAWN's buffer. The game shows each frame
   a frame later (it displays the buffer it finished last frame while drawing
   the next); interpolated frames must be seen as soon as they are drawn, in
   order. Each frame record displays the other's buffer
   (InitGraphicsHardware), so the other record's display shows DRAWN's.
   With RESTORE the display then goes back to what the game shows; the real
   frame's present leaves it on the frame shown, so a stalled update's
   stale presents (host present.c) repeat that frame, not the one before it
   (the game puts its own display again when it next draws). */
static void PresentDrawn(DRAWENV *drawn, int restore) {
  FrameDB *other = drawn == &g_FrameDrawEnv0 ? FRAME_DB(&g_FrameDrawEnv1)
                                             : FRAME_DB(&g_FrameDrawEnv0);

  PutDispEnv(&other->disp);
  Present();
  if (restore) {
    PutDispEnv(&FRAME_DB(g_pActiveFrameDrawEnv)->disp);
  }
}

void NativePresentFrame(void) {
  if (!host_interpolating()) {
    return; /* each blocking VSync presents (host present.c) */
  }
  if (Interpolated(g_nGamestate)) {
    PresentDrawn(DrawnEnv(), 0);
  } else {
    Present();
  }
}

/* This frame and the last were both interpolated, in the same gamestate. */
static int Eligible(void) {
  int gs = Interpolated(g_nGamestate) ? g_nGamestate : -1;
  int ok = gs >= 0 && gs == prev_gamestate;

  prev_gamestate = gs;
  return ok;
}

/* The last vblank taken with a blocking VSync (VSync(-1)'s count). */
static int vblank_taken;

/* Waits until US on host_vblank_clock_us's clock, taking each vblank on the
   way with a blocking VSync, as the frame's own pacing loop would: the
   VBlank callback fills one pad substep per vblank (g_nFrameTicks,
   PollPadAndDistributeInput), and the pad reads and the audio run per
   VSync too. Skipping one leaves Spyro a stale pad sample to move by. A
   vblank that passed while a frame was drawing is taken at once (the host
   does not wait for another: present.c), as its interrupt would have been.
   The frame's last vblank (its deadline) is left to its pacing loop. */
static void WaitUntil(unsigned int us, int last_vblank) {
  for (;;) {
    int now = VSync(-1);
    unsigned int next = (unsigned int)(long long)((now + 1) * VBLANK_US);

    /* a vblank passed with none taken, taken without a wait: up to 2
       behind, as the host does (present.c); further behind (an update that
       ran past the deadline), the pacing loop does not wait either */
    if (vblank_taken < now && vblank_taken >= now - 2 &&
        vblank_taken + 1 < last_vblank) {
      VSync(0);
      vblank_taken++;
    } else if ((int)(next - us) <= 0 && now + 1 < last_vblank) {
      VSync(0);
      vblank_taken = now + 1;
    } else {
      host_sleep_until_us(us);
      return;
    }
  }
}

static void DrawIntermediate(void) {
  g_nNativeInterpDrawing = 1;
  GamestateDraw();
  g_nNativeInterpDrawing = 0;
}

void NativeDrawIntermediateFrames(void) {
  unsigned int deadline, start, period, slot, now;
  DRAWENV *drawn;
  Snapshot *cur = prev_snap == &snaps[0] ? &snaps[1] : &snaps[0];
  int n = 0, fast_n, t, last_vblank;

  if (!host_interpolating()) {
    have_prev_snap = 0;
    prev_gamestate = -1;
    return;
  }
  /* The real frame's pacing loop releases at g_nVsyncFramePaceAnchor + 2
     vertical blanks (or its one VSync at the next). It must still start
     before then: its blocking VSyncs run the VBlank callback that counts
     g_nFrameTicks. The vblanks before it are taken here, between frames
     (the pacing loop that ended the last frame took the anchor's). */
  if (OneVblankFrames(g_nGamestate)) {
    vblank_taken = VSync(-1);
    last_vblank = vblank_taken + 1;
  } else {
    vblank_taken = g_nVsyncFramePaceAnchor;
    last_vblank = g_nVsyncFramePaceAnchor + 2;
  }
  deadline = (unsigned int)(long long)(last_vblank * VBLANK_US);
  Capture(cur);
  if (!Eligible() || !have_prev_snap) {
    prev_snap = cur;
    have_prev_snap = 1;
    cam_move_last = 0;
    prev_deadline = deadline;
    return;
  }
  fast_n = host_fast_intermediates();
  if (fast_n > 0 && last_vblank == vblank_taken + 1) {
    fast_n = (fast_n + 1) / 2 - 1; /* counted for a 2-vblank frame */
  }
  period = host_present_period_us();
  slot = last_present_us + period;
  now = host_vblank_clock_us();
  while ((int)(now - slot) > 0) {
    slot += period;
  }
  for (;;) {
    if (fast_n > 0) {
      /* --fast: a fixed number, evenly spaced, so a run repeats */
      if (n == fast_n) {
        break;
      }
      t = (n + 1) * INTERP_ONE / (fast_n + 1);
    } else {
      /* After this frame the real one still has to be drawn before its
         pacing loop starts at the deadline. */
      if ((int)(deadline - slot) < draw_max + DEADLINE_MARGIN_US) {
        break;
      }
      /* ready just as the present is due */
      WaitUntil(slot - draw_max, last_vblank);
      t = interp_time_t(prev_deadline, deadline, slot);
    }
    /* after the waits: a VSync's callbacks change the live state. The
       save and restore count toward the frame's cost. */
    start = host_vblank_clock_us();
    Checkpoint();
    Apply(prev_snap, cur, t);
    DrawIntermediate();
    drawn = DrawnEnv();
    Restore();
    PresentDrawn(drawn, 1);
    now = host_vblank_clock_us();
    draw_max = Worst(draw_max, (int)(now - start));
    /* A present can take longer than a period (one faster than the display
       refreshes waits for it); the schedule plans with that, up to the
       frame's own vblank. */
    if (draw_max > (int)VBLANK_US) {
      draw_max = (int)VBLANK_US;
    }
    /* the next slot not already passed */
    do {
      slot += period;
    } while ((int)(now - slot) > 0);
    n++;
  }
  /* a vblank that passed during the last frames */
  WaitUntil(host_vblank_clock_us(), last_vblank);
  cam_move_last = CameraMove(prev_snap, cur);
  prev_snap = cur;
  prev_deadline = deadline;
}
