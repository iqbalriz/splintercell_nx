/* sc_java.c -- the Java side of Splinter Cell Conviction, as the library sees
 * it.
 *
 * Gameloft's Java (SCHP, GameRenderer, GLMediaPlayer, the installer and its
 * licence screens) does not run here: sc_game.c does what the activity and the
 * renderer did. What the LIBRARY calls back through JNI is small, all of it
 * static methods:
 *
 *   SCHP           quit, the time, the network's state, Gameloft's shop
 *   GLMediaPlayer  the sound (one MediaPlayer per sound id: the "Big" calls;
 *                  the library never uses the SoundPool ones) and the movies
 *
 * The answers are those of a phone with no network. Anything else the library
 * asks for is logged once as unhandled (jni_core.c): that list is the to-do
 * list. MIT.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <switch.h>

#include "sc.h"
#include "config.h"
#include "dcr_config.h"
#include "jni.h"
#include "util.h"

#define H(fn) static jvalue fn(JObj *self, const jvalue *a, const JMethod *m)

static int g_quit;

int sc_quit_requested(void) { return g_quit; }

/* GLMediaPlayer.detectPhoneLang() and SCHP.GetDeviceLanguage(): en 0, fr 1,
 * de 2, es 3, it 4, ja 5; sc_language_codes[] is in that order. */
int sc_language(void) {
  const int i = dcr_config()->language;
  return i >= 0 && i < 6 ? i : 0;
}

H(h_lang) { return jv_i(sc_language()); }

/* SCHP.Exit(): the game's own quit. On Android nothing of the library runs
 * after it, so the port closes here and now. */
H(h_exit) {
  debugPrintf("[java] Exit(): closing the game\n");
  g_quit = 1;
  sc_game_quit_now();
  return jv_none();
}

