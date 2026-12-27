// Inside of legal.h. A C version of the rules of PKHeX.Core (github.com/kwsch/PKHeX, commit 3937423, GPLv3).
// The names follow PKHeX's, and so does each order that a result depends on.
#ifndef PS3_GAME_LEGAL_INT_H
#define PS3_GAME_LEGAL_INT_H

#include <stdbool.h>
#include <stdint.h>

#include "legal.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

enum { FORMAT_PK3, FORMAT_CK3, FORMAT_XK3 };
enum { VER_S = 1, VER_R, VER_E, VER_FR, VER_LG, VER_CXD = 15 };
enum { LANG_JP = 1, LANG_EN, LANG_FR, LANG_IT, LANG_DE, LANG_6, LANG_ES };
enum { HP, ATK, DEF, SPE, SPA, SPD };
enum { COOL, BEAUTY, CUTE, SMART, TOUGH, SHEEN };
enum { BALL_SAFARI = 5, BALL_POKE = 4 };
enum { MALE, FEMALE, GENDERLESS };
enum { REGION_J = 1, REGION_U, REGION_PAL };
enum { NAME_GC = 22 }; // bytes of a name in Colosseum and XD
enum { MAX_SPECIES = 386, MAX_MOVE = 354, MAX_ITEM = 376, MAX_ABILITY = 77, MAX_CHARS = 12 };

// The bits of Pkm.ribbons.
enum {
    RIB_CHAMPION, RIB_WINNING, RIB_VICTORY, RIB_ARTIST, RIB_EFFORT, RIB_BATTLE, RIB_REGIONAL, RIB_NATIONAL_CHAMPION,
    RIB_COUNTRY, RIB_NATIONAL, RIB_EARTH, RIB_WORLD, RIB_UNUSED
};

typedef struct Pkm {
    u8 format, form, version, language, met_level, ball, ot_gender, gender, nature, level, friendship;
    u8 markings, strain, days, ability, ratio;
    u16 internal, species, tid, sid, met, item, shadow;
    u32 pid, exp, iv32;
    int purification;
    bool egg, bad_egg, ability_bit, fateful, valid, nicknamed;
    u16 moves[4];
    u8 pp[4], ups[4];
    u8 iv[6], ev[6], contest[6], contest_ribbons[5];
    u16 ribbons;
    u8 region, original_region;
    u16 name[MAX_CHARS], ot[MAX_CHARS];
    u8 name_len, ot_len;
    u8 name_raw[22], ot_raw[22];
} Pkm;

// PKHeX's PIDType.
enum {
    PID_NONE, PID_1, PID_2, PID_3, PID_4, PID_1_UNOWN, PID_2_UNOWN, PID_3_UNOWN, PID_4_UNOWN, PID_ROAMER, PID_BACD,
    PID_BACD_A, PID_BACD_AX, PID_BACD_S, PID_BACD_EA, PID_BACD_EAX, PID_BACD_ES, PID_BACD_U, PID_BACD_U_AX, PID_BACD_R,
    PID_BACD_R_A, PID_BACD_RBCD, PID_BACD_TA, PID_BACD_TS, PID_BACD_M, PID_CUTE_CHARM, PID_CHAIN_SHINY, PID_CXD,
    PID_CXD_ANTI, PID_COLO_STARTER, PID_CHANNEL, PID_POKE_SPOT, PID_ANTI_SHINY_4, PID_SHINY_5, PID_POKEWALKER
};

typedef struct PidIv {
    u8 type, mutated;
    u32 seed;
} PidIv;

// One stage of a line of evolution, and the levels at which the Pokemon can have been in it.
typedef struct Evo {
    u16 species;
    u8 form, up, max, min, method;
} Evo;

