#include "arduino_compat.h"
#include "constants.h"
#include "level.h"
#include "sprites.h"
#include "input.h"
#include "bench.h"
#include "leds.h"
#include "entities.h"
#include "types.h"
#include "display.h"
#include "ink.h"
#include "sound.h"
#include "doom_main.h"


// Prototypes (the Arduino IDE generated these automatically)
void jumpTo(uint8_t target_scene);
void initializeLevel(const uint8_t level[]);
uint8_t getBlockAt(const uint8_t level[], uint8_t x, uint8_t y);
bool isSpawned(UID uid);
bool isStatic(UID uid);
void spawnEntity(uint8_t type, uint8_t x, uint8_t y);
void spawnFireball(double x, double y);
void removeEntity(UID uid, bool makeStatic = false);
void removeStaticEntity(UID uid);
UID detectCollision(const uint8_t level[], Coords *pos, double relative_x, double relative_y, bool only_walls = false);
void fire();
UID updatePosition(const uint8_t level[], Coords *pos, double relative_x, double relative_y, bool only_walls = false);
void updateEntities(const uint8_t level[]);
void renderMap(const uint8_t level[], double view_height);
void sortEntities();
Coords translateIntoView(Coords *pos);
void renderEntities(double view_height);
void renderGun(uint8_t gun_pos, double amount_jogging);
void renderHud();
void updateHud();
void renderStats();
void loopIntro();
void loopGamePlay();

// Useful macros
#define swap(a, b)            do { typeof(a) temp = a; a = b; b = temp; } while (0)
#define sign(a, b)            (double) (a > b ? 1 : (b > a ? -1 : 0))

// general
uint8_t scene = INTRO;
bool exit_scene = false;
bool invert_screen = false;
uint8_t flash_screen = 0;

// game
// player and entities
Player player;
Entity entity[MAX_ENTITIES];
StaticEntity static_entity[MAX_STATIC_ENTITIES];
uint8_t num_entities = 0;
uint8_t num_static_entities = 0;

extern "C" void doom_init(SPI_HandleTypeDef *imu_spi) {
  setupDisplay();
  input_setup(imu_spi);
  leds_init(imu_spi);               // matrix + mode lights share SPI2 with the IMU (NULL = no LEDs)
#ifndef LEDS_BOOT_SWEEP
#define LEDS_BOOT_SWEEP 1           // 1: after reset the 12 LEDs turn green one by one (about 2 s): shows the fill order is right
#endif
#if LEDS_BOOT_SWEEP
  leds_selftest();
#endif
  sound_init();
}

// Jump to another scene
void jumpTo(uint8_t target_scene) {
  scene = target_scene;
  exit_scene = true;
}

// ---- Doors --------------------------------------------------------------------------------
// The map holds E_DOOR ('D') and E_LOCKEDDOOR ('L') blocks. A door is solid until the player walks into it:
//   D  opens at once,   L  opens only if the player has a key and uses one up.
// An opened door stays open (no animation: the block simply stops being solid and is no longer drawn).
// Only the player opens doors; enemies and fireballs treat a closed door like a wall.
#define MAX_OPEN_DOORS 24                          // the level has 15 doors + 6 locked doors
static uint8_t open_door_x[MAX_OPEN_DOORS], open_door_y[MAX_OPEN_DOORS];
static uint8_t num_open_doors = 0;

static bool isDoorOpen(uint8_t x, uint8_t y) {
  for (uint8_t i = 0; i < num_open_doors; i++)
    if (open_door_x[i] == x && open_door_y[i] == y) return true;
  return false;
}

static bool isClosedDoor(uint8_t block, uint8_t x, uint8_t y) {
  return (block == E_DOOR || block == E_LOCKEDDOOR) && !isDoorOpen(x, y);
}

// The player pushes against a closed door. Returns true if it opened.
static bool tryOpenDoor(uint8_t block, uint8_t x, uint8_t y) {
  if (num_open_doors >= MAX_OPEN_DOORS) return false;
  if (block == E_LOCKEDDOOR) {
    if (player.keys == 0) return false;            // no key: stays shut
    player.keys--;
    updateHud();
  }
  open_door_x[num_open_doors] = x;
  open_door_y[num_open_doors] = y;
  num_open_doors++;
  playSound(get_key_snd, GET_KEY_SND_LEN);
  return true;
}

// Finds the player in the map
void initializeLevel(const uint8_t level[]) {
  num_open_doors = 0;                              // every new game starts with all doors shut
  for (uint8_t y = LEVEL_HEIGHT - 1; y >= 0; y--) {
    for (uint8_t x = 0; x < LEVEL_WIDTH; x++) {
      uint8_t block = getBlockAt(level, x, y);

      if (block == E_PLAYER) {
        player = create_player(x, y);
        return;
      }

      // todo create other static entities
    }
  }
}

uint8_t getBlockAt(const uint8_t level[], uint8_t x, uint8_t y) {
  if (x < 0 || x >= LEVEL_WIDTH || y < 0 || y >= LEVEL_HEIGHT) {
    return E_FLOOR;
  }

  // y is read in inverse order
  return pgm_read_byte(level + (((LEVEL_HEIGHT - 1 - y) * LEVEL_WIDTH + x) / 2))
         >> (!(x % 2) * 4)       // displace part of wanted bits
         & 0b1111;               // mask wanted bits
}

