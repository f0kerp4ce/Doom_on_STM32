#ifndef COLORS_H
#define COLORS_H
/* The 16 colours of the 4 bit framebuffer.
 *
 * ONE place to change them: edit PALETTE_LIST below. The firmware sends the palette to the viewer
 * (every second or so), so the viewer needs no change when you pick other colours.
 * The order of the lines is the colour index (0..15) that sits in the framebuffer. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* How the colours were chosen: 2778 frames of the real Doom engine (17 maps) were clustered in CIELab (colour_analysis/).
 *   [data] = one of the 16 most common colours of those frames (walls, floors, ceilings, dark reds ...)
 *   [hand] = picked by hand because the pixels are too few to show up in a pixel count: fireball, medikit, key, and the interface colours */
/*          name        R    G    B                                       used for */
#define PALETTE_LIST(X) \
    X(BLACK,       18,  15,  13)   /* [data] #120F0D  background, "off" pixels, sprite outlines (Doom's darkest colour) */ \
    X(WHITE,      238, 237, 235)   /* [data] #EEEDEB  default ink */ \
    X(WALL,       135,  87,  51)   /* [data] #875733  E_WALL: the brick brown; Doom's walls come out dark, so the brighter brown */ \
    X(DOOR,        78,  57,  35)   /* [data] #4E3923  E_DOOR (not drawn by this port yet) */ \
    X(LOCKEDDOOR, 116,  16,  13)   /* [data] #74100D  E_LOCKEDDOOR (not drawn yet) */ \
    X(EXIT,        97,  97,  96)   /* [data] #616160  E_EXIT (not drawn yet) */ \
    X(ENEMY,      169,  10,   7)   /* [data] #A90A07  E_ENEMY: the red of the imp's lit parts */ \
    X(FIREBALL,   240, 140,  40)   /* [hand] orange: Doom's fireball runs from #CF5822 over #E39545 to #EFDA66 */ \
    X(MEDIKIT,     80, 200, 100)   /* [hand] green: the medikit's cross; Doom's health items have #518F46 / #5FA14A */ \
    X(KEY,        250, 215,  50)   /* [hand] yellow: the yellow key card (too few key pixels in the frames to measure) */ \
    X(GUN,        144, 144, 143)   /* [data] #90908F  the gun in your hands */ \
    X(MUZZLE,     239, 218, 102)   /* [data] #EFDA66  muzzle flash (the bright end of Doom's fire colours) */ \
    X(HUD_HEALTH, 220,  60,  50)   /* [hand] health symbol and number: lighter than the enemy red so it reads on black */ \
    X(HUD_KEYS,   250, 215,  50)   /* [hand] key symbol and number: the same yellow as the key */ \
    X(TEXT,       196, 192, 189)   /* [hand] text: menus, stats */ \
    X(ACCENT,      70, 120, 240)   /* [hand] logo, menu frame, cursor: Doom's blue (#0B079F) is too dark to see on black */

enum {
#define X(name, r, g, b) COL_##name,
    PALETTE_LIST(X)
#undef X
    PALETTE_SIZE
};

extern const uint8_t palette_rgb[PALETTE_SIZE][3];

/* The "ink": what a set pixel looks like. drawPixel(x, y, 1) and everything built on it
 * (text, bitmaps, sprites, wall columns) paints with this colour, drawPixel(x, y, 0) paints black. */
extern uint8_t g_ink;

#ifdef __cplusplus
}
#endif
#endif
