#ifndef DOOM_MAIN_H
#define DOOM_MAIN_H
#ifdef __cplusplus
extern "C" {
#endif
void doom_init(void);  /* call once after link_init() */
void doom_loop(void);  /* call repeatedly from the main while(1) */
#ifdef __cplusplus
}
#endif
#endif