bool isSpawned(UID uid) {
  for (uint8_t i = 0; i < num_entities; i++) {
    if (entity[i].uid == uid) return true;
  }

  return false;
}

bool isStatic(UID uid) {
  for (uint8_t i = 0; i < num_static_entities; i++) {
    if (static_entity[i].uid == uid) return true;
  }

  return false;
}

void spawnEntity(uint8_t type, uint8_t x, uint8_t y) {
  // Limit the number of spawned entities
  if (num_entities >= MAX_ENTITIES) {
    return;
  }

  // todo: read static entity status
  
  switch (type) {
    case E_ENEMY:
      entity[num_entities] = create_enemy(x, y);
      num_entities++;
      break;

    case E_KEY:
      entity[num_entities] = create_key(x, y);
      num_entities++;
      break;

    case E_MEDIKIT:
      entity[num_entities] = create_medikit(x, y);
      num_entities++;
      break;
  }
}

void spawnFireball(double x, double y) {
  // Limit the number of spawned entities
  if (num_entities >= MAX_ENTITIES) {
    return;
  }

  UID uid = create_uid(E_FIREBALL, x, y);
  // Remove if already exists, don't throw anything. Not the best, but shouldn't happen too often
  if (isSpawned(uid)) return;

  // Calculate direction. 32 angles
  int16_t dir = FIREBALL_ANGLES + atan2(y - player.pos.y, x - player.pos.x) / PI * FIREBALL_ANGLES;
  if (dir < 0) dir += FIREBALL_ANGLES * 2;
  entity[num_entities] = create_fireball(x, y, dir);
  num_entities++;
}

void removeEntity(UID uid, bool makeStatic) {
  uint8_t i = 0;
  bool found = false;

  while (i < num_entities) {
    if (!found && entity[i].uid == uid) {
      // todo: doze it
      found = true;
      num_entities--;
    }

    // displace entities
    if (found) {
      entity[i] = entity[i + 1];
    }

    i++;
  }
}

void removeStaticEntity(UID uid) {
  uint8_t i = 0;
  bool found = false;

  while (i < num_static_entities) {
    if (!found && static_entity[i].uid == uid) {
      found = true;
      num_static_entities--;
    }

    // displace entities
    if (found) {
      static_entity[i] = static_entity[i + 1];
    }

    i++;
  }
}

UID detectCollision(const uint8_t level[], Coords *pos, double relative_x, double relative_y, bool only_walls) {
  // Wall collision
  uint8_t round_x = int(pos->x + relative_x);
  uint8_t round_y = int(pos->y + relative_y);
  uint8_t block = getBlockAt(level, round_x, round_y);

  if (block == E_WALL) {
    playSound(hit_wall_snd, HIT_WALL_SND_LEN);
    return create_uid(block, round_x, round_y);
  }

  if (isClosedDoor(block, round_x, round_y)) {
    if (pos == &(player.pos) && tryOpenDoor(block, round_x, round_y)) {
      // opened: the way is free
    } else {
      playSound(hit_wall_snd, HIT_WALL_SND_LEN);
      return create_uid(block, round_x, round_y);
    }
  }

  if (only_walls) {
    return UID_null;
  }

  // Entity collision
  for (uint8_t i=0; i < num_entities; i++) {
    // Don't collide with itself
    if (&(entity[i].pos) == pos) {
      continue;
    }

    uint8_t type = uid_get_type(entity[i].uid);

    // Only ALIVE enemy collision
    if (type != E_ENEMY || entity[i].state == S_DEAD || entity[i].state == S_HIDDEN) {
      continue;
    }

    Coords new_coords = { entity[i].pos.x - relative_x, entity[i].pos.y - relative_y };
    uint8_t distance = coords_distance(pos, &new_coords);

    // Check distance and if it's getting closer
    if (distance < ENEMY_COLLIDER_DIST && distance < entity[i].distance) {
      return entity[i].uid;
    }
  }

  return UID_null;
}

// Shoot
void fire() {
  playSound(shoot_snd, SHOOT_SND_LEN);

  for (uint8_t i = 0; i < num_entities; i++) {
    // Shoot only ALIVE enemies
    if (uid_get_type(entity[i].uid) != E_ENEMY || entity[i].state == S_DEAD || entity[i].state == S_HIDDEN) {
      continue;
    }

    Coords transform = translateIntoView(&(entity[i].pos));
    if (abs(transform.x) < 20 && transform.y > 0) {
      uint8_t damage = (double) min(GUN_MAX_DAMAGE, GUN_MAX_DAMAGE / (abs(transform.x) * entity[i].distance) / 5);
      if (damage > 0) {
        entity[i].health = max(0, entity[i].health - damage);
        entity[i].state = S_HIT;
        entity[i].timer = 4;
      }
    }
  }
}

// Update coords if possible. Return the collided uid, if any
UID updatePosition(const uint8_t level[], Coords *pos, double relative_x, double relative_y, bool only_walls) {
  UID collide_x = detectCollision(level, pos, relative_x, 0, only_walls);
  UID collide_y = detectCollision(level, pos, 0, relative_y, only_walls);

  if (!collide_x) pos->x += relative_x;
  if (!collide_y) pos->y += relative_y;

  return collide_x || collide_y || UID_null;
}

