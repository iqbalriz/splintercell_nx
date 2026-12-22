/* sc_audio.c -- the game's GLMediaPlayer, played through audout.
 *
 * Gameloft's Java makes one android.media.MediaPlayer per sound id, from
 * data/sound/raw_NNN.ogg: ids 282 to 394 are the music, 276 to 281 and 395 up
 * the voices, the rest the effects. Answered here (sc_java.c routes the
 * calls): a voice decodes its ogg as it plays (stb_vorbis, a short chunk at a
 * time), and the runtime's mixer pump (rt_audout.c) sums the playing voices,
 * resampled to the device's 48 kHz. Short files stay in memory after their
 * first play, so a repeated effect does not read the SD card in the middle of
 * the game. MIT (stb_vorbis: public domain / MIT, Sean Barrett).
 */
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.h"

#include "sc.h"
#include "config.h"
#include "dcr_config.h"
#include "dcr_path.h"
#include "rt_audout.h"
#include "util.h"

#define MAX_VOICES 24
#define KEEP_BYTES (128 * 1024) /* files up to this size stay in memory */
#define FADE_MS 450
#define CHUNK 2048 /* frames decoded at a time */


typedef struct {
  int used;
  int id, cls;
  stb_vorbis *vb;
  int ch, rate, loop, paused;
  int fade, fade_len; /* output frames left of a fade-out, of how many; 0, 0: none */
  float gain;
  double pos, step; /* in source frames, relative to buf[0]; source frames per output frame */
  int n;            /* frames in buf */
  uint32_t age;
  int16_t buf[(CHUNK + 1) * 2];
} Voice;

static Voice g_voices[MAX_VOICES];
static float g_vol[2] = {1.0f, 1.0f}; /* setVolumeBig: the effects and voices, the music */
static struct { uint8_t *data; int len; } g_keep[SC_SOUNDS];
static Mutex g_lock;
static uint32_t g_started;
static unsigned g_out_rate = 48000;
static float g_master = 1.0f;
static int g_ready;

#define LOG(...)                       \
  do {                                 \
    if (dcr_config()->log_sound)       \
      debugPrintf("[audio] " __VA_ARGS__); \
  } while (0)

int sc_audio_class(int id) {
  return id >= 282 && id < 395 ? SC_MUSIC : id >= 395 || (id >= 276 && id < 282) ? SC_VOICE : SC_SFX;
}

static void voice_free(Voice *v) {
  if (v->vb)
    stb_vorbis_close(v->vb);
  v->vb = NULL;
  v->used = 0;
}

/* the next chunk of the ogg, the last frame kept in front for the interpolation */
static int refill(Voice *v) {
  const int ch = v->ch;
  int base = 0;
  if (v->n > 0) {
    memcpy(v->buf, v->buf + (size_t)(v->n - 1) * ch, sizeof(int16_t) * ch);
    base = 1;
  }
  int got = stb_vorbis_get_samples_short_interleaved(v->vb, ch, v->buf + base * ch, CHUNK * ch);
  if (got == 0 && v->loop && stb_vorbis_seek_start(v->vb))
    got = stb_vorbis_get_samples_short_interleaved(v->vb, ch, v->buf + base * ch, CHUNK * ch);
  if (got == 0)
    return 0;
  if (base)
    v->pos -= (double)(v->n - 1);
  else
    v->pos = 0;
  v->n = base + got;
  return 1;
}

static void mix(int16_t *out, int frames, void *ud) {
  (void)ud;
  static int32_t acc[RT_AUDOUT_FRAMES * 2];
  memset(acc, 0, sizeof(int32_t) * (size_t)frames * 2);
  mutexLock(&g_lock);
  for (int k = 0; k < MAX_VOICES; k++) {
    Voice *v = &g_voices[k];
    if (!v->used || v->paused)
      continue;
    float g = v->gain * g_vol[v->cls == SC_MUSIC] * g_master * 0.8f;
    if (v->fade_len) { /* a step per mixed buffer (21 ms) */
      if (v->fade <= 0) {
        voice_free(v);
        continue;
      }
      g *= (float)v->fade / (float)v->fade_len;
      v->fade -= frames;
    }
    for (int f = 0; f < frames; f++) {
      while ((int)v->pos + 1 >= v->n) {
        if (!refill(v)) {
          voice_free(v);
          goto next;
        }
      }
      const int i0 = (int)v->pos;
      const float t = (float)(v->pos - (double)i0);
      float l, r;
      if (v->ch == 2) {
        l = v->buf[i0 * 2] + (v->buf[i0 * 2 + 2] - v->buf[i0 * 2]) * t;
        r = v->buf[i0 * 2 + 1] + (v->buf[i0 * 2 + 3] - v->buf[i0 * 2 + 1]) * t;
      } else {
        l = r = v->buf[i0] + (v->buf[i0 + 1] - v->buf[i0]) * t;
      }
      acc[f * 2] += (int32_t)lrintf(l * g);
      acc[f * 2 + 1] += (int32_t)lrintf(r * g);
      v->pos += v->step;
    }
  next:;
  }
  mutexUnlock(&g_lock);
  for (int i = 0; i < frames * 2; i++)
    out[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
  sc_video_mix(out, frames, (int)g_out_rate, g_master); /* a movie's sound, if one plays */
}

int sc_audio_init(void) {
  mutexInit(&g_lock);
  g_master = (float)dcr_config()->volume / 100.0f;
  if (rt_audout_open() != 0)
    return -1;
  g_out_rate = rt_audout_rate();
  if (rt_audout_pump_start(mix, NULL, 0x2A, -2) != 0) {
    debugPrintf("[audio] mixer thread -- no sound\n");
    return -1;
  }
  g_ready = 1;
  debugPrintf("[audio] %d voices, mixed at %u Hz, volume %d%%\n", MAX_VOICES, g_out_rate, dcr_config()->volume);
  return 0;
}

void sc_audio_shutdown(void) {
  if (!g_ready)
    return;
  g_ready = 0;
  rt_audout_pump_stop();
  rt_audout_close();
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used)
      voice_free(&g_voices[i]);
  mutexUnlock(&g_lock);
}

