/* src/native/game/boot/direct_test.c — unit tests for direct.c
 * (make native-test).
 *
 * direct.c is included, not linked; the game globals it reads and writes are
 * defined here and the game and libgpu functions it calls are stubs that
 * record the boot's order. As in warp_test.c, funcs.h is kept out and the
 * calls direct.c makes are declared here instead. All tests link into one
 * binary, so the stubs and globals are renamed (warp_test.c has some too). */

#define InitNewGameState direct_InitNewGameState
#define ApplySaveGameBuffer direct_ApplySaveGameBuffer
#define LoadAssetDirectoryFromCd direct_LoadAssetDirectoryFromCd
#define LoadActorMeshTables direct_LoadActorMeshTables
#define BeginStoryIntro direct_BeginStoryIntro
#define FillWord direct_FillWord
#define PutDispEnv direct_PutDispEnv
#define ClearImage direct_ClearImage
#define DrawSync direct_DrawSync
#define SetDispMask direct_SetDispMask
#define g_nGamestate direct_g_nGamestate
#define g_nActiveLevelId direct_g_nActiveLevelId
#define g_nStoryIntroSubstate direct_g_nStoryIntroSubstate
#define g_nTitleExitPath direct_g_nTitleExitPath
#define g_nScreenFadeLevel direct_g_nScreenFadeLevel
#define g_nSkipGamestateDraw direct_g_nSkipGamestateDraw
#define g_nFrameStep direct_g_nFrameStep
#define g_nFrameTicks direct_g_nFrameTicks
#define g_nWorldChunkLodDepth direct_g_nWorldChunkLodDepth
#define g_nCrt0StackSize direct_g_nCrt0StackSize
#define g_pWorkAreaTop direct_g_pWorkAreaTop
#define g_anTitleModeBlock direct_g_anTitleModeBlock
#define g_FrameDispEnv0 direct_g_FrameDispEnv0
#define g_FrameDispEnv1 direct_g_FrameDispEnv1

#define __ssize_t game___ssize_t
#define ssize_t game_ssize_t
#define __jmp_buf game___jmp_buf
#define OPEN_SPYRO_FUNCS_H
#include "types.h"
void InitNewGameState(void);
int ApplySaveGameBuffer(unsigned char *buf);
void LoadAssetDirectoryFromCd(void);
void FillWord(void *dst, int value, int bytes);
void PutDispEnv(DISPENV *env);
int ClearImage(RECT *rect, int r, int g, int b);
int DrawSync(int mode);
void SetDispMask(int mask);
#include "level_id.h"
#include "direct.c"
#undef __ssize_t
#undef ssize_t
#undef __jmp_buf

#include <string.h>

#include "test.h"

int g_nGamestate;
int g_nActiveLevelId;
int g_nStoryIntroSubstate;
int g_nTitleExitPath;
int g_nScreenFadeLevel;
int g_nSkipGamestateDraw;
int g_nFrameStep;
int g_nFrameTicks;
int g_nWorldChunkLodDepth;
int g_nCrt0StackSize = 0x8000;
void *g_pWorkAreaTop;
int g_anTitleModeBlock[0x5C / 4];
DISPENV g_FrameDispEnv0, g_FrameDispEnv1;

/* The stubbed calls, in order, as one letter each. */
static char calls[32];
static RECT cleared;
static void called(char c) { calls[strlen(calls)] = c; }

void LoadAssetDirectoryFromCd(void) { called('D'); }
void LoadActorMeshTables(void) { called('M'); }
void InitNewGameState(void) { called('N'); }
int ApplySaveGameBuffer(unsigned char *buf) {
  /* As the original: the level the game was saved in. */
  g_nActiveLevelId = buf[SAVE_OFFSET(levelId)];
  called('A');
  return 1;
}
void BeginStoryIntro(void) {
  /* As the original: GS_TITLE and the mode block zeroed. */
  g_nGamestate = GS_TITLE;
  memset(g_anTitleModeBlock, 0, sizeof(g_anTitleModeBlock));
  called('S');
}
void FillWord(void *dst, int value, int bytes) {
  (void)dst;
  (void)value;
  (void)bytes;
}
void PutDispEnv(DISPENV *env) { (void)env; }
int ClearImage(RECT *rect, int r, int g, int b) {
  (void)r;
  (void)g;
  (void)b;
  cleared = *rect;
  called('C');
  return 0;
}
int DrawSync(int mode) {
  (void)mode;
  return 0;
}
void SetDispMask(int mask) { (void)mask; }

static void reset(void) {
  memset(calls, 0, sizeof(calls));
  g_nGamestate = -1;
  g_nActiveLevelId = -1;
  g_nStoryIntroSubstate = -1;
  g_nTitleExitPath = -1;
  g_nSkipGamestateDraw = 0;
  g_FrameDispEnv0.isrgb24 = 1;
  g_FrameDispEnv1.isrgb24 = 1;
  g_pWorkAreaTop = NULL;
  boot_level = 0;
  has_start_save = 0;
}

TEST(direct_boot_off_by_default) {
  reset();
  CHECK_INT(NativeBootToLevel(), 0);
  CHECK_STR(calls, "");
  CHECK_INT(g_nGamestate, -1);
}

TEST(direct_boot_takes_loaded_game_exit) {
  reset();
  native_set_boot_level(LEVEL_STONE_HILL);
  CHECK_INT(NativeBootToLevel(), 1);
  /* TOC, clear VRAM, resident meshes, story intro, then a fresh game. */
  CHECK_STR(calls, "DCMSN");
  CHECK_INT(cleared.w, SCREEN_W);
  CHECK_INT(cleared.h, SCREEN_H * 2);
  CHECK_INT(g_FrameDispEnv0.isrgb24, 0);
  CHECK_INT(g_FrameDispEnv1.isrgb24, 0);
  CHECK((char *)g_pWorkAreaTop == (char *)RAM_END - g_nCrt0StackSize);
  CHECK_INT(g_nGamestate, GS_TITLE);
  CHECK_INT(g_anTitleModeBlock[0], TITLE_MODE_STORY_INTRO);
  CHECK_INT(g_nStoryIntroSubstate, STORY_INTRO_ARM);
  CHECK_INT(g_nTitleExitPath, TITLE_EXIT_LOADED_GAME);
  CHECK_INT(g_nActiveLevelId, LEVEL_STONE_HILL);
  CHECK_INT(g_nSkipGamestateDraw, 1);
  CHECK_INT(g_nFrameStep, 2);
}

/* The save's progress goes over the fresh game's, but not its level. */
TEST(direct_boot_applies_start_save) {
  SaveGameBuffer *save;

  reset();
  native_set_boot_level(LEVEL_STONE_HILL);
  save = native_start_save_buffer();
  save->levelId = LEVEL_ARTISANS;
  CHECK_INT(NativeBootToLevel(), 1);
  CHECK_STR(calls, "DCMSNA");
  CHECK_INT(g_nActiveLevelId, LEVEL_STONE_HILL);
}