void updateEntities(const uint8_t level[]) {
  uint8_t i = 0;
  while (i < num_entities) {
    // update distance
    entity[i].distance = coords_distance(&(player.pos), &(entity[i].pos));

    // Run the timer. Works with actual frames.
    // Todo: use delta here. But needs double type and more memory
    if (entity[i].timer > 0) entity[i].timer--;

    // too far away. put it in doze mode
    if (entity[i].distance > MAX_ENTITY_DISTANCE) {
      removeEntity(entity[i].uid);
      // don't increase 'i', since current one has been removed
      continue;
    }

    // bypass render if hidden
    if (entity[i].state == S_HIDDEN) {
      i++;
      continue;
    }

    uint8_t type = uid_get_type(entity[i].uid);

    switch (type) {
      case E_ENEMY: {
          // Enemy "IA"
          if (entity[i].health == 0) {
            if (entity[i].state != S_DEAD) {
              entity[i].state = S_DEAD;
              entity[i].timer = 6;
            }
          } else  if (entity[i].state == S_HIT) {
            if (entity[i].timer == 0) {
              // Back to alert state
              entity[i].state = S_ALERT;
              entity[i].timer = 40;     // delay next fireball thrown
            }
          } else if (entity[i].state == S_FIRING) {
            if (entity[i].timer == 0) {
              // Back to alert state
              entity[i].state = S_ALERT;
              entity[i].timer = 40;     // delay next fireball throwm
            }
          } else {
            // ALERT STATE
            if (entity[i].distance > ENEMY_MELEE_DIST && entity[i].distance < MAX_ENEMY_VIEW) {
              if (entity[i].state != S_ALERT) {
                entity[i].state = S_ALERT;
                entity[i].timer = 20;   // used to throw fireballs
              } else {
                if (entity[i].timer == 0) {
                  // Throw a fireball
                  spawnFireball(entity[i].pos.x, entity[i].pos.y);
                  entity[i].state = S_FIRING;
                  entity[i].timer = 6;
                } else {
                  // move towards to the player.
                  updatePosition(
                    level,
                    &(entity[i].pos),
                    sign(player.pos.x, entity[i].pos.x) * ENEMY_SPEED * delta,
                    sign(player.pos.y, entity[i].pos.y) * ENEMY_SPEED * delta,
                    true
                  );
                }
              }
            } else if (entity[i].distance <= ENEMY_MELEE_DIST) {
              if (entity[i].state != S_MELEE) {
                // Preparing the melee attack
                entity[i].state = S_MELEE;
                entity[i].timer = 10;
              } else if (entity[i].timer == 0) {
                // Melee attack
                player.health = max(0, player.health - ENEMY_MELEE_DAMAGE);
                entity[i].timer = 14;
                flash_screen = 1;
                updateHud();
              }
            } else {
              // stand
              entity[i].state = S_STAND;
            }
          }
          break;
        }

      case E_FIREBALL: {
          if (entity[i].distance < FIREBALL_COLLIDER_DIST) {
            // Hit the player and disappear
            player.health = max(0, player.health - ENEMY_FIREBALL_DAMAGE);
            flash_screen = 1;
            updateHud();
            removeEntity(entity[i].uid);
            continue; // continue in the loop
          } else {
            // Move. Only collide with walls.
            // Note: using health to store the angle of the movement
            UID collided = updatePosition(
              level,
              &(entity[i].pos),
              cos((double) entity[i].health / FIREBALL_ANGLES * PI) * FIREBALL_SPEED,
              sin((double) entity[i].health / FIREBALL_ANGLES * PI) * FIREBALL_SPEED,
              true
            );

            if (collided) {
              removeEntity(entity[i].uid);
              continue; // continue in the entity check loop
            }
          }
          break;
        }

      case E_MEDIKIT: {
          if (entity[i].distance < ITEM_COLLIDER_DIST) {
            // pickup
            playSound(medkit_snd, MEDKIT_SND_LEN);
            entity[i].state = S_HIDDEN;
            player.health = min(100, player.health + 50);
            updateHud();
            flash_screen = 1;
          }
          break;
        }

      case E_KEY: {
          if (entity[i].distance < ITEM_COLLIDER_DIST) {
            // pickup
            playSound(get_key_snd, GET_KEY_SND_LEN);
            entity[i].state = S_HIDDEN;
            player.keys++;
            updateHud();
            flash_screen = 1;
          }
          break;
        }
    }

    i++;
  }
}

