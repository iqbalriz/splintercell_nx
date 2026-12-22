/* sc_game.c -- plays the part of the game's Java: the activity (SCHP) and its
 * GLSurfaceView (GameGLSurfaceView) with its renderer (GameRenderer).
 *
 * What the Java does, in order (read out of the APK's classes.dex), and what
 * this file does for it:
 *
 *   SCHP.onCreate                   nativeGetInfo(country, device, model, OS)
 *   GameRenderer.onSurfaceCreated   nativeInit(phone model, display width,
 *                                   height, language); GLMediaPlayer.init():
 *                                   nativeInit(0), the sound counts;
 *                                   SCHP.nativeInit()
 *   GameRenderer.onSurfaceChanged   nativeResize(width, height)
 *   GameRenderer.onDrawFrame        nativeRender(), then a sleep until 56 ms
 *                                   have passed since the frame began
 *   GameGLSurfaceView.onTouchEvent  nativeOnTouch(action, x, y, pointer id):
 *                                   1 down, 0 up, 2 move; x and y in the
 *                                   display's pixels
 *   SCHP.onKeyDown / onKeyUp        nativeOnKeyDown / Up(Android key code)
 *   GameGLSurfaceView.onPause/Resume  nativePause() / nativeResume()
 *
 * The movies are asked for by the library through GLMediaPlayer.loadMovie and
 * played between two frames (sc_video.c).
 *
 * On Android the UI thread (input) and the GL thread (frames) run side by side;
 * here one thread does both, in the order a frame sees them: input, then the
 * frame, then the present. The library is never called from two threads at
 * once. MIT.
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "sc.h"
#include "config.h"
#include "dcr_boost.h"
#include "dcr_config.h"
#include "dcr_path.h"
#include "dcr_setup.h"
#include "error.h"
#include "gl_layer.h"
#include "jni.h"
#include "rt_applet.h"
#include "rt_pad.h"
#include "rt_window.h"
#include "util.h"
#include "watchdog.h"

#define ENV g_jni_env

/* The shared EGL layer (gl_mesa.c / gl_null.c), as plain C: both define
 * these with the same register-level signatures. */
typedef int32_t fEGLint;
void *b_eglGetDisplay(void *native);
unsigned b_eglInitialize(void *d, fEGLint *maj, fEGLint *min);
unsigned b_eglChooseConfig(void *d, const fEGLint *attrs, void **cfgs, fEGLint cap, fEGLint *num);
void *b_eglCreateWindowSurface(void *d, void *cfg, void *win, const fEGLint *attrs);
void *b_eglCreateContext(void *d, void *cfg, void *share, const fEGLint *attrs);
unsigned b_eglMakeCurrent(void *d, void *draw, void *read, void *ctx);
unsigned b_eglSwapInterval(void *d, fEGLint interval);
unsigned b_eglSwapBuffers(void *d, void *s);
unsigned b_eglDestroySurface(void *d, void *s);
unsigned b_eglDestroyContext(void *d, void *c);
unsigned b_eglTerminate(void *d);
fEGLint b_eglGetError(void);

#define EGL_NONE 0x3038
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_SURFACE_TYPE 0x3033
#define EGL_WINDOW_BIT 0x0004
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES_BIT 0x0001
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_OPENGL_ES_API 0x30A0

/* Android key codes the library acts on (Game::UpdateKeys, on their release) */
#define AK_BACK 4
#define AK_MENU 82

static void *g_dpy, *g_surf, *g_ctx;
static int g_engine_up;
static void *g_cls_renderer, *g_cls_game, *g_cls_media, *g_cls_view; /* every native is static */

/* For the watchdog: frames presented, and whether frames are expected. */
uint64_t dcr_boot_frames(void) { return dcr_gl_frames(); }

/* The runtime logs the translation of the paths this answers 1 for, and the
 * first opens (dcr_path.c, bionic_io.c): the game's own files, once asked for. */
int dcr_path_traced(const char *p) {
  if (!p)
    return 0;
  if (strstr(p, ".apk"))
    return 1;
  return dcr_config()->log_files && strstr(p, "gameloft");
}

/* --------------------------------------------- what the engine is doing */
/* Read from the engine's own objects, on its thread, between its frames. */
static void *(*g_game_instance)(void); /* Game::Instance() */
static uint8_t **g_keypad;             /* KeyPad::s_pInstance */
static float *g_step;                  /* GApplication::m_FPSTicksPerFrame */
static uint8_t *g_cutscene;            /* World::m_bIsInCutScene */

static void engine_syms(void) {
  g_game_instance = (void *(*)(void))sc_engine_sym("_ZN4Game8InstanceEv");
  g_keypad = (uint8_t **)sc_engine_sym("_ZN6KeyPad11s_pInstanceE");
  g_step = (float *)sc_engine_sym("_ZN12GApplication18m_FPSTicksPerFrameE");
  g_cutscene = (uint8_t *)sc_engine_sym("_ZN5World15m_bIsInCutSceneE");
  if (!g_game_instance || !g_keypad || !g_step)
    debugPrintf("[game] engine objects MISSING: game %p, keypad %p, clock %p\n", (void *)g_game_instance,
                (void *)g_keypad, (void *)g_step);
}

/* The top of the game's stack of states (StateMachine: the depth at +8, the
 * ids from +12, their top bit a flag) */
enum { ST_NONE = -1, ST_TRAILER = 0, ST_INTRO = 1, ST_LOAD_MENU = 4, ST_PLAY = 13, ST_LOAD = 14, ST_LOAD_NEXT = 15 };
static const char *const k_state[] = {
    "movie trailer", "game intro", "splash", "main menu", "loading the menu", "options", "confirm", "confirm restart",
    "dead", "?", "sound menu", "cheats", "in-game menu", "gameplay", "loading a level", "loading the next level",
    "satellite intro", "minigames menu", "laptop message", "lockpicking", "?", "IGP", "equipment", "help"};
#define NSTATES ((int)(sizeof k_state / sizeof k_state[0]))

static int game_state(void) {
  if (!g_engine_up || !g_game_instance)
    return ST_NONE;
  const uint8_t *g = g_game_instance();
  if (!g)
    return ST_NONE;
  int top;
  memcpy(&top, g + 8, 4);
  if (top < 0 || top > 15)
    return ST_NONE;
  uint32_t id;
  memcpy(&id, g + (size_t)(top + 3) * 4, 4);
  return (int)(id & 0x7fffffffu);
}

/* The HUD's buttons: KeyPad keeps an array of InterfButton* from +4, their
 * count at +0x90; a button has its id, its box on the screen, whether it is
 * shown and whether it is being removed. */
typedef struct { int id, shown, x0, y0, x1, y1; } HudBtn;
#define HUD_MAX 35

static int hud_buttons(HudBtn *out) {
  const uint8_t *kp = g_keypad && g_engine_up ? *g_keypad : NULL;
  if (!kp)
    return 0;
  int n, got = 0;
  memcpy(&n, kp + 0x90, 4);
  if (n < 0 || n > HUD_MAX)
    return 0;
  for (int i = 0; i < n; i++) {
    const uint8_t *b;
    memcpy(&b, kp + 4 + (size_t)i * 4, 4);
    if (!b || ((uintptr_t)b & 3) || b[5])
      continue;
    HudBtn *h = &out[got++];
    h->shown = b[0x58] != 0;
    memcpy(&h->id, b + 0x7c, 4);
    memcpy(&h->x0, b + 0x80, 4);
    memcpy(&h->y0, b + 0x84, 4);
    memcpy(&h->x1, b + 0x88, 4);
    memcpy(&h->y1, b + 0x8c, 4);
  }
  return got;
}

/* What the player can do right now: ActionManager (World + 4, the world is at
 * Game + 0x7c8) keeps a slot per kind of action, 0x30 bytes each from +0x378:
 * the action's id, its priority, its icon, the object it is about (+12) and
 * whether it is on (+16). Slot 1 is started by the HUD's button 1, slot 2 by
 * its button 2. */
