// The random numbers behind a Pokemon's PID and IVs: PKHeX's MethodFinder, MethodCXD, MethodPokeSpot, LockFinder.
#include "legal_int.h"

#include <stddef.h>

#include "legal_data.h"

#define LC_MULT 0x41C64E6Du
#define LC_ADD 0x00006073u
#define LC_RMULT 0xEEB9EB65u
#define LC_RADD 0x0A3561A1u
#define XD_MULT 0x000343FDu
#define XD_ADD 0x00269EC3u
#define XD_RMULT 0xB9B33155u
#define XD_RADD 0xA170F641u
#define MAX_SEEDS 8

static u32 lc_next(u32 s)
{
    return s * LC_MULT + LC_ADD;
}

static u32 lc_prev(u32 s)
{
    return s * LC_RMULT + LC_RADD;
}

static u32 lc_next_n(u32 s, int n)
{
    while (n-- > 0) {
        s = lc_next(s);
    }
    return s;
}

static u32 lc_prev_n(u32 s, int n)
{
    while (n-- > 0) {
        s = lc_prev(s);
    }
    return s;
}

static u32 lc_next15(u32* s)
{
    *s = lc_next(*s);
    return (*s >> 16) & 0x7FFF;
}

static u32 lc_prev16(u32* s)
{
    *s = lc_prev(*s);
    return *s >> 16;
}

static u32 xd_next(u32 s)
{
    return s * XD_MULT + XD_ADD;
}

static u32 xd_prev(u32 s)
{
    return s * XD_RMULT + XD_RADD;
}

u32 legal_xd_next(u32 s, int n)
{
    while (n-- > 0) {
        s = xd_next(s);
    }
    return s;
}

static u32 xd_prev_n(u32 s, int n)
{
    while (n-- > 0) {
        s = xd_prev(s);
    }
    return s;
}

static u32 xd_next16(u32* s)
{
    *s = xd_next(*s);
    return *s >> 16;
}

static u32 xd_next15(u32* s)
{
    return xd_next16(s) & 0x7FFF;
}

static u32 xd_prev16(u32* s)
{
    *s = xd_prev(*s);
    return *s >> 16;
}

// The seeds before two outputs in a row (LCRNGReversal.GetSeeds). The inputs are in the high halves.
static int lc_seeds(u32* out, u32 first, u32 second)
{
    const u32 tmp = ((second * LC_RMULT - first) >> 16) * 0x7ED7u;
    const u32 lo = (tmp + 0x50F5A0Bu) >> 16, up = (tmp + 0x50F40B4u) >> 16;
    u32 low = (lo * 0xD33u) % 0x7ED7u;
    int n = 0;

    if (lo != up) {
        return 0;
    }
    do {
        const u32 s = lc_prev(second | low);

        if ((s & 0xFFFF0000u) == first) {
            out[n++] = lc_prev(s);
        }
    } while ((low += 0x7ED7u) < 0x10000u);
    return n;
}

// As lc_seeds, with one output between the two (LCRNGReversalSkip.GetSeeds).
static int lc_seeds_skip(u32* out, u32 first, u32 third)
{
    const u32 tmp = ((third * 0xDC6C95D9u - first) >> 16) * 0x6C31u;
    const u32 lo = (tmp + 0x20A4F729u) >> 16, up = (tmp + 0x20A49DE2u) >> 16;
    u32 low = (lo * 0xF11u) % 0x6C31u;
    int n = 0;

    if (lo != up) {
        return 0;
    }
    do {
        const u32 s = lc_prev_n(third | low, 2);

        if ((s & 0xFFFF0000u) == first) {
            out[n++] = lc_prev(s);
        }
    } while ((low += 0x6C31u) < 0x10000u);
    return n;
}

static int lc_add_iv_seeds(u32* out, int n, u32 low, u32 first, u32 second)
{
    low %= 0xC907u;
    do {
        u32 s = first | low;

        if ((lc_next(s) & 0x7FFF0000u) == second) {
            s = lc_prev(s);
            out[n++] = s;
            out[n++] = s ^ 0x80000000u;
        }
    } while ((low += 0xC907u) < 0x10000u);
    return n;
}

// LCRNGReversal.GetSeedsIVs: outputs whose top bit is not known.
static int lc_iv_seeds(u32* out, u32 first, u32 second)
{
    const u32 tmp = ((second - LC_MULT * first) >> 16) * 0xC907u;
    const u32 lo = ((tmp + 0x3443u) >> 15) * 0x67D3u, mi = lo + 0x67D3u, up = ((tmp + 0xC34Eu) >> 15) * 0x67D3u;
    int n = lc_add_iv_seeds(out, 0, lo, first, second);

    n = lc_add_iv_seeds(out, n, mi, first, second);
    return mi != up ? lc_add_iv_seeds(out, n, up, first, second) : n;
}

