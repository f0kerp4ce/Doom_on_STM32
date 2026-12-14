#ifndef _sound_h
#define _sound_h

/* The shield has no buzzer, so sound is stubbed out. The game only ever checks
 * `sound` to avoid retriggering the walking noise. Hook the LEDs in here later
 * if you want visual feedback (e.g. blink LED1 in playSound). */
#include "arduino_compat.h"

static const uint8_t SHOOT_SND_LEN = 0, GET_KEY_SND_LEN = 0, HIT_WALL_SND_LEN = 0,
                     WALK1_SND_LEN = 0, WALK2_SND_LEN = 0, MEDKIT_SND_LEN = 0;
static const uint8_t shoot_snd[1] = {0}, get_key_snd[1] = {0}, hit_wall_snd[1] = {0},
                     walk1_snd[1] = {0}, walk2_snd[1] = {0}, medkit_snd[1] = {0};

static bool sound = false;

static inline void sound_init() { }
static inline void playSound(const uint8_t *, uint8_t) { }

#endif