typedef struct { int id, prio, icon; const uint8_t *obj; int on; } ActSlot;
#define ACT_SLOTS 6

static int act_slots(ActSlot *out) {
  const uint8_t *g = g_engine_up && g_game_instance ? g_game_instance() : NULL;
  const uint8_t *world = NULL, *am = NULL;
  if (g)
    memcpy(&world, g + 0x7c8, 4);
  if (world)
    memcpy(&am, world + 4, 4);
  if (!am)
    return 0;
  for (int i = 0; i < ACT_SLOTS; i++) {
    const uint8_t *a = am + 0x378 + (size_t)i * 0x30;
    memcpy(&out[i].id, a, 4);
    memcpy(&out[i].prio, a + 4, 4);
    memcpy(&out[i].icon, a + 8, 4);
    memcpy(&out[i].obj, a + 12, 4);
    out[i].on = a[16] != 0;
  }
  return 1;
}

static int act_obj_type(const ActSlot *a) {
  int t = 0;
  if (a->obj && !((uintptr_t)a->obj & 3))
    memcpy(&t, a->obj + 0xa4, 4);
  return t;
}

/* The hand (or arrow, ...) that floats over a thing in the level is no HUD
 * button: it is a CInteractionButton, an object of the level, so it moves on
 * the screen with the camera. The game presses it by a tap on the camera's
 * part of the screen: its update shoots a ray through the tapped place and, if
 * the ray meets the button's box, activates the thing it is about (vtable
 * +0x8c) and calls Open(). The pad does the same without the ray: this wraps
 * that update in the class's vtable, remembers which button that can be
 * pressed is nearest to the middle of the view, and presses it when asked. */
#define IB_OWNER 0xec     /* the InteractionArea */
#define IB_CENTRE 0xf4    /* the middle of its box */
#define IB_READY 0x114    /* the player is near enough */
#define IB_OPENED 0x115
#define IB_CHANGING 0x116 /* it is being switched on or off */
static void (*g_ib_update)(void *);
static void (*g_ib_open)(void *);
static uint8_t *(*g_get_camera)(void *), *(*g_get_player)(void *);
static uint8_t *g_ib_best, *g_ib_next; /* the last frame's, and this one's so far */
static float g_ib_next_dot;
static int g_ib_seen, g_ib_want; /* frames either stays good for */

static int ib_pressable(uint8_t *b, const uint8_t *cam) {
  if (!cam || !b[IB_READY] || b[IB_OPENED] || b[IB_CHANGING])
    return 0;
  int kind;
  memcpy(&kind, cam + 0x120, 4);
  if (kind != 3 && kind != 7) /* the cameras the game takes a tap from */
    return 0;
  const uint8_t *pl = g_get_player(b);
  if (!pl)
    return 0;
  uint32_t st;
  memcpy(&st, pl + ((int)(int8_t)pl[0xf0] + 0x3c) * 4 + 4, 4);
  st &= 0x7fffffffu;
  return st != 0x30 && st != 0x31; /* busy with one already */
}

static void ib_update(void *self) {
  uint8_t *b = self;
  g_ib_update(self);
  const uint8_t *cam = g_get_camera(self);
  if (!ib_pressable(b, cam)) {
    if (g_ib_best == b)
      g_ib_best = NULL;
    return;
  }
  if (g_ib_want && g_ib_best == b) {
    g_ib_want = 0, g_ib_best = NULL;
    uint8_t *owner;
    memcpy(&owner, b + IB_OWNER, 4);
    if (!owner)
      return;
    debugPrintf("[action] the floating button is pressed\n");
    void (*activate)(void *);
    const uint8_t *vt;
    memcpy(&vt, owner, 4);
    memcpy(&activate, vt + 0x8c, 4);
    activate(owner);
    g_ib_open(b);
    return;
  }
  float c[3], eye[3], front[3], d = 0, len = 0;
  memcpy(c, b + IB_CENTRE, 12);
  memcpy(eye, cam + 0x90, 12);
  memcpy(front, cam + 0x15c, 12);
  for (int i = 0; i < 3; i++) {
    const float v = c[i] - eye[i];
    d += v * front[i], len += v * v;
  }
  d = len > 0 ? d / sqrtf(len) : 1.0f;
  if (!g_ib_next || d > g_ib_next_dot)
    g_ib_next = b, g_ib_next_dot = d;
}

/* before each of the game's frames */
static void ib_frame(void) {
  if (g_ib_next) {
    if (g_ib_next != g_ib_best && !g_ib_seen)
      debugPrintf("[action] a floating button can be pressed\n");
    if (!g_ib_want) /* the one that was asked for stays */
      g_ib_best = g_ib_next;
    g_ib_seen = 3;
  } else if (g_ib_seen && !--g_ib_seen)
    g_ib_best = NULL;
  g_ib_next = NULL;
  if (g_ib_want && !--g_ib_want)
    debugPrintf("[action] the floating button went away\n");
}

/* Y: 1 when there is one to press */
static int ib_press(void) {
  if (!g_ib_update || !g_ib_best || !g_ib_seen)
    return 0;
  g_ib_want = 4;
  return 1;
}

static void ib_hook(void) {
  uint8_t *vt = (uint8_t *)sc_engine_sym("_ZTV18CInteractionButton");
  const uintptr_t up = sc_engine_sym("_ZN18CInteractionButton19Update_PreCollisionEv");
  g_ib_open = (void (*)(void *))sc_engine_sym("_ZN18CInteractionButton4OpenEv");
  g_get_camera = (uint8_t * (*)(void *)) sc_engine_sym("_ZN10GameObject9GetCameraEv");
  g_get_player = (uint8_t * (*)(void *)) sc_engine_sym("_ZN10GameObject9GetPlayerEv");
  uintptr_t was = 0;
  if (vt)
    memcpy(&was, vt + 8 + 0x28, 4);
  if (!up || (was & ~1u) != (up & ~1u) || !g_ib_open || !g_get_camera || !g_get_player) {
    debugPrintf("[action] the floating buttons are not where they were expected (%x, %x)\n", (unsigned)was, (unsigned)up);
    return;
  }
  g_ib_update = (void (*)(void *))was;
  const uintptr_t mine = (uintptr_t)ib_update;
  memcpy(vt + 8 + 0x28, &mine, 4);
}

/* The middle of a box, kept on the screen; 0 when it is off it */
static int box_centre(const HudBtn *b, int *x, int *y) {
  int x0 = b->x0 < 0 ? 0 : b->x0, y0 = b->y0 < 0 ? 0 : b->y0;
  int x1 = b->x1 > SC_GAME_W ? SC_GAME_W : b->x1, y1 = b->y1 > SC_GAME_H ? SC_GAME_H : b->y1;
  if (x1 <= x0 || y1 <= y0)
    return 0;
  *x = (x0 + x1) / 2, *y = (y0 + y1) / 2;
  return 1;
}