/* SCHP.GetCurrentTime(): System.currentTimeMillis() */
H(h_time) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return jv_j((jlong)tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

H(h_debug_log) {
  if (dcr_config()->log_jni)
    debugPrintf("[java] DebugLog: %s\n", a[0].l ? jni_utf(a[0].l) : "");
  return jv_none();
}

/* ------------------------------------------------------------ GLMediaPlayer */
/* playSoundBig(id, distance, loop): the float is NOT a volume: the engine
 * gives the squared distance from the player (0 for menus, music and voices),
 * and the Java picks the loudness from it. A sound asked for again starts
 * again, but not within 100 ms of its last start. */
H(h_play) {
  static u64 last[SC_SOUNDS];
  const int id = a[0].i;
  if (id < 0 || id >= SC_SOUNDS)
    return jv_none();
  const u64 now = armTicksToNs(armGetSystemTick());
  if (last[id] && now - last[id] < 100000000ull)
    return jv_none();
  last[id] = now;
  const float d = a[1].f;
  float gain = d > 512.0f ? 0.1f : d > 125.0f ? 0.3f : d > 8.0f ? 0.6f : d > 1.0f ? 0.8f : 1.0f;
  if (sc_audio_class(id) == SC_MUSIC)
    gain = 1.0f;
  else if (id >= 35 && id <= 42)
    gain *= 0.8f;
  else if (id == 147)
    gain = 1.0f;
  sc_audio_play(id, gain, a[2].z);
  return jv_none();
}
/* stopSoundBig(id, fade): at once, or faded out */
H(h_stop) { sc_audio_stop(a[0].i, a[1].i > 0); return jv_none(); }
H(h_pause) { sc_audio_pause(a[0].i, 1); return jv_none(); }
H(h_resume) { sc_audio_pause(a[0].i, 0); return jv_none(); }
H(h_pause_all) { sc_audio_pause(-1, 1); return jv_none(); }
H(h_resume_all) { sc_audio_pause(-1, 0); return jv_none(); }
H(h_playing) { return jv_i(sc_audio_playing(a[0].i)); }
H(h_stop_all) { sc_audio_stop_class(-1); return jv_none(); }
H(h_stop_sfx) { sc_audio_stop_class(SC_SFX); return jv_none(); }
H(h_stop_music) { sc_audio_stop_class(SC_MUSIC); return jv_none(); }
H(h_stop_voice) { sc_audio_stop_class(SC_VOICE); return jv_none(); }
/* setVolumeBig / getVolumeBig(which): 1 the effects and voices, 2 the music */
H(h_volume) {
  if (a[0].i == 1 || a[0].i == 2)
    sc_audio_set_volume(a[0].i == 2 ? SC_MUSIC : SC_SFX, a[1].f);
  return jv_none();
}
H(h_get_volume) {
  return jv_f(a[0].i == 1 ? sc_audio_volume(SC_SFX) : a[0].i == 2 ? sc_audio_volume(SC_MUSIC) : 0.0f);
}

/* The movies: the game's state asks isVideoCompleted() each frame and calls
 * loadMovie(path) while it is 0; resetVideo() makes it 0 again for the next
 * one. Played by the frame loop before the next frame (sc_video.c). */
static int g_movie_done;

void sc_java_movie_over(void) { g_movie_done = 1; }

H(h_movie_done) { return jv_i(g_movie_done); }
H(h_movie_reset) { g_movie_done = 0; return jv_none(); }
H(h_movie) {
  const char *name = a[0].l ? jni_utf(a[0].l) : NULL;
  if (g_movie_done || sc_video_pending())
    return jv_none();
  const int play = name && name[0] && dcr_config()->intro_video;
  debugPrintf("[java] loadMovie(%s)%s\n", name ? name : "?", play ? "" : ": skipped");
  if (play)
    sc_video_request(name);
  else
    g_movie_done = 1;
  return jv_none();
}

#define GAME SC_CLS_GAME
#define MP SC_CLS_MEDIA

const JMethodDef jni_method_defs[] = {
    {GAME, "Exit", NULL, h_exit},
    {GAME, "GetCurrentTime", NULL, h_time},
    {GAME, "DebugLog", NULL, h_debug_log},
    {GAME, "isWifiEnabled", NULL, jni_h_zero},
    {GAME, "enableWifi", NULL, jni_h_void},
    {GAME, "sendAppToBackground", NULL, jni_h_void}, /* the HOME button does that here */
    {GAME, "launchGetGames", NULL, jni_h_void},
    {GAME, "SetIGPLanguage", NULL, jni_h_void},
    {GAME, "Pause", NULL, jni_h_void},
    {GAME, "sendTrackingInfo", NULL, jni_h_void},
    {MP, "playSoundBig", NULL, h_play},
    {MP, "stopSoundBig", NULL, h_stop},
    {MP, "pauseSoundBig", NULL, h_pause},
    {MP, "resumeSoundBig", NULL, h_resume},
    {MP, "pauseAllSoundBig", NULL, h_pause_all},
    {MP, "resumeAllSoundBig", NULL, h_resume_all},
    {MP, "isMediaPlaying", NULL, h_playing},
    {MP, "setVolumeBig", NULL, h_volume},
    {MP, "getVolumeBig", NULL, h_get_volume},
    {MP, "stopAllSounds", NULL, h_stop_all},
    {MP, "stopAllBig", NULL, h_stop_all},
    {MP, "stopAllSfx", NULL, h_stop_sfx},
    {MP, "stopAllMusic", NULL, h_stop_music},
    {MP, "stopAllVoice", NULL, h_stop_voice},
    /* a file is opened when it plays: nothing to load beforehand */
    {MP, "loadSoundBig", NULL, jni_h_void},
    {MP, "unloadSoundBig", NULL, jni_h_void},
    {MP, "isSoundLoadedBig", NULL, jni_h_true},
    {MP, "updateSoundVolume", NULL, jni_h_void},
    /* the SoundPool: declared by the library, not used by it */
    {MP, "stopAllPool", NULL, jni_h_void},
    {MP, "destroySoundPool", NULL, jni_h_void},
    {MP, "releaseSoundPool", NULL, jni_h_void},
    {MP, "refreshSoundPool", NULL, jni_h_void},
    {MP, "initSoundPoolArray", NULL, jni_h_void},
    {MP, "loadMovie", NULL, h_movie},
    {MP, "isVideoCompleted", NULL, h_movie_done},
    {MP, "resetVideo", NULL, h_movie_reset},
    {MP, "Paused", NULL, jni_h_void},
    {MP, "PausedVideo", NULL, jni_h_void},
    {MP, "detectPhoneLang", NULL, h_lang},
    {MP, "detectPhoneManufacturer", NULL, jni_h_zero},
    {MP, "OpenGLive", NULL, jni_h_void},
    {MP, "openBrowser", NULL, jni_h_void},
    {NULL, NULL, NULL, NULL},
};

const JFieldDef jni_field_defs[] = {
    {NULL, NULL, NULL, 0, NULL},
};

const char *const jni_class_supers[][2] = {
    {NULL, NULL},
};

/* The game's own dex has no optional classes the library probes for. */
const char *const jni_missing_classes[] = {
    NULL,
};

void sc_java_init(void) {
  jni_init();
  debugPrintf("[java] JNI up\n");
}