// The map raycaster. Based on https://lodev.org/cgtutor/raycasting.html
void renderMap(const uint8_t level[], double view_height) {
  UID last_uid = UID_null;
  g_ink = type_colour(E_WALL);

  for (uint8_t x = 0; x < SCREEN_WIDTH; x += RES_DIVIDER) {
    double camera_x = 2 * (double) x / SCREEN_WIDTH - 1;
    double ray_x = player.dir.x + player.plane.x * camera_x;
    double ray_y = player.dir.y + player.plane.y * camera_x;
    uint8_t map_x = uint8_t(player.pos.x);
    uint8_t map_y = uint8_t(player.pos.y);
    Coords map_coords = { player.pos.x, player.pos.y };
    double delta_x = abs(1 / ray_x);
    double delta_y = abs(1 / ray_y);

    int8_t step_x; 
    int8_t step_y;
    double side_x;
    double side_y;

    if (ray_x < 0) {
      step_x = -1;
      side_x = (player.pos.x - map_x) * delta_x;
    } else {
      step_x = 1;
      side_x = (map_x + 1.0 - player.pos.x) * delta_x;
    }

    if (ray_y < 0) {
      step_y = -1;
      side_y = (player.pos.y - map_y) * delta_y;
    } else {
      step_y = 1;
      side_y = (map_y + 1.0 - player.pos.y) * delta_y;
    }

    // Wall detection
    uint8_t depth = 0;
    bool hit = 0;
    uint8_t hit_block = E_WALL;
    bool side; 
    while (!hit && depth < MAX_RENDER_DEPTH) {
      if (side_x < side_y) {
        side_x += delta_x;
        map_x += step_x;
        side = 0;
      } else {
        side_y += delta_y;
        map_y += step_y;
        side = 1;
      }

      uint8_t block = getBlockAt(level, map_x, map_y);

      if (block == E_WALL || isClosedDoor(block, map_x, map_y)) {
        hit = 1;
        hit_block = block;
      } else {
        // Spawning entities here, as soon they are visible for the
        // player. Not the best place, but would be a very performance
        // cost scan for them in another loop
        if (block == E_ENEMY || (block & 0b00001000) /* all collectable items */) {
          // Check that it's close to the player
          if (coords_distance(&(player.pos), &map_coords) < MAX_ENTITY_DISTANCE) {
            UID uid = create_uid(block, map_x, map_y);
            if (last_uid != uid && !isSpawned(uid)) {
              spawnEntity(block, map_x, map_y);
              last_uid = uid;
            }
          }
        }
      }

      depth++;
    }

    if (hit) {
      double distance;
      
      if (side == 0) {
        distance = max(1, (map_x - player.pos.x + (1 - step_x) / 2) / ray_x);
      } else {
        distance = max(1, (map_y - player.pos.y + (1 - step_y) / 2) / ray_y);
      }

      // store zbuffer value for the column
      zbuffer[x / Z_RES_DIVIDER] = min(distance * DISTANCE_MULTIPLIER, 255);

      // rendered line height
      uint8_t line_height = RENDER_HEIGHT / distance;

      g_ink = type_colour(hit_block);               // walls, doors and locked doors each have their own colour
      drawVLine(
        x,
        view_height / distance - line_height / 2 + RENDER_HEIGHT / 2,
        view_height / distance + line_height / 2 + RENDER_HEIGHT / 2,
        GRADIENT_COUNT - int(distance / MAX_RENDER_DEPTH * GRADIENT_COUNT) - side * 2
      );
    }
  }
}

// Sort entities from far to close
void sortEntities() {
  uint8_t gap = num_entities;
  bool swapped = false;
  while (gap > 1 || swapped) {
    //shrink factor 1.3
    gap = (gap * 10) / 13;
    if (gap == 9 || gap == 10) gap = 11;
    if (gap < 1) gap = 1;
    swapped = false;
    for (uint8_t i = 0; i < num_entities - gap; i++)
    {
      uint8_t j = i + gap;
      if (entity[i].distance < entity[j].distance)
      {
        swap(entity[i], entity[j]);
        swapped = true;
      }
    }
  }
}

Coords translateIntoView(Coords *pos) {
  //translate sprite position to relative to camera
  double sprite_x = pos->x - player.pos.x;
  double sprite_y = pos->y - player.pos.y;

  //required for correct matrix multiplication
  double inv_det = 1.0 / (player.plane.x * player.dir.y - player.dir.x * player.plane.y);
  double transform_x = inv_det * (player.dir.y * sprite_x - player.dir.x * sprite_y);
  double transform_y = inv_det * (- player.plane.y * sprite_x + player.plane.x * sprite_y); // Z in screen

  return { transform_x, transform_y };
}

void renderEntities(double view_height) {
  sortEntities();

  for (uint8_t i = 0; i < num_entities; i++) {
    if (entity[i].state == S_HIDDEN) continue;

    Coords transform = translateIntoView(&(entity[i].pos));

    // don´t render if behind the player or too far away
    if (transform.y <= 0.1 || transform.y > MAX_SPRITE_DEPTH) {
      continue;
    }

    int16_t sprite_screen_x = HALF_WIDTH * (1.0 + transform.x / transform.y);
    int8_t sprite_screen_y = RENDER_HEIGHT / 2 + view_height / transform.y;
    uint8_t type = uid_get_type(entity[i].uid);

    // don´t try to render if outside of screen
    // doing this pre-shortcut due int16 -> int8 conversion makes out-of-screen
    // values fit into the screen space
    if (sprite_screen_x < - HALF_WIDTH || sprite_screen_x > SCREEN_WIDTH + HALF_WIDTH) {
      continue;
    }

    g_ink = type_colour(type);               // each entity type has its own colour (colors.h / ink.h)
    switch (type) {
      case E_ENEMY: {
          uint8_t sprite;
          if (entity[i].state == S_ALERT) {
            // walking
            sprite = int(millis() / 500) % 2;
          } else if (entity[i].state == S_FIRING) {
            // fireball
            sprite = 2;
          } else if (entity[i].state == S_HIT) {
            // hit
            sprite = 3;
          } else if (entity[i].state == S_MELEE) {
            // melee atack
            sprite = entity[i].timer > 10 ? 2 : 1;
          } else if (entity[i].state == S_DEAD) {
            // dying
            sprite = entity[i].timer > 0 ? 3 : 4;
          } else {
            // stand
            sprite = 0;
          }

          drawSprite(
            sprite_screen_x - BMP_IMP_WIDTH * .5 / transform.y,
            sprite_screen_y - 8 / transform.y,
            bmp_imp_bits,
            bmp_imp_mask,
            BMP_IMP_WIDTH,
            BMP_IMP_HEIGHT,
            sprite,
            transform.y
          );
          break;
        }

      case E_FIREBALL: {
          drawSprite(
            sprite_screen_x - BMP_FIREBALL_WIDTH / 2 / transform.y,
            sprite_screen_y - BMP_FIREBALL_HEIGHT / 2 / transform.y,
            bmp_fireball_bits,
            bmp_fireball_mask,
            BMP_FIREBALL_WIDTH,
            BMP_FIREBALL_HEIGHT,
            0,
            transform.y
          );
          break;
        }

      case E_MEDIKIT: {
          drawSprite(
            sprite_screen_x - BMP_ITEMS_WIDTH / 2 / transform.y,
            sprite_screen_y + 5 / transform.y,
            bmp_items_bits,
            bmp_items_mask,
            BMP_ITEMS_WIDTH,
            BMP_ITEMS_HEIGHT,
            0,
            transform.y
          );
          break;
        }

      case E_KEY: {
          drawSprite(
            sprite_screen_x - BMP_ITEMS_WIDTH / 2 / transform.y,
            sprite_screen_y + 5 / transform.y,
            bmp_items_bits,
            bmp_items_mask,
            BMP_ITEMS_WIDTH,
            BMP_ITEMS_HEIGHT,
            1,
            transform.y
          );
          break;
        }
    }
  }
}