void sc_audio_hold(int held) {
  if (g_ready)
    rt_audout_pause(held);
}

/* with g_lock held */
static Voice *find(int id) {
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used && g_voices[i].id == id)
      return &g_voices[i];
  return NULL;
}

/* raw_NNN.ogg, opened: from memory when it was kept (only the game's thread
 * comes here; a kept file is never let go, so its decoders may read it) */
static stb_vorbis *open_sound(int id, int *err) {
  if (g_keep[id].data)
    return stb_vorbis_open_memory(g_keep[id].data, g_keep[id].len, err, NULL);
  char path[96], real[DCR_PATH_MAX];
  snprintf(path, sizeof path, SC_DATA_DIR "/data/sound/raw_%03d.ogg", id);
  const char *file = dcr_translate_path(path, real, sizeof real);
  FILE *f = fopen(file, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n > 0 && n <= KEEP_BYTES) {
    uint8_t *d = malloc((size_t)n);
    if (d && fread(d, 1, (size_t)n, f) == (size_t)n) {
      fclose(f);
      g_keep[id].data = d, g_keep[id].len = (int)n;
      return stb_vorbis_open_memory(d, (int)n, err, NULL);
    }
    free(d);
    fseek(f, 0, SEEK_SET);
  }
  return stb_vorbis_open_file(f, 1, err, NULL); /* closes f when it is done; also on failure */
}

void sc_audio_play(int id, float gain, int loop) {
  if (!g_ready || id < 0 || id >= SC_SOUNDS)
    return;
  int err = 0;
  stb_vorbis *vb = open_sound(id, &err);
  LOG("%d%s, gain %.2f: %s\n", id, loop ? " loop" : "", (double)gain, vb ? "playing" : "cannot open");
  if (!vb) {
    static int told;
    if (told++ < 10)
      debugPrintf("[audio] sound %d: cannot open raw_%03d.ogg (%d)\n", id, id, err);
    return;
  }
  const stb_vorbis_info info = stb_vorbis_get_info(vb);
  if (info.channels < 1 || info.channels > 2) {
    stb_vorbis_close(vb);
    return;
  }
  mutexLock(&g_lock);
  Voice *v = find(id); /* one player per id: a new play restarts it */
  for (int i = 0; i < MAX_VOICES && !v; i++)
    if (!g_voices[i].used)
      v = &g_voices[i];
  if (!v) { /* all busy: the oldest effect goes (a looping one, a voice, a music last) */
    int vk = 0;
    for (int i = 0; i < MAX_VOICES; i++) {
      Voice *c = &g_voices[i];
      const int ck = c->loop + (c->cls == SC_SFX ? 0 : c->cls == SC_VOICE ? 2 : 4);
      if (!v || ck < vk || (ck == vk && (int32_t)(c->age - v->age) < 0))
        v = c, vk = ck;
    }
  }
  voice_free(v);
  v->used = 1;
  v->id = id;
  v->cls = sc_audio_class(id);
  v->vb = vb;
  v->ch = info.channels;
  v->rate = (int)info.sample_rate;
  v->loop = loop != 0;
  v->paused = 0;
  v->fade = v->fade_len = 0;
  v->gain = gain;
  v->pos = 0;
  v->n = 0;
  v->step = (double)v->rate / (double)g_out_rate;
  v->age = ++g_started;
  mutexUnlock(&g_lock);
}

void sc_audio_stop(int id, int fade) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  Voice *v = find(id);
  if (v && fade && !v->paused) {
    if (!v->fade_len)
      v->fade = v->fade_len = (int)(g_out_rate * FADE_MS / 1000);
  } else if (v) {
    voice_free(v);
  }
  mutexUnlock(&g_lock);
}

void sc_audio_pause(int id, int paused) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used && (id < 0 || g_voices[i].id == id))
      g_voices[i].paused = paused;
  mutexUnlock(&g_lock);
}

void sc_audio_stop_class(int cls) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used && (cls < 0 || g_voices[i].cls == cls))
      voice_free(&g_voices[i]);
  mutexUnlock(&g_lock);
}

int sc_audio_playing(int id) {
  if (!g_ready)
    return 0;
  mutexLock(&g_lock);
  const Voice *v = find(id);
  const int on = v && !v->paused;
  mutexUnlock(&g_lock);
  return on;
}

void sc_audio_set_volume(int cls, float volume) {
  g_vol[cls == SC_MUSIC] = volume < 0 ? 0 : volume > 1 ? 1 : volume;
  LOG("%s volume %.2f\n", cls == SC_MUSIC ? "music" : "effects", (double)volume);
}

float sc_audio_volume(int cls) { return g_vol[cls == SC_MUSIC]; }
