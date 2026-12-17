#include "main.h"
#include "link.h"
#include <stdio.h>
extern "C" { extern int g_autoinc; void chip_reset(void); }
#include "doom_nano.cpp"
static int count(uint8_t c) { int n = 0; for (int y = 0; y < FB_H; y++) for (int x = 0; x < FB_W; x++) { unsigned i = y * FB_W + x; n += (((fb[i >> 1] >> ((i & 1) * 4)) & 15) == c); } return n; }
int main()
{
    UART_HandleTypeDef u; link_init(&u); g_autoinc = 1;
    setupDisplay();
    int fails = 0;
    struct { uint8_t type; uint8_t col; const char *name; } T[] = {
        { E_ENEMY, COL_ENEMY, "enemy" }, { E_FIREBALL, COL_FIREBALL, "fireball" }, { E_MEDIKIT, COL_MEDIKIT, "medikit" },
        { E_KEY, COL_KEY, "key" }, { E_WALL, COL_WALL, "wall" } };
    for (auto &t : T) {
        fb_clear();
        g_ink = type_colour(t.type);
        // the same call the renderer makes for each type (sprite 0 of the sheet, distance 1)
        if (t.type == E_ENEMY)         drawSprite(40, 10, bmp_imp_bits, bmp_imp_mask, BMP_IMP_WIDTH, BMP_IMP_HEIGHT, 0, 1);
        else if (t.type == E_FIREBALL) drawSprite(40, 10, bmp_fireball_bits, bmp_fireball_mask, BMP_FIREBALL_WIDTH, BMP_FIREBALL_HEIGHT, 0, 1);
        else if (t.type == E_WALL)     drawVLine(40, 5, 50, GRADIENT_COUNT - 1);
        else                           drawSprite(40, 10, bmp_items_bits, bmp_items_mask, BMP_ITEMS_WIDTH, BMP_ITEMS_HEIGHT, t.type == E_KEY, 1);
        int n = count(t.col), others = 0;
        for (int c = 1; c < 16; c++) if (c != t.col) others += count(c);
        printf("%-9s colour %2d: %4d pixels, %d pixels of other colours\n", t.name, t.col, n, others);
        if (n == 0 || others != 0) { printf("FAIL\n"); fails++; }
    }
    // the real renderer: an entity of each type two cells in front of the player, drawn by renderEntities()
    {
        struct { uint8_t type; uint8_t col; const char *name; } R[] = { { E_ENEMY, COL_ENEMY, "enemy" }, { E_MEDIKIT, COL_MEDIKIT, "medikit" },
            { E_KEY, COL_KEY, "key" }, { E_FIREBALL, COL_FIREBALL, "fireball" } };
        for (auto &r : R) {
            fb_clear();
            player.pos = create_coords(10.5, 10.5); player.dir = create_coords(1, 0); player.plane = create_coords(0, -0.66);
            memset(zbuffer, 0xFF, sizeof zbuffer);
            entity[0] = create_entity(r.type, 12, 10, S_STAND, r.type == E_FIREBALL ? 0 : 100);
            num_entities = 1;
            g_ink = COL_WALL;                                   // what renderMap leaves behind: must not leak into the sprite
            renderEntities(0);
            int n = count(r.col), wall = count(COL_WALL), others = 0;
            for (int c = 1; c < 16; c++) if (c != r.col) others += count(c);
            printf("renderEntities %-9s: %4d px in its colour, %d in the wall colour, %d other\n", r.name, n, wall, others - wall);
            if (n == 0 || others != 0) { printf("FAIL: %s is not drawn in its own colour\n", r.name); fails++; }
        }
    }
    // text and HUD colours
    fb_clear(); g_ink = COL_HUD_HEALTH; drawText(2, 58, F("{}"), 0);
    printf("hud symbol %d px in HUD_HEALTH\n", count(COL_HUD_HEALTH)); if (!count(COL_HUD_HEALTH)) fails++;
    // drawPixel(0) is black even when the ink is set
    fb_clear(); g_ink = COL_KEY; drawPixel(5, 5, 1); drawPixel(6, 5, 0); drawPixel(7, 5, 1);
    if (count(COL_KEY) != 2 || count(0) != FB_W * FB_H - 2) { printf("FAIL drawPixel\n"); fails++; }
    // all 16 palette entries survive the nibble packing
    fb_clear(); for (int c = 0; c < 16; c++) fb_put(c, 0, c);
    for (int c = 0; c < 16; c++) if (count(c) != 1 + (c == 0 ? FB_W * FB_H - 16 : 0)) { printf("FAIL colour %d\n", c); fails++; }
    printf(fails ? "INK TEST FAILED\n" : "INK TEST OK\n");
    return fails;
}
