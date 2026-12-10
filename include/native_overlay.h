/* include/native_overlay.h — the native build's overlays come from the
 * binary, not the disc.
 *
 * The game reads each overlay from its WAD.WAD slot into 0x8007aa38: the
 * titlescreen (slot 2), level index i's (slot 9 + 2i) and the credits (slot
 * 81). Natively only an overlay's .rodata and .data matter, and those are
 * built into the host (src/native/host/data_image.h), so each of those reads
 * is replaced by NativeReadOverlay with the slot it reads. The disc's slot is
 * never read, so its size does not matter: a blank disc's slots are empty.
 *
 * The slot comes from the call site, not from the read's WAD offset: an
 * empty slot shares its offset with the next one, so on a disc with several
 * empty slots in a row the offset does not say which slot a read is for. */

#ifndef OPEN_SPYRO_NATIVE_OVERLAY_H
#define OPEN_SPYRO_NATIVE_OVERLAY_H

#ifdef __psyz
#define WAD_SLOT_TITLESCREEN 2
#define WAD_SLOT_LEVEL_OVERLAY(index) (9 + 2 * (index))
#define WAD_SLOT_CREDITS 81

/* src/native/game/load/overlay.c: puts SLOT's built-in overlay image at DST,
   which must be the overlay base, as a completed read of the slot would. */
void NativeReadOverlay(int slot, void *dst);
#endif

#endif