static int xd_add_seeds(u32* out, int n, u32 low, u32 first, u32 second)
{
    low = (low * 0x5F47u) % 0xE8D1u;
    do {
        const u32 s = xd_prev(second | low);

        if ((s & 0xFFFF0000u) == first) {
            out[n++] = xd_prev(s);
        }
    } while ((low += 0xE8D1u) < 0x10000u);
    return n;
}

// XDRNG.GetSeeds.
int legal_xd_seeds(u32* out, u32 first, u32 second)
{
    const uint64_t tmp = (uint64_t) ((first - second * XD_RMULT) >> 16) * 0xE8D1u;
    const u32 lo = (u32) ((tmp + 0x55FF8537u) >> 16), up = (u32) ((tmp + 0x55FFBC6Cu) >> 16);
    const int n = xd_add_seeds(out, 0, lo, first, second);

    return lo == up ? n : xd_add_seeds(out, n, up, first, second);
}

static int xd_add_iv_seeds(u32* out, int n, u32 low, u32 first, u32 second)
{
    low %= 0xE8D1u;
    do {
        u32 s = xd_prev(second | low);

        if ((s & 0x7FFF0000u) == first) {
            s = xd_prev(s);
            out[n++] = s;
            out[n++] = s ^ 0x80000000u;
        }
    } while ((low += 0xE8D1u) < 0x10000u);
    return n;
}

// XDRNG.GetSeedsIVs.
static int xd_iv_seeds(u32* out, u32 first, u32 second)
{
    const uint64_t tmp = (uint64_t) ((XD_RMULT * second - first) >> 16) * 0xE8D1u;
    const u32 lo = (u32) ((tmp + 0x1E694393u) >> 15) * 0x44C5u, mi = lo + 0x44C5u;
    const u32 up = (u32) ((tmp + 0x1E69FAC8u) >> 15) * 0x44C5u;
    int n = xd_add_iv_seeds(out, 0, lo, first, second);

    n = xd_add_iv_seeds(out, n, mi, first, second);
    return mi == up ? n : xd_add_iv_seeds(out, n, up, first, second);
}

static bool is_shiny(u32 id, u32 pid)
{
    const u32 x = pid ^ id;

    return ((x ^ (x >> 16)) & 0xFFFF) < 8;
}

static u32 id32(const Pkm* p)
{
    return ((u32) p->sid << 16) | p->tid;
}

bool legal_is_shiny(const Pkm* p)
{
    return is_shiny(id32(p), p->pid);
}

u8 legal_gender(u32 pid, u8 ratio)
{
    return ratio == 255 ? GENDERLESS : ratio == 254 ? FEMALE : ratio == 0 ? MALE : (pid & 0xFF) < ratio ? FEMALE : MALE;
}

static bool found(PidIv* out, int type, u32 seed)
{
    out->type = (u8) type;
    out->mutated = 0;
    out->seed = seed;
    return true;
}

// Methods 1, 2, 4, then 3. unown: PID_1_UNOWN - PID_1 for the halves of the PID in the other order.
static bool lc_match(u32 first, u32 second, u32 iv1, u32 iv2, int unown, PidIv* out)
{
    u32 seeds[MAX_SEEDS];
    int n = lc_seeds(seeds, first, second), i;

    for (i = 0; i < n; i++) {
        u32 s = lc_next_n(seeds[i], 2);

        if (iv1 == lc_next15(&s)) {
            if (iv2 == lc_next15(&s)) {
                return found(out, PID_1 + unown, seeds[i]);
            }
            if (iv2 == lc_next15(&s)) {
                return found(out, PID_4 + unown, seeds[i]);
            }
        } else if (iv1 == lc_next15(&s) && iv2 == lc_next15(&s)) {
            return found(out, PID_2 + unown, seeds[i]);
        }
    }
    n = lc_seeds_skip(seeds, first, second);
    for (i = 0; i < n; i++) {
        u32 s = lc_next_n(seeds[i], 3);

        if (iv1 == lc_next15(&s) && iv2 == lc_next15(&s)) {
            return found(out, PID_3 + unown, seeds[i]);
        }
    }
    return false;
}

static bool matches_ivs(u32 iv1, u32 iv2, u32 s)
{
    return iv1 == xd_next15(&s) && iv2 == xd_next15(&s);
}