void renderGun(uint8_t gun_pos, double amount_jogging) {
  // jogging
  char x = 48 + sin((double) millis() * JOGGING_SPEED) * 10 * amount_jogging;
  char y = RENDER_HEIGHT - gun_pos + abs(cos((double) millis() * JOGGING_SPEED)) * 8 * amount_jogging;

  if (gun_pos > GUN_SHOT_POS - 2) {
    // Gun fire
    g_ink = COL_MUZZLE;
    display.drawBitmap(x + 6, y - 11, bmp_fire_bits, BMP_FIRE_WIDTH, BMP_FIRE_HEIGHT, 1);
  }

  // Don't draw over the hud!
  uint8_t clip_height = max(0, min(y + BMP_GUN_HEIGHT, RENDER_HEIGHT) - y);

  // Draw the gun (black mask + actual sprite).
  g_ink = COL_GUN;
  display.drawBitmap(x, y, bmp_gun_mask, BMP_GUN_WIDTH, clip_height, 0);
  display.drawBitmap(x, y, bmp_gun_bits, BMP_GUN_WIDTH, clip_height, 1);
}

// Only needed first time
void renderHud() {
  g_ink = COL_HUD_HEALTH;
  drawText(2, 58, F("{}"), 0);        // Health symbol
  g_ink = COL_HUD_KEYS;
  drawText(40, 58, F("[]"), 0);       // Keys symbol
  updateHud();
}

// Render values for the HUD
void updateHud() {
  display.clearRect(12, 58, 15, 6);
  display.clearRect(50, 58, 5, 6);

  g_ink = COL_HUD_HEALTH;
  drawText(12, 58, player.health);
  g_ink = COL_HUD_KEYS;
  drawText(50, 58, player.keys);
}

// Debug stats
void renderStats() {
  display.clearRect(58, 58, 70, 6);
  g_ink = COL_TEXT;
  drawText(114, 58, int(getActualFps()));
  drawText(82, 58, num_entities);
  // drawText(94, 58, freeMemory());
}

// Intro screen
void loopIntro() {
  leds_mode(0);                     // title screen: not playing, matrix dark
  leds_bar_off();
  g_ink = COL_ACCENT;
  display.drawBitmap(
    (SCREEN_WIDTH - BMP_LOGO_WIDTH) / 2,
    (SCREEN_HEIGHT - BMP_LOGO_HEIGHT) / 3,
    bmp_logo_bits,
    BMP_LOGO_WIDTH,
    BMP_LOGO_HEIGHT,
    1
  );

  delay(1000);
  g_ink = COL_TEXT;
  drawText(SCREEN_WIDTH / 2 - 25, SCREEN_HEIGHT * .8, F("PRESS FIRE"));
  display.display();

  // wait for fire
  while (!exit_scene) {
    #ifdef SNES_CONTROLLER
    getControllerData();
    #endif
    if (input_fire()) jumpTo(GAME_PLAY);
  };
}

// ---------------------------------------------------------------------------------------------
// Pause / menu / dash (driven by the motion pipeline)
//   lay the controller flat and still for ~0.8 s  -> PAUSE (game frame frozen)
//   pick it up again                              -> back to PLAY
//   FIRE while paused                             -> MENU. Picking the controller up does NOT resume
//                                                    while the menu is open; BACK returns to PAUSE.
//   shake / jerk the controller while playing     -> dash backwards
// ---------------------------------------------------------------------------------------------
#define PLAYER_MAX_HEALTH     100        // health at full bar (the medikit caps at 100)
#define DASH_SPEED            .35        // backward speed during the dash (walking is MOV_SPEED = .2)
#define DASH_FRAMES           6          // 6 frames at 30 fps = the same distance as 3 frames at 15 fps
#define SHOCK_BLOCK_MS        600        // after resuming, the pick-up itself must not count as a shake
enum { PS_PLAY, PS_PAUSE, PS_MENU };
enum { MENU_BACK, MENU_ALGO, MENU_CAL, MENU_BENCH, MENU_QUIT, MENU_ITEMS };

