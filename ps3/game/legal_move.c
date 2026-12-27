// The moves a Pokemon can have: PKHeX's LearnVerifier, LearnGroup3, MoveBreed3 and ChainBreedLegality.
#include <string.h>

#include "legal_data.h"

enum { EGG_LEVEL = 5, NO_EGGS = 15, DITTO_EGGS = 13 };

typedef struct Moves {
    const u16* m; // level << 9 | move
    int count;
} Moves;

static u16 move_of(u16 m)
{
    return m & 0x1FF;
}

static Moves learnset(int game, u16 species)
{
    Moves l;

    l.m = &legal_learn[legal_learn_at[game][species]];
    l.count = legal_learn_at[game][species + 1] - legal_learn_at[game][species];
    return l;
}

static int learn_index(Moves l, u16 move)
{
    int i;

    for (i = 0; i < l.count && move_of(l.m[i]) != move; i++) {
    }
    return i < l.count ? i : -1;
}

static int learn_level(int game, u16 species, u16 move)
{
    const Moves l = learnset(game, species);
    const int i = learn_index(l, move);

    return i >= 0 ? l.m[i] >> 9 : -1;
}

// Learnset.GetBaseEggMoves: what a new egg of this species knows.
static Moves base_moves(int game, u16 species)
{
    Moves l = learnset(game, species);
    int n = 0;

    while (n < l.count && l.m[n] >> 9 <= EGG_LEVEL) {
        n++;
    }
    if (n > 4) {
        l.m += n - 4;
        n = 4;
    }
    l.count = n;
    return l;
}

static int index_of(const u16* list, int count, u16 move)
{
    int i;

    for (i = 0; i < count && list[i] != move; i++) {
    }
    return i < count ? i : -1;
}

static bool is_egg_move(u16 species, u16 move)
{
    return index_of(&legal_egg[legal_egg_at[species]], legal_egg_at[species + 1] - legal_egg_at[species], move) >= 0;
}

static bool by_machine(int game, u16 species, u16 move)
{
    const int i = index_of(legal_machines, LEGAL_MACHINES, move);

    return i >= 0 && ((legal_personal[species].machines[game > GAME_FR ? GAME_FR : game][i / 32] >> (i % 32)) & 1);
}

static bool by_tutor(u16 species, u16 move, int tutors)
{
    const int i = index_of(legal_tutors, tutors, move);

    return i >= 0 && ((legal_personal[species].tutors >> i) & 1);
}

// The tutors of XD.
static bool by_xd_tutor(u16 species, u16 move)
{
    static const u16 of_mew[6] = { 185, 252, 95, 101, 272, 192 };
    static const u16 of_all[3] = { 120, 143, 171 };
    int i = index_of(of_all, 3, move);

    return (species == SPECIES_MEW && index_of(of_mew, 6, move) >= 0)
           || (i >= 0 && ((legal_xd_tutors[species] >> i) & 1));
}

static bool can_learn(const Evo* e, u16 move)
{
    static const u8 games[GAMES] = { GAME_E, GAME_RS, GAME_FR, GAME_LG };
    int i;

    for (i = 0; i < GAMES; i++) {
        const int level = learn_level(games[i], e->species, move);

        if (level >= 0 && level <= e->max) {
            return true;
        }
    }
    return by_machine(GAME_E, e->species, move) || by_tutor(e->species, move, LEGAL_TUTORS)
           || by_xd_tutor(e->species, move) || (move == 307 && e->species == SPECIES_CHARIZARD)
           || (move == 308 && e->species == SPECIES_BLASTOISE) || (move == 338 && e->species == SPECIES_VENUSAUR);
}

static bool can_inherit(u16 species)
{
    const u8 r = legal_personal[species].ratio;

    return (r != 0 && r != 255) || species == SPECIES_NIDORAN_F || species == SPECIES_NIDORAN_M
           || species == SPECIES_VOLBEAT || species == SPECIES_ILLUMISE;
}

