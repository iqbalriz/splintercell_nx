/* sc.h -- the Splinter Cell Conviction side of the port: the pieces that stand
 * in for the game's Java (the activity, its GLSurfaceView renderer, the sound
 * player), talking to each other. MIT. */
#ifndef SC_H
#define SC_H
#include <stddef.h>
#include <stdint.h>

#include "jni.h"

/* ------------------------------------------------------------ the library */
/* The natives libschp.so exports: (env, class, args...), all static methods.
 * NULL when the library lacks one. Signatures from the APK's classes.dex;
 * argument meanings from the Java that calls them. sc_loader.c fills this in. */
typedef struct {
  /* GameRenderer: nativeInit(phone model, display width, height, language) */
  void (*RendererInit)(void *env, void *cls, jint phone, jint w, jint h, jint language);
  void (*RendererResize)(void *env, void *cls, jint w, jint h);
  void (*RendererRender)(void *env, void *cls);
  void (*RendererDone)(void *env, void *cls);
  /* GameGLSurfaceView: nativeOnTouch(action 1 down / 0 up / 2 move, x, y,
   * pointer id), x and y in the display's pixels */
  void (*Touch)(void *env, void *cls, jint action, jint x, jint y, jint id);
  void (*ViewPause)(void *env, void *cls);
  void (*ViewResume)(void *env, void *cls);
  /* SCHP (the activity) */
  void (*GameInit)(void *env, void *cls);
  /* nativeGetInfo(country, device id, "MANUFACTURER_MODEL", OS version) */
  void (*GameInfo)(void *env, void *cls, void *country, void *device, void *model, void *os);
  void (*KeyDown)(void *env, void *cls, jint code);
  void (*KeyUp)(void *env, void *cls, jint code);
  /* GLMediaPlayer */
  void (*MediaInit)(void *env, void *cls, jint zero);
  jint (*MediaTotalSounds)(void *env, void *cls);
  jint (*MediaTotalSame)(void *env, void *cls);
} HxNatives;

extern HxNatives g_n;

int sc_load_engine(void);        /* load, relocate, resolve, map the module; 0 on success */
void sc_run_constructors(void);  /* and its JNI_OnLoad: after sc_java_init() */
/* an export of libschp.so, or 0 */
uintptr_t sc_engine_sym(const char *name);

/* ---------------------------------------------------------- the Java side */
void sc_java_init(void);
int sc_quit_requested(void);
int sc_language(void); /* the game's number for [game] language */
void sc_java_movie_over(void); /* isVideoCompleted() is 1 from here on */

/* ------------------------------------------------------------- the game */
int sc_game_run(void);
void sc_game_quit_now(void) __attribute__((noreturn));

/* ------------------------------------------------------------- sound */
/* sc_audio.c: GLMediaPlayer, through audout. One player per sound id
 * (raw_NNN.ogg), of three classes by its number; the game sets the volume of
 * the effects (voices included) and of the music. */
enum { SC_SFX = 0, SC_MUSIC = 1, SC_VOICE = 2 };
#define SC_SOUNDS 1024 /* ids 0..1023 (the game has 681) */
int sc_audio_init(void);
void sc_audio_shutdown(void);
void sc_audio_hold(int held);             /* HOME: everything holds */
int sc_audio_class(int id);
void sc_audio_play(int id, float gain, int loop); /* from its beginning */
void sc_audio_stop(int id, int fade);
void sc_audio_pause(int id, int paused);  /* id < 0: every one */
int sc_audio_playing(int id);             /* started, not over, not paused */
void sc_audio_stop_class(int cls);        /* cls < 0: every one */
void sc_audio_set_volume(int cls, float volume); /* SC_SFX or SC_MUSIC */
float sc_audio_volume(int cls);

/* ------------------------------------------------------------- the movies */
/* sc_video.c: the intro (MP4), played by FFmpeg
 * between the engine's frames */
void sc_video_request(const char *name);
int sc_video_pending(void);
int sc_video_begin(void);  /* 1: playing */
int sc_video_active(void);
void sc_video_skip(void);
void sc_video_draw(void);  /* one frame's picture, before the swap */
void sc_video_end(void);
void sc_video_mix(int16_t *out, int frames, int out_rate, float gain); /* from the mixer */

/* ------------------------------------------------------------- the data */
/* sc_res.c: a movie the game names ("/sdcard/gameloft/games/SCHP/data/intro/
 * x.mp4") as a file on the SD card; 0 when found */
int sc_movie_file(const char *name, char *out, size_t cap);

/* ------------------------------------------------------------- GL */
void sc_gltrace_report(void);           /* sc_gltrace.c */
uintptr_t sc_gltrace_wrap(const char *name, uintptr_t real);
void sc_gl_set_window(int w, int h);    /* sc_gl.c: the size to scale the game's picture to */
void sc_gl_raw(int on);                  /* 1: what follows is in the window's pixels */
void sc_gl_report(void);

#endif /* SC_H */
