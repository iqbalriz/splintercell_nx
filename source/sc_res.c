/* sc_res.c -- where a movie is. The game's data is loose files and .pack
 * archives the engine reads itself; its two movies are files in data/intro/,
 * played from there as MyVideoView does on Android. MIT.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <switch.h>

#include "sc.h"
#include "config.h"
#include "dcr_path.h"
#include "util.h"

/* A full path, which the library gives without its first slash
 * ("sdcard/gameloft/games/SCHP/data/intro/logo.mp4"), or one relative to the
 * data folder. */
int sc_movie_file(const char *name, char *out, size_t cap) {
  const char *dir = SC_DATA_DIR + 1;
  const size_t root = strlen(dir);
  while (name[0] == '/')
    name++;
  if (!strncasecmp(name, dir, root) && name[root] == '/')
    name += root + 1;
  while (name[0] == '/' || (name[0] == '.' && name[1] == '/'))
    name++;
  char want[DCR_PATH_MAX], real[DCR_PATH_MAX];
  snprintf(want, sizeof want, "%s/%s", SC_DATA_DIR, name);
  struct stat sb;
  if (stat(dcr_translate_path(want, real, sizeof real), &sb) != 0 || sb.st_size <= 0)
    return -1;
  snprintf(out, cap, "%s", real);
  return 0;
}