static void history_moves(const Pkm* p, const Enc* e, const Stages* s, u8 result[4])
{
    int i, j;

    for (i = 0; i < 4 && e->moves[i] != 0; i++) {
        j = index_of(p->moves, 4, e->moves[i]);
        if (j >= 0) {
            result[j] = LEARN_OK;
        }
    }
    for (j = 0; j < s->count; j++) {
        for (i = 0; i < 4; i++) {
            if (result[i] == LEARN_NONE && can_learn(&s->evo[j], p->moves[i])) {
                result[i] = LEARN_OK;
            }
        }
    }
    for (i = 3; i >= 0 && e->kind == ENC_EGG; i--) {
        if (result[i] != LEARN_NONE) {
            continue;
        }
        if (is_egg_move(e->species, p->moves[i])) {
            result[i] = LEARN_EGG_MOVE;
        } else if (can_inherit(e->species) && learn_level(e->game, e->species, p->moves[i]) >= 0) {
            result[i] = LEARN_INHERIT;
        } else if (p->moves[i] == MOVE_VOLT_TACKLE && e->species == SPECIES_PICHU && e->game == GAME_E) {
            result[i] = LEARN_OK;
        }
    }
    // A Shedinja has the move that Ninjask learns at the level of the evolution: only one.
    if (e->species == SPECIES_NINCADA && s->count == 2 && s->evo[0].species == SPECIES_SHEDINJA) {
        for (i = 0; i < 4 && (result[i] != LEARN_NONE || p->moves[i] != 0); i++) {
            const int level = result[i] == LEARN_NONE ? learn_level(GAME_E, SPECIES_NINJASK, p->moves[i]) : -1;

            if (level >= s->evo[1].min && level <= s->evo[1].max) {
                result[i] = LEARN_SHEDINJA;
                break;
            }
        }
    }
}

bool legal_moves(const Pkm* p, const Enc* e, const Stages* s, u8 result[4])
{
    int i, j;

    memset(result, LEARN_NONE, 4);
    if (e->species == SPECIES_SMEARGLE) {
        for (i = 0; i < 4; i++) {
            const u16 m = p->moves[i];

            result[i] = m == 0 || (m <= MAX_MOVE && !(legal_move_pp[m] & 0x80)) ? LEARN_OK : LEARN_NONE;
        }
    } else {
        for (i = 3; i >= 0 && p->moves[i] == 0; i--) {
            result[i] = LEARN_OK;
        }
        history_moves(p, e, s, result);
    }
    for (i = 0; i < 4; i++) {
        for (j = i + 1; j < 4; j++) {
            if (p->moves[i] != 0 && p->moves[j] == p->moves[i]) {
                result[i] = LEARN_DUPLICATE;
            } else if (p->moves[i] == 0 && p->moves[j] != 0) {
                result[i] = LEARN_EMPTY_WRONG;
            }
        }
    }
    if (p->moves[0] == 0) {
        result[0] = LEARN_EMPTY_WRONG;
    }
    for (i = 0; i < 4 && result[i] != LEARN_NONE && result[i] < LEARN_DUPLICATE; i++) {
    }
    return i == 4;
}

// Chain breeding: a father that knows all of the egg's inherited moves, or that hatched with them itself.
enum { CHAIN_DEPTH = 10, CHAIN_BASE = 1, CHAIN_INHERIT = 2 };

typedef struct Chain {
    int game;
    u16 species[CHAIN_DEPTH];
    u16 moves[CHAIN_DEPTH][4];
} Chain;

static bool chain_egg(Chain* c, u16 species, const u16* moves, int count, int depth);

static bool learns_directly(int game, u16 species, u16 move)
{
    return learn_level(game, species, move) >= 0 || by_machine(game, species, move) || by_tutor(species, move, 15);
}

static bool learns_in_line(const Chain* c, u16 species, u16 move)
{
    u16 later[8], before;
    int n, i;

    if (species == SPECIES_SMEARGLE) {
        return move <= MAX_MOVE && !(legal_move_pp[move] & 0x80);
    }
    for (before = species; before != 0; before = legal_evolves_from(before)) {
        if (learns_directly(c->game, before, move)) {
            return true;
        }
    }
    n = legal_evolutions_of(species, later, 8);
    for (i = 0; i < n; i++) {
        if (learns_directly(c->game, later[i], move)) {
            return true;
        }
    }
    return learns_directly(GAME_RS, species, move);
}

static bool child_flags(int game, u16 species, const u16* moves, int count, u8 flags[4])
{
    const bool inherit = can_inherit(species);
    const Moves base = base_moves(game, species);
    int i;

    for (i = 0; i < count; i++) {
        flags[i] = learn_index(base, moves[i]) >= 0 ? CHAIN_BASE : 0;
        if (is_egg_move(species, moves[i]) || (inherit && learn_level(game, species, moves[i]) >= 0)
            || by_machine(game == GAME_RS ? GAME_E : game, species, moves[i])) {
            flags[i] |= CHAIN_INHERIT;
        }
        if (flags[i] == 0) {
            return false;
        }
    }
    return true;
}

