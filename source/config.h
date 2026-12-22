/* config.h -- Splinter Cell Conviction's own constants (the runtime's settings
 * are in port_config.h).
 *
 * com.gameloft.android.GAND.GloftSCHP.ML 3.0.4, armeabi: libschp.so is the
 * whole game (Irrlicht, OpenGL ES 1, soft-float, one thread). Its Java is a
 * GLSurfaceView activity; what the library asks of it is small -- the sound
 * (GLMediaPlayer), the two intro movies and a few activity methods -- and is
 * done here. MIT.
 */
#ifndef SC_CONFIG_H
#define SC_CONFIG_H

#include "rt_settings.h"

#define SC_LIB "libschp.so"

/* The Java classes whose natives the library exports */
#define SC_PKG "com/gameloft/android/GAND/GloftSCHP/ML/"
#define SC_CLS_GAME     SC_PKG "SCHP"
#define SC_CLS_RENDERER SC_PKG "GameRenderer"
#define SC_CLS_VIEW     SC_PKG "GameGLSurfaceView"
#define SC_CLS_MEDIA    SC_PKG "GLMediaPlayer"

/* GameRenderer.isMotoPhone(): 11 is the Motorola Atrix, the 960 x 540 phone
 * this build's HUD is laid out for. Other numbers (3, 4, 5, 9) choose other
 * camera and drawing paths inside the library. */
#define SC_PHONE_ATRIX 11

/* The display the game is told it has, whatever the window is: the size its HUD
 * is laid out for (at 800 or 854 wide its buttons fall off the screen). sc_gl.c
 * scales what it draws to the window. Touches are in these pixels too. */
#define SC_GAME_W 960
#define SC_GAME_H 540

/* Where the player's files are, as the game names them (the library and the
 * Java both use "/sdcard/gameloft/games/SCHP/"; dcr_path.c maps it) */
#define SC_DATA_DIR "/sdcard/gameloft/games/SCHP"

#endif /* SC_CONFIG_H */