static uint8_t frozen[FB_BYTES];         // the last game frame, kept while paused
uint8_t pstate = PS_PLAY;                // PS_PLAY / PS_PAUSE / PS_MENU (file scope so tests can read it)

static void numToText(char *out, const char *label, uint32_t v) {
  while (*label) *out++ = *label++;
  char tmp[11]; int n = 0;
  do { tmp[n++] = '0' + v % 10; v /= 10; } while (v && n < 10);
  while (n) *out++ = tmp[--n];
  *out = 0;
}

static void drawBox(int16_t x, int16_t y, int16_t w, int16_t h) {
  display.clearRect(x, y, w, h);
  g_ink = COL_ACCENT;
  for (int16_t i = x; i < x + w; i++) { display.drawPixel(i, y, 1); display.drawPixel(i, y + h - 1, 1); }
  for (int16_t j = y; j < y + h; j++) { display.drawPixel(x, j, 1); display.drawPixel(x + w - 1, j, 1); }
  g_ink = COL_TEXT;                                // whatever is written inside the box
}

static void drawPauseScreen() {
  memcpy(display_buf, frozen, FB_BYTES);
  drawBox(32, 20, 64, 24);
  drawText(49, 25, F("PAUSED"));
  drawText(41, 34, F("FIRE MENU"));
}

static void drawMenuScreen(uint8_t sel, uint8_t cal_status) {
  memcpy(display_buf, frozen, FB_BYTES);
  drawBox(12, 3, 104, 59);
  drawText(54, 6, F("MENU"));
  g_ink = COL_ACCENT;
  drawText(16, 14 + sel * 8, F("#"));
  g_ink = COL_TEXT;
  drawText(24, 14, F("BACK"));
  if (input_is_complex()) drawText(24, 22, F("ALGO COMPLEX"));
  else                    drawText(24, 22, F("ALGO SIMPLE"));
  drawText(24, 30, F("CALIBRATE"));
  if (cal_status == 1)      drawText(80, 30, F("OK"));
  else if (cal_status == 2) drawText(80, 30, F("MOVED"));
  drawText(24, 38, F("BENCHMARK"));
  drawText(24, 46, F("QUIT TO TITLE"));
  char buf[24];
  numToText(buf, "CYC ", input_cycles());
  drawText(16, 54, buf);
  numToText(buf, "MG ", input_peak_mg());
  drawText(76, 54, buf);
}

// ---------------------------------------------------------------------------------------------
// Benchmark screen: 25 characters per line (the font is 5 px per character on a 128 px screen)
//   BENCH 80MHZ 64X480HZ
//   VAR   ALGK  UJ  TOTK   UJ      ALGK = kcycles of the classifier alone, UJ = its energy
//   POL S 40.5  20 10614 5307      TOTK = kcycles the CPU was awake for the whole period, UJ = its energy
//   ...
//   SLEEP 5S 15UW 75UJ             (after the sleep)
//   SHARE PCT  1  1 33 31          sleep energy as a percentage of (active + sleep), per row
// ---------------------------------------------------------------------------------------------
static void putText(char *line, int col, const char *s) { while (*s && col < 25) line[col++] = *s++; }

static void putNum(char *line, int col, int width, uint32_t v) {       // right aligned in `width` characters
  uint32_t lim = 1; for (int i = 0; i < width; i++) lim *= 10;
  if (v >= lim) v = lim - 1;
  for (int i = width - 1; i >= 0; i--) {
    if (v == 0 && i < width - 1) { line[col + i] = ' '; continue; }
    line[col + i] = '0' + v % 10; v /= 10;
  }
}

static void putKc(char *line, int col, uint32_t cycles) {              // 4 characters: "40.5" below 100 k, "123" above
  if (cycles < 100000) {
    uint32_t t = cycles / 100;                                          // tenths of a kilocycle
    if (t >= 100) { putNum(line, col, 2, t / 10); line[col + 2] = '.'; line[col + 3] = '0' + t % 10; }
    else          { line[col] = ' '; line[col + 1] = '0' + t / 10; line[col + 2] = '.'; line[col + 3] = '0' + t % 10; }
  } else {
    putNum(line, col, 4, cycles / 1000);
  }
}

static uint32_t uj(float v) { return v <= 0 ? 0 : (uint32_t)(v + 0.5f); }

