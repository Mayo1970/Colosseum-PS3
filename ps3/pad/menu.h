// The options' menu, over the game. SELECT opens and closes it; on a GameCube pad, START with Z held.
#ifndef PS3_PAD_MENU_H
#define PS3_PAD_MENU_H

#include <stdbool.h>

#include <dolphin/pad.h>

void ps3_menu_init(void);
// The pads' new state; select: the button was pressed. While the menu is open the game goes on, but status is cleared
// for it: it does not see what works the menu.
void ps3_menu_pad(PADStatus status[PAD_MAX_CONTROLLERS], bool select);

#endif