/* debug.log: the state and the HUD's buttons, when they change */
static void watch_engine(int state) {
  static int last_state = -2, told, last_cut = -1;
  const int cut = g_cutscene ? *g_cutscene : 0;
  if (state != last_state || cut != last_cut) {
    if (told < 400 || dcr_config()->log_input)
      told++, debugPrintf("[state] %d (%s)%s\n", state, state >= 0 && state < NSTATES ? k_state[state] : "none",
                          cut ? ", cutscene" : "");
    last_state = state, last_cut = cut;
  }
  static ActSlot acts_were[ACT_SLOTS];
  static int act_told;
  ActSlot acts[ACT_SLOTS];
  memset(acts, 0, sizeof acts);
  if (state == ST_PLAY && act_slots(acts) && memcmp(acts, acts_were, sizeof acts)) {
    int same = 1; /* the priority alone changes all the time */
    for (int i = 0; i < ACT_SLOTS; i++)
      same &= acts[i].id == acts_were[i].id && acts[i].icon == acts_were[i].icon && acts[i].obj == acts_were[i].obj &&
              acts[i].on == acts_were[i].on;
    memcpy(acts_were, acts, sizeof acts);
    if (!same && (act_told < 40 || dcr_config()->log_input)) {
      act_told++;
      char l[300];
      int k = snprintf(l, sizeof l, "[action] slots:");
      for (int i = 0; i < ACT_SLOTS && k < (int)sizeof l - 60; i++)
        if (acts[i].id || acts[i].obj)
          k += snprintf(l + k, sizeof l - (size_t)k, " %d=(id 0x%x icon 0x%x type 0x%x%s)", i, (unsigned)acts[i].id,
                        (unsigned)acts[i].icon, (unsigned)act_obj_type(&acts[i]), acts[i].on ? "" : " off");
      debugPrintf("%s\n", l);
    }
  }
  static HudBtn was[HUD_MAX];
  static int nwas, hud_told;
  HudBtn now[HUD_MAX];
  memset(now, 0, sizeof now);
  const int n = hud_buttons(now);
  if (n == nwas && !memcmp(now, was, sizeof(HudBtn) * (size_t)n))
    return;
  memcpy(was, now, sizeof was);
  nwas = n;
  if (hud_told >= 150 && !dcr_config()->log_input)
    return;
  hud_told++;
  char line[600];
  int k = snprintf(line, sizeof line, "[hud] %d button(s):", n);
  for (int i = 0; i < n && k < (int)sizeof line - 48; i++)
    k += snprintf(line + k, sizeof line - (size_t)k, " %d%s(%d,%d-%d,%d)", now[i].id, now[i].shown ? "" : "-", now[i].x0,
                  now[i].y0, now[i].x1, now[i].y1);
  debugPrintf("%s\n", line);
}

/* ----------------------------------------------------------- touch */
/* The game is played by touch (its HUD is a set of screen zones). Real
 * fingers and the pad's virtual ones share these slots, in the game's
 * 960 x 540; a finger's slot is its id for the library (it keeps 20). */
#define MAX_FINGERS 8
static struct {
  int on, virt;
  u32 id;
  int x, y;
} g_finger[MAX_FINGERS];
static int g_touch_ready;

static void touch_init(void) {
  hidInitializeTouchScreen();
  g_touch_ready = 1;
}

static void send_touch(int slot, int action, int x, int y) {
  if (dcr_config()->log_input && action != 2)
    debugPrintf("[input] touch %s %d,%d (slot %d)\n", action == 1 ? "down" : "up", x, y, slot);
  g_n.Touch(ENV, g_cls_view, action, x, y, slot);
}

/* a pad-made finger: a slot from the pool, held until it is let go */
static int vt_down(int x, int y) {
  for (int k = 0; k < MAX_FINGERS; k++)
    if (!g_finger[k].on) {
      g_finger[k].on = 1, g_finger[k].virt = 1, g_finger[k].id = 0xffff0000u + (u32)k;
      g_finger[k].x = x, g_finger[k].y = y;
      send_touch(k, 1, x, y);
      return k;
    }
  return -1;
}

static void vt_move(int slot, int x, int y) {
  if (slot < 0 || (g_finger[slot].x == x && g_finger[slot].y == y))
    return;
  g_finger[slot].x = x, g_finger[slot].y = y;
  send_touch(slot, 2, x, y);
}

static void vt_up(int slot) {
  if (slot < 0 || !g_finger[slot].on)
    return;
  send_touch(slot, 0, g_finger[slot].x, g_finger[slot].y);
  g_finger[slot].on = 0, g_finger[slot].virt = 0;
}

/* HidTouchScreenState -> nativeOnTouch per finger: the 1280x720 touch screen
 * mapped onto the game's display. The engine looks at the fingers once a
 * frame, so a finger that came and went between two frames is not seen by it
 * (as on a phone). */
static void touch_poll(void) {
  if (!g_touch_ready || !dcr_config()->touch)
    return;
  HidTouchScreenState st;
  memset(&st, 0, sizeof st);
  if (!hidGetTouchScreenStates(&st, 1))
    return;
  int seen[MAX_FINGERS] = {0};
  for (s32 i = 0; i < st.count; i++) {
    const int x = (int)((int64_t)st.touches[i].x * SC_GAME_W / 1280);
    const int y = (int)((int64_t)st.touches[i].y * SC_GAME_H / 720);
    int slot = -1, free_slot = -1;
    for (int k = 0; k < MAX_FINGERS; k++) {
      if (g_finger[k].on && !g_finger[k].virt && g_finger[k].id == st.touches[i].finger_id)
        slot = k;
      else if (!g_finger[k].on && free_slot < 0)
        free_slot = k;
    }
    if (slot < 0) {
      if (free_slot < 0)
        continue;
      slot = free_slot;
      g_finger[slot].on = 1, g_finger[slot].virt = 0, g_finger[slot].id = st.touches[i].finger_id;
      g_finger[slot].x = x, g_finger[slot].y = y;
      send_touch(slot, 1, x, y);
    } else if (g_finger[slot].x != x || g_finger[slot].y != y) {
      g_finger[slot].x = x, g_finger[slot].y = y;
      send_touch(slot, 2, x, y);
    }
    seen[slot] = 1;
  }
  for (int k = 0; k < MAX_FINGERS; k++)
    if (g_finger[k].on && !g_finger[k].virt && !seen[k]) {
      send_touch(k, 0, g_finger[k].x, g_finger[k].y);
      g_finger[k].on = 0;
    }
}

/* ----------------------------------------------------------- buttons.txt */
/* What the pad's buttons do in the gameplay: press one of the HUD's buttons
 * (by the engine's own number for it, wherever it is at that moment), touch a
 * place or drag from one place to another (960 x 540), or send an Android key.
 * <game folder>/buttons.txt can change each one. Written on the first start,
 * commented out.
 *
 * The HUD's buttons, from the library's code: 1 attack / fire (held: aim),
 * 2 the action the game offers (take, open, climb...), 4 pause (and skip in a
 * cutscene), 5 at the top left, 20 at the lower right. The weapon and gadget boxes at
 * the top right change with a sideways drag and act on a tap. */
enum { DO_NOTHING, DO_HUD, DO_PLACE, DO_KEY, DO_ICON }; /* DO_ICON: ib_press() */
typedef struct {
  int what;
  int n;              /* DO_HUD: the button's id; DO_KEY: the key code */
  int x, y, x2, y2;   /* DO_PLACE; x2 < 0: no drag */
} BtnDo;
#define HUD(id) {DO_HUD, id, 0, 0, -1, 0}
#define TAP(x, y) {DO_PLACE, 0, x, y, -1, 0}
#define DRAG(x, y, x2, y2) {DO_PLACE, 0, x, y, x2, y2}
#define ICON {DO_ICON, 0, 0, 0, -1, 0}
#define NOTHING {DO_NOTHING, 0, 0, 0, -1, 0}
static struct {
  const char *name;
  u64 button;
  BtnDo act;
  /* while it is held */
  int slot;     /* finger + 1, 0 = none */
  int step;     /* of a drag: DRAG_STEPS when it is there */
  int key;      /* the Android key that is down, 0: none */
  int waiting;  /* frames left to look for a HUD button that is not up yet */
} g_btn[] = {
    {"A", HidNpadButton_A, HUD(2)},
    {"B", HidNpadButton_B, HUD(20)},
    {"X", HidNpadButton_X, HUD(1)},
    {"Y", HidNpadButton_Y, ICON},
    {"L", HidNpadButton_L, TAP(819, 98)},
    {"R", HidNpadButton_R, TAP(844, 41)},
    {"ZL", HidNpadButton_ZL, HUD(20)},
    {"ZR", HidNpadButton_ZR, HUD(1)},
    {"UP", HidNpadButton_Up, DRAG(819, 98, 889, 98)},
    {"DOWN", HidNpadButton_Down, DRAG(819, 98, 749, 98)},
    {"LEFT", HidNpadButton_Left, DRAG(844, 41, 774, 41)},
    {"RIGHT", HidNpadButton_Right, DRAG(844, 41, 914, 41)},
    {"MINUS", HidNpadButton_Minus, HUD(4)},
    {"PLUS", HidNpadButton_Plus, NOTHING},
};
#define NBTN ((int)(sizeof g_btn / sizeof g_btn[0]))
#define DRAG_STEPS 4
#define BTN_WAIT 8 /* frames */

