// The tables of the checker, which ps3/tools/legal_data writes from PKHeX.Core (GPLv3).
#ifndef PS3_GAME_LEGAL_DATA_H
#define PS3_GAME_LEGAL_DATA_H

#include "legal_int.h"

enum {
    SPECIES_VENUSAUR = 3, SPECIES_CHARIZARD = 6, SPECIES_BLASTOISE = 9, SPECIES_NIDORAN_F = 29, SPECIES_NIDORAN_M = 32,
    SPECIES_FARFETCHD = 83, SPECIES_JYNX = 124, SPECIES_EEVEE = 133,
    SPECIES_MEW = 151, SPECIES_PICHU = 172, SPECIES_TOGEPI = 175, SPECIES_MARILL = 183,
    SPECIES_AZUMARILL = 184, SPECIES_ESPEON = 196, SPECIES_UMBREON = 197, SPECIES_UNOWN = 201, SPECIES_WOBBUFFET = 202,
    SPECIES_GRANBULL = 210, SPECIES_SMEARGLE = 235, SPECIES_WURMPLE = 265, SPECIES_SILCOON = 266,
    SPECIES_BEAUTIFLY = 267, SPECIES_CASCOON = 268, SPECIES_DUSTOX = 269, SPECIES_NINCADA = 290, SPECIES_NINJASK = 291,
    SPECIES_SHEDINJA = 292, SPECIES_AZURILL = 298, SPECIES_VOLBEAT = 313, SPECIES_ILLUMISE = 314,
    SPECIES_VIBRAVA = 329, SPECIES_FLYGON = 330, SPECIES_JIRACHI = 385, SPECIES_DEOXYS = 386
};
enum { MOVE_VOLT_TACKLE = 344, MOVE_WISH = 273, MOVE_SKETCH = 166 };

// The games with their own list of moves.
enum { GAME_RS, GAME_E, GAME_FR, GAME_LG, GAMES };

typedef struct LegalPersonal {
    u8 stats[6]; // in the order of Pkm.ev
    u8 ratio, gender_hgss, growth, growth_hgss, cycles, egg1, egg2, friendship;
    u8 ability[2];
    u32 machines[3][2]; // GAME_RS, GAME_E, GAME_FR (LG's are the same)
    u32 tutors;
} LegalPersonal;

typedef struct LegalEvolution {
    u16 from, to, argument;
    u8 method, level, up;
} LegalEvolution;

typedef struct LegalLock {
    u8 nature, gender, ratio, state; // state 1: a shadow Pokemon, 2: one that the player has seen before
} LegalLock;

typedef struct LegalTeam {
    u16 first;
    u8 count;
} LegalTeam;

typedef struct LegalFree {
    u16 name;
    u8 lists;
} LegalFree;

typedef struct LegalTrash {
    u8 version, language, gender;
    u8 bytes[7];
} LegalTrash;

enum { LEGAL_MACHINES = 58, LEGAL_TUTORS = 30, LEGAL_LANGUAGES = 8 };

extern const LegalPersonal legal_personal[MAX_SPECIES + 1];
extern const u16 legal_national[];     // by the games' own number of a species
extern const u16 legal_national_count;
// level << 9 | move, for a species from [n] to [n + 1].
extern const u16 legal_learn_at[GAMES][MAX_SPECIES + 2];
extern const u16 legal_learn[];
extern const u16 legal_egg_at[MAX_SPECIES + 2];
extern const u16 legal_egg[];
extern const u16 legal_machines[LEGAL_MACHINES];
extern const u16 legal_tutors[LEGAL_TUTORS];
extern const u8 legal_xd_tutors[MAX_SPECIES + 1]; // bits: Self-Destruct, Sky Attack, Nightmare, Mew's
extern const LegalEvolution legal_evolutions[];
extern const u16 legal_evolution_count;
extern const u8 legal_move_pp[MAX_MOVE + 1];     // bit 7: Sketch cannot learn it
extern const u32 legal_exp[6][100];
extern const u8 legal_items[MAX_ITEM + 1];
extern const u8 legal_hatch[256];

extern const Enc legal_encounters[];
// The parts of legal_encounters, in the order in which PKHeX goes through them.
enum {
    SET_COLO_R, SET_COLO_S, SET_WC3, SET_NY, SET_JP, SET_TRADE_RS, SET_TRADE_E, SET_TRADE_FR, SET_TRADE_LG,
    SET_TRADE_FRLG, SET_STATIC_R, SET_STATIC_S, SET_STATIC_E, SET_STATIC_RSE, SET_STATIC_FR, SET_STATIC_LG,
    SET_STATIC_FRLG, SET_SWARM, SET_SLOTS_R, SET_SLOTS_S, SET_SLOTS_E, SET_SLOTS_FR, SET_SLOTS_LG, SET_XD_TRADE,
    SET_COLO_SHADOW, SET_COLO_STARTER, SET_COLO_GIFT, SET_XD_SHADOW, SET_XD_GIFT, SET_EREADER, SET_XD_SLOTS, SETS
};
extern const u16 legal_sets[SETS + 1];
extern const LegalTeam legal_teams[];
extern const LegalLock legal_locks[];

// Strings are UTF-16 with a 0 at the end; legal_names has where each starts, LEGAL_LANGUAGES for a name. 0: none.
extern const u16 legal_names[][LEGAL_LANGUAGES];
extern const u16 legal_text[];
extern const u16 legal_species_names[LEGAL_LANGUAGES][MAX_SPECIES + 1]; // 0: the egg
extern const u16 legal_species_list[LEGAL_LANGUAGES][MAX_SPECIES + 1];  // as PKHeX writes them
// 0: the end of the name.
extern const u16 legal_chars[2][256];    // of a .pk3: not Japanese, Japanese
extern const u16 legal_chars_gc[2][256]; // of Colosseum and XD: not Japanese, Japanese

// The words of the filters of the Switch and then the 3DS; 0xFFFF ends each list. A word: bit 0: only at the start of
// a name, bit 1: only at its end, from bit 2: the length. In a word, 0xFFFF is any character but the next one.
extern const u16 legal_words[];
// The names of Pokemon that a filter would hit, in lowercase, and the lists that let them through.
extern const LegalFree legal_free[];
extern const u16 legal_free_count;
// What the names that Hoenn's games suggest for the player leave in the name's 7 bytes.
extern const LegalTrash legal_trash[];
extern const u16 legal_trash_count;

#endif