static u32 xd_pid(u32* s)
{
    const u32 a = xd_next16(s);

    return (a << 16) | xd_next16(s);
}

// Colosseum draws again until its two starters are male and not shiny.
static u32 colo_starter_pid(u32* s, u32 id)
{
    u32 pid;

    do {
        pid = xd_pid(s);
    } while ((pid & 0xFF) < 31 || is_shiny(id, pid));
    return pid;
}

static bool colo_starter_match(const Pkm* p, u32 iv1, u32 iv2, PidIv* out)
{
    const bool umbreon = p->species == SPECIES_UMBREON;
    u32 seeds[MAX_SEEDS];
    int n, i;

    if (p->version != VER_CXD || (p->species != SPECIES_ESPEON && !umbreon) || p->met_level < (umbreon ? 26 : 25)) {
        return false;
    }
    n = legal_xd_seeds(seeds, (u32) p->tid << 16, (u32) p->sid << 16);
    for (i = 0; i < n; i++) {
        u32 s = legal_xd_next(seeds[i], 7), pid;

        if (umbreon && !matches_ivs(iv1, iv2, legal_xd_next(seeds[i], 4))) {
            continue;
        }
        pid = colo_starter_pid(&s, id32(p));
        if (!umbreon) {
            s = legal_xd_next(s, 2);
            if (!matches_ivs(iv1, iv2, s)) {
                continue;
            }
            s = legal_xd_next(s, 3);
            pid = colo_starter_pid(&s, id32(p));
        }
        if (pid == p->pid) {
            return found(out, PID_COLO_STARTER, seeds[i]);
        }
    }
    return false;
}

static bool xd_match(const Pkm* p, u32 iv1, u32 iv2, PidIv* out)
{
    const u32 top = p->pid & 0xFFFF0000u, bot = p->pid << 16, tsv = (u32) (p->tid ^ p->sid) >> 3;
    u32 seeds[MAX_SEEDS];
    const int n = legal_xd_seeds(seeds, top, bot);
    int i;

    for (i = 0; i < n; i++) {
        u32 b = xd_prev(seeds[i]), a = xd_prev(b), p1, p2;

        if (((a >> 16) & 0x7FFF) == iv1 && ((b >> 16) & 0x7FFF) == iv2) {
            return found(out, PID_CXD, xd_prev(a));
        }
        if ((top ^ bot) >> 19 == tsv || (seeds[i] ^ b) >> 19 != tsv) {
            continue; // no draw before this one, as only a shiny one is drawn again
        }
        p1 = b;
        do {
            b = xd_prev(a);
            a = xd_prev(b);
            if (((a >> 16) & 0x7FFF) == iv1 && ((b >> 16) & 0x7FFF) == iv2) {
                return found(out, PID_CXD_ANTI, xd_prev(a));
            }
            p2 = xd_prev(p1);
            p1 = xd_prev(p2);
        } while ((p2 ^ p1) >> 19 == tsv);
    }
    return false;
}

static bool roamer_match(const Pkm* p, PidIv* out)
{
    u32 seeds[MAX_SEEDS];
    int n, i;

    if (p->iv32 > 0xFF) {
        return false;
    }
    n = lc_seeds(seeds, p->pid << 16, p->pid & 0xFFFF0000u);
    for (i = 0; i < n; i++) {
        if (p->iv32 == ((lc_next_n(seeds[i], 3) >> 16) & 0xFF)) {
            return found(out, PID_ROAMER, seeds[i]);
        }
    }
    return false;
}

static bool channel_match(const Pkm* p, PidIv* out)
{
    const u32 bot = p->pid << 16, undo = (p->pid >> 16) ^ 0x8000;
    u32 top = p->pid & 0xFFFF0000u, seeds[MAX_SEEDS];
    int n, i, j;

    if (p->version != VER_R && p->version != VER_S) {
        return false;
    }
    if ((undo > 7 ? 0u : 1u) != ((bot >> 16) ^ p->sid ^ 40122u)) {
        top = undo << 16;
    }
    n = legal_xd_seeds(seeds, top, bot);
    for (i = 0; i < n; i++) {
        u32 s = legal_xd_next(seeds[i], 4), ivs = 0;

        if ((s >> 31) + 1 != p->version) {
            continue;
        }
        s = xd_next(s);
        if (s >> 31 != p->ot_gender) {
            continue;
        }
        for (j = 0; j < 6; j++) {
            s = xd_next(s);
            ivs |= (s >> 27) << (j * 5);
        }
        if (ivs == p->iv32 && seeds[i] >> 16 == p->sid) {
            return found(out, PID_CHANNEL, xd_prev(seeds[i]));
        }
    }
    return false;
}

