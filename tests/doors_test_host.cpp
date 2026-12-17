#include "main.h"
#include "link.h"
#include <stdio.h>
extern "C" { extern int g_autoinc; void chip_reset(void); }
#include "doom_nano.cpp"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)
static int count(uint8_t c) { int n = 0; for (int y = 0; y < FB_H; y++) for (int x = 0; x < FB_W; x++) { unsigned i = y * FB_W + x; n += (((fb[i >> 1] >> ((i & 1) * 4)) & 15) == c); } return n; }
static bool passable(uint8_t b) { return b == E_FLOOR || b == E_PLAYER || b == E_ENEMY || (b != E_WALL && (b & 8)); }
// walk the player from (sx,sy) in direction (dx,dy) for n steps of 0.2 (the game's normal speed)
static void walk(double sx, double sy, int dx, int dy, int n) {
    player.pos = create_coords(sx, sy); player.dir = create_coords(dx, dy); player.plane = create_coords(-dy * 0.66, dx * 0.66);
    for (int i = 0; i < n; i++) updatePosition(sto_level_1, &(player.pos), dx * 0.2, dy * 0.2);
}
int main()
{
    UART_HandleTypeDef u; link_init(&u); g_autoinc = 1;
    setupDisplay();
    initializeLevel(sto_level_1);
    int nD = 0, nL = 0, nK = 0, nX = 0;
    for (int y = 0; y < LEVEL_HEIGHT; y++) for (int x = 0; x < LEVEL_WIDTH; x++) {
        uint8_t b = getBlockAt(sto_level_1, x, y); nD += b == E_DOOR; nL += b == E_LOCKEDDOOR; nK += b == E_KEY; nX += b == E_EXIT; }
    printf("packed map: %d doors, %d locked doors, %d keys, %d exits\n", nD, nL, nK, nX);
    CHECK(nD == 15 && nL == 6 && nK == 5, "map data differs from the ASCII map");

    int tested = 0, plain = 0, locked = 0;
    for (int y = 0; y < LEVEL_HEIGHT; y++) for (int x = 0; x < LEVEL_WIDTH; x++) {
        uint8_t b = getBlockAt(sto_level_1, x, y);
        if (b != E_DOOR && b != E_LOCKEDDOOR) continue;
        int dx = 0, dy = 0;                                              // find the corridor direction through the door
        if (passable(getBlockAt(sto_level_1, x - 1, y)) && passable(getBlockAt(sto_level_1, x + 1, y))) dx = 1;
        else if (passable(getBlockAt(sto_level_1, x, y - 1)) && passable(getBlockAt(sto_level_1, x, y + 1))) dy = 1;
        else { printf("door (%d,%d) has no free cell on both sides\n", x, y); fails++; continue; }
        double sx = x + .5 - dx * 1.0, sy = y + .5 - dy * 1.0;          // centre of the cell in front of the door
        initializeLevel(sto_level_1);
        tested++;
        if (b == E_DOOR) {
            plain++;
            player.keys = 0; walk(sx, sy, dx, dy, 14);
            CHECK(isDoorOpen(x, y), "door (%d,%d) did not open", x, y);
            CHECK(player.keys == 0, "door (%d,%d) used a key", x, y);
            CHECK((player.pos.x - (x + .5)) * dx + (player.pos.y - (y + .5)) * dy > 0.3, "door (%d,%d): player did not get through (%.2f,%.2f)", x, y, player.pos.x, player.pos.y);
            // an enemy (any other position than the player's) cannot open it
            initializeLevel(sto_level_1);
            Coords e = create_coords(sx, sy);
            for (int i = 0; i < 14; i++) updatePosition(sto_level_1, &e, dx * 0.2, dy * 0.2, true);
            CHECK(!isDoorOpen(x, y) && (e.x - (x + .5)) * dx + (e.y - (y + .5)) * dy < 0, "door (%d,%d): an enemy got through", x, y);
        } else {
            locked++;
            player.keys = 0; walk(sx, sy, dx, dy, 14);
            CHECK(!isDoorOpen(x, y), "locked door (%d,%d) opened without a key", x, y);
            CHECK((player.pos.x - (x + .5)) * dx + (player.pos.y - (y + .5)) * dy < 0, "locked door (%d,%d): player walked through it", x, y);
            player.keys = 2; walk(sx, sy, dx, dy, 14);
            CHECK(isDoorOpen(x, y) && player.keys == 1, "locked door (%d,%d): with a key it must open and use exactly one (keys now %d)", x, y, player.keys);
            CHECK((player.pos.x - (x + .5)) * dx + (player.pos.y - (y + .5)) * dy > 0.3, "locked door (%d,%d): not through with a key", x, y);
        }
    }
    printf("walked into %d doors (%d plain, %d locked)\n", tested, plain, locked);
    CHECK(tested == nD + nL, "only %d of %d doors could be tested", tested, nD + nL);

    // rendering: a closed door is drawn in its own colour, an open one is not drawn
    for (int pass = 0; pass < 2; pass++) {
        uint8_t type = pass ? E_LOCKEDDOOR : E_DOOR, col = pass ? COL_LOCKEDDOOR : COL_DOOR;
        int dx = 0, dy = 0, fx = -1, fy = -1;
        for (int y = 0; y < LEVEL_HEIGHT && fx < 0; y++) for (int x = 0; x < LEVEL_WIDTH && fx < 0; x++) {
            if (getBlockAt(sto_level_1, x, y) != type) continue;
            if (passable(getBlockAt(sto_level_1, x - 1, y)) && passable(getBlockAt(sto_level_1, x - 2, y))) { fx = x; fy = y; dx = 1; }
            else if (passable(getBlockAt(sto_level_1, x, y - 1)) && passable(getBlockAt(sto_level_1, x, y - 2))) { fx = x; fy = y; dy = 1; }
        }
        if (fx < 0) { printf("no %s with a straight approach\n", pass ? "locked door" : "door"); fails++; continue; }
        initializeLevel(sto_level_1);
        player.pos = create_coords(fx + .5 - dx * 1.5, fy + .5 - dy * 1.5); player.dir = create_coords(dx, dy); player.plane = create_coords(-dy * 0.66, dx * 0.66);
        fb_clear(); renderMap(sto_level_1, 0);
        int closed = count(col), wall = count(COL_WALL);
        player.keys = 1; walk(player.pos.x, player.pos.y, dx, dy, 3);   // nothing opens yet at distance
        if (!isDoorOpen(fx, fy)) { walk(fx + .5 - dx * 1.0, fy + .5 - dy * 1.0, dx, dy, 3); }
        CHECK(isDoorOpen(fx, fy), "could not open the door for the render test");
        player.pos = create_coords(fx + .5 - dx * 1.5, fy + .5 - dy * 1.5); player.dir = create_coords(dx, dy); player.plane = create_coords(-dy * 0.66, dx * 0.66);
        fb_clear(); renderMap(sto_level_1, 0);
        int opened = count(col);
        printf("%s at (%d,%d): closed %d px in colour %d (walls %d px), open %d px\n", pass ? "locked door" : "door", fx, fy, closed, col, wall, opened);
        CHECK(closed > 0, "closed door not drawn in its colour");
        CHECK(opened * 10 < closed, "open door is still drawn (%d of %d px; other doors further down the corridor may remain)", opened, closed);
    }
    // a new game shuts every door again
    initializeLevel(sto_level_1); CHECK(num_open_doors == 0, "doors stayed open after a restart");
    printf(fails ? "DOOR TEST FAILED (%d)\n" : "DOOR TEST OK\n", fails);
    return fails;
}
