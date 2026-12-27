// Where a Pokemon can be from: PKHeX's EvolutionChain, EncounterEnumerator3, EncounterGenerator3 and their 3GC twins.
#include <string.h>

#include "legal_data.h"

enum { HOW_NOT_REACHED = 255, HOW_TRADE = 5, HOW_TRADE_ITEM = 6, HOW_ITEM = 8, HOW_BEAUTY = 16 };
enum { EGG_LEVEL = 5, MAX_LEVEL = 100 };

u16 legal_version_bit(u8 version)
{
    return version >= VER_S && version <= VER_LG ? (u16) (1 << (version - 1)) : version == VER_CXD ? 0x80 : 0;
}

static const LegalEvolution* reverse(u16 species, int nth)
{
    int i;

    for (i = 0; i < legal_evolution_count; i++) {
        if (legal_evolutions[i].to == species && nth-- == 0) {
            return &legal_evolutions[i];
        }
    }
    return NULL;
}

u16 legal_evolves_from(u16 species)
{
    const LegalEvolution* v = reverse(species, 0);

    return v != NULL ? v->from : 0;
}

int legal_evolutions_of(u16 species, u16* out, int max)
{
    int i, n = 0;

    for (i = 0; i < legal_evolution_count && n < max; i++) {
        if (legal_evolutions[i].from == species) {
            out[n++] = legal_evolutions[i].to;
            n += legal_evolutions_of(legal_evolutions[i].to, out + n, max - n);
        }
    }
    return n;
}

static bool can_evolve(const LegalEvolution* v, const Pkm* p, u8 level, u8 min)
{
    if (v->method == HOW_TRADE || v->method == HOW_TRADE_ITEM || v->method == HOW_ITEM) {
        return true;
    }
    return !(v->method == HOW_BEAUTY && p->contest[BEAUTY] < v->argument) && level >= v->level
           && (v->up == 0 || (!(v->level == 0 && level < 2) && level >= min + v->up));
}

// EvolutionChain.GetOriginChain: the species and those that it was before.
static Stages origin_chain(const Pkm* p, u8 min, u8 max)
{
    Stages s;
    int i, nth;
    u8 up = 0, method = 0;

    memset(&s, 0, sizeof(s));
    s.count = 1;
    s.evo[0].species = p->species;
    s.evo[0].form = p->form;
    s.evo[0].max = max;
    while (s.count < MAX_STAGES) {
        const LegalEvolution* v = NULL;
        Evo* e = &s.evo[s.count];

        for (nth = 0; nth < 2; nth++) {
            v = reverse(e[-1].species, nth);
            if (v == NULL || can_evolve(v, p, max, min)) {
                break;
            }
            v = NULL;
        }
        if (v == NULL) {
            break;
        }
        e->species = v->from;
        e->form = p->form;
        e->max = max;
        e->min = v->level;
        e->up = v->up;
        e->method = v->method;
        s.count++;
    }
    for (i = s.count - 1; i >= 0; i--) {
        Evo* e = &s.evo[i];
        const Evo next = *e;

        e->min = e->max < min ? e->max : min;
        e->up = up;
        e->method = method;
        min = next.min > min ? next.min : min;
        up = next.up;
        method = next.method;
    }
    return s;
}

