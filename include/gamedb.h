#ifndef GAMEDB_H
#define GAMEDB_H
/* Look up a real game title from a disc serial, using niemasd/GameDB release JSON
 * (serial -> title). Cached under APP_DIR. Network is used only on first lookup per system. */
#include "disc.h"   /* DISC_* types */

/* Fills out with the title for id (e.g. "SLES-54466"); returns 1 on success, 0 if not found/offline.
 * type is a DISC_* value. Only PS2 (and PS3 by serial) are covered; others return 0. */
int gamedb_title(int type, const char *id, char *out, int n);

#endif