/* the movement stick (bottom left of the HUD): its centre and how far the
 * finger goes at full push (the game's stick ends at 65) */
static int g_joy_x = 180, g_joy_y = 380, g_joy_r = 68;

static const char k_buttons_help[] =
    "# splintercell_nx: what the controller's buttons do while you play. One line per\n"
    "# button, without the '#' in front:\n"
    "#   NAME button N      press the HUD's button number N, wherever it is: 1 attack /\n"
    "#                      fire, 2 the action the game offers, 4 and 5 pause, 20 aim\n"
    "#                      (also leaves what you are in)\n"
    "#   NAME icon          the hand or arrow that floats over a thing in the level\n"
    "#   NAME x y           touch that place of the 960 x 540 picture (0 0 top left)\n"
    "#   NAME x y x2 y2     drag a finger from x,y to x2,y2\n"
    "#   NAME key N         send the Android key code N (4 Back, 82 Menu)\n"
    "#   NAME off           nothing\n"
    "#   JOY x y r          the left stick: a finger on the movement stick at x,y,\n"
    "#                      pushed up to r pixels\n"
    "# NAME is A B X Y L R ZL ZR UP DOWN LEFT RIGHT MINUS PLUS. Read when the game\n"
    "# starts. In menus A taps with the cursor and B is Back. The defaults:\n"
    "#A button 2\n"
    "#B button 20\n"
    "#X button 1\n"
    "#Y icon\n"
    "#L 819 98\n"
    "#R 844 41\n"
    "#ZL button 20\n"
    "#ZR button 1\n"
    "#UP 819 98 889 98\n"
    "#DOWN 819 98 749 98\n"
    "#LEFT 844 41 774 41\n"
    "#RIGHT 844 41 914 41\n"
    "#MINUS button 4\n"
    "#JOY 180 380 68\n";

static void buttons_load(void) {
  char path[DCR_PATH_MAX];
  snprintf(path, sizeof path, "%s/buttons.txt", dcr_game_root());
  FILE *f = fopen(path, "r");
  if (!f) {
    f = fopen(path, "w");
    if (f) {
      fputs(k_buttons_help, f);
      fclose(f);
    }
    return;
  }
  char line[160];
  int n = 0;
  while (fgets(line, sizeof line, f)) {
    char name[16], word[16];
    int v[4];
    for (char *c = line; *c; c++)
      *c = (char)toupper((unsigned char)*c);
    if (sscanf(line, " %15s", name) != 1 || name[0] == '#')
      continue;
    BtnDo act = NOTHING;
    int got = sscanf(line, " %15s %d %d %d %d", name, &v[0], &v[1], &v[2], &v[3]) - 1;
    if (!strcmp(name, "JOY")) {
      if (got >= 2) {
        g_joy_x = v[0], g_joy_y = v[1];
        if (got >= 3 && v[2] > 0)
          g_joy_r = v[2];
        n++;
      }
      continue;
    }
    if (got >= 2) {
      act.what = DO_PLACE;
      act.x = v[0], act.y = v[1];
      if (got == 4)
        act.x2 = v[2], act.y2 = v[3];
    } else if (sscanf(line, " %15s %15s %d", name, word, &v[0]) == 3 && !strcmp(word, "BUTTON")) {
      act.what = DO_HUD, act.n = v[0];
    } else if (sscanf(line, " %15s %15s %d", name, word, &v[0]) == 3 && !strcmp(word, "KEY")) {
      act.what = DO_KEY, act.n = v[0];
    } else if (sscanf(line, " %15s %15s", name, word) == 2 && !strcmp(word, "ICON")) {
      act.what = DO_ICON;
    } else if (sscanf(line, " %15s %15s", name, word) != 2 || strcmp(word, "OFF")) {
      debugPrintf("[input] buttons.txt: not understood: %s", line);
      continue;
    }
    for (int i = 0; i < NBTN; i++)
      if (!strcmp(name, g_btn[i].name)) {
        g_btn[i].act = act;
        n++;
      }
  }
  fclose(f);
  debugPrintf("[input] buttons.txt: %d line(s) over the defaults\n", n);
}

/* SCHP.onKeyDown / onKeyUp: nativeOnKeyDown / Up(Android key code) */
static void key_event(int code, int down) {
  if (dcr_config()->log_input)
    debugPrintf("[input] key %d %s\n", code, down ? "down" : "up");
  if (down && g_n.KeyDown)
    g_n.KeyDown(ENV, g_cls_game, code);
  else if (!down && g_n.KeyUp)
    g_n.KeyUp(ENV, g_cls_game, code);
}

/* A finger on the HUD's button `id`: 1 when it is up and pressed. For the
 * action button (2), when it is not up, any other the game shows besides the
 * usual ones: a prompt it waits for. */
static int press_hud(int i, int id) {
  HudBtn b[HUD_MAX];
  const int n = hud_buttons(b);
  const HudBtn *hit = NULL;
  for (int k = 0; k < n; k++)
    if (b[k].id == id && b[k].shown)
      hit = &b[k];
  for (int k = 0; k < n && !hit && id == 2; k++)
    if (b[k].shown && b[k].id != 1 && b[k].id != 4 && b[k].id != 5 && b[k].id != 20)
      hit = &b[k];
  int x, y;
  if (!hit || !box_centre(hit, &x, &y))
    return 0;
  g_btn[i].slot = vt_down(x, y) + 1;
  g_btn[i].step = DRAG_STEPS;
  return 1;
}

static void btn_press(int i) {
  const BtnDo *d = &g_btn[i].act;
  g_btn[i].waiting = 0;
  switch (d->what) {
  case DO_HUD:
    if (press_hud(i, d->n))
      break;
    if (d->n == 4) { /* no pause button on the screen: the phone's Back key */
      g_btn[i].key = AK_BACK;
      key_event(AK_BACK, 1);
    } else {
      g_btn[i].waiting = BTN_WAIT;
    }
    break;
  case DO_PLACE:
    g_btn[i].slot = vt_down(d->x, d->y) + 1;
    g_btn[i].step = d->x2 >= 0 ? 0 : DRAG_STEPS;
    break;
  case DO_ICON:
    ib_press();
    break;
  case DO_KEY:
    g_btn[i].key = d->n;
    key_event(d->n, 1);
    break;
  default:
    break;
  }
}

/* once a frame while the button is down or its drag is not over */
static void btn_hold(int i, int down) {
  const BtnDo *d = &g_btn[i].act;
  if (g_btn[i].waiting && down) {
    if (press_hud(i, d->n))
      g_btn[i].waiting = 0;
    else
      g_btn[i].waiting--;
    return;
  }
  g_btn[i].waiting = 0;
  if (g_btn[i].key && !down) {
    key_event(g_btn[i].key, 0);
    g_btn[i].key = 0;
  }
  if (!g_btn[i].slot)
    return;
  if (g_btn[i].step < DRAG_STEPS) { /* a drag goes on to its end, held or not */
    const int s = ++g_btn[i].step;
    vt_move(g_btn[i].slot - 1, d->x + (d->x2 - d->x) * s / DRAG_STEPS, d->y + (d->y2 - d->y) * s / DRAG_STEPS);
  } else if (!down) {
    vt_up(g_btn[i].slot - 1);
    g_btn[i].slot = 0;
  }
}

/* ----------------------------------------------------------------- pad */
static PadState g_pads[RT_PAD_SLOTS]; /* players 1-8, then the attached Joy-Cons */
static int g_pad_ready, g_pad_present;
static float g_stick[2][2];
static u64 g_buttons;
static float g_ptr_x = SC_GAME_W / 2.0f, g_ptr_y = SC_GAME_H / 2.0f; /* the cursor, in the game's pixels */
static int g_ptr_slot = -1;
#define PTR_SPEED 640.0f /* game pixels a second at full stick */