static bool father_knows(Chain* c, u16 father, const u16* moves, int count, int depth)
{
    u16 pending[4], egg = father, split = 0, before;
    u8 flags[4];
    int n = 0, i;

    for (i = 0; i < count; i++) {
        if (!learns_in_line(c, father, moves[i])) {
            pending[n++] = moves[i];
        }
    }
    if (n == 0) {
        return true;
    }
    for (before = father; before != 0; before = legal_evolves_from(before)) {
        egg = before;
        if (split == 0 && (before == SPECIES_MARILL || before == SPECIES_WOBBUFFET)) {
            split = before;
        }
    }
    return (child_flags(c->game, egg, pending, n, flags) && chain_egg(c, egg, pending, n, depth))
           || (split != 0 && split != egg && child_flags(c->game, split, pending, n, flags)
               && chain_egg(c, split, pending, n, depth));
}

static bool shares_eggs(const LegalPersonal* a, const LegalPersonal* b)
{
    return a->egg1 == b->egg1 || a->egg2 == b->egg1 || a->egg1 == b->egg2 || a->egg2 == b->egg2;
}

static bool find_father(Chain* c, u16 species, const u16* moves, int count, int depth)
{
    u16 later[8], mother = species, father;
    const int n = legal_evolutions_of(species, later, 8);
    const LegalPersonal* m;
    int i;

    if (species == SPECIES_NIDORAN_M) {
        mother = SPECIES_NIDORAN_F;
    } else if (species == SPECIES_VOLBEAT) {
        mother = SPECIES_ILLUMISE;
    } else if (legal_personal[species].egg1 == NO_EGGS) {
        for (i = 0; i < n && legal_personal[later[i]].egg1 == NO_EGGS; i++) {
        }
        mother = i < n ? later[i] : species;
    }
    m = &legal_personal[mother];
    if (m->ratio == 255 || m->ratio == 0 || m->egg1 == NO_EGGS) {
        for (i = 0; i < n; i++) {
            if (father_knows(c, later[i], moves, count, depth)) {
                return true;
            }
        }
        return false;
    }
    for (father = 1; father <= MAX_SPECIES; father++) {
        const LegalPersonal* f = &legal_personal[father];

        if (f->egg1 != 0 && f->egg1 != DITTO_EGGS && f->egg1 != NO_EGGS && f->ratio < 254 && shares_eggs(m, f)
            && father_knows(c, father, moves, count, depth)) {
            return true;
        }
    }
    return false;
}

static bool base_count_ok(int n, const u16* moves, int count, Moves base, const u8 flags[4])
{
    int i;

    for (i = 0; i < n; i++) {
        if (!(flags[i] & CHAIN_BASE) || moves[i] != move_of(base.m[base.count - n + i])) {
            return false;
        }
    }
    for (i = n; i < count; i++) {
        if (!(flags[i] & CHAIN_INHERIT)
            || ((flags[i] & CHAIN_BASE) && i < count - base.count + learn_index(base, moves[i]) + n)) {
            return false;
        }
    }
    return true;
}

static bool chain_egg(Chain* c, u16 species, const u16* moves, int count, int depth)
{
    const Moves base = base_moves(c->game, species);
    u16 list[4] = { 0 };
    u8 flags[4];
    int i;

    if (depth >= CHAIN_DEPTH || !child_flags(c->game, species, moves, count, flags)) {
        return false;
    }
    memcpy(list, moves, (size_t) count * sizeof(*moves));
    for (i = 0; i < depth; i++) {
        if (c->species[i] == species && memcmp(c->moves[i], list, sizeof(list)) == 0) {
            return false;
        }
    }
    c->species[depth] = species;
    memcpy(c->moves[depth], list, sizeof(list));
    for (i = 0; i <= count && i <= base.count; i++) {
        if (base_count_ok(i, list, count, base, flags)
            && (i == count || find_father(c, species, list + i, count - i, depth + 1))) {
            return true;
        }
    }
    return false;
}

// EggVerifier.VerifyEggBreedingChain.
bool legal_egg_moves_ok(const Pkm* p, const Enc* e, const u8 result[4])
{
    static Chain c;
    const bool level_too = legal_personal[e->species].ratio == 254 || e->species == SPECIES_NIDORAN_F
                           || e->species == SPECIES_NIDORAN_M || e->species == SPECIES_VOLBEAT
                           || e->species == SPECIES_ILLUMISE;
    u16 moves[4];
    int n = 0, i;

    for (i = 0; i < 4 && p->moves[i] != 0; i++) {
        if (result[i] == LEARN_EGG_MOVE || (level_too && result[i] == LEARN_INHERIT)) {
            moves[n++] = p->moves[i];
        }
    }
    if (n == 0 || (n == 1 && !level_too)) {
        return true;
    }
    c.game = e->game;
    return chain_egg(&c, e->species, moves, n, 0);
}