static u32 psv(u32 pid)
{
    return ((pid >> 16) ^ (pid & 0xFFFF)) >> 3;
}

static u32 arng_prev(u32 s)
{
    return s * 0x9638806Du + 0x69C77F93u;
}

static bool anti_shiny_4_match(const Pkm* p, u32 iv1, u32 iv2, PidIv* out)
{
    u32 pid = arng_prev(p->pid), seeds[MAX_SEEDS];
    const u32 original = psv(pid);
    int round, n, i;

    if (original == psv(p->pid)) {
        return false;
    }
    for (round = 0; round < 3; round++) {
        n = lc_seeds(seeds, pid << 16, pid & 0xFFFF0000u);
        for (i = 0; i < n; i++) {
            u32 s = lc_next_n(seeds[i], 2);

            if (iv1 == lc_next15(&s) && iv2 == lc_next15(&s)) {
                return found(out, PID_ANTI_SHINY_4, seeds[i]);
            }
        }
        pid = arng_prev(pid);
        if (psv(pid) != original) {
            break;
        }
    }
    return false;
}

static u32 anti_shiny_pid(u32 a, u32 b, u32 id_xor)
{
    return ((a ^ (id_xor ^ b)) << 16) | b;
}

static bool bacd_match(const Pkm* p, u32 iv1, u32 iv2, PidIv* out)
{
    const u32 id_xor = p->tid ^ p->sid, pid = p->pid;
    u32 seeds[MAX_SEEDS];
    const int n = lc_iv_seeds(seeds, iv1 << 16, iv2 << 16);
    int i;

    for (i = 0; i < n; i++) {
        u32 s = seeds[i];
        const u32 b = s >> 16, a = lc_prev16(&s), expect = (a << 16) | b;
        int type = PID_BACD;

        if (expect != pid && !is_shiny(id_xor, pid)) {
            if (((expect + 8) & 0xFFFFFFF8u) == pid) {
                type = PID_BACD_A;
            } else if ((a & ~7u) != 0 && anti_shiny_pid(a, b, id_xor) == pid) {
                type = PID_BACD_AX;
            } else {
                const u32 x = lc_prev16(&s);

                if (x != pid >> 16 || (pid & 7) != (b & 7) || ((id_xor ^ x) & 0xFFF8) == (pid & 0xFFF8)) {
                    continue;
                }
                type = PID_BACD_ES;
            }
        } else if (expect != pid) {
            if ((pid & 7) == 0 && pid - expect < 8) {
                type = PID_BACD_EA;
            } else if ((a & ~7u) != 0 && (pid & 0xFFFF) == b && anti_shiny_pid(a, b, id_xor) >> 19 != pid >> 19) {
                type = PID_BACD_EAX;
            } else {
                const u32 x = lc_prev16(&s);

                if (x != pid >> 16 || ((x << 16) | ((id_xor ^ x) & 0xFFF8) | (b & 7)) != pid) {
                    continue;
                }
                type = PID_BACD_S;
            }
        }
        return found(out, type, lc_prev(s));
    }
    return false;
}

static bool chain_shiny_match(const Pkm* p, u32 iv1, u32 iv2, PidIv* out)
{
    const u32 pid = p->pid;
    u32 seeds[MAX_SEEDS];
    const int n = lc_iv_seeds(seeds, iv1 << 16, iv2 << 16);
    int i;

    for (i = 0; i < n; i++) {
        u32 s = seeds[i], lower;
        int bit = 15;

        do {
            if (((s >> 16) & 1) != ((pid >> bit) & 1)) {
                break;
            }
            s = lc_prev(s);
        } while (--bit != 2);
        if (bit != 2 || ((s >> 16) & 7) != ((pid >> 16) & 7)) {
            continue;
        }
        lower = lc_prev(s);
        if (((lower >> 16) & 7) == (pid & 7)
            && ((((pid & 0xFFFF) ^ p->tid ^ p->sid) & 0xFFF8) | ((s >> 16) & 7)) == pid >> 16) {
            return found(out, PID_CHAIN_SHINY, lc_prev_n(lower, 2));
        }
    }
    return false;
}

static bool is_shiny_5(const Pkm* p)
{
    const u32 low = p->pid & 0xFFFF;
    u32 expect;

    if (low > 0xFF) {
        return false;
    }
    expect = ((low ^ p->tid ^ p->sid) << 16) | low;
    if ((expect ^ p->pid) & 0x10000) {
        expect ^= 0x10000;
    }
    return expect == p->pid;
}