static void drawBenchScreen(const bench_t *b, bool slept) {
  static const char *label[BENCH_ROWS] = { "POL S", "POL C", "INT S", "INT C" };
  memset(display_buf, 0, FB_BYTES);
  g_ink = COL_TEXT;
  char line[26];

  memset(line, ' ', 25); line[25] = 0;
  putText(line, 0, "BENCH ");
  putNum(line, 6, 3, b->f_hz / 1000000); putText(line, 9, "MHZ ");
  if (b->int_ok) putText(line, 13, "64X480HZ"); else putText(line, 13, "NO INT1");
  drawText(2, 2, line);

  memset(line, ' ', 25);
  putText(line, 0, "VAR"); putText(line, 6, "ALGK"); putText(line, 12, "UJ"); putText(line, 16, "TOTK"); putText(line, 23, "UJ");
  drawText(2, 10, line);

  uint32_t e_sleep = uj(bench_sleep_energy_uj());
  for (uint8_t i = 0; i < BENCH_ROWS; i++) {
    const bench_row_t *r = &b->row[i];
    memset(line, ' ', 25);
    putText(line, 0, label[i]);
    if (!r->valid) {
      putText(line, 6, "N/A");
    } else {
      putKc(line, 6, r->algo_cycles);
      putNum(line, 11, 3, uj(bench_energy_uj(b, r->algo_cycles)));
      putNum(line, 15, 5, r->total_cycles / 1000);
      putNum(line, 21, 4, uj(bench_energy_uj(b, r->total_cycles)));
    }
    drawText(2, 17 + i * 7, line);
  }

  if (slept) {
    memset(line, ' ', 25);
    putText(line, 0, "SLEEP "); putNum(line, 6, 1, BENCH_SLEEP_S); putText(line, 7, "S ");
    putNum(line, 9, 2, (uint32_t)BENCH_SLEEP_UW); putText(line, 11, "UW ");
    putNum(line, 14, 3, e_sleep); putText(line, 17, "UJ");
    drawText(2, 47, line);

    memset(line, ' ', 25);
    putText(line, 0, "SHARE PCT");
    for (uint8_t i = 0; i < BENCH_ROWS; i++) {
      if (!b->row[i].valid) { putText(line, 11 + i * 3, " -"); continue; }
      uint32_t e_act = uj(bench_energy_uj(b, b->row[i].total_cycles));
      putNum(line, 10 + i * 3, 3, 100 * e_sleep / (e_sleep + e_act + 1));
    }
    drawText(2, 54, line);
  } else {
    drawText(2, 47, F("SLEEP 5S..."));
  }
}