/* While you play, the right stick is the camera (on a phone, a finger dragged
 * on an empty part of the screen turns it: a whole screen width is 100
 * degrees) and the left one moves; everywhere else (menus, minigames, the
 * map) both move the cursor. R3 brings the cursor up over the gameplay, for a
 * prompt that must be touched, and puts it away. */
static int g_state = ST_NONE;
static int g_cursor_play; /* R3: the cursor during gameplay */
static int g_joy_slot = -1, g_cam_slot = -1;
static float g_cam_x, g_cam_y;
#define CAM_X (SC_GAME_W * 0.52f) /* where its finger goes down: clear of the HUD */
#define CAM_Y (SC_GAME_H * 0.42f)
#define CAM_SPEED 650.0f          /* game pixels a second at full stick */
#define CAM_DEAD 0.15f            /* the stick's dead zone; the speed starts from 0 at its edge */
#define CAM_CURVE 1.8f            /* > 1: finer near the middle */
#define CAM_FIRING 0.55f          /* of that speed while the attack button is held */
#define CAM_FAR 6000.0f           /* the finger is put down again beyond this */

static int playing(void) { return g_state == ST_PLAY; }
static int cursor_on(void) { return !playing() || g_cursor_play; }

static int pointer_visible(void) {
  return cursor_on() && g_state != ST_NONE && g_state != ST_TRAILER && g_state != ST_INTRO && g_state != ST_LOAD_MENU &&
         g_state != ST_LOAD && g_state != ST_LOAD_NEXT;
}

static float stick_len(int s) { return sqrtf(g_stick[s][0] * g_stick[s][0] + g_stick[s][1] * g_stick[s][1]); }

static void pointer_move(float dt) {
  const int s = !playing() && stick_len(0) > stick_len(1) ? 0 : 1;
  const float len = stick_len(s);
  if (len <= 0.15f)
    return;
  /* finer near the middle */
  const float v = PTR_SPEED * dt * (len > 1.0f ? 1.0f : len);
  g_ptr_x += g_stick[s][0] * v;
  g_ptr_y -= g_stick[s][1] * v; /* the pad's y is up */
  g_ptr_x = g_ptr_x < 0 ? 0 : g_ptr_x > SC_GAME_W - 1 ? SC_GAME_W - 1 : g_ptr_x;
  g_ptr_y = g_ptr_y < 0 ? 0 : g_ptr_y > SC_GAME_H - 1 ? SC_GAME_H - 1 : g_ptr_y;
}

static void finger_off(int *slot) {
  if (*slot >= 0)
    vt_up(*slot);
  *slot = -1;
}

/* The camera's finger is lifted well away from where it was: the game takes a
 * finger that leaves within 20 pixels of its last place for a tap, and a tap
 * there presses whatever floats in the level under it. Lifting does not turn
 * the camera, only moving does. */
static void cam_off(void) {
  if (g_cam_slot >= 0) {
    g_finger[g_cam_slot].x += 200;
    g_finger[g_cam_slot].y += 200;
  }
  finger_off(&g_cam_slot);
}

/* is the HUD's attack / fire button held by a pad button? */
static int firing(void) {
  for (int i = 0; i < NBTN; i++)
    if (g_btn[i].slot && g_btn[i].act.what == DO_HUD && g_btn[i].act.n == 1)
      return 1;
  return 0;
}

/* debug.log, a few times: how far the engine turned for the pixels dragged */
static void cam_measure(float dx) {
  static float was, turned, dragged;
  static int have, told;
  const uint8_t *cam = g_ib_update && told < 5 ? g_get_camera(NULL) : NULL;
  if (!cam)
    return;
  float f[3];
  memcpy(f, cam + 0x15c, 12);
  const float yaw = atan2f(f[0], f[2]) * 57.29578f;
  if (have && dx != 0) {
    float d = fabsf(yaw - was);
    turned += d > 180 ? 360 - d : d;
    dragged += fabsf(dx);
    if (dragged > 4000) {
      told++;
      debugPrintf("[input] camera: %.0f pixels turned it %.0f degrees\n", dragged, turned);
      turned = dragged = 0;
    }
  }
  was = yaw, have = 1;
}

/* the camera's finger, dragged by the right stick. The engine turns by how far
 * it moved since the last frame, on or off the screen. */
static void camera_move(float dt) {
  const float len = stick_len(1);
  if (len <= CAM_DEAD) {
    cam_off();
    return;
  }
  if (g_cam_slot >= 0 && (fabsf(g_cam_x) > CAM_FAR || fabsf(g_cam_y) > CAM_FAR))
    cam_off(); /* down again next frame */
  else if (g_cam_slot < 0) {
    g_cam_x = CAM_X, g_cam_y = CAM_Y;
    g_cam_slot = vt_down((int)g_cam_x, (int)g_cam_y);
  } else {
    const float t = len >= 1.0f ? 1.0f : (len - CAM_DEAD) / (1.0f - CAM_DEAD);
    const float v = CAM_SPEED * dt * (float)dcr_config()->look_speed / 100.0f * powf(t, CAM_CURVE) *
                    (firing() ? CAM_FIRING : 1.0f) / len;
    cam_measure(g_stick[1][0] * v);
    g_cam_x += g_stick[1][0] * v;
    g_cam_y += g_stick[1][1] * v * (dcr_config()->invert_y ? 0.7f : -0.7f);
    vt_move(g_cam_slot, (int)g_cam_x, (int)g_cam_y);
  }
}

/* the left stick: a finger on the game's movement stick */
static void joystick_move(void) {
  const float len = stick_len(0);
  if (len <= 0.2f) {
    finger_off(&g_joy_slot);
    return;
  }
  const float r = (float)g_joy_r / (len > 1.0f ? len : 1.0f);
  const int x = g_joy_x + (int)(g_stick[0][0] * r), y = g_joy_y - (int)(g_stick[0][1] * r);
  if (g_joy_slot < 0)
    g_joy_slot = vt_down(g_joy_x, g_joy_y);
  else
    vt_move(g_joy_slot, x, y);
}

/* the cursor's finger: A or ZR held */
static void pointer_click(void) {
  const int click = cursor_on() && (g_buttons & (playing() ? HidNpadButton_A : HidNpadButton_A | HidNpadButton_ZR));
  if (!click)
    finger_off(&g_ptr_slot);
  else if (g_ptr_slot < 0)
    g_ptr_slot = vt_down((int)g_ptr_x, (int)g_ptr_y);
  else
    vt_move(g_ptr_slot, (int)g_ptr_x, (int)g_ptr_y);
}

static void release_pad_fingers(void) {
  for (int i = 0; i < NBTN; i++) {
    if (g_btn[i].slot)
      vt_up(g_btn[i].slot - 1);
    if (g_btn[i].key)
      key_event(g_btn[i].key, 0);
    g_btn[i].slot = g_btn[i].key = g_btn[i].waiting = 0;
  }
  finger_off(&g_joy_slot);
  cam_off();
  finger_off(&g_ptr_slot);
}

static void release_all_fingers(void) {
  release_pad_fingers();
  for (int k = 0; k < MAX_FINGERS; k++)
    if (g_finger[k].on)
      vt_up(k);
}

