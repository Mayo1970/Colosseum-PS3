// See legal.h. Reads the file, looks for a place where the Pokemon can be from, and applies PKHeX's other checks.
#include <string.h>

#include "legal_data.h"

enum { SIZE_BOX = 80, SIZE_PARTY = 100, SIZE_XK3 = 196, SIZE_CK3 = 0x138 };
enum { PURIFIED = -100, ITEM_ENIGMA = 175 };
enum { NAME_GBA = 10, OT_GBA = 7 };

static u16 le16(const u8* p)
{
    return (u16) (p[0] | p[1] << 8);
}

static u32 le32(const u8* p)
{
    return le16(p) | (u32) le16(p + 2) << 16;
}

static u16 be16(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

static u32 be32(const u8* p)
{
    return (u32) be16(p) << 16 | be16(p + 2);
}

static void put16(u8* p, unsigned v)
{
    p[0] = (u8) (v >> 8);
    p[1] = (u8) v;
}

static void put32(u8* p, u32 v)
{
    put16(p, v >> 16);
    put16(p + 2, v & 0xFFFF);
}

static u8 at_most(u16 v, u8 max)
{
    return v > max ? max : (u8) v;
}

static u8 swap_marks(u8 v)
{
    return (u8) ((v & ~6) | (v & 2) << 1 | (v & 4) >> 1);
}

static u16 checksum(const u8* pk3)
{
    unsigned i, sum = 0;

    for (i = 0x20; i < SIZE_BOX; i += 2) {
        sum += le16(pk3 + i);
    }
    return (u16) sum;
}

static void decrypt(u8* pk3)
{
    // Where the parts G, A, E and M are, by PID % 24.
    static const char order[24][5] = {
        "GAEM", "GAME", "GEAM", "GEMA", "GMAE", "GMEA", "AGEM", "AGME", "AEGM", "AEMG", "AMGE", "AMEG",
        "EGAM", "EGMA", "EAGM", "EAMG", "EMGA", "EMAG", "MGAE", "MGEA", "MAGE", "MAEG", "MEGA", "MEAG"
    };
    const u32 pid = le32(pk3), key = pid ^ le32(pk3 + 4);
    u8 plain[48];
    int i;

    for (i = 0; i < 48; i++) {
        pk3[0x20 + i] ^= (u8) (key >> (i % 4 * 8));
    }
    for (i = 0; i < 4; i++) {
        memcpy(plain + i * 12, pk3 + 0x20 + (strchr(order[pid % 24], "GAEM"[i]) - order[pid % 24]) * 12, 12);
    }
    memcpy(pk3 + 0x20, plain, 48);
}

static void load_pk3(Pkm* p, const u8* d)
{
    const u16 origins = le16(d + 0x46);
    const u32 ribbons = le32(d + 0x4C);
    int i;

    p->format = FORMAT_PK3;
    p->pid = le32(d);
    p->tid = le16(d + 4);
    p->sid = le16(d + 6);
    memcpy(p->name_raw, d + 8, NAME_GBA);
    p->language = d[0x12];
    p->bad_egg = d[0x13] & 1;
    memcpy(p->ot_raw, d + 0x14, OT_GBA);
    p->markings = swap_marks(d[0x1B]);
    p->internal = le16(d + 0x20);
    p->item = le16(d + 0x22);
    p->exp = le32(d + 0x24);
    p->friendship = d[0x29];
    for (i = 0; i < 4; i++) {
        p->ups[i] = d[0x28] >> (i * 2) & 3;
        p->moves[i] = le16(d + 0x2C + i * 2);
        p->pp[i] = d[0x34 + i];
    }
    memcpy(p->ev, d + 0x38, 6);
    memcpy(p->contest, d + 0x3E, 6);
    p->days = d[0x44] & 15;
    p->strain = d[0x44] >> 4;
    p->met = d[0x45];
    p->met_level = origins & 0x7F;
    p->version = origins >> 7 & 15;
    p->ball = origins >> 11 & 15;
    p->ot_gender = (u8) (origins >> 15);
    p->iv32 = le32(d + 0x48);
    p->egg = p->iv32 >> 30 & 1;
    p->ability_bit = p->iv32 >> 31;
    for (i = 0; i < 6; i++) {
        p->iv[i] = p->iv32 >> (i * 5) & 31;
    }
    for (i = 0; i < 5; i++) {
        p->contest_ribbons[i] = ribbons >> (i * 3) & 7;
    }
    p->ribbons = ribbons >> 15 & 0xFFFF;
    p->fateful = ribbons >> 31;
    p->valid = true;
    p->name_len = (u8) legal_load_gba(p->name_raw, NAME_GBA, p->language, p->name);
    p->ot_len = (u8) legal_load_gba(p->ot_raw, OT_GBA, p->language, p->ot);
}

static void load_gc_common(Pkm* p, u8 version, u8 region, u8 original_region, u8 language)
{
    static const u8 versions[12] = { 0, VER_FR, VER_LG, 0, 0, 0, 0, 0, VER_S, VER_R, VER_E, VER_CXD };
    static const u8 languages[7] = { 0, LANG_JP, LANG_EN, LANG_DE, LANG_FR, LANG_IT, LANG_ES };
    int i;

    p->version = version < sizeof(versions) ? versions[version] : 0;
    p->region = region;
    p->original_region = original_region;
    p->language = language < sizeof(languages) ? languages[language] : LANG_6;
    p->name_len = (u8) legal_load_gc(p->name_raw, region, p->language, p->name);
    p->ot_len = (u8) legal_load_gc(p->ot_raw, region, p->language, p->ot);
    for (i = 0; i < 6; i++) {
        p->iv32 |= (u32) p->iv[i] << (i * 5);
    }
}

// The order of the stats in the files of the GameCube, as indexes of Pkm.ev.
static const u8 gc_stats[6] = { HP, ATK, DEF, SPA, SPD, SPE };

static void load_ck3(Pkm* p, const u8* d)
{
    int i;

    p->format = FORMAT_CK3;
    p->internal = be16(d);
    p->pid = be32(d + 4);
    p->met = be16(d + 0xC);
    p->met_level = d[0xE];
    p->ball = d[0xF];
    p->ot_gender = d[0x10];
    p->sid = be16(d + 0x14);
    p->tid = be16(d + 0x16);
    memcpy(p->ot_raw, d + 0x18, NAME_GC);
    memcpy(p->name_raw, d + 0x44, NAME_GC);
    p->exp = be32(d + 0x5C);
    for (i = 0; i < 4; i++) {
        p->moves[i] = be16(d + 0x78 + i * 4);
        p->pp[i] = d[0x7A + i * 4];
        p->ups[i] = d[0x7B + i * 4];
    }
    p->item = be16(d + 0x88);
    for (i = 0; i < 6; i++) {
        p->ev[gc_stats[i]] = at_most(be16(d + 0x98 + i * 2), 255);
        p->iv[gc_stats[i]] = at_most(be16(d + 0xA4 + i * 2), 31);
    }
    p->friendship = at_most(be16(d + 0xB0), 255);
    memcpy(p->contest, d + 0xB2, 5);
    memcpy(p->contest_ribbons, d + 0xB7, 5);
    p->contest[SHEEN] = d[0xBC];
    for (i = 0; i < RIB_UNUSED; i++) {
        p->ribbons |= (u16) ((d[0xBD + i] == 1) << i);
    }
    p->ribbons |= (u16) ((d[0xC9] & 15) << RIB_UNUSED);
    p->strain = d[0xCA] & 15;
    p->egg = d[0xCB] == 1;
    p->ability_bit = d[0xCC] == 1;
    p->valid = d[0xCD] == 0;
    p->markings = swap_marks(d[0xCF]);
    p->days = d[0xD0] & 0x80 ? 0 : d[0xD0];
    p->shadow = be16(d + 0xD8);
    p->purification = (int) be32(d + 0xDC);
    p->fateful = (d[0xC9] >> 4 & 1) != (d[0xFB] & 1);
    load_gc_common(p, d[8], d[9], d[0xA], d[0xB]);
}

static void load_xk3(Pkm* p, const u8* d)
{
    const u16 ribbons = be16(d + 0x7C);
    int i;

    p->format = FORMAT_XK3;
    p->internal = be16(d);
    p->item = be16(d + 2);
    p->friendship = at_most(be16(d + 6), 255);
    p->met = be16(d + 8);
    p->met_level = d[0xE];
    p->ball = d[0xF];
    p->ot_gender = d[0x10];
    p->contest[SHEEN] = d[0x12];
    p->strain = d[0x13] & 15;
    p->markings = swap_marks(d[0x14]);
    p->days = d[0x15] & 0x80 ? 0 : d[0x15];
    p->valid = !(d[0x1D] >> 5 & 1);
    p->ability_bit = d[0x1D] >> 6 & 1;
    p->egg = d[0x1D] >> 7;
    p->exp = be32(d + 0x20);
    p->sid = be16(d + 0x24);
    p->tid = be16(d + 0x26);
    p->pid = be32(d + 0x28);
    p->fateful = d[0x33] != 0 || d[0x30] == 1;
    memcpy(p->ot_raw, d + 0x38, NAME_GC);
    memcpy(p->name_raw, d + 0x64, NAME_GC);
    for (i = 0; i < 16; i++) {
        p->ribbons |= (u16) ((ribbons >> (15 - i) & 1) << i);
    }
    for (i = 0; i < 4; i++) {
        p->moves[i] = be16(d + 0x80 + i * 4);
        p->pp[i] = d[0x82 + i * 4];
        p->ups[i] = d[0x83 + i * 4];
    }
    for (i = 0; i < 6; i++) {
        p->ev[gc_stats[i]] = at_most(be16(d + 0x9C + i * 2), 255);
        p->iv[gc_stats[i]] = at_most(d[0xA8 + i], 31);
    }
    memcpy(p->contest, d + 0xAE, 5);
    memcpy(p->contest_ribbons, d + 0xB3, 5);
    // The purification is in XD's save, not in the file: PKHeX takes such a Pokemon as purified.
    load_gc_common(p, d[0x34], d[0x35], d[0x36], d[0x37]);
}

static u32 exp_of(int level, u8 growth)
{
    return legal_exp[growth][level - 1];
}

static u8 unown_form(u32 pid)
{
    return (u8) (((pid & 0x3000000) >> 18 | (pid & 0x30000) >> 12 | (pid & 0x300) >> 6 | (pid & 3)) % 28);
}

static void derive(Pkm* p)
{
    const LegalPersonal* s;
    int level;

    p->iv32 &= 0x3FFFFFFF;
    p->species = p->internal < legal_national_count ? legal_national[p->internal] : 0;
    if (p->species > MAX_SPECIES) {
        p->species = 0;
    }
    s = &legal_personal[p->species];
    p->ratio = s->gender_hgss;
    p->gender = legal_gender(p->pid, p->ratio);
    p->nature = (u8) (p->pid % 25);
    p->form = p->species == SPECIES_UNOWN ? unown_form(p->pid) : 0;
    p->ability = s->ability[p->ability_bit && s->ability[1] != 0];
    for (level = 1; level < 100 && p->exp >= exp_of(level + 1, s->growth); level++) {
    }
    p->level = (u8) level;
    p->nicknamed = !legal_is_species(p->name, p->name_len, p->species, p->language);
}

typedef struct Check {
    const Pkm* p;
    const Enc* e;
    Stages stages;
    u8 moves[4];
    const char* why; // the first fault
} Check;

static void bad(Check* c, const char* why)
{
    if (c->why == NULL) {
        c->why = why;
    }
}

static bool encounter_ok(const Pkm* p, const Enc* e)
{
    if (e->kind == ENC_COLO_SHADOW && e->location == 128) { // of the e-Reader
        return p->language == LANG_JP;
    }
    if (e->kind == ENC_STATIC && e->species == SPECIES_MEW) {
        return p->language == LANG_JP;
    }
    if (e->kind == ENC_STATIC && e->species == SPECIES_DEOXYS && e->location == 200) {
        return p->language != LANG_JP;
    }
    if (e->flags & ENCF_EGG) {
        // PKHeX takes the low byte of the place, which can be longer in a .ck3 or .xk3 file.
        const u8 met = (u8) p->met;

        return p->met_level == 0 && met != (p->language == LANG_JP ? 200 : 201) && legal_hatch[met] != 0;
    }
    return true;
}

// EncounterFinder.FindVerifiedEncounter.
static void find_encounter(Check* c)
{
    static Candidates found;
    int i;

    legal_candidates(c->p, &found);
    if (found.count == 0) {
        bad(c, "No place gives it like this.");
        return;
    }
    for (i = 0; i < found.count; i++) {
        const bool more = i + 1 < found.count;
        bool ok;

        c->e = found.enc[i];
        c->why = NULL;
        if (!encounter_ok(c->p, c->e)) {
            if (more) {
                continue;
            }
            bad(c, "The place where it was met is wrong.");
        }
        c->stages = legal_history(c->p, c->e);
        ok = legal_moves(c->p, c->e, &c->stages, c->moves);
        if (!ok) {
            bad(c, "It cannot know these moves.");
        }
        if (!ok && more) {
            continue;
        }
        ok = legal_evolution_ok(c->p, c->e, &c->stages);
        if (!ok) {
            bad(c, "It cannot have evolved like this.");
        }
        if (!ok && more) {
            continue;
        }
        if (c->e->kind == ENC_EGG || legal_rating(c->e, c->p) < MATCH_PARTIAL) {
            break;
        }
        if (!more) {
            bad(c, "No place gives it like this.");
        }
    }
    if (i >= found.count - 1 && found.last_has_wrong_pid) {
        bad(c, "Its PID and IVs do not match.");
    }
}

static void check_pid(Check* c)
{
    const Pkm* p = c->p;
    const Enc* e = c->e;
    int i;

    if (e->species == SPECIES_WURMPLE && p->species != SPECIES_WURMPLE && !legal_wurmple_ok(p)) {
        bad(c, "Its PID gives another evolution.");
    }
    if (e->kind == ENC_EGG) {
        const bool by_gender = e->species == SPECIES_NIDORAN_F || e->species == SPECIES_NIDORAN_M
                               || e->species == SPECIES_VOLBEAT || e->species == SPECIES_ILLUMISE;
        bool male_only = p->gender == FEMALE;

        if (p->version == VER_E ? p->pid == 0 : (p->pid & 0xFFFF) == 0) {
            bad(c, "No egg has this PID.");
        }
        for (i = 0; i < 4; i++) {
            male_only |= c->moves[i] == LEARN_INHERIT;
        }
        if (by_gender && p->gender == (p->pid >> 15 & 1) && male_only) {
            bad(c, "Its PID and gender do not match.");
        }
    }
    if (!(e->flags & ENCF_EGG)
        && ((e->shiny == SHINY_NEVER && legal_is_shiny(p)) || (e->shiny == SHINY_ALWAYS && !legal_is_shiny(p)))) {
        bad(c, legal_is_shiny(p) ? "It cannot be shiny." : "It must be shiny.");
    }
}

// IFixedTrainer: the encounter gives the trainer's name.
static bool fixed_trainer(const Enc* e)
{
    return e->kind == ENC_TRADE || e->kind == ENC_GIFT_NY || e->kind == ENC_GIFT_JP || e->kind == ENC_COLO_GIFT
           || e->kind == ENC_XD_TRADE || (e->kind == ENC_GIFT && e->trainer != 0);
}

static bool trainer_matches(const Pkm* p, const Enc* e, int language)
{
    const u16* t;
    int len, max;

    if (e->kind == ENC_TRADE || e->kind == ENC_XD_TRADE) {
        return legal_name_is(p->ot, p->ot_len, e->trainer, language);
    }
    if (e->kind != ENC_COLO_GIFT) {
        return true;
    }
    if (p->language >= LEGAL_LANGUAGES) {
        return false;
    }
    t = &legal_text[legal_names[e->trainer][p->language]];
    for (len = 0; t[len] != 0; len++) {
    }
    max = p->language == LANG_JP ? 5 : 7;
    return (p->format == FORMAT_CK3 && p->ot_len == len && memcmp(p->ot, t, (size_t) len * 2) == 0)
           || (p->ot_len == (len < max ? len : max) && memcmp(p->ot, t, (size_t) p->ot_len * 2) == 0);
}

static void check_name(Check* c)
{
    const Pkm* p = c->p;
    const Enc* e = c->e;
    // This trade has its English names in the Italian LeafGreen.
    const int language = e->kind == ENC_TRADE && e->species == SPECIES_JYNX && p->version == VER_LG
                                 && p->language == LANG_IT ? LANG_EN : p->language;
    int i;

    if (p->name_len == 0) {
        bad(c, "It has no name.");
        return;
    }
    if (fixed_trainer(e) && !trainer_matches(p, e, language)) {
        bad(c, "Its trainer has another name.");
    }
    if ((e->kind == ENC_TRADE || e->kind == ENC_XD_TRADE) && e->nickname != 0) {
        if (!legal_name_is(p->name, p->name_len, e->nickname, language)) {
            bad(c, "It has another nickname.");
        }
        return;
    }
    if (!p->nicknamed) {
        return;
    }
    if (legal_is_listed(p->name, p->name_len)) {
        return;
    }
    for (i = 0; i < p->name_len; i++) {
        if (p->name[i] >= 0x4E00 && p->name[i] <= 0x9FFF) {
            bad(c, "Its nickname has a wrong character.");
            return;
        }
    }
    if (p->name_len > (p->language == LANG_JP ? 5 : 10)) {
        bad(c, "Its nickname is too long.");
        return;
    }
    if (legal_word_filtered(p->name, p->name_len)) {
        bad(c, "Its nickname has a forbidden word.");
    }
}

static void check_trainer(Check* c)
{
    const Pkm* p = c->p;
    const Enc* e = c->e;
    const bool in_xd = e->kind == ENC_XD_SLOT || e->kind == ENC_XD_SHADOW || e->kind == ENC_XD_STATIC;

    if (fixed_trainer(e)) {
        return;
    }
    if (p->ot_len == 0) {
        bad(c, "Its trainer has no name.");
        return;
    }
    if (p->language == LANG_JP && p->ot_len > 6) {
        bad(c, "Its trainer's name is too long.");
    }
    if (legal_word_filtered(p->ot, p->ot_len)) {
        bad(c, "Its trainer has a forbidden word.");
    }
    if (p->version == VER_CXD && !(in_xd && p->language >= LANG_EN) && !legal_id_gamecube(p->tid, p->sid)) {
        bad(c, "No game gives this trainer ID.");
    }
    if ((p->version == VER_R || p->version == VER_S) && e->kind != ENC_EGG
        && !legal_id_ruby(p->tid, p->sid)) {
        bad(c, "No game gives this trainer ID.");
    }
}

// The fewest experience points that give this many EVs of a stat (EffortExpLegality.SolveExact).
static int exp_for(int stat, int need, bool pokerus)
{
    static const u8 options[6][4][2] = { // EV, EXP; the last ones only with the Pokerus
        { { 1, 1 }, { 2, 1 }, { 4, 1 }, { 0, 0 } }, { { 1, 1 }, { 2, 1 }, { 4, 1 }, { 0, 0 } },
        { { 1, 4 }, { 2, 3 }, { 4, 3 }, { 8, 3 } }, { { 1, 1 }, { 2, 1 }, { 4, 1 }, { 0, 0 } },
        { { 1, 3 }, { 2, 3 }, { 4, 3 }, { 0, 0 } }, { { 1, 2 }, { 2, 2 }, { 4, 2 }, { 0, 0 } }
    };
    const int count = (stat == DEF ? 3 : 2) + pokerus;
    int least[256], i, k;

    least[0] = 0;
    for (i = 1; i <= need; i++) {
        least[i] = 1 << 20;
        for (k = 0; k < count; k++) {
            const int ev = options[stat][k][0], cost = options[stat][k][1];

            if (ev <= i && least[i - ev] + cost < least[i]) {
                least[i] = least[i - ev] + cost;
            }
        }
    }
    return least[need];
}

static void check_evs(Check* c)
{
    const Pkm* p = c->p;
    const u8 met = p->met_level > c->e->min ? p->met_level : c->e->min;
    int i, sum = 0, need = 0;
    bool vitamins = true;
    u32 base;

    for (i = 0; i < 6; i++) {
        sum += p->ev[i];
        vitamins &= p->ev[i] <= 100 && p->ev[i] % 10 == 0;
    }
    if (sum > 510) {
        bad(c, "It has too many EVs.");
        return;
    }
    if (vitamins || met == 0 || met > 100) {
        return;
    }
    base = exp_of(met, legal_personal[c->e->species].growth_hgss);
    for (i = 0; i < 6; i++) {
        const int tens = p->ev[i] / 10 * 10;

        need += exp_for(i, p->ev[i] - (tens < 100 ? tens : 100), p->strain != 0 || p->days != 0);
    }
    if (p->exp == base || (need != 0 && need - (int) (p->exp - base) > 0)) {
        bad(c, "It has more EVs than its EXP gives.");
    }
}

static void check_level(Check* c)
{
    const Pkm* p = c->p;
    const u8 growth = legal_personal[p->species].growth;

    if (p->level < p->met_level) {
        bad(c, "Its level is below the one it had.");
    } else if (p->level == 100 && p->exp != exp_of(100, growth)) {
        bad(c, "It has too much EXP.");
    }
}

static bool battle_tower(u16 s)
{
    return s != 150 && s != SPECIES_MEW && !(s >= 249 && s <= 251) && !(s >= 382 && s <= SPECIES_DEOXYS);
}

static void check_ribbons(Check* c)
{
    const Pkm* p = c->p;
    const bool shadow = c->e->kind == ENC_COLO_SHADOW || c->e->kind == ENC_XD_SHADOW;
    const bool still_shadow = p->shadow != 0 && p->purification != PURIFIED;
    const bool national = c->e->kind == ENC_GIFT ? (c->e->flags & ENCF_NATIONAL) != 0 : shadow && !still_shadow;
    const u16 never = 1 << RIB_BATTLE | 1 << RIB_REGIONAL | 1 << RIB_NATIONAL_CHAMPION | 1 << RIB_COUNTRY
                      | 1 << RIB_WORLD;
    int i;

    for (i = 0; i < 5; i++) {
        if (p->contest_ribbons[i] > 4) {
            bad(c, "It has a wrong contest ribbon.");
        }
    }
    if (p->ribbons & never) {
        bad(c, "It has a ribbon of no event.");
    }
    if ((p->ribbons >> RIB_NATIONAL & 1) != national) {
        bad(c, national ? "It has no National Ribbon." : "It cannot have a National Ribbon.");
    }
    if (((p->ribbons >> RIB_WINNING & 1) && (!battle_tower(p->species) || p->met_level > 50))
        || ((p->ribbons >> RIB_VICTORY & 1) && !battle_tower(p->species))) {
        bad(c, "It cannot have this tower ribbon.");
    }
}

static void check_ability(Check* c)
{
    static const char* const why = "It has the wrong ability.";
    const Pkm* p = c->p;
    const Enc* e = c->e;
    const u8* a = legal_personal[p->species].ability;
    const bool same = a[0] == a[1], must = same || p->version != VER_CXD;
    const bool dual = !same || p->species == SPECIES_GRANBULL || p->species == SPECIES_VIBRAVA
                      || p->species == SPECIES_FLYGON;
    const int index = p->ability == a[0] ? 0 : 1;

    if (p->ability != a[0] && p->ability != a[1]) {
        bad(c, why);
        return;
    }
    if (e->ability != 0) {
        const int fixed = e->ability - 1;

        if (index != fixed && ((e->species != p->species && must) || p->ability_bit != fixed)) {
            bad(c, why);
        }
        return;
    }
    if (!must) {
        return;
    }
    if (dual ? p->version != VER_CXD && p->ability_bit != (p->pid & 1)
             : p->ability_bit && e->kind != ENC_COLO_SHADOW && e->kind != ENC_XD_SHADOW) {
        bad(c, why);
    }
}

static void check_ball(Check* c)
{
    const Enc* e = c->e;
    const u8 ball = c->p->ball;
    bool ok;

    if (e->species == SPECIES_NINCADA && c->p->species == SPECIES_SHEDINJA
        && !((e->kind == ENC_SLOT || e->kind == ENC_SWARM) && c->stages.count == 2)) {
        ok = ball == BALL_POKE;
    } else if (e->ball != 0) {
        ok = ball == e->ball;
    } else {
        ok = ball >= 1 && ball <= 12 && ball != BALL_SAFARI;
    }
    if (!ok) {
        bad(c, "It is in the wrong ball.");
    }
}

// The bytes after the first end mark: 0xFF up to fill, then 0 (TrashByteRules3).
static bool clean_after_end(const u8* raw, int size, int fill, u8 fill_with)
{
    const u8* end = memchr(raw, 0xFF, (size_t) size);
    int i;

    for (i = end == NULL ? size : (int) (end - raw) + 1; i < size; i++) {
        if (raw[i] != (i < fill ? fill_with : 0)) {
            return false;
        }
    }
    return true;
}

static bool default_trainer(const Pkm* p, const Enc* e)
{
    const bool hatched = (e->flags & ENCF_EGG) != 0;
    int i;

    if (p->language == LANG_JP || p->version > VER_E) {
        return false;
    }
    for (i = 0; i < legal_trash_count; i++) {
        const LegalTrash* t = &legal_trash[i];

        if (t->language == p->language && t->gender == p->ot_gender && memcmp(t->bytes, p->ot_raw, OT_GBA) == 0
            && (hatched ? (legal_hatch[(u8) p->met] & (t->version == VER_E ? 2 : 1)) != 0 : t->version == p->version)) {
            return true;
        }
    }
    return false;
}

static void check_trash(Check* c)
{
    static const char* const why_name = "Its nickname has leftover data.";
    static const char* const why_ot = "Its trainer's name has leftover data.";
    const Pkm* p = c->p;
    const Enc* e = c->e;
    const int prefill = p->language == LANG_JP ? 6 : NAME_GBA;
    int i;

    if (p->format != FORMAT_PK3) {
        bool end_name = false, end_ot = false;

        for (i = 0; i < NAME_GC; i += 2) {
            const bool name = p->name_raw[i] || p->name_raw[i + 1], ot = p->ot_raw[i] || p->ot_raw[i + 1];

            if ((end_name && name) || (end_ot && ot)) {
                bad(c, end_name && name ? why_name : why_ot);
            }
            end_name |= !name;
            end_ot |= !ot;
        }
        return;
    }
    if (clean_after_end(p->ot_raw, OT_GBA, 0, 0)
        && (p->nicknamed || clean_after_end(p->name_raw, NAME_GBA, 0, 0))) {
        return;
    }
    if (e->kind == ENC_TRADE) {
        if (!clean_after_end(p->ot_raw, OT_GBA, 0, 0) || !clean_after_end(p->name_raw, NAME_GBA, 0, 0)) {
            bad(c, why_name);
        }
        return;
    }
    if (e->kind == ENC_GIFT || e->kind == ENC_GIFT_JP || e->kind == ENC_GIFT_NY) {
        return;
    }
    if (p->language == LANG_JP) {
        if (!clean_after_end(p->ot_raw, OT_GBA, 6, 0xFF)) {
            bad(c, why_ot);
        }
    } else if (!clean_after_end(p->ot_raw, OT_GBA, 7, 0xFF) && !default_trainer(p, e)) {
        bad(c, why_ot);
    }
    if (!p->nicknamed) {
        return;
    }
    for (i = 1; i < c->stages.count; i++) {
        if (!legal_is_species_any(p->name, p->name_len, c->stages.evo[i].species)) {
            return;
        }
    }
    if (!clean_after_end(p->name_raw, prefill, prefill, 0xFF) && !clean_after_end(p->name_raw, prefill, 0, 0)) {
        bad(c, why_name);
    }
}

static void check_misc(Check* c)
{
    const Pkm* p = c->p;
    const Enc* e = c->e;
    bool must = (e->flags & ENCF_FATEFUL) != 0;

    if (e->kind == ENC_EGG && !legal_egg_moves_ok(p, e, c->moves)) {
        bad(c, "An egg cannot have these moves.");
    }
    check_trash(c);
    if (e->kind == ENC_GIFT && must && (e->flags & ENCF_EGG) && p->met <= 87) {
        must = p->fateful; // hatched in Hoenn: both can be
    }
    if (must != p->fateful) {
        bad(c, must ? "It must obey as an event gift does." : "It is no event gift.");
    }
    if (p->days > (p->strain & 3) + 1) {
        bad(c, "Its Pokerus lasts too long.");
    }
}

static void check_pp(Check* c)
{
    const Pkm* p = c->p;
    int i;

    for (i = 0; i < 4; i++) {
        const u16 move = p->moves[i];
        const int base = move <= MAX_MOVE ? legal_move_pp[move] & 0x7F : 0;

        if (((move == 0 || move == MOVE_SKETCH) && p->ups[i] != 0) || p->pp[i] > base * (5 + p->ups[i]) / 5) {
            bad(c, "A move has too many PP.");
        }
    }
}

static void check_gender_item(Check* c)
{
    const Pkm* p = c->p;
    const u8 ratio = legal_personal[p->species].ratio;
    const u8 expect = ratio == 255 ? GENDERLESS : ratio == 254 ? FEMALE : ratio == 0 ? MALE : legal_gender(p->pid, ratio);

    if (p->gender != expect) {
        bad(c, "Its PID gives another gender.");
    }
    if (p->item > MAX_ITEM || !legal_items[p->item] || p->item == ITEM_ENIGMA) {
        bad(c, "It cannot hold this item.");
    }
    if (p->markings > 15) {
        bad(c, "It has wrong markings.");
    }
}

// ContestStatInfo.GetGainedSum: what the Pokeblocks gave, without what the nature does to it.
static int gained(const u8* now, const u8* first, int nature)
{
    static const u8 by_nature[5] = { COOL, TOUGH, CUTE, BEAUTY, SMART };
    const int up = nature / 5, down = nature % 5;
    int i, sum = 0;

    for (i = 0; i < 5; i++) {
        const int gain = now[i] - first[i];

        if (gain <= 0) {
            continue;
        }
        sum += gain;
        if (up != down && by_nature[up] == i) {
            sum -= gain / 11 + (gain % 11 >= 5);
        } else if (up != down && by_nature[down] == i) {
            sum += gain / 9 + (gain % 9 >= 5);
        }
    }
    return sum;
}

static void check_contest(Check* c)
{
    const Pkm* p = c->p;
    const u8* first = c->e->contest;
    int i, least, most, raw, avg, risen = 0;
    bool any = false, full = false;

    for (i = 0; i < 6; i++) {
        any |= p->contest[i] != 0;
    }
    if (!any || memcmp(p->contest, first, 6) == 0) {
        return;
    }
    for (i = 0; i < 5; i++) {
        full |= p->contest[i] == 255;
        risen += p->contest[i] - first[i] >= 2;
    }
    raw = (gained(p->contest, first, 0) + 4) / 5;
    avg = (gained(p->contest, first, p->nature) + 4) / 5;
    avg = avg < 1 ? 1 : avg;
    avg = 214 * (raw < avg ? raw : avg) / 255;
    least = raw == 255 ? 214 : avg < 1 ? 1 : avg > 214 ? 214 : avg;
    i = gained(p->contest, first, p->nature);
    most = risen >= 3 ? i * 83 / 6 : i * 19 / 9;
    most = full || most > 255 ? 255 : i == 0 ? 0 : most < 1 ? 1 : most;
    if (memcmp(p->contest, first, 5) == 0) {
        least = first[SHEEN];
        most = full ? 255 : first[SHEEN];
    }
    if (p->contest[SHEEN] < least || p->contest[SHEEN] > most) {
        bad(c, "Its sheen and condition differ.");
    }
}

static void check_gamecube(Check* c)
{
    const Pkm* p = c->p;

    if (p->version != VER_CXD) {
        return;
    }
    if (c->e->kind == ENC_XD_STATIC && c->e->species == SPECIES_EEVEE) {
        const PidIv v = legal_pid_analyze(p);

        if ((v.type == PID_CXD || v.type == PID_COLO_STARTER) && !legal_starter_xd(p)) {
            bad(c, "Its PID and trainer do not match.");
        }
    }
    if (p->ot_gender == FEMALE) {
        bad(c, "Its trainer cannot be a girl.");
    }
}

static const char* find_fault(const Pkm* p)
{
    Check c;

    memset(&c, 0, sizeof(c));
    c.p = p;
    if (p->species == 0) {
        return "There is no Pokemon in it.";
    }
    find_encounter(&c);
    if (c.why != NULL) {
        return c.why;
    }
    check_pid(&c);
    if (p->language == 0 || p->language == LANG_6 || p->language > LANG_ES) {
        bad(&c, "Its language is wrong.");
    }
    check_name(&c);
    check_trainer(&c);
    check_evs(&c);
    check_level(&c);
    check_ribbons(&c);
    check_ability(&c);
    check_ball(&c);
    check_misc(&c);
    check_pp(&c);
    check_gender_item(&c);
    check_contest(&c);
    check_gamecube(&c);
    return c.why;
}

static void save_name(const Pkm* p, const u8* raw, int size, u8* out)
{
    u8 gba[NAME_GC / 2];

    if (p->format == FORMAT_PK3) {
        memset(out, 0, NAME_GC);
        legal_gba_to_gc(raw, size, REGION_U, p->language, out);
    } else if (p->region == REGION_U) {
        memcpy(out, raw, NAME_GC);
    } else {
        legal_gc_to_gba(raw, p->region, p->language, gba, NAME_GC / 2);
        legal_gba_to_gc(gba, NAME_GC / 2, REGION_U, p->language, out);
    }
}

// The stats of a Pokemon at its level, in the order of Pkm.ev.
static void stats_of(const Pkm* p, u16 stats[6])
{
    static const u8 by_nature[5] = { ATK, DEF, SPE, SPA, SPD };
    const u8* base = legal_personal[p->species].stats;
    const int up = p->nature / 5, down = p->nature % 5;
    int i;

    for (i = 0; i < 6; i++) {
        const int v = p->iv[i] + 2 * base[i] + p->ev[i] / 4;

        stats[i] = (u16) (i == HP ? (v + 100) * p->level / 100 + 10 : v * p->level / 100 + 5);
    }
    if (p->species == SPECIES_SHEDINJA) {
        stats[HP] = 1;
    }
    if (up != down) {
        stats[by_nature[up]] = (u16) (stats[by_nature[up]] * 11 / 10);
        stats[by_nature[down]] = (u16) (stats[by_nature[down]] * 9 / 10);
    }
}

static void save_record(const Pkm* p, u8* d)
{
    static const u8 versions[16] = { 0, 8, 9, 10, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11 };
    static const u8 languages[8] = { 0, 1, 2, 4, 5, 3, 0, 6 };
    u16 stats[6];
    int i;

    stats_of(p, stats);
    put16(d, p->internal);
    put32(d + 4, p->pid);
    d[8] = versions[p->version];
    d[9] = d[0xA] = REGION_U;
    d[0xB] = languages[p->language];
    put16(d + 0xC, p->met);
    d[0xE] = p->met_level;
    d[0xF] = p->ball;
    d[0x10] = p->ot_gender;
    put16(d + 0x14, p->sid);
    put16(d + 0x16, p->tid);
    save_name(p, p->ot_raw, OT_GBA, d + 0x18);
    save_name(p, p->name_raw, NAME_GBA, d + 0x44);
    memcpy(d + 0x2E, d + 0x44, NAME_GC);
    put32(d + 0x5C, p->exp);
    d[0x60] = p->level;
    for (i = 0; i < 4; i++) {
        put16(d + 0x78 + i * 4, p->moves[i]);
        d[0x7A + i * 4] = p->pp[i];
        d[0x7B + i * 4] = p->ups[i];
    }
    put16(d + 0x88, p->item);
    put16(d + 0x8A, stats[HP]);
    for (i = 0; i < 6; i++) {
        put16(d + 0x8C + i * 2, stats[gc_stats[i]]);
        put16(d + 0x98 + i * 2, p->ev[gc_stats[i]]);
        put16(d + 0xA4 + i * 2, p->iv[gc_stats[i]]);
    }
    put16(d + 0xB0, p->friendship);
    memcpy(d + 0xB2, p->contest, 5);
    memcpy(d + 0xB7, p->contest_ribbons, 5);
    d[0xBC] = p->contest[SHEEN];
    for (i = 0; i < RIB_UNUSED; i++) {
        d[0xBD + i] = p->ribbons >> i & 1;
    }
    d[0xC9] = (u8) (p->ribbons >> RIB_UNUSED);
    d[0xCA] = p->strain;
    d[0xCB] = 0;
    d[0xCC] = p->ability_bit;
    d[0xCD] = 0;
    d[0xCF] = swap_marks(p->markings);
    d[0xD0] = p->days == 0 ? 0xFF : p->days;
    d[0xFB] = p->fateful;
}

bool legal_check(const unsigned char* file, unsigned size, unsigned char record[0x138], char why[2][LEGAL_TEXT])
{
    static Pkm p;
    u8 pk3[SIZE_BOX];
    const char* fault = NULL;

    memset(&p, 0, sizeof(p));
    why[0][0] = why[1][0] = '\0';
    if (size == SIZE_BOX || size == SIZE_PARTY) {
        memcpy(pk3, file, SIZE_BOX);
        if (checksum(pk3) != le16(pk3 + 0x1C)) {
            decrypt(pk3);
        }
        if (checksum(pk3) != le16(pk3 + 0x1C)) {
            fault = "The file is damaged.";
        }
        load_pk3(&p, pk3);
    } else if (size == SIZE_CK3) {
        load_ck3(&p, file);
    } else if (size == SIZE_XK3) {
        load_xk3(&p, file);
    } else {
        strcpy(why[0], "This file is not of Generation 3.");
        return false;
    }
    derive(&p);
    if (fault == NULL && (p.bad_egg || !p.valid)) {
        fault = "The file is damaged.";
    }
    if (fault == NULL && p.egg) {
        strcpy(why[0], "Colosseum cannot hold an egg.");
        return false;
    }
    if (fault == NULL) {
        fault = find_fault(&p);
    }
    if (fault != NULL) {
        strcpy(why[0], "This Pokemon is not legal.");
        strncpy(why[1], fault, LEGAL_TEXT - 1);
        why[1][LEGAL_TEXT - 1] = '\0';
        return false;
    }
    // The save has a table of these too, which a file does not bring along.
    if (p.shadow != 0 && p.purification != PURIFIED) {
        strcpy(why[0], "It is still a Shadow Pokemon.");
        strcpy(why[1], "Purify it first.");
        return false;
    }
    save_record(&p, record);
    return true;
}