static bool is_cute_charm(const Pkm* p)
{
    u16 species = p->species;
    u8 gender = p->gender, ratio;

    if (p->pid > 0xFF) {
        return false;
    }
    if (species == SPECIES_SHEDINJA) {
        species = SPECIES_NINCADA;
        gender = legal_gender(p->pid, 127);
    } else if ((species == SPECIES_MARILL || species == SPECIES_AZUMARILL) && p->pid >= 0xC8 && p->pid <= 0xE0) {
        species = SPECIES_AZURILL;
        gender = MALE;
    }
    ratio = legal_personal[species].gender_hgss;
    if (ratio >= 254) {
        return false;
    }
    if (gender == MALE) {
        return p->pid == 25u * (ratio / 25u + 1) + p->pid % 25;
    }
    return gender == FEMALE && p->pid < 25;
}

static u32 pokewalker_pid(const Pkm* p, u32 nature, u8 gender, u8 ratio)
{
    u32 pid = ((((u32) p->tid ^ p->sid) >> 8) ^ 0xFF) << 24;

    pid += nature - pid % 25;
    if (ratio == 0 || ratio >= 254 || gender == legal_gender(pid, ratio)) {
        return pid;
    }
    if (gender == MALE) {
        pid += ((ratio - (pid & 0xFF)) / 25 + 1) * 25;
        return (nature & 1) != (pid & 1) ? pid + 25 : pid;
    }
    pid -= (((pid & 0xFF) - ratio) / 25 + 1) * 25;
    return (nature & 1) != (pid & 1) ? pid - 25 : pid;
}

static bool is_pokewalker(const Pkm* p)
{
    const u32 mid = p->pid & 0x00FFFF00, nature = p->pid % 25;

    if ((mid != 0 && mid != 0x00FFFF00) || nature == 24) {
        return false;
    }
    if (pokewalker_pid(p, nature, p->gender, p->ratio) == p->pid) {
        return true;
    }
    // Azurill has another gender ratio than Marill.
    return p->gender == MALE && (p->species == SPECIES_MARILL || p->species == SPECIES_AZUMARILL)
           && legal_gender(p->pid, 191) == FEMALE && pokewalker_pid(p, nature, FEMALE, 191) == p->pid;
}

PidIv legal_pid_analyze(const Pkm* p)
{
    const u32 iv1 = p->iv32 & 0x7FFF, iv2 = p->iv32 >> 15, top = p->pid & 0xFFFF0000u, bot = p->pid << 16;
    PidIv v = { PID_NONE, 0, 0 };

    if (lc_match(bot, top, iv1, iv2, 0, &v)
        || (p->species == SPECIES_UNOWN && lc_match(top, bot, iv1, iv2, PID_1_UNOWN - PID_1, &v))
        || colo_starter_match(p, iv1, iv2, &v) || xd_match(p, iv1, iv2, &v) || roamer_match(p, &v)
        || channel_match(p, &v) || anti_shiny_4_match(p, iv1, iv2, &v) || bacd_match(p, iv1, iv2, &v)) {
        return v;
    }
    if (legal_is_shiny(p)) {
        if (chain_shiny_match(p, iv1, iv2, &v)) {
            return v;
        }
        // PKHeX asks for the one of generation 5 first, but both give the same verdict here.
        v.type = is_shiny_5(p) ? PID_SHINY_5 : is_cute_charm(p) ? PID_CUTE_CHARM : PID_NONE;
    } else if (is_cute_charm(p)) {
        v.type = PID_CUTE_CHARM;
    }
    if (v.type == PID_NONE && is_pokewalker(p)) {
        v.type = PID_POKEWALKER;
    }
    return v;
}

bool legal_starter_xd(const Pkm* p)
{
    u32 seeds[MAX_SEEDS];
    const int n = legal_xd_seeds(seeds, (u32) p->tid << 16, (u32) p->sid << 16);
    int i;

    for (i = 0; i < n; i++) {
        u32 s = legal_xd_next(seeds[i], 7);

        if (matches_ivs(p->iv32 & 0x7FFF, p->iv32 >> 15, legal_xd_next(seeds[i], 4)) && xd_pid(&s) == p->pid) {
            return true;
        }
    }
    return false;
}

static bool poke_spot_animation(u32 s, u32* origin)
{
    u32 a = xd_prev16(&s) % 10;

    if (a >= 5 || a == 3) {
        a = xd_prev16(&s) % 10;
        if (a < 5 || a == 8) {
            s = xd_prev_n(s, 3);
            if ((s >> 16) % 10 != 8) {
                return false;
            }
        }
    }
    *origin = xd_prev(s);
    return true;
}

