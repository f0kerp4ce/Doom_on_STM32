#ifndef _input_h
#define _input_h

/* Shield buttons -> doom-nano controls
 *   UP / DWN : walk forward / backward
 *   L / R    : turn left / right (both together = back to intro screen)
 *   ENTR     : fire / confirm
 */
void input_setup();
bool input_up();
bool input_down();
bool input_left();
bool input_right();
bool input_fire();

#endif
