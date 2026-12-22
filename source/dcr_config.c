/* dcr_config.c -- Splinter Cell Conviction's settings: config.ini's options, on
 * the runtime's INI engine (runtime/source/rt_cfg.c).
 *
 * Written whole on the first start, the options a newer build adds appended at
 * the end. Booleans take true/false, yes/no, on/off, 1/0. Read once at
 * start-up: changes apply the next time the game starts. MIT.
 */
#include <switch.h>

#include "dcr_config.h"
#include "rt_cfg.h"
#include "util.h"

const char *const sc_language_codes[] = {"en", "fr", "de", "es", "it", "ja"};

static DcrConfig g_cfg = {
    .language = 0,
    .intro_video = 1,
    .frame_rate = SC_RATE_60,
    .volume = 100,
    .touch = 1,
    .look_speed = 100,
    .res_w = 1280,
    .res_h = 720,
    .boost = 1,
};

const DcrConfig *dcr_config(void) { return &g_cfg; }

static const CfgOpt k_opts[] = {
    {"game", "language", "en",
     "The language the game is told the phone has: en, fr, de, es, it or ja.",
     CFG_CHOICE, "en,fr,de,es,it,ja", &g_cfg.language},
    {"game", "movies", "true",
     "Play the game's movies (the logo and the intro). Any button or a touch skips one.\n"
     "# Off: the game goes straight on.",
     CFG_BOOL, NULL, &g_cfg.intro_video},
    {"game", "frame_rate", "60",
     "Frames a second: 60, 30 or original. The game was made for about 16 (its clock\n"
     "# moves by a fixed step each frame); the port gives it the time that really\n"
     "# passed, so its speed is the same at 30 and 60. original: its own clock and the\n"
     "# pace of its Android version.",
     CFG_CHOICE, "30,60,original", &g_cfg.frame_rate},
    {"sound", "volume", "100", "Sound volume, 0 to 100 (the console's volume applies too).",
     CFG_INT, NULL, &g_cfg.volume, 0, 100},
    {"graphics", "decode_textures", "false",
     "Unpack the textures instead of giving them to the GPU as they are. Only if\n"
     "# they look wrong: it takes four times the memory and longer loading.",
     CFG_BOOL, NULL, &g_cfg.decode_textures},
    {"controls", "touch_screen", "true",
     "The touch screen plays the game (handheld mode).", CFG_BOOL, NULL, &g_cfg.touch},
    {"controls", "look_speed", "100", "The right stick's camera speed, in percent (20 to 300).",
     CFG_INT, NULL, &g_cfg.look_speed, 20, 300},
    {"controls", "invert_y", "false", "Right stick up looks down.", CFG_BOOL, NULL, &g_cfg.invert_y},
    CFG_ROW_RESOLUTION("auto",
                       "The resolution the game is drawn at: 720, 1080 or auto (1080 if docked\n"
                       "# when the game starts). Its HUD keeps the same layout."),
    CFG_ROW_BOOST("CPU at 1785 MHz while the game starts (until its first picture).", &g_cfg.boost),
    CFG_ROW_GL_SELFTEST(&g_cfg.gl_selftest),
    CFG_ROW_BOOT_LOG("Show the start-up log on screen at every launch. Off: the log appears only\n"
                     "# while something is being set up (first launch, a new APK or NRO).",
                     &g_cfg.boot_log),
    CFG_ROW_LOG_JNI("Write every Java method the game calls to debug.log (for bug reports).", &g_cfg.log_jni),
    {"debug", "log_input", "false",
     "Write the game's touches and keys to debug.log (for bug reports).",
     CFG_BOOL, NULL, &g_cfg.log_input},
    {"debug", "log_sound", "false",
     "Write every sound the game loads and plays to debug.log (for bug reports).",
     CFG_BOOL, NULL, &g_cfg.log_sound},
    {"debug", "log_file_access", "false",
     "Write the game's file openings to debug.log, with the SD card path they became\n"
     "# (for bug reports; makes the log long).",
     CFG_BOOL, NULL, &g_cfg.log_files},
    {"debug", "gl_trace", "false",
     "Check every OpenGL call for errors and write the failing ones (their name and\n"
     "# arguments) to debug.log (for bug reports; it slows the game a little).",
     CFG_BOOL, NULL, &g_cfg.gl_trace},
    /* [config] version = 1: the engine's row, last (CfgTable.version) */
};

static void apply(void) {
  const RtConfig *rt = rt_config(); /* the resolution: rt_cfg.c sets the window to it */
  g_cfg.res_w = rt->res_w;
  g_cfg.res_h = rt->res_h;
  const int docked = appletGetOperationMode() == AppletOperationMode_Console;
  debugPrintf("[config] %dx%d (%s, %s); language %s, frame rate %s, touch %s, CPU boost %s\n", g_cfg.res_w,
              g_cfg.res_h, rt_config_get("display", "resolution"), docked ? "docked" : "handheld",
              sc_language_codes[g_cfg.language], rt_config_get("game", "frame_rate"),
              g_cfg.touch ? "on" : "off", g_cfg.boost ? "on" : "off");
}

static const CfgTable k_table = {
    .opts = k_opts,
    .nopts = CFG_COUNT(k_opts),
    .version = 1,
    .apply = apply,
};

void dcr_config_load(void) { rt_config_load(&k_table); }