// EvolutionChain.GetEvolutionChainsAllGens: the stages after the encounter, with the levels of each.
Stages legal_history(const Pkm* p, const Enc* e)
{
    const u8 min = p->met_level > e->min ? p->met_level : e->min;
    Stages s = origin_chain(p, min, p->level), out;
    int i, j, start = 0, count = 0;

    memset(&out, 0, sizeof(out));
    for (i = 0; i < s.count && s.evo[i].species != e->species; i++) {
        s.evo[i].method = HOW_NOT_REACHED;
    }
    if (i == s.count) {
        return out;
    }
    s.count = i + 1;
    for (i = s.count - 1; i >= 1; i--) {
        const Evo from = s.evo[i];
        Evo* to = &s.evo[i - 1];

        for (j = 0; j < legal_evolution_count; j++) {
            const LegalEvolution* v = &legal_evolutions[j];

            if (v->from == from.species && v->to == to->species && can_evolve(v, p, p->level, from.min)) {
                const u8 least = from.min + v->up > v->level ? (u8) (from.min + v->up) : v->level;

                // What there is stays unless the new way needs no higher level.
                if (to->method == HOW_NOT_REACHED || (least + v->up <= to->min + to->up && p->level > to->max)) {
                    to->max = p->level;
                    to->method = v->method;
                    to->min = least;
                    to->up = v->up;
                }
                break;
            }
        }
        if (j == legal_evolution_count && to->method == HOW_NOT_REACHED) {
            break;
        }
    }
    for (i = 0; i < s.count; i++) {
        if (s.evo[i].method == HOW_NOT_REACHED) {
            start += count + 1;
            count = 0;
        } else {
            count++;
        }
    }
    for (i = 0; i < count; i++) {
        out.evo[i] = s.evo[start + i];
        if (i > 0) {
            if (out.evo[i].min > out.evo[i - 1].max - out.evo[i - 1].up) {
                break;
            }
            out.evo[i].max = out.evo[i - 1].max;
        }
    }
    out.count = i;
    return out;
}

static bool visited(const Stages* s, u16 species)
{
    int i;

    for (i = 0; i < s->count && s->evo[i].species != species; i++) {
    }
    return i < s->count;
}

bool legal_evolution_ok(const Pkm* p, const Enc* e, const Stages* s)
{
    return p->species == e->species || (visited(s, p->species) && visited(s, e->species));
}

bool legal_name_is(const u16* s, int len, u16 name, int language)
{
    const u16* t;
    int i;

    if (name == 0 || language <= 0 || language >= LEGAL_LANGUAGES) {
        return false;
    }
    t = &legal_text[legal_names[name][language]];
    for (i = 0; i < len && s[i] == t[i]; i++) {
    }
    return i == len && t[len] == 0;
}

static bool is_ascii(const u16* s, int len, const char* t)
{
    int i;

    for (i = 0; i < len && s[i] == (u8) t[i]; i++) {
    }
    return i == len && t[len] == '\0';
}

static bool is_safari(u8 location)
{
    return location == 57 || location == 136;
}

// WurmpleUtil.IsWurmpleEvoValid.
bool legal_wurmple_ok(const Pkm* p)
{
    const bool silcoon = (p->pid >> 16) % 10 <= 4;

    return p->species == SPECIES_SILCOON || p->species == SPECIES_BEAUTIFLY ? silcoon : !silcoon;
}

static bool gift_matches(const Enc* e, const Pkm* p, const Evo* evo)
{
    const bool hatched = (e->flags & ENCF_EGG) != 0;

    if (!(e->versions & legal_version_bit(p->version))) {
        return false;
    }
    if (!hatched
        && ((e->sid != 0xFFFF && e->sid != p->sid) || (e->tid != 0xFFFF && e->tid != p->tid)
            || ((e->ot_gender == 1 || e->ot_gender == 8) && p->ot_gender != 0)
            || ((e->ot_gender == 2 || e->ot_gender == 9) && p->ot_gender != 1)
            || (e->trainer != 0 && !legal_name_is(p->ot, p->ot_len, e->trainer, LANG_EN)))) {
        return false;
    }
    if (e->form != evo->form || (e->language != 0 ? e->language != p->language : !hatched && p->language == LANG_JP)
        || e->ball != p->ball || (((e->flags & ENCF_FATEFUL) != 0) != p->fateful && !hatched)) {
        return false;
    }
    return hatched || (e->met_level == p->met_level && e->location == p->met);
}

