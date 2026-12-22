/* sc_loader.c -- loading Splinter Cell Conviction's one module,
 * libschp.so.
 *
 * The APK's lib/armeabi holds the game as one library (Irrlicht and Gameloft's
 * own engine: soft-float, OpenGL ES 1). Its imports (214: libc, libm and gl*)
 * are all served by the shims; it starts no thread. (The other library in the
 * APK, libStormGLOFT.so, is a repacker's hook on this one: not loaded.)
 *
 * Its natives are exported by name (Java_com_gameloft_..._GameRenderer_
 * nativeInit and so on) and are looked up once into g_n. MIT. */
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "sc.h"
#include "codespace.h"
#include "config.h"
#include "dcr_path.h"
#include "error.h"
#include "imports.h"
#include "so_util.h"
#include "util.h"

static so_module g_mod;
HxNatives g_n;

#define P "Java_com_gameloft_android_GAND_GloftSCHP_ML_"

static const struct {
  const char *sym;
  size_t off;
  int required;
} k_natives[] = {
#define NAT(s, f, req) {P s, offsetof(HxNatives, f), req}
    NAT("GameRenderer_nativeInit", RendererInit, 1),
    NAT("GameRenderer_nativeResize", RendererResize, 0),
    NAT("GameRenderer_nativeRender", RendererRender, 1),
    NAT("GameRenderer_nativeDone", RendererDone, 0),
    NAT("GameGLSurfaceView_nativeOnTouch", Touch, 1),
    NAT("GameGLSurfaceView_nativePause", ViewPause, 0),
    NAT("GameGLSurfaceView_nativeResume", ViewResume, 0),
    NAT("SCHP_nativeInit", GameInit, 1),
    NAT("SCHP_nativeGetInfo", GameInfo, 0),
    NAT("SCHP_nativeOnKeyDown", KeyDown, 0),
    NAT("SCHP_nativeOnKeyUp", KeyUp, 0),
    NAT("GLMediaPlayer_nativeInit", MediaInit, 1),
    NAT("GLMediaPlayer_nativeGetTotalSounds", MediaTotalSounds, 0),
    NAT("GLMediaPlayer_nativeGetTotalSoundsOfSameInstance", MediaTotalSame, 0),
#undef NAT
};

static int bind_natives(void) {
  int missing = 0;
  for (unsigned i = 0; i < sizeof k_natives / sizeof k_natives[0]; i++) {
    uintptr_t a = so_try_find_addr_rx(&g_mod, k_natives[i].sym);
    memcpy((uint8_t *)&g_n + k_natives[i].off, &a, sizeof a); /* a function pointer's slot */
    if (!a) {
      debugPrintf("[boot] %s native %s%s\n", k_natives[i].required ? "MISSING" : "no", k_natives[i].sym,
                  k_natives[i].required ? "" : " (optional)");
      missing += k_natives[i].required;
    }
  }
  return missing;
}

uintptr_t sc_engine_sym(const char *name) { return so_try_find_addr_rx(&g_mod, name); }

int sc_load_engine(void) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s", dcr_game_root(), SC_LIB);
  int rc = so_load(&g_mod, path, NULL, PORT_SO_REGION_BYTES);
  if (rc < 0) {
    const char *why = rc == -1 ? "cannot open it, or it is not a 32-bit ARM ELF"
                    : rc == -2 ? "out of memory"
                    : rc == -3 ? "larger than PORT_SO_REGION_BYTES"
                    : rc == -4 ? "too many program headers" : "?";
    debugPrintf("[boot] so_load(%s) failed rc=%d: %s\n", path, rc, why);
    return -1;
  }
  so_relocate(&g_mod);
  const int missing = so_resolve(&g_mod, dcr_imports, dcr_imports_count, 1);
  debugPrintf("[boot] %s %u KB  staged %p -> %p  (%d unresolved imports)\n", g_mod.base_name,
              (unsigned)(g_mod.load_size >> 10), g_mod.load_base, g_mod.load_virtbase, missing);
  so_fix_kuser_helpers(&g_mod);
  so_finalize(&g_mod);
  so_flush_caches(&g_mod);
  if (bind_natives()) {
    debugPrintf("[boot] %s is not the Splinter Cell Conviction library this port knows\n", SC_LIB);
    return -2;
  }
  debugPrintf("[boot] engine: Splinter Cell Conviction, mapped at %p\n", g_mod.load_virtbase);
  return 0;
}

/* Android runs a library's constructors inside System.loadLibrary. */
void sc_run_constructors(void) {
  so_execute_init_array(&g_mod);
  /* and then its JNI_OnLoad, where the library keeps the VM */
  jint (*onload)(void *, void *) = (jint (*)(void *, void *))sc_engine_sym("JNI_OnLoad");
  if (onload)
    debugPrintf("[boot] JNI_OnLoad: 0x%x\n", (unsigned)onload(g_jni_vm, NULL));
  debugPrintf("[boot] %s constructors done\n", SC_LIB);
}
