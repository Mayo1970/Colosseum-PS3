// The PS3's and the PSP's names in place of the GameCube's and the Game Boy Advance's, in the game's messages.
#ifndef PS3_GAME_NAMES_H
#define PS3_GAME_NAMES_H

#include <dolphin/types.h>

// The game's record of messages (src/game/gs_msg.c). The offsets are in bytes from its start.
typedef struct MessageGroup {
    u16 id;
    u8 pad_02, font;
    u16 count;
    u8 pad_06[2];
    struct MessageGroup *next, *previous;
    struct {
        u32 key, offset;
    } entries[1];
} MessageGroup;

// A new group with the messages of this one that change, to open before it: the game takes the first it finds. NULL when
// none changes or there is no room. It must stay until ps3_names_close returns it.
MessageGroup* ps3_names_open(MessageGroup* group);
// Call when a group closes. Returns the one that ps3_names_open made for it, or NULL. The caller closes and frees it.
MessageGroup* ps3_names_close(MessageGroup* group);
// Call once a picture. With the PlayStation's "Button layout" the new names show, and the console on the connection
// screen is lower. With the GameCube's, the game's own names and place come back.
void ps3_names_update(void);

#endif