static bool ny_matches(const Enc* e, const Pkm* p)
{
    // Distribution3NY: which of the machines b, c and d gave each list.
    static const u8 machines[12] = { 3, 7, 3, 3, 3, 6, 6, 6, 4, 4, 4, 4 };
    const u8 m = machines[e->list];

    return (p->version == VER_R || p->version == VER_S) && p->sid == 0 && p->tid != 0 && p->tid < 3000
           && (((m & 1) && is_ascii(p->ot, p->ot_len, "PCNYb")) || ((m & 2) && is_ascii(p->ot, p->ot_len, "PCNYc"))
               || ((m & 4) && is_ascii(p->ot, p->ot_len, "PCNYd")))
           && p->language != LANG_JP && p->ball == BALL_POKE && p->met_level == e->min && p->met == 255;
}

static bool jp_matches(const Enc* e, const Pkm* p)
{
    static const u16 ids[6] = { 51126, 51224, 60114, 60227, 60321, 60505 };
    // The names of six shops; the last list was not in Sapporo.
    int i;

    if (p->version != VER_R || p->sid != 0 || p->tid != ids[e->list] || p->language != LANG_JP
        || p->ball != BALL_POKE || p->met_level != e->min || p->met != 255) {
        return false;
    }
    for (i = 0; i < (e->list == 5 ? 5 : 6); i++) {
        if (legal_name_is(p->ot, p->ot_len, e->trainer, i + 1)) {
            return true;
        }
    }
    return false;
}

static bool trade_matches(const Enc* e, const Pkm* p, const Evo* evo)
{
    int i;

    for (i = 0; i < 6; i++) {
        if (e->iv[i] != p->iv[i] || p->contest[i] < e->contest[i]) {
            return false;
        }
    }
    return p->pid == e->pid && p->tid == e->tid && p->sid == e->sid && evo->max >= e->min && evo->form == e->form
           && p->gender == e->gender && p->ot_gender == e->ot_gender;
}

static bool matches(const Enc* e, const Pkm* p, const Evo* evo)
{
    switch (e->kind) {
    case ENC_GIFT:
        return gift_matches(e, p, evo);
    case ENC_GIFT_NY:
        return ny_matches(e, p);
    case ENC_GIFT_JP:
        return jp_matches(e, p);
    case ENC_TRADE:
        return trade_matches(e, p, evo);
    case ENC_SLOT:
    case ENC_SWARM:
        return e->form == evo->form && p->met_level >= e->min && p->met_level <= e->max;
    case ENC_XD_SLOT:
        return true;
    case ENC_STATIC:
        if (e->flags & ENCF_EGG) {
            return p->met_level == 0 && p->level >= EGG_LEVEL;
        }
        if (e->flags & ENCF_ROAMER) {
            if (p->version <= VER_E ? p->met < 16 || p->met > 49 : p->met < 101 || p->met > 125) {
                return false;
            }
        } else if (p->met != e->location) {
            return false;
        }
        return p->met_level == e->min && (e->form == evo->form || e->species == SPECIES_DEOXYS);
    case ENC_COLO_GIFT:
        if (!(e->versions & legal_version_bit(p->version))) {
            return false;
        }
        break;
    case ENC_COLO_STARTER:
        if (p->gender != MALE) {
            return false;
        }
        break;
    case ENC_XD_TRADE:
        if (p->tid != e->tid) {
            return false;
        }
        break;
    case ENC_XD_SHADOW:
        if (p->met == 59 || (p->met >= 90 && p->met <= 92) || p->met == 113) {
            return p->met_level == e->min;
        }
        break;
    default:
        break;
    }
    return p->met == e->location && p->met_level == e->min;
}