void loopGamePlay() {
  bool gun_fired = false;
  bool walkSoundToggle = false;
  uint8_t gun_pos = 0;
  double rot_speed;
  double old_dir_x;
  double old_plane_x;
  double view_height = 0;
  double jogging = 0;
  uint8_t fade = GRADIENT_COUNT - 1;
  pstate = PS_PLAY;
  uint8_t menu_sel = 0, cal_status = 0;
  uint8_t dash_frames = 0;
  uint32_t shock_block_until = 0;
  bool p_up = false, p_dn = false, p_fire = false;   // previous button states for edge detection

  initializeLevel(sto_level_1);
  input_flush();                    // drop turning/shocks from the title screen, forget "laid down"
  leds_mode(1);

  do {
    fps();
    double yaw = input_turn_rad();    // controller rotation since the last frame (radians, + = right)
    bool shock = input_take_shock();  // consumed every frame, so shakes while paused are thrown away
    bool laid  = input_laid_down();
    bool b_up = input_up(), b_dn = input_down(), b_fire = input_fire();
    bool e_up = b_up && !p_up, e_dn = b_dn && !p_dn, e_fire = b_fire && !p_fire;
    p_up = b_up; p_dn = b_dn; p_fire = b_fire;

    // ---- pause / menu state machine ----
    if (pstate == PS_PLAY && laid) {
      memcpy(frozen, display_buf, FB_BYTES);        // display_buf still holds the last finished frame
      pstate = PS_PAUSE;
    }
    if (pstate == PS_PAUSE) {
      if (!laid) {                                  // picked up: carry on playing
        memcpy(display_buf, frozen, FB_BYTES);      // the menu box may reach into the HUD rows: put the HUD back
        pstate = PS_PLAY;
        input_flush();
        shock_block_until = millis() + SHOCK_BLOCK_MS;
        yaw = 0; shock = false;
      } else if (e_fire) {
        pstate = PS_MENU; menu_sel = 0; cal_status = 0;
      }
    } else if (pstate == PS_MENU) {                 // "laid" is ignored here: no unpausing from the menu
      if (e_up && menu_sel > 0) menu_sel--;
      if (e_dn && menu_sel < MENU_ITEMS - 1) menu_sel++;
      if (e_fire) {
        switch (menu_sel) {
          case MENU_BACK: pstate = PS_PAUSE; break;
          case MENU_ALGO: input_set_complex(!input_is_complex()); break;
          case MENU_CAL:
            memcpy(display_buf, frozen, FB_BYTES);
            drawBox(24, 22, 80, 20);
            drawText(38, 29, F("KEEP STILL"));
            display.display();
            cal_status = input_calibrate() ? 1 : 2;
            break;
          case MENU_BENCH: {
            if (!input_imu_ok()) break;
            static bench_t bn;
            memcpy(display_buf, frozen, FB_BYTES);
            drawBox(24, 22, 80, 20);
            drawText(36, 29, F("RUNNING..."));
            display.display();
            bench_run(&bn);                          // about 1 s of measurements
            drawBenchScreen(&bn, false);
            display.display();
            while (!link_ready()) { }                // the frame must have left the UART before the CPU stops
            leds_dark();                             // nothing may burn power during the sleep
            bench_sleep();                           // 5 s, IMU off, CPU in STOP2
            leds_restore();
            input_resume();
            drawBenchScreen(&bn, true);
            display.display();
            bool held = true;                        // wait until FIRE was released and pressed again
            for (;;) {
              fps();                                 // keeps draining the IMU FIFO
              bool f = input_fire();
              if (f && !held) break;
              held = f;
            }
            p_fire = true;                           // this press must not select BENCHMARK again
            cal_status = 0;
            break;
          }
          case MENU_QUIT: jumpTo(INTRO); break;
        }
      }
    }
    leds_health(player.health, PLAYER_MAX_HEALTH);   // health bar: only talks to the chip when it changes
    leds_mode(pstate == PS_PLAY);                    // LED1 + LED2: on = playing, off = pause / menu / benchmark
    leds_tick();
    if (pstate != PS_PLAY) {
      if (pstate == PS_PAUSE) drawPauseScreen(); else drawMenuScreen(menu_sel, cal_status);
      display.invertDisplay(false);
      display.display();
      continue;                                      // game world stays frozen
    }

    // Clear only the 3d view
    memset(display_buf, 0, SCREEN_WIDTH * RENDER_HEIGHT / 2);     // 4 bits per pixel, rows 0..55 are the first bytes

    #ifdef SNES_CONTROLLER
    getControllerData();
    #endif

    // If the player is alive
    if (player.health > 0) {
      // Shake -> dash backwards for a few frames (overrides UP/DWN)
      if (shock && dash_frames == 0 && millis() >= shock_block_until) dash_frames = DASH_FRAMES;

      // Player speed
      if (dash_frames > 0) {
        player.velocity = -DASH_SPEED;
        jogging = 1;
        dash_frames--;
      } else if (input_up()) {
        player.velocity += (MOV_SPEED - player.velocity) * .4;
        jogging = abs(player.velocity) * MOV_SPEED_INV;
      } else if (input_down()) {
        player.velocity += (- MOV_SPEED - player.velocity) * .4;
        jogging = abs(player.velocity) * MOV_SPEED_INV;
      } else {
        player.velocity *= .5;
        jogging = abs(player.velocity) * MOV_SPEED_INV;
      }

      // Player rotation. Buttons turn at a fixed speed; the gyro turns the view exactly as far
      // as the controller was turned. Engine angle: right = negative, left = positive.
      double angle = -yaw;
      if (input_right()) angle -= ROT_SPEED * delta;
      else if (input_left()) angle += ROT_SPEED * delta;
      if (angle != 0) {
        old_dir_x = player.dir.x;
        player.dir.x = player.dir.x * cos(angle) - player.dir.y * sin(angle);
        player.dir.y = old_dir_x * sin(angle) + player.dir.y * cos(angle);
        old_plane_x = player.plane.x;
        player.plane.x = player.plane.x * cos(angle) - player.plane.y * sin(angle);
        player.plane.y = old_plane_x * sin(angle) + player.plane.y * cos(angle);
      }

      view_height = abs(sin((double) millis() * JOGGING_SPEED)) * 6 * jogging;

      if(view_height > 5.9) {
        if(sound == false) {
          if(walkSoundToggle) {
            playSound(walk1_snd, WALK1_SND_LEN);
            walkSoundToggle = false;
          } else {
            playSound(walk2_snd, WALK2_SND_LEN);
            walkSoundToggle = true;
          }
        }
      }
      // Update gun
      if (gun_pos > GUN_TARGET_POS) {
        // Right after fire
        gun_pos -= 1;
      } else if (gun_pos < GUN_TARGET_POS) {
        // Showing up
        gun_pos += 2;
      } else if (!gun_fired && input_fire()) {
        // ready to fire and fire pressed
        gun_pos = GUN_SHOT_POS;
        gun_fired = true;
        fire();
      } else if (gun_fired && !input_fire()) {
        // just fired and restored position
        gun_fired = false;
      }
    } else {
      // The player is dead
      if (view_height > -10) view_height--;
      else if (input_fire()) jumpTo(INTRO);

      if (gun_pos > 1) gun_pos -= 2;
    }

    // Player movement
    if (abs(player.velocity) > 0.003) {
      updatePosition(
        sto_level_1,
        &(player.pos),
        player.dir.x * player.velocity * delta,
        player.dir.y * player.velocity * delta
      );
    } else {
      player.velocity = 0;
    }

    // Update things
    updateEntities(sto_level_1);

    // Render stuff
    renderMap(sto_level_1, view_height);
    renderEntities(view_height);
    renderGun(gun_pos, jogging);

    // Fade in effect
    if (fade > 0) {
      fadeScreen(fade);
      fade--;

      if (fade == 0) {
        // Only draw the hud after fade in effect
        renderHud();
      }
    } else {
      renderStats();
    }

    // flash screen
    if (flash_screen > 0) {
      invert_screen = !invert_screen;
      flash_screen--;
    } else if (invert_screen) {
      invert_screen = 0;
    }

    // Draw the frame
    display.invertDisplay(invert_screen);
    display.display();

    // Exit routine
    #ifdef SNES_CONTROLLER
    if (input_start()) {
    #else
    if (input_left() && input_right()) {
    #endif
      jumpTo(INTRO);
    }
  } while (!exit_scene);
}

extern "C" void doom_loop(void) {
  switch (scene) {
    case INTRO: {
        loopIntro();
        break;
      }
    case GAME_PLAY: {
        loopGamePlay();
        break;
      }
  }

  // fade out effect
  for (uint8_t i=0; i<GRADIENT_COUNT; i++) {
    fadeScreen(i, 0);
    display.display();
    delay(40);
  }
  exit_scene = false;
}
