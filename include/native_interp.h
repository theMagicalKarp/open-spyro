/* include/native_interp.h — frame interpolation in the native build
 * (video.fps above the game's 30 fps, video.interpolate).
 *
 * The game updates once per 2..4 vblanks. Between an update and its real
 * draw, the frame loop (boot/main.c) draws in-between frames and presents
 * each at video.fps: the state just updated, with the camera, Spyro, the
 * actors and the particles moved back part of the way to where the last
 * frame had them (render/interp.c). Main RAM, the scratchpad and the GTE
 * are saved before each in-between frame and restored after it, so the real
 * draw, and the simulation, run on exactly the state they would have had.
 * The real frame is then presented as soon as it is drawn, instead of a
 * frame later as the PS1 shows it, so the frames are seen in order. */

#ifndef OPEN_SPYRO_NATIVE_INTERP_H
#define OPEN_SPYRO_NATIVE_INTERP_H

#ifdef __psyz
/* Between an update and its real draw: draws and presents the in-between
   frames that fit before the real frame is due. */
void NativeDrawIntermediateFrames(void);

/* After the real draw: presents it (interpolating only). */
void NativePresentFrame(void);

/* Nonzero while an in-between frame draws: its VSyncs neither wait nor run
   what a VSync runs (sdk_shim.c). */
extern int g_nNativeInterpDrawing;

/* The cosine-table index of the all-gems text wave (EnqueueHudSprites),
   TIMER * 4 from its hold timer: an in-between frame sets it back part of
   the way to the last frame's. */
int NativeHudGemWaveIndex(int timer);

/* DragonRescue_Draw's statue light-up scales at the rescue timer TIMER:
   CURVE[TIMER], and the cosine of (TIMER - 8) * 42. An in-between frame
   takes them between the last frame's timer and this one's. */
int NativeRescueScaleCurve(const short *curve, int timer);
int NativeRescueScaleCosine(int timer);
#endif

#endif /* OPEN_SPYRO_NATIVE_INTERP_H */