int legal_rating(const Enc* e, const Pkm* p)
{
    const bool safari = p->ball == BALL_SAFARI, fateful = (e->flags & ENCF_FATEFUL) != 0;
    bool partial = false;

    switch (e->kind) {
    case ENC_STATIC:
        partial = safari != is_safari(e->location) || (e->ball == BALL_POKE && p->ball != BALL_POKE)
                  || fateful != p->fateful;
        break;
    case ENC_SLOT:
    case ENC_SWARM:
        partial = safari != is_safari(e->location)
                  || (e->species == SPECIES_WURMPLE && p->species != SPECIES_WURMPLE && !legal_wurmple_ok(p));
        break;
    case ENC_COLO_GIFT:
        // The bonus disc with the gifts in Ruby is Japanese.
        partial = p->ball != BALL_POKE || (e->versions == legal_version_bit(VER_R) && p->language != LANG_JP);
        break;
    case ENC_COLO_STARTER:
        if (p->ball == BALL_POKE && p->fateful) {
            return MATCH_ERRORS;
        }
        partial = p->ball != BALL_POKE;
        break;
    case ENC_COLO_SHADOW:
        partial = p->fateful || (e->ball != 0 && p->ball != e->ball);
        break;
    case ENC_XD_SHADOW:
        partial = !p->fateful || (e->ball != 0 && p->ball != e->ball);
        break;
    case ENC_XD_STATIC:
    case ENC_XD_TRADE:
        partial = p->ball != BALL_POKE;
        break;
    default:
        break;
    }
    return partial ? MATCH_PARTIAL : MATCH;
}

typedef struct Search {
    const Pkm* p;
    Stages chain;
    Candidates found;
    const Enc* deferred;
    int rating;
} Search;

static void add(Search* s, const Enc* e)
{
    if (s->found.count < MAX_CANDIDATES) {
        s->found.enc[s->found.count++] = e;
    }
}

static void try_set(Search* s, int set)
{
    const bool slots = (set >= SET_SWARM && set <= SET_SLOTS_LG) || set == SET_XD_SLOTS;
    int i, j;

    for (i = legal_sets[set]; i < legal_sets[set + 1]; i++) {
        const Enc* e = &legal_encounters[i];

        if (slots && e->location != s->p->met) {
            continue;
        }
        for (j = 0; j < s->chain.count && s->chain.evo[j].species != e->species; j++) {
        }
        if (j < s->chain.count && matches(e, s->p, &s->chain.evo[j])) {
            const int rating = legal_rating(e, s->p);

            if (rating == MATCH) {
                add(s, e);
            } else if (rating < s->rating) {
                s->deferred = e;
                s->rating = rating;
            }
        }
    }
}

static void add_egg(Search* s, Enc* e, u16 species)
{
    const u8 version = s->p->version;

    memset(e, 0, sizeof(*e));
    e->kind = ENC_EGG;
    e->species = species;
    e->versions = (u8) legal_version_bit(version);
    e->min = e->max = EGG_LEVEL;
    e->ball = BALL_POKE;
    e->flags = ENCF_EGG;
    e->game = version == VER_E ? GAME_E : version == VER_FR ? GAME_FR : version == VER_LG ? GAME_LG : GAME_RS;
    add(s, e);
}

static bool is_split_breed(u16 species)
{
    return species == SPECIES_MARILL || species == SPECIES_WOBBUFFET;
}

// Breeding.CanHatchAsEgg: not Ditto, Unown and the legendary ones.
static bool can_hatch(u16 species)
{
    return species != 132 && (species < 144 || species > 146) && species != 150 && species != 151
           && species != SPECIES_UNOWN && (species < 243 || species > 245) && (species < 249 || species > 251)
           && species < 377;
}

static void add_eggs(Search* s, Enc eggs[2])
{
    const Evo* low = &s->chain.evo[s->chain.count - 1];
    u16 species = low->species, before;

    if (low->min > EGG_LEVEL || low->max < EGG_LEVEL) {
        return;
    }
    while ((before = legal_evolves_from(species)) != 0) {
        species = before;
    }
    if ((species != low->species && !is_split_breed(low->species)) || !can_hatch(species) || low->form != 0) {
        return;
    }
    add_egg(s, &eggs[0], species);
    if (species == low->species) {
        if (s->chain.count < 2) {
            return;
        }
        low--;
    }
    if (is_split_breed(low->species)) {
        add_egg(s, &eggs[1], low->species);
    }
}