static void pad_poll(void) {
  if (!g_pad_ready)
    return;
  /* Every controller plays: their buttons together, each stick from the
   * controller pushing it furthest. The Joy-Cons are not always player 1
   * (another controller, or a remote tool's virtual one, may hold that slot). */
  u64 buttons = 0;
  float sticks[4] = {0, 0, 0, 0};
  g_pad_present = 0;
  for (int s = 0; s < RT_PAD_SLOTS; s++) {
    padUpdate(&g_pads[s]);
    if (!padIsConnected(&g_pads[s]))
      continue;
    g_pad_present = 1;
    float st[4] = {0, 0, 0, 0};
    buttons |= rt_pad_read(&g_pads[s], st);
    for (int k = 0; k < 4; k += 2)
      if (st[k] * st[k] + st[k + 1] * st[k + 1] > sticks[k] * sticks[k] + sticks[k + 1] * sticks[k + 1])
        sticks[k] = st[k], sticks[k + 1] = st[k + 1];
  }
  g_stick[0][0] = sticks[0], g_stick[0][1] = sticks[1];
  g_stick[1][0] = sticks[2], g_stick[1][1] = sticks[3];
  const u64 pressed = buttons & ~g_buttons;
  g_buttons = buttons;

  static u64 last;
  const u64 now = armGetSystemTick();
  float dt = last ? (float)armTicksToNs(now - last) / 1e9f : 0.0f;
  last = now;
  if (dt > 0.1f)
    dt = 0.1f;

  const int state = game_state();
  watch_engine(state);
  if (state != g_state) { /* another screen: nothing stays held into it */
    release_pad_fingers();
    g_cursor_play = 0;
    g_state = state;
    return;
  }
  if ((pressed & HidNpadButton_StickR) && playing()) {
    release_pad_fingers();
    g_cursor_play = !g_cursor_play;
  }

  for (int i = 0; i < NBTN; i++) {
    const int down = !!(buttons & g_btn[i].button), hit = !!(pressed & g_btn[i].button);
    if (g_btn[i].slot || g_btn[i].key || g_btn[i].waiting) {
      btn_hold(i, down);
    } else if (hit && playing()) {
      if (!(g_cursor_play && g_btn[i].button == HidNpadButton_A)) /* A taps with the cursor then */
        btn_press(i);
    } else if (hit && (g_btn[i].button & (HidNpadButton_B | HidNpadButton_Minus))) {
      g_btn[i].key = AK_BACK; /* menus: the phone's Back key */
      key_event(AK_BACK, 1);
    }
  }
  if (playing())
    joystick_move();
  if (cursor_on())
    pointer_move(dt);
  else
    camera_move(dt);
  pointer_click();
}

/* the cursor: an arrow over the engine's frame, drawn with OpenGL ES 1 calls
 * that leave the engine's state as they found it */
static struct {
  void (*GetIntegerv)(unsigned, int *);
  void (*GetFloatv)(unsigned, float *);
  unsigned char (*IsEnabled)(unsigned);
  void (*Enable)(unsigned);
  void (*Disable)(unsigned);
  void (*EnableClientState)(unsigned);
  void (*DisableClientState)(unsigned);
  void (*ClientActiveTexture)(unsigned);
  void (*MatrixMode)(unsigned);
  void (*PushMatrix)(void);
  void (*PopMatrix)(void);
  void (*LoadMatrixf)(const float *);
  void (*LoadIdentity)(void);
  void (*Color4f)(float, float, float, float);
  void (*BlendFunc)(unsigned, unsigned);
  void (*BindBuffer)(unsigned, unsigned);
  void (*VertexPointer)(int, unsigned, int, const void *);
  void (*DrawArrays)(unsigned, int, int);
  void (*Viewport)(int, int, int, int);
  int ok;
} g_gl;

static void pointer_gl_init(void) {
  if (g_gl.ok)
    return;
#define L(n) g_gl.n = (void *)dcr_gl_lookup("gl" #n)
  L(GetIntegerv); L(GetFloatv); L(IsEnabled); L(Enable); L(Disable); L(EnableClientState);
  L(DisableClientState); L(ClientActiveTexture); L(MatrixMode); L(PushMatrix); L(PopMatrix);
  L(LoadMatrixf); L(LoadIdentity); L(Color4f); L(BlendFunc); L(BindBuffer); L(VertexPointer); L(DrawArrays);
#undef L
  g_gl.Viewport = (void *)dcr_gl_lookup("glViewport");
  const int have = g_gl.GetIntegerv && g_gl.GetFloatv && g_gl.IsEnabled && g_gl.Enable && g_gl.Disable &&
            g_gl.EnableClientState && g_gl.DisableClientState && g_gl.ClientActiveTexture && g_gl.MatrixMode &&
            g_gl.PushMatrix && g_gl.PopMatrix && g_gl.LoadMatrixf && g_gl.LoadIdentity && g_gl.Color4f &&
            g_gl.BlendFunc && g_gl.BindBuffer && g_gl.VertexPointer && g_gl.DrawArrays && g_gl.Viewport;
  g_gl.ok = have ? 1 : -1;
  if (!have)
    debugPrintf("[game] the pointer cursor cannot be drawn: a GL function is missing\n");
}

static void pointer_draw(void) {
  if (!g_pad_present || !pointer_visible())
    return;
  pointer_gl_init();
  if (g_gl.ok != 1)
    return;
  static const unsigned caps[] = {0x0DE1 /*TEXTURE_2D*/, 0x0B71 /*DEPTH_TEST*/, 0x0B90 /*STENCIL_TEST*/,
                                  0x0B44 /*CULL_FACE*/,  0x0BE2 /*BLEND*/,      0x0C11 /*SCISSOR_TEST*/,
                                  0x0B50 /*LIGHTING*/,   0x0B60 /*FOG*/,        0x0BC0 /*ALPHA_TEST*/};
  static const unsigned arrays[] = {0x8074 /*VERTEX*/, 0x8075 /*NORMAL*/, 0x8076 /*COLOR*/, 0x8078 /*TEXCOORD*/};
  unsigned char cap_on[sizeof caps / sizeof caps[0]], arr_on[sizeof arrays / sizeof arrays[0]];
  int matrix_mode = 0, client_tex = 0x84C0, blend_src = 1, blend_dst = 0, array_buf = 0, vp[4] = {0, 0, 0, 0};
  float color[4] = {1, 1, 1, 1};
  g_gl.GetIntegerv(0x0BA0 /*MATRIX_MODE*/, &matrix_mode);
  g_gl.GetIntegerv(0x84E1 /*CLIENT_ACTIVE_TEXTURE*/, &client_tex);
  g_gl.GetIntegerv(0x0BE1 /*BLEND_SRC*/, &blend_src);
  g_gl.GetIntegerv(0x0BE0 /*BLEND_DST*/, &blend_dst);
  g_gl.GetIntegerv(0x8894 /*ARRAY_BUFFER_BINDING*/, &array_buf);
  g_gl.GetIntegerv(0x0BA2 /*VIEWPORT*/, vp);
  g_gl.GetFloatv(0x0B00 /*CURRENT_COLOR*/, color);
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    cap_on[i] = g_gl.IsEnabled(caps[i]);
  g_gl.ClientActiveTexture(0x84C0);
  for (unsigned i = 0; i < sizeof arrays / sizeof arrays[0]; i++)
    arr_on[i] = g_gl.IsEnabled(arrays[i]);

  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    g_gl.Disable(caps[i]);
  g_gl.Viewport(0, 0, SC_GAME_W, SC_GAME_H); /* scaled as the engine's own (sc_gl.c) */
  g_gl.Enable(0x0BE2 /*BLEND*/);
  g_gl.BlendFunc(0x0302 /*SRC_ALPHA*/, 0x0303 /*ONE_MINUS_SRC_ALPHA*/);
  g_gl.DisableClientState(0x8075);
  g_gl.DisableClientState(0x8076);
  g_gl.DisableClientState(0x8078);
  g_gl.EnableClientState(0x8074);
  g_gl.BindBuffer(0x8892 /*ARRAY_BUFFER*/, 0);
  const float W = (float)SC_GAME_W, H = (float)SC_GAME_H;
  const float proj[16] = {2.0f / W, 0, 0, 0, 0, -2.0f / H, 0, 0, 0, 0, -1, 0, -1, 1, 0, 1};
  g_gl.MatrixMode(0x1701 /*PROJECTION*/);
  g_gl.PushMatrix();
  g_gl.LoadMatrixf(proj);
  g_gl.MatrixMode(0x1700 /*MODELVIEW*/);
  g_gl.PushMatrix();
  g_gl.LoadIdentity();
  const float s = H / 720.0f * 1.3f * (g_ptr_slot >= 0 ? 0.85f : 1.0f);
  const float x = g_ptr_x, y = g_ptr_y;
  const float fade = 1.0f;
  const float out[6] = {x, y, x, y + 32 * s, x + 22 * s, y + 23 * s};
  const float in[6] = {x + 2.5f * s, y + 6.5f * s, x + 2.5f * s, y + 25 * s, x + 17 * s, y + 21 * s};
  g_gl.Color4f(0.0f, 0.0f, 0.0f, 0.9f * fade);
  g_gl.VertexPointer(2, 0x1406 /*FLOAT*/, 0, out);
  g_gl.DrawArrays(0x0004 /*TRIANGLES*/, 0, 3);
  g_gl.Color4f(1.0f, 1.0f, 1.0f, 0.95f * fade);
  g_gl.VertexPointer(2, 0x1406, 0, in);
  g_gl.DrawArrays(0x0004, 0, 3);

  g_gl.PopMatrix();
  g_gl.MatrixMode(0x1701);
  g_gl.PopMatrix();
  g_gl.MatrixMode((unsigned)matrix_mode);
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    cap_on[i] ? g_gl.Enable(caps[i]) : g_gl.Disable(caps[i]);
  for (unsigned i = 0; i < sizeof arrays / sizeof arrays[0]; i++)
    arr_on[i] ? g_gl.EnableClientState(arrays[i]) : g_gl.DisableClientState(arrays[i]);
  g_gl.ClientActiveTexture((unsigned)client_tex);
  g_gl.BlendFunc((unsigned)blend_src, (unsigned)blend_dst);
  g_gl.BindBuffer(0x8892, (unsigned)array_buf);
  g_gl.Color4f(color[0], color[1], color[2], color[3]);
  /* the viewport as it was */
  if (vp[2] > 0 && vp[3] > 0)
    g_gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
}

