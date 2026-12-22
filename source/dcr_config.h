/* dcr_config.h -- the user's settings, from <game folder>/config.ini (dcr_config.c). */
#ifndef DCR_USER_CONFIG_H
#define DCR_USER_CONFIG_H

enum { SC_RATE_30 = 0, SC_RATE_60 = 1, SC_RATE_ORIGINAL = 2 }; /* [game] frame_rate */

typedef struct {
  int language;      /* [game] language: index into sc_language_codes[] */
  int intro_video;   /* [game] movies: play the intro */
  int frame_rate;    /* [game] frame_rate: SC_RATE_* */
  int volume;        /* [sound] volume, 0..100 */
  int decode_textures; /* [graphics] decode_textures */
  int touch;         /* [controls] touch_screen */
  int look_speed;    /* [controls] look_speed, percent */
  int invert_y;      /* [controls] invert_y */
  int res_w, res_h;  /* [display] resolution */
  int boost;         /* [performance] boost_cpu_when_loading */
  int gl_selftest;   /* [debug] gl_selftest */
  int boot_log;      /* [debug] boot_log_on_screen */
  int log_jni;       /* [debug] log_java_calls */
  int log_input;     /* [debug] log_input */
  int log_sound;     /* [debug] log_sound */
  int log_files;     /* [debug] log_file_access */
  int gl_trace;      /* [debug] gl_trace */
} DcrConfig;

/* The options' language codes, in the order of the game's own numbers (what
 * GLMediaPlayer.detectPhoneLang() returns). */
extern const char *const sc_language_codes[];

/* Read config.ini (writing it with the defaults, or adding missing options,
 * first). Early in main(); the defaults hold until then. */
void dcr_config_load(void);
const DcrConfig *dcr_config(void);

#endif
