/* src/native/wasm/sdk_shim.c — the SDK functions the game calls, under the
 * names the game C uses for them.
 *
 * The PS1 links the PSY-Q libraries from the original EXE; the matched C
 * calls them by project names (`GetRandomU32` is libc `rand`,
 * `CdControlBlocking` is `CdControlB`, ...). Natively PsyZ provides the
 * libraries, so each project name forwards to its PsyZ function here. What
 * PsyZ lacks (libpad's direct mode, a few kernel calls) is shimmed or
 * stubbed; the libmcrd upper layer is memcard.c. Each definition keeps the
 * wasm signature of the game's prototype in include/funcs.h: a call whose
 * signature differs from the definition traps in wasm. */

#include <psyz.h>
#include <libapi.h>
#include <libcd.h>
#include <libetc.h>
#include <libgpu.h>
#include <libgte.h>
#include <libspu.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim_helpers.h"

#define SHIM_LOG(...) printf("sdk_shim: " __VA_ARGS__)

/* ---- libc ------------------------------------------------------------------
 */

unsigned int GetRandomU32(void) { return (unsigned int)rand(); }

int WritePrintf(const char *fmt, ...) {
  va_list ap;
  int n;

  va_start(ap, fmt);
  n = vprintf(fmt, ap);
  va_end(ap);
  return n;
}

/* ---- libapi / kernel --------------------------------------------------------
 */

void InstallVSyncCallback(unsigned int cb) { VSyncCallback((void (*)())cb); }

void Bios96Remove(void) { _96_remove(); }

void _96_init(void) { SHIM_LOG("_96_init: ignored\n"); }

/* The libapi vtable slot 0x10 call the boot path makes. No native meaning. */
void CallLibapiSysSlot10(void) { SHIM_LOG("libapi slot 0x10: ignored\n"); }

long Shim_LoadExec(char *file, unsigned long sp, unsigned long sp_size) {
  (void)sp;
  (void)sp_size;
  SHIM_LOG("LoadExec(%s): no other executable natively; exiting\n", file);
  exit(0);
}

/* ---- libgpu -----------------------------------------------------------------
 */

DRAWENV *InitDefaultDrawEnv(DRAWENV *env, int x, int y, int w, int h) {
  return SetDefDrawEnv(env, x, y, w, h);
}

DISPENV *InitDefaultDispEnv(DISPENV *env, int x, int y, int w, int h) {
  return SetDefDispEnv(env, x, y, w, h);
}

/* The game builds its ordering tables in the PS1 packet format: one tag
 * word per packet, the next packet's address in the low 24 bits and the
 * packet's word count in the top 8, 0xFFFFFF ending the chain. PsyZ's native
 * libgpu walks a different format (a two-word tag: full next pointer, then
 * length; P_TAG under __psyz). Shim_DrawOTag walks the game's chain and
 * re-emits it in PsyZ's format, flushing to PsyZ's DrawOTag whenever the
 * buffer fills. PsyZ dispatches a DrawOTag before it returns, so the buffer
 * is free again afterwards. */
#define OT_END 0xFFFFFFu
#define OT_BUF_WORDS (64 * 1024)
/* a corrupt chain stops here, not in a loop */
#define OT_MAX_PACKETS (1 << 20)

static u_long ot_buf[OT_BUF_WORDS];

static void ot_flush(int last) {
  u_long *end = &ot_buf[last];

  end[0] = OT_END; /* the last packet ends PsyZ's chain */
  DrawOTag((OT_TYPE *)ot_buf);
}

void Shim_DrawOTag(unsigned int *ot) {
  int pos = 0, last = -1, n = 0;
  unsigned int *p = ot;

  for (;;) {
    unsigned int tag = *p;
    unsigned int len = tag >> 24;
    unsigned int next = tag & 0xFFFFFFu;
    unsigned int i;

    if (pos + 2 + (int)len > OT_BUF_WORDS) {
      if (last >= 0) {
        ot_flush(last);
      }
      pos = 0;
      last = -1;
    }
    if (last >= 0) {
      ot_buf[last] = (u_long)&ot_buf[pos];
    }
    last = pos;
    ot_buf[pos] = OT_END;
    ot_buf[pos + 1] = len;
    for (i = 0; i < len; i++) {
      ot_buf[pos + 2 + i] = p[1 + i];
    }
    shim_mask_poly_tpages(&ot_buf[pos + 2], len);
    pos += 2 + (int)len;
    if (next == OT_END) {
      break;
    }
    if (++n >= OT_MAX_PACKETS) {
      SHIM_LOG("DrawOTag: chain from %p does not end\n", (void *)ot);
      break;
    }
    /* A 24-bit link is a KSEG0 RAM address with its top byte dropped. */
    p = (unsigned int *)(uintptr_t)(0x80000000u | next);
  }
  ot_flush(last);
}

/* PsyZ's SetDrawMode writes PsyZ's native packet (a two-word tag), which
 * would put the E1/E2 words one slot late in the game's 3-word PS1 DR_MODE
 * and overwrite the tag of the primitive the game packs right after it. This
 * builds the PS1 packet: tag length 2, then the draw-mode and texture-window
 * commands, from PsyZ's own encoders. */
u_long get_mode(int dfe, int dtd, u_short tpage); /* PsyZ libgpu/sys.c */
u_long get_tw(RECT *rect);