static void find_gba(Search* s, Enc eggs[2])
{
    static const u8 trades[6][3] = { { 0 }, { SET_TRADE_RS, SET_TRADE_E }, { SET_TRADE_RS, SET_TRADE_E },
                                     { SET_TRADE_E, SET_TRADE_E }, { SET_TRADE_FR, SET_TRADE_FRLG },
                                     { SET_TRADE_LG, SET_TRADE_FRLG } };
    static const u8 statics[6][2] = { { 0 }, { SET_STATIC_S, SET_STATIC_RSE }, { SET_STATIC_R, SET_STATIC_RSE },
                                      { SET_STATIC_E, SET_STATIC_RSE }, { SET_STATIC_FR, SET_STATIC_FRLG },
                                      { SET_STATIC_LG, SET_STATIC_FRLG } };
    static const u8 slots[6] = { 0, SET_SLOTS_S, SET_SLOTS_R, SET_SLOTS_E, SET_SLOTS_FR, SET_SLOTS_LG };
    const u8 v = s->p->version;
    const bool slot_first = s->p->ball == BALL_SAFARI;
    int turn;

    try_set(s, SET_COLO_R);
    try_set(s, SET_COLO_S);
    try_set(s, SET_WC3);
    if (s->p->language == LANG_EN) {
        try_set(s, SET_NY);
    } else if (s->p->language == LANG_JP) {
        try_set(s, SET_JP);
    }
    try_set(s, trades[v][0]);
    if (trades[v][1] != trades[v][0]) {
        try_set(s, trades[v][1]);
    }
    for (turn = 0; turn < 2; turn++) {
        if ((turn == 0) != slot_first) {
            try_set(s, statics[v][0]);
            try_set(s, statics[v][1]);
        } else {
            if (v <= VER_E) {
                try_set(s, SET_SWARM);
            }
            try_set(s, slots[v]);
        }
    }
    add_eggs(s, eggs);
}

static void find_gamecube(Search* s)
{
    try_set(s, SET_XD_TRADE);
    try_set(s, SET_COLO_SHADOW);
    try_set(s, SET_COLO_STARTER);
    try_set(s, SET_COLO_GIFT);
    try_set(s, SET_XD_SHADOW);
    try_set(s, SET_XD_GIFT);
    if (s->p->language == LANG_JP) {
        try_set(s, SET_EREADER);
    }
    try_set(s, SET_XD_SLOTS);
}

enum { TYPE_MATCH, TYPE_NOT_IDEAL, TYPE_MISMATCH };

// IRandomCorrelation.IsCompatible: does the encounter make this kind of PID?
static int type_match(const Enc* e, PidIv* v, const Pkm* p)
{
    const int t = v->type;
    bool ok;

    switch (e->kind) {
    case ENC_GIFT:
    case ENC_GIFT_NY:
    case ENC_GIFT_JP:
        ok = legal_event_type(e, v, p);
        break;
    case ENC_STATIC:
        if (p->version == VER_E) {
            ok = t == PID_1;
        } else if (e->flags & ENCF_ROAMER) {
            ok = t == PID_ROAMER || (t == PID_1 && p->iv32 <= 0xFF);
        } else if (t == PID_4 && (p->version == VER_R || p->version == VER_S || e->species == SPECIES_TOGEPI)) {
            return TYPE_NOT_IDEAL;
        } else {
            ok = t == PID_1;
        }
        break;
    case ENC_SLOT:
    case ENC_SWARM:
        ok = e->species == SPECIES_UNOWN ? t >= PID_1_UNOWN && t <= PID_4_UNOWN : t >= PID_1 && t <= PID_4;
        break;
    case ENC_COLO_GIFT:
    case ENC_XD_SHADOW:
        ok = t == PID_CXD || t == PID_CXD_ANTI;
        break;
    case ENC_XD_STATIC:
        ok = t == PID_CXD || t == PID_CXD_ANTI || (t == PID_COLO_STARTER && p->species == SPECIES_UMBREON);
        break;
    case ENC_COLO_SHADOW:
    case ENC_XD_TRADE:
        ok = t == PID_CXD;
        break;
    case ENC_COLO_STARTER:
        ok = t == PID_COLO_STARTER;
        break;
    case ENC_XD_SLOT:
        ok = t == PID_POKE_SPOT;
        break;
    default: // eggs and the trades of the GBA games
        ok = t == PID_NONE;
        break;
    }
    return ok ? TYPE_MATCH : TYPE_MISMATCH;
}