// MethodPokeSpot.TryGetOriginSeeds.
bool legal_poke_spot(const Pkm* p, const Enc* e)
{
    u32 seeds[MAX_SEEDS], origin;
    int n = legal_xd_seeds(seeds, p->pid & 0xFFFF0000u, p->pid << 16), i;

    for (i = 0; i < n; i++) {
        const u32 roll = (seeds[i] >> 16) % 100;

        if (e->slot == (roll <= 50 ? 0 : roll <= 85 ? 1 : 2)) {
            break;
        }
    }
    if (i == n) {
        return false;
    }
    n = xd_iv_seeds(seeds, (p->iv32 & 0x7FFF) << 16, (p->iv32 >> 15) << 16);
    for (i = 0; i < n; i++) {
        if (poke_spot_animation(xd_prev_n(seeds[i], 6), &origin)
            && p->met_level == e->min + (xd_prev_n(seeds[i], 2) >> 16) % (1u + e->max - e->min)) {
            return true;
        }
    }
    return false;
}

// TeamLockResult: the Pokemon of the same trainer that the game made before the shadow one, back from its seed.
#define NOT_FORCED 0xFFFFFFFFu
#define MAX_TEAM 6
#define MAX_FRAMES 4096

typedef struct Lock {
    const LegalLock* specs;
    int count, depth;
    u32 tsv, rcsv;
    u32 team[MAX_TEAM];
    int frames;
    u32 last;
    u16 values[MAX_FRAMES];
} Lock;

static u32 frame(Lock* l, int i)
{
    // Not reached: a search ends after some hundred frames.
    if (i >= MAX_FRAMES) {
        return 0;
    }
    while (i >= l->frames) {
        l->last = xd_prev(l->last);
        l->values[l->frames++] = (u16) (l->last >> 16);
    }
    return l->values[i];
}

static u32 frame_pid(Lock* l, int i)
{
    return (frame(l, i + 1) << 16) | frame(l, i);
}

static bool matches_lock(const LegalLock* k, u32 pid)
{
    if (k->state != 0 && k->nature == 0) {
        return true;
    }
    return (k->gender == 2 || k->gender == ((pid & 0xFF) < k->ratio ? 1 : 0)) && k->nature == pid % 25;
}

static bool verify_team(Lock* l, int at)
{
    const u32 cpu = (frame(l, at + 1) ^ frame(l, at)) >> 3;
    int i;

    if (l->rcsv != NOT_FORCED && l->rcsv != cpu) {
        return false;
    }
    for (i = l->depth - 1; i >= 0; i--) {
        if (psv(l->team[i]) == cpu && (l->specs[i].state == 0 || l->tsv != NOT_FORCED)) {
            return false;
        }
    }
    return true;
}

static bool find_lock_seed(Lock* l, int at, const LegalLock* prior);

static bool try_frame(Lock* l, u32 pid, int next, const LegalLock* k)
{
    bool ok;

    l->team[l->depth++] = pid;
    ok = find_lock_seed(l, next, k);
    l->depth--;
    return ok;
}

static bool single_lock(Lock* l, int at, const LegalLock* k)
{
    const int used = k->state > 1 ? 5 : 7;
    const u32 pid = frame_pid(l, at);
    bool forced = false;
    int start;

    if (!matches_lock(k, pid)) {
        return false;
    }
    if (try_frame(l, pid, at + used, k)) {
        return true;
    }
    for (start = 2; start < MAX_FRAMES - 64; start += 2) {
        const u32 sv = (frame(l, start + 1) ^ frame(l, start)) >> 3;

        if (sv != l->tsv && l->rcsv != NOT_FORCED) {
            if (sv == l->rcsv) {
                forced = true;
                continue; // PKHeX stays at this frame for ever here
            }
            if (forced) {
                l->rcsv = NOT_FORCED;
            }
            return false;
        }
        if (try_frame(l, pid, start + used, k)) {
            return true;
        }
    }
    return false;
}

static bool all_locks(Lock* l, const int start, const LegalLock* k, const LegalLock* prior)
{
    const int used = k->state > 1 ? 5 : 7;
    bool forced = false;
    int at;

    for (at = start; at < MAX_FRAMES - 64; at += 2) {
        const int before = at - 7;
        u32 pid;

        if (before > start) {
            const u32 upper = frame(l, before + 1), lower = frame(l, before), sv = (upper ^ lower) >> 3;

            if (sv != l->tsv && matches_lock(prior, (upper << 16) | lower)) {
                if (l->rcsv == NOT_FORCED) {
                    l->rcsv = sv; // this one is out if the trainer's ID made it shiny
                    forced = true;
                } else if (sv != l->rcsv) {
                    if (forced) {
                        l->rcsv = NOT_FORCED;
                    }
                    return false;
                }
            }
        }
        pid = frame_pid(l, at);
        if (matches_lock(k, pid) && try_frame(l, pid, at + used, k)) {
            return true;
        }
    }
    return false;
}