/* --------------------------------------------------------- lifecycle */
/* The runtime's applet lifecycle (rt_applet.c) calls these from the frame
 * loop's rt_applet_poll(): what the activity's onWindowFocusChanged did. */
void port_focus_lost(void) {
  sc_audio_hold(1); /* a movie's sound too */
  if (!g_engine_up)
    return;
  if (g_n.ViewPause)
    g_n.ViewPause(ENV, g_cls_view);
  release_all_fingers();
}

void port_focus_gained(void) {
  sc_audio_hold(0);
  if (g_engine_up && g_n.ViewResume)
    g_n.ViewResume(ENV, g_cls_view);
}

/* HOME and sleep freeze the whole process; the runtime's clocks find each
 * freeze: what Android does around it, the focus lost then back. */
void port_process_frozen(unsigned count) {
  debugPrintf("[game] the process was held (HOME menu or sleep; freeze %u)\n", count);
  port_focus_lost();
  port_focus_gained();
}

/* ---------------------------------------------------------------- EGL */
static int choose_config(void *dpy, void **cfg) {
  /* the best first: RGB8 with 24-bit depth and stencil, then less */
  static const struct { int depth, stencil; } tries[] = {{24, 8}, {16, 8}, {24, 0}, {16, 0}, {0, 0}};
  for (unsigned t = 0; t < sizeof tries / sizeof tries[0]; t++) {
    const fEGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                             EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, tries[t].depth,
                             EGL_STENCIL_SIZE, tries[t].stencil, EGL_NONE};
    fEGLint n = 0;
    if (b_eglChooseConfig(dpy, attrs, cfg, 1, &n) && n >= 1) {
      debugPrintf("[game] EGL config: RGB8, depth %d, stencil %d\n", tries[t].depth, tries[t].stencil);
      return 0;
    }
  }
  return -1;
}

/* The game draws with fixed-function OpenGL ES 1 (Irrlicht's OpenGL ES 1 driver):
 * an ES 1 context. */
static void egl_up(void) {
  int w = 0, h = 0;
  dcr_window_size(&w, &h); /* [display] resolution */
  sc_gl_set_window(w, h);
  g_dpy = b_eglGetDisplay(NULL);
  fEGLint maj = 0, min = 0;
  if (!g_dpy || !b_eglInitialize(g_dpy, &maj, &min))
    fatal_error("The graphics driver did not start (eglInitialize 0x%x).", (unsigned)b_eglGetError());
  unsigned (*bind_api)(unsigned) = (unsigned (*)(unsigned))dcr_gl_lookup("eglBindAPI");
  if (bind_api)
    bind_api(EGL_OPENGL_ES_API);
  void *cfg = NULL;
  if (choose_config(g_dpy, &cfg))
    fatal_error("No OpenGL ES 1 window configuration (0x%x).", (unsigned)b_eglGetError());
  const fEGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 1, EGL_NONE};
  g_ctx = b_eglCreateContext(g_dpy, cfg, NULL, ctx_attrs);
  g_surf = b_eglCreateWindowSurface(g_dpy, cfg, nwindowGetDefault(), NULL);
  if (!g_surf || !g_ctx || !b_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx))
    fatal_error("Could not create the OpenGL ES 1 context (surface %p, context %p, 0x%x).", g_surf, g_ctx,
                (unsigned)b_eglGetError());
  b_eglSwapInterval(g_dpy, 1);
  debugPrintf("[game] EGL %d.%d: OpenGL ES 1 on the window, %dx%d (the game: %dx%d)\n", (int)maj, (int)min, w, h, SC_GAME_W,
              SC_GAME_H);
}

static void egl_down(void) {
  if (!g_dpy)
    return;
  b_eglMakeCurrent(g_dpy, NULL, NULL, NULL);
  if (g_ctx)
    b_eglDestroyContext(g_dpy, g_ctx);
  if (g_surf)
    b_eglDestroySurface(g_dpy, g_surf);
  b_eglTerminate(g_dpy);
  g_dpy = g_surf = g_ctx = NULL;
}

/* ---------------------------------------------------------------- report */
static void report(void) {
  static u64 last_tick;
  static unsigned long last_frames;
  const u64 tick = armGetSystemTick();
  const unsigned long frames = (unsigned long)dcr_gl_frames();
  const double fps = last_tick ? (double)(frames - last_frames) * 1e9 / (double)armTicksToNs(tick - last_tick) : 0.0;
  last_tick = tick;
  last_frames = frames;
  char rate[24] = "";
  if (fps > 0.0)
    snprintf(rate, sizeof rate, " (%.1f fps)", fps);
  debugPrintf("[game] %lu frames%s, %d Java objects\n", frames, rate, jni_live_objects());
  dcr_boost_report();
  sc_gl_report();
  sc_gltrace_report();
}

/* ------------------------------------------------------------ frame pace */
/* The engine does not measure time: every nativeRender moves the game by a
 * fixed step, GApplication::m_FPSTicksPerFrame (1/16 s; 1/20 s in cutscenes),
 * and GameRenderer.onDrawFrame sleeps so that a frame takes 56 ms. Here the
 * frames come at 30 or 60 a second and the step is written before each: the
 * time that really passed, counted in screen refreshes (the swap waits for
 * them, so that is what a frame lasts; what is left over goes to the next
 * one). A long frame (loading) counts as 1/15 s at most, as the engine never
 * saw a longer one. [game] frame_rate = original leaves its clock alone and
 * keeps the 56 ms. */
#define REFRESH_NS 16666667ll
#define MAX_REFRESHES 4

static int swap_interval(void) { return dcr_config()->frame_rate == SC_RATE_30 ? 2 : 1; }

static void frame_clock(void) {
  static s64 last, owed;
  s64 now = (s64)armTicksToNs(armGetSystemTick());
  if (dcr_config()->frame_rate == SC_RATE_ORIGINAL) {
    if (last && now - last < 56000000ll) {
      svcSleepThread(56000000ll - (now - last));
      now = (s64)armTicksToNs(armGetSystemTick());
    }
    last = now;
    return;
  }
  owed += last ? now - last : REFRESH_NS;
  last = now;
  s64 n = (owed + REFRESH_NS / 2) / REFRESH_NS;
  if (n > MAX_REFRESHES)
    n = MAX_REFRESHES, owed = 0;
  else {
    if (n < 1)
      n = 1;
    owed -= n * REFRESH_NS;
    if (owed < -REFRESH_NS)
      owed = -REFRESH_NS;
  }
  if (g_step)
    *g_step = (float)n / 60.0f;
}

