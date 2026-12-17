#ifndef INK_H
#define INK_H
/* Which palette colour each kind of thing is drawn in. The colours themselves are in firmware/colors.h. */
#include "colors.h"      /* before types.h: it brings in stdint */
#include "types.h"

/* Colour of an entity / map block type (the E_* values of types.h) */
static inline uint8_t type_colour(EType t) {
  switch (t) {
    case E_WALL:        return COL_WALL;
    case E_DOOR:        return COL_DOOR;
    case E_LOCKEDDOOR:  return COL_LOCKEDDOOR;
    case E_EXIT:        return COL_EXIT;
    case E_ENEMY:       return COL_ENEMY;
    case E_FIREBALL:    return COL_FIREBALL;
    case E_MEDIKIT:     return COL_MEDIKIT;
    case E_KEY:         return COL_KEY;
    default:            return COL_WHITE;
  }
}

#endif