static bool find_lock_seed(Lock* l, int at, const LegalLock* prior)
{
    const LegalLock* k;

    if (l->depth == l->count) {
        return verify_team(l, at);
    }
    k = &l->specs[l->count - 1 - l->depth];
    return prior == NULL || prior->state != 0 ? single_lock(l, at, k) : all_locks(l, at, k, prior);
}

bool legal_shadow_locks(const Enc* e, u32 seed, const Pkm* p)
{
    static Lock l;
    const bool xd = e->kind == ENC_XD_SHADOW;
    int t;

    if (xd && legal_is_shiny(p)) {
        return false;
    }
    for (t = 0; t < e->team_count; t++) {
        const LegalTeam* team = &legal_teams[e->teams + t];

        l.specs = &legal_locks[team->first];
        l.count = team->count;
        l.depth = 0;
        l.tsv = xd ? (u32) (p->tid ^ p->sid) >> 3 : NOT_FORCED;
        l.rcsv = NOT_FORCED;
        l.last = xd_prev_n(seed, 2);
        l.values[0] = (u16) (l.last >> 16);
        l.frames = 1;
        if (find_lock_seed(&l, 0, NULL)) {
            return true;
        }
    }
    return e->team_count == 0;
}

static u32 gender_d3(u32 s)
{
    return ((s >> 16) / 3) & 1;
}

// EncounterGift3.GiftGender3.
enum { OT_RECIPIENT, OT_0, OT_1, OT_ALGORITHM, OT_D3, OT_S3, OT_S7, OT_SG15, OT_D3_0, OT_D3_1 };

static bool event_gender(const Enc* e, u32 seed, const Pkm* p)
{
    const u32 s = lc_next_n(seed, 5);
    u32 expect;

    switch (e->ot_gender) {
    case OT_D3_0:
    case OT_D3_1:
        expect = gender_d3(lc_next(s));
        break;
    case OT_1:
        expect = 1;
        break;
    case OT_D3:
        expect = gender_d3(s);
        break;
    case OT_S3:
        expect = (s >> 19) & 1;
        break;
    case OT_S7:
        expect = ((s >> 23) & 1) ^ 1;
        break;
    case OT_SG15:
        expect = lc_next(s) >> 31;
        break;
    default:
        expect = 0;
        break;
    }
    return p->ot_gender == expect;
}

// PCJPFifthAnniversary: which egg its table gave for a random number.
static bool fifth_anniversary(const Enc* e, u32 origin, bool shiny)
{
    u32 s = origin, high, low, first, second, eighth, result;
    bool wish = false;
    int i;

    if (e->species == SPECIES_JIRACHI) {
        return true;
    }
    for (i = 0; i < 4; i++) {
        wish = wish || e->moves[i] == MOVE_WISH;
    }
    s = lc_next(s);
    high = s >> 16;
    low = lc_next(s) >> 16;
    first = ((high << 2) & 0xFFFF) + high;
    second = (low << 1) + (first >> 16);
    second += high + (second >> 16);
    result = (1000 * (second & 0xFFFF)) >> 16;
    eighth = result / 125;
    return (eighth >> 1) == ((((u32) e->species >> 2) + 1) & 3) && (eighth & 1) == wish
           && (eighth >> 1 == 0 && result % 125 >= 100) == shiny;
}

static bool mystry_mew(u32 s)
{
    int sub = 0;

    while (s > 0xFFFF && sub < 5) {
        s = lc_prev_n(s, 5);
        sub++;
    }
    if (s > 0xFFFF || sub == 5) {
        return false;
    }
    // PKHeX has a list of seeds, but it takes each one that is not before the list's first. Only the second sibling
    // of 0x6065 was given away.
    return s >= 0x0652 && (s != 0x6065 || sub == 2);
}

static bool channel_menu(u32 s)
{
    const u32 end = s >> 30;
    u32 seen = 1u << end;

    if (end == 0) {
        return false;
    }
    for (;;) {
        s = xd_prev(s);
        if (s >> 30 == end) {
            return false;
        }
        seen |= 1u << (s >> 30);
        if (seen >= 14) {
            return true;
        }
    }
}