void Shim_SetDrawMode(void *p, int dfe, int dtd, int tpage, RECT *tw) {
  unsigned int *w = p;

  w[0] = (w[0] & 0xFFFFFFu) | (2u << 24);
  w[1] = get_mode(dfe, dtd, (u_short)tpage);
  w[2] = get_tw(tw);
}

/* An in-between frame (include/native_interp.h) is drawn between an update
   and its real draw. It must not wait, nor run what a VSync runs (the
   kernel's timers, the pad callback), which belong to the real frame: its
   frame-end pacing reads a count past any anchor and ends at once. */
extern int g_nNativeInterpDrawing;
#define INTERP_VSYNC_COUNT 0x3FFFFFFF

int Shim_VSync(int mode) {
  if (g_nNativeInterpDrawing) {
    return mode < 0 ? INTERP_VSYNC_COUNT : 0;
  }
  return VSync(mode);
}

/* The drawing environment last put: the buffer the GPU draws into, which a
   draw that leaves it set (the pause menu's, after its first frame) keeps
   from frame to frame, whichever frame record is active. */
void *g_pNativeDrawEnv;

void *Shim_PutDrawEnv(void *env) {
  g_pNativeDrawEnv = env;
  return PutDrawEnv((DRAWENV *)env);
}

/* ---- libgte -----------------------------------------------------------------
 */

/* m2 = m0 * m1 (rotation parts), as the GTE computes it. */
void Shim_MulMatrix0(MATRIX *m0, MATRIX *m1, MATRIX *m2) {
  shim_mul_matrix0(m0->m, m1->m, m2->m);
}

/* ---- libspu -----------------------------------------------------------------
 */

void InitSpu(void) { SpuInit(); }

void ApplySpuVoiceAttr(SpuVoiceAttr *attr) { SpuSetVoiceAttr(attr); }

/* Voices keyed on since the SPU last ran (psyz_bridge.c clears it). */
unsigned int native_spu_fresh_keys;

void SetSpuKeyMask(int on, unsigned int voices) {
  if (on) {
    native_spu_fresh_keys |= voices;
  } else {
    native_spu_fresh_keys &= ~voices;
  }
  SpuSetKey(on, voices);
}

/* The SPU only runs when the host asks for samples (once per frame), but on
   PS1 it runs alongside the CPU: CdReadSyncSectors polls the game's voice
   tick while it waits for the disc, and by the next poll a voice keyed on
   has left its envelope's zero point. A natively instant read polls twice
   with no samples between, sees SPU_OFF_ENV_ON (keyed, envelope 0: how the
   tick spots a finished sound) and frees the voice. Until the SPU has run,
   a freshly keyed voice reads SPU_ON. */
int GetSpuVoiceKeyStatus(unsigned int voice_bit) {
  long status = SpuGetKeyStatus(voice_bit);

  if (status == SPU_OFF_ENV_ON && (voice_bit & native_spu_fresh_keys)) {
    status = SPU_ON;
  }
  return (int)status;
}

void GetAllSpuVoiceKeyStatus(char *status) { SpuGetAllKeysStatus(status); }

unsigned int ReadSpuRam(unsigned char *buf, unsigned int size) {
  return SpuRead(buf, size);
}

unsigned int WriteSpuRam(unsigned char *buf, unsigned int size) {
  return SpuWrite(buf, size);
}

int SetSpuTransferStartAddr(unsigned int addr) {
  return (int)SpuSetTransferStartAddr(addr);
}

void SetSpuTransferMode(int mode) { SpuSetTransferMode(mode); }

long GetSpuTransferStatus(int mode) { return SpuIsTransferCompleted(mode); }

void SetSpuCommonAttr(SpuCommonAttr *attr) { SpuSetCommonAttr(attr); }

void SetSpuVoiceVolumeLR(int voice, short l, short r) {
  SpuSetVoiceVolume(voice, l, r);
}

/* ---- libcd ------------------------------------------------------------------
 */

int CallCdSync(int mode, unsigned char *result) { return CdSync(mode, result); }

int CdControlBlocking(int com, unsigned char *param, unsigned char *result) {
  return CdControlB(com, param, result);
}

int CdControlForce(unsigned char com, unsigned char *param) {
  return CdControlF(com, param);
}

/* libcd's CdLastCom (0x80063aac, between CdMode and CdLastPos), not a
 * status byte. */
int GetCdStatusByte(void) { return CdLastCom(); }

/* ---- libpad (direct mode) ---------------------------------------------------
 */

/* PsyZ's InitPAD fills the two raw report buffers on every VBlank, the way
 * libpad's direct mode does. */
#define PAD_REPORT_LEN 34

void PadInitDirect(unsigned char *report1, unsigned char *report2) {
  InitPAD((char *)report1, PAD_REPORT_LEN, (char *)report2, PAD_REPORT_LEN);
  StartPAD();
}

int PadSetMainMode(int socket, int offs, int lock) {
  (void)socket;
  (void)offs;
  (void)lock;
  return 1;
}

/* No actuator / mode tables natively: report a pad with none. */
int PadInfoMode(int socket, int term, int offs) {
  (void)socket;
  (void)term;
  (void)offs;
  return 0;
}

void PadStopCom(void) {}
