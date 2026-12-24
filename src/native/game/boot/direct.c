/* debug.start.direct: boot straight into a level, without the logo splash,
 * the title screen or the story intro, and without reading their disc data.
 * A synthetic disc (issue #322) only has the WAD table of contents, the
 * resident mesh directory (`pete`) and the levels it boots into. */

#include "frame_db.h"
#include "funcs.h"
#include "gamestate.h"
#include "globals.h"
#include "gpu_prim.h"
#include "main_shared.h"
#include "save_game.h"
#include "title_state.h"

int ApplySaveGameBuffer(unsigned char *buf); /* save.c */

/* The level id to boot into, set by the host before the game's main();
 * 0 boots as the original does. */
static int boot_level;

__attribute__((export_name("native_set_boot_level"))) void
native_set_boot_level(int level) {
  boot_level = level;
}

/* debug.start.save: the save image a direct boot starts with, copied in by the
 * host (which has checked it) before the game's main(). */
static SaveGameBuffer start_save;
static int has_start_save;

__attribute__((export_name("native_start_save_buffer"))) void *
native_start_save_buffer(void) {
  has_start_save = 1;
  return &start_save;
}

/* Called from Initialize once the hardware and CD are up. When a boot level is
 * set, does the rest of the boot with no logo, title data or title backdrop
 * cutscene: reads the WAD table of contents and the resident mesh directory,
 * then leaves the game where the opening cutscene's end leaves it
 * (DispatchSpecialCutscene), on the story intro's load-game exit into the
 * level, which StoryIntro_Update streams in (the host cuts its fly-over
 * short). With a start save, the game has its progress instead of a fresh
 * one's; the level is still the boot level. Returns 1 when it did the boot
 * (Initialize returns), else 0. */
int NativeBootToLevel(void) {
  int *mode = g_anTitleModeBlock;
  RECT clear;

  if (boot_level == 0) {
    return 0;
  }
  LoadAssetDirectoryFromCd();
  g_FrameDispEnv0.isrgb24 = 0;
  g_FrameDispEnv1.isrgb24 = 0;
  PutDispEnv(&g_FrameDispEnv1);
  clear.x = 0;
  clear.y = 0;
  clear.w = SCREEN_W;
  clear.h = SCREEN_H * 2;
  ClearImage(&clear, 0, 0, 0);
  DrawSync(0);
  SetDispMask(1);
  g_pWorkAreaTop = (char *)RAM_END - g_nCrt0StackSize;
  LoadActorMeshTables();

  /* GS_TITLE with the volumes, SPU attributes and RNG seed the boot leaves
     (Initialize ends with it), then the opening cutscene's exit. */
  BeginStoryIntro();
  mode[0] = TITLE_MODE_STORY_INTRO;
  g_nStoryIntroSubstate = STORY_INTRO_ARM;
  g_nTitleExitPath = TITLE_EXIT_LOADED_GAME;
  InitNewGameState();
  if (has_start_save) {
    ApplySaveGameBuffer((unsigned char *)&start_save);
  }
  g_nActiveLevelId = boot_level;
  g_nScreenFadeLevel = 0;
  g_nSkipGamestateDraw = 1;
  g_nFrameStep = 2;
  g_nFrameTicks = 0;
  g_nWorldChunkLodDepth = 0x8000;
  return 1;
}