static bool ereader_locks(const Enc* e, const Pkm* p)
{
    u32 seeds[8];
    int n, i;

    if (p->iv32 != 0) {
        return false;
    }
    n = legal_xd_seeds(seeds, p->pid & 0xFFFF0000u, p->pid << 16);
    for (i = 0; i < n; i++) {
        if (legal_shadow_locks(e, legal_xd_next(seeds[i], 4), p)) {
            return true;
        }
    }
    return false;
}

// Deferrals of EncounterGenerator3, the best first.
enum { LATE_NOT_IDEAL = 1, LATE_BALL = 3, LATE_PID = 4, LATE_NONE = 5 };

void legal_candidates(const Pkm* p, Candidates* c)
{
    static Search s;
    static const Enc* slots[MAX_CANDIDATES];
    PidIv v = legal_pid_analyze(p);
    const Enc* late = NULL;
    int late_type = LATE_NONE, slot_count = 0, i;

    memset(&s, 0, sizeof(s));
    s.p = p;
    s.rating = MATCH_PARTIAL + 1;
    c->count = 0;
    c->last_has_wrong_pid = false;
    s.chain = origin_chain(p, p->met_level, p->level);
    if (p->version == VER_CXD) {
        find_gamecube(&s);
    } else if (p->version >= VER_S && p->version <= VER_LG) {
        find_gba(&s, c->eggs);
    }
    if (s.deferred != NULL) {
        add(&s, s.deferred);
    }
    for (i = 0; i < s.found.count; i++) {
        const Enc* e = s.found.enc[i];
        int type, why;

        if (e->kind == ENC_XD_SLOT && legal_poke_spot(p, e)) {
            v.type = PID_POKE_SPOT;
        }
        if (e->kind == ENC_COLO_SHADOW && e->location == 128) {
            type = ereader_locks(e, p) ? TYPE_MATCH : TYPE_MISMATCH;
        } else {
            type = type_match(e, &v, p);
            if (type == TYPE_MATCH && (e->kind == ENC_COLO_SHADOW || e->kind == ENC_XD_SHADOW)
                && !legal_shadow_locks(e, v.seed, p)) {
                type = TYPE_MISMATCH;
            }
        }
        why = type == TYPE_NOT_IDEAL ? LATE_NOT_IDEAL : type == TYPE_MISMATCH ? LATE_PID : 0;
        if (why == 0 && p->version != VER_CXD && p->ball == BALL_SAFARI && e->ball != BALL_SAFARI) {
            why = LATE_BALL;
        }
        if (why != 0) {
            if (why < late_type) {
                late = e;
                late_type = why;
            }
        } else if (e->kind == ENC_SLOT || e->kind == ENC_SWARM) {
            slots[slot_count++] = e;
        } else {
            c->enc[c->count++] = e;
        }
    }
    for (i = 0; i < slot_count && c->count < MAX_CANDIDATES; i++) {
        c->enc[c->count++] = slots[i];
    }
    if (late != NULL && c->count < MAX_CANDIDATES) {
        c->enc[c->count++] = late;
        c->last_has_wrong_pid = late_type == LATE_PID;
    }
}