static bool channel_jirachi(u32 seed)
{
    u32 s = xd_prev(seed);

    if (xd_prev16(&s) > 0x547A && xd_prev16(&s) > 0x4000 && channel_menu(xd_prev_n(s, 5))) {
        return true;
    }
    s = seed;
    if (xd_prev16(&s) <= 0x4000 && channel_menu(xd_prev_n(s, 5))) {
        return true;
    }
    s = seed;
    return xd_prev16(&s) <= 0x547A && xd_prev16(&s) > 0x4000 && channel_menu(xd_prev_n(s, 5));
}

// IRandomCorrelationEvent3.IsCompatibleReviseReset. As there, a match changes what the next gift sees.
bool legal_event_type(const Enc* e, PidIv* v, const Pkm* p)
{
    const int type = v->mutated != 0 ? v->mutated : v->type;
    const bool regular = type == PID_BACD || type == PID_BACD_A || type == PID_BACD_EA;
    bool ok;
    int to = PID_BACD_R;

    if (e->kind == ENC_GIFT_NY) {
        return type == PID_BACD_AX;
    }
    if (e->kind == ENC_GIFT_JP) {
        return (type == PID_BACD || type == PID_BACD_R)
               && p->ot_gender == (((lc_next_n(v->seed, 5) >> 23) & 1) ^ 1);
    }
    if ((type == PID_BACD_EA || type == PID_BACD_ES) && !(e->flags & ENCF_EGG)) {
        return false;
    }
    if (e->ot_gender != OT_ALGORITHM && e->ot_gender != OT_RECIPIENT && !(e->flags & ENCF_EGG)
        && !event_gender(e, v->seed, p)) {
        return false;
    }
    switch (e->method) {
    case PID_BACD_U:
        return type == PID_BACD;
    case PID_2:
        return type == PID_2 || type == PID_1 || type == PID_4;
    case PID_BACD_R:
        ok = type == PID_BACD && v->seed <= 0xFFFF;
        break;
    case PID_BACD_R_A:
        ok = regular && v->seed <= 0xFFFF;
        break;
    case PID_BACD_U_AX:
        ok = type == PID_BACD_AX;
        to = PID_BACD_AX;
        break;
    case PID_BACD_TA:
    case PID_BACD_TS: {
        const u32 origin = lc_prev_n(v->seed, 2);
        const bool shiny = e->method == PID_BACD_TS;

        ok = (shiny ? type == PID_BACD_S || type == PID_BACD_ES : regular) && origin <= 0xFFFF
             && fifth_anniversary(e, origin, shiny);
        break;
    }
    case PID_BACD_RBCD:
        ok = type == PID_BACD_S && v->seed <= 213;
        break;
    case PID_BACD_M:
        ok = type == PID_BACD && mystry_mew(v->seed);
        break;
    case PID_CHANNEL:
        ok = type == PID_CHANNEL && channel_jirachi(v->seed);
        to = PID_CHANNEL;
        break;
    default:
        return false;
    }
    if (ok) {
        v->mutated = (u8) to;
    }
    return ok;
}

bool legal_id_ruby(u16 tid, u16 sid)
{
    u32 seeds[MAX_SEEDS];

    return lc_seeds(seeds, (u32) sid << 16, (u32) tid << 16) > 0;
}

// MethodCXD.IsValidNameScreenEndSeed: the screen for the name draws balls, which use up more random numbers.
static bool name_screen(u32 s)
{
    enum { NO_BALL_ABOVE = 0x1999 };
    const bool p1 = s >> 16 > NO_BALL_ABOVE, p2 = xd_prev16(&s) > NO_BALL_ABOVE, p3 = xd_prev16(&s) > NO_BALL_ABOVE,
               p4 = xd_prev16(&s) > NO_BALL_ABOVE;

    return (p1 && p2 && p3 && p4) || (xd_prev16(&s) <= NO_BALL_ABOVE && name_screen(xd_prev(s)))
           || (xd_prev16(&s) <= NO_BALL_ABOVE && p1 && name_screen(xd_prev(s)))
           || (xd_prev16(&s) <= NO_BALL_ABOVE && p1 && p2 && name_screen(xd_prev(s)))
           || (xd_prev16(&s) <= NO_BALL_ABOVE && p1 && p2 && p3 && name_screen(xd_prev(s)));
}

bool legal_id_gamecube(u16 tid, u16 sid)
{
    u32 seeds[MAX_SEEDS];
    const int n = legal_xd_seeds(seeds, (u32) tid << 16, (u32) sid << 16);
    int i;

    for (i = 0; i < n; i++) {
        if (name_screen(seeds[i] * 0x251CC8E1u + 0x94750758u)) { // 1000 steps back
            return true;
        }
    }
    return false;
}