/* ------------------------------------------------------------ the movies */
/* Played by sc_video.c on this thread, nothing of the engine running in
 * between (on Android an activity plays it over the paused game). A button
 * or a new touch skips it; the HOME menu holds it where it is. */
static void play_movie(void) {
  if (!sc_video_pending())
    return;
  const int engine = g_engine_up;
  if (engine) {
    if (g_n.ViewPause)
      g_n.ViewPause(ENV, g_cls_view);
    release_all_fingers();
  }
  b_eglSwapInterval(g_dpy, 1);
  sc_gl_raw(1); /* a movie is drawn in the window's own pixels */
  if (sc_video_begin()) {
    s32 touching = 0;
    HidTouchScreenState st;
    memset(&st, 0, sizeof st);
    if (hidGetTouchScreenStates(&st, 1))
      touching = st.count;
    while (sc_video_active() && !sc_quit_requested() && !rt_exit_requested() && appletMainLoop()) {
      rt_applet_poll();
      if (!rt_focused()) {
        /* HOME / sleep: the movie holds (its clock leaves this time out) */
        svcSleepThread(20000000ll);
        continue;
      } else {
        u64 down = 0;
        for (int s = 0; s < RT_PAD_SLOTS; s++) {
          padUpdate(&g_pads[s]);
          down |= padGetButtonsDown(&g_pads[s]);
        }
        if (down)
          sc_video_skip();
        memset(&st, 0, sizeof st);
        if (hidGetTouchScreenStates(&st, 1)) {
          if (st.count > touching)
            sc_video_skip();
          touching = st.count;
        }
      }
      sc_video_draw();
      b_eglSwapBuffers(g_dpy, g_surf);
    }
    sc_video_end();
    debugPrintf("[game] movie over, the game goes on\n");
    log_flush_ring();
  }
  sc_gl_raw(0);
  b_eglSwapInterval(g_dpy, swap_interval());
  sc_java_movie_over();
  /* the buttons that skipped it are not the game's */
  for (int s = 0; s < RT_PAD_SLOTS; s++)
    padUpdate(&g_pads[s]);
  g_buttons = ~0ull;
  if (engine && g_n.ViewResume)
    g_n.ViewResume(ENV, g_cls_view);
}

/* ----------------------------------------------------------------- run */
int sc_game_run(void) {
  egl_up();

  /* a pad, handheld Joy-Cons included, and the touch screen */
  rt_pad_setup(8, 1);
  for (int s = 0; s < RT_PAD_SLOTS; s++)
    rt_pad_slot(&g_pads[s], s);
  g_pad_ready = 1;
  touch_init();
  buttons_load();
  engine_syms();
  ib_hook();

  {
    char real[DCR_PATH_MAX], probe[DCR_PATH_MAX + 32];
    snprintf(probe, sizeof probe, "%s/data/entities.pack", dcr_translate_path(SC_DATA_DIR, real, sizeof real));
    struct stat sb;
    if (stat(probe, &sb) != 0)
      debugPrintf("[game] WARNING: no game data at %s -- copy the \"gameloft\" folder to %s\n", real, dcr_game_root());
    else
      debugPrintf("[game] game data: %s\n", real);
  }

  sc_audio_init();

  /* the classes the natives belong to: the static natives get them as "this",
   * the instance ones one object of their class */
  g_cls_renderer = jni_class(SC_CLS_RENDERER)->obj;
  g_cls_game = jni_class(SC_CLS_GAME)->obj;
  g_cls_media = jni_class(SC_CLS_MEDIA)->obj;
  g_cls_view = jni_class(SC_CLS_VIEW)->obj;

  /* ---- SCHP.onCreate ---- */
  if (g_n.GameInfo)
    g_n.GameInfo(ENV, g_cls_game, jni_str("US"), jni_str("000000000000000"), jni_str("motorola_MB860"), jni_str("2.3.4"));
  /* ---- GameRenderer.onSurfaceCreated ---- */
  debugPrintf("[game] GameRenderer.nativeInit(%d, %d, %d, language %d)\n", SC_PHONE_ATRIX, SC_GAME_W, SC_GAME_H,
              sc_language());
  g_n.RendererInit(ENV, g_cls_renderer, SC_PHONE_ATRIX, SC_GAME_W, SC_GAME_H, sc_language());
  /* GLMediaPlayer.init(): nativeInit(0), then the sound counts */
  g_n.MediaInit(ENV, g_cls_media, 0);
  debugPrintf("[game] GLMediaPlayer: %d sounds, %d of the same instance\n",
              g_n.MediaTotalSounds ? (int)g_n.MediaTotalSounds(ENV, g_cls_media) : 0,
              g_n.MediaTotalSame ? (int)g_n.MediaTotalSame(ENV, g_cls_media) : 0);
  g_n.GameInit(ENV, g_cls_game);
  /* ---- GameRenderer.onSurfaceChanged ---- */
  if (g_n.RendererResize)
    g_n.RendererResize(ENV, g_cls_renderer, SC_GAME_W, SC_GAME_H);
  /* ---- the view's onResume ---- */
  if (g_n.ViewResume)
    g_n.ViewResume(ENV, g_cls_view);
  g_engine_up = 1;
  debugPrintf("[game] the engine is up\n");
  b_eglSwapInterval(g_dpy, swap_interval());
  log_flush_ring();

  dcr_watchdog_start();

  u64 last_report = armGetSystemTick();
  int first = 1;
  unsigned long quiet_at = 0;
  while (!sc_quit_requested() && !rt_exit_requested() && appletMainLoop()) {
    rt_applet_poll(); /* focus, freezes: port_focus_lost/gained, port_process_frozen */
    if (!rt_focused()) {
      svcSleepThread(50000000ll);
      continue;
    }
    play_movie(); /* GLMediaPlayer.loadMovie, if the last frame asked for one */
    frame_clock();
    pad_poll();
    touch_poll();
    ib_frame();
    g_n.RendererRender(ENV, g_cls_renderer); /* onDrawFrame */
    pointer_draw();
    b_eglSwapBuffers(g_dpy, g_surf);

    const unsigned long frames = (unsigned long)dcr_gl_frames();
    if (first) {
      first = 0;
      dcr_boost_launch_end();
      debugPrintf("[game] first frame presented\n");
      quiet_at = frames + 180;
    }
    /* From ~3 s after the first picture the log goes to a RAM ring (util.c),
     * written out every 10 s and by the watchdog. */
    if (quiet_at && frames >= quiet_at) {
      quiet_at = 0;
      log_set_quiet(1);
    }
    const u64 now = armGetSystemTick();
    if (armTicksToNs(now - last_report) >= 10000000000ull) {
      last_report = now;
      report();
      log_flush_ring();
    }
  }

  /* ---- onPause, onDestroy ---- */
  debugPrintf("[game] leaving (%s)\n", sc_quit_requested() ? "the game quit" : "closed from the system");
  log_set_quiet(0);
  rt_applet_stop();
  if (g_n.RendererDone)
    g_n.RendererDone(ENV, g_cls_renderer);
  sc_audio_shutdown();
  egl_down();
  debugPrintf("[game] closed\n");
  log_flush_ring();
  return 0;
}

/* SCHP.Exit() (sc_java.c): System.exit, from inside nativeRender. The
 * engine is not asked to finish (it is mid-frame); the port's own parts are. */
void sc_game_quit_now(void) {
  debugPrintf("[game] leaving (the game quit)\n");
  log_set_quiet(0);
  rt_applet_stop();
  sc_audio_shutdown();
  egl_down();
  debugPrintf("[game] closed\n");
  log_flush_ring();
  exit(0);
}