enum {
    ENC_NONE, ENC_STATIC, ENC_SLOT, ENC_SWARM, ENC_EGG, ENC_TRADE, ENC_GIFT, ENC_GIFT_NY, ENC_GIFT_JP, ENC_COLO_GIFT,
    ENC_COLO_SHADOW, ENC_COLO_STARTER, ENC_XD_SHADOW, ENC_XD_STATIC, ENC_XD_TRADE, ENC_XD_SLOT
};
enum { ENCF_EGG = 1, ENCF_FATEFUL = 2, ENCF_ROAMER = 4, ENCF_NATIONAL = 8 };
enum { SHINY_RANDOM, SHINY_NEVER, SHINY_ALWAYS, SHINY_FIXED };

typedef struct Enc {
    u8 kind, versions, form, min, max, location, ball, shiny, flags, met_level, method, language, ot_gender, gender;
    u8 slot, ability, list;
    u8 game;                 // whose moves its egg has (GAME_*); 255: none
    u16 species, moves[4], tid, sid;
    u16 trainer, nickname;   // of legal_names, one for each language; 0: none
    u16 teams, team_count;   // of legal_teams
    u32 pid;
    u8 iv[6], contest[6];
} Enc;

enum { MATCH, MATCH_DEFERRED, MATCH_ERRORS, MATCH_PARTIAL };
enum { MAX_STAGES = 3, MAX_CANDIDATES = 128 };

// The places where a Pokemon can be from, the best first.
typedef struct Candidates {
    const Enc* enc[MAX_CANDIDATES];
    int count;
    bool last_has_wrong_pid;
    Enc eggs[2];
} Candidates;

enum {
    LEARN_NONE, LEARN_OK, LEARN_EGG_MOVE, LEARN_INHERIT, LEARN_SHEDINJA, LEARN_DUPLICATE, LEARN_EMPTY_WRONG
};

typedef struct Stages {
    Evo evo[MAX_STAGES];
    int count;
} Stages;

// legal_enc.c
u16 legal_version_bit(u8 version);
void legal_candidates(const Pkm* p, Candidates* c);
int legal_rating(const Enc* e, const Pkm* p);
Stages legal_history(const Pkm* p, const Enc* e);
bool legal_evolution_ok(const Pkm* p, const Enc* e, const Stages* s);
int legal_evolutions_of(u16 species, u16* out, int max); // all later stages
u16 legal_evolves_from(u16 species);
bool legal_name_is(const u16* s, int len, u16 name, int language);
bool legal_wurmple_ok(const Pkm* p);

// legal_text.c. The number of characters is the result of the load functions.
int legal_load_gba(const u8* raw, int size, int language, u16* out);
int legal_load_gc(const u8* raw, int region, int language, u16* out);
void legal_gc_to_gba(const u8* raw, int region, int language, u8* out, int size);
void legal_gba_to_gc(const u8* raw, int size, int region, int language, u8* out);
bool legal_is_species(const u16* s, int len, u16 species, int language); // as the games write it
bool legal_is_species_any(const u16* s, int len, u16 species);
bool legal_is_listed(const u16* s, int len); // any species, as PKHeX writes it
bool legal_word_filtered(const u16* s, int len);

// legal_move.c
bool legal_moves(const Pkm* p, const Enc* e, const Stages* s, u8 result[4]);
bool legal_egg_moves_ok(const Pkm* p, const Enc* e, const u8 result[4]);

// legal_rng.c
PidIv legal_pid_analyze(const Pkm* p);
bool legal_shadow_locks(const Enc* e, u32 seed, const Pkm* p);
int legal_xd_seeds(u32* out, u32 first, u32 second);
u32 legal_xd_next(u32 seed, int n);
bool legal_poke_spot(const Pkm* p, const Enc* e);
bool legal_starter_xd(const Pkm* p);
bool legal_event_type(const Enc* e, PidIv* v, const Pkm* p);
bool legal_is_shiny(const Pkm* p);
u8 legal_gender(u32 pid, u8 ratio);
bool legal_id_ruby(u16 tid, u16 sid); // also Sapphire
bool legal_id_gamecube(u16 tid, u16 sid);

#endif
