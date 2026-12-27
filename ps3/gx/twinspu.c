// The in-between picture's SPU program (twin_shared.h), after the Dusklight PS3 port's ps3/spu/twin.c. It reads the RSX
// commands of a picture and the last one's constants, and writes those half way between. TWIN_HOST: a PC test.
#include <stddef.h>
#include <string.h>

#include "twin_shared.h"
#include "vxspu_io.h"

#ifdef TWIN_HOST
typedef float V __attribute__((vector_size(16)));
#define TICKS() 0u
static inline V splat(float f) { return (V) { f, f, f, f }; }
static inline int same(V a, V b) { return memcmp(&a, &b, 16) == 0; }
#else
#pragma GCC optimize("O3")
#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#define TICKS() spu_read_decrementer()
typedef vec_float4 V;
static inline V splat(float f) { return spu_splats(f); }
static inline int same(V a, V b)
{
    return spu_extract(spu_gather(spu_cmpeq((vec_uint4) a, (vec_uint4) b)), 0) == 15;
}
#endif
#define job_get vxio_get
#define job_put vxio_put

static inline V vabs(V v)
{
#ifdef TWIN_HOST
    return (V) { v[0] < 0 ? -v[0] : v[0], v[1] < 0 ? -v[1] : v[1], v[2] < 0 ? -v[2] : v[2], v[3] < 0 ? -v[3] : v[3] };
#else
    return (V) spu_andc((vec_uint4) v, spu_splats(0x80000000u));
#endif
}

// Equal as numbers: -0 is 0.
static inline int equal(V a, V b)
{
#ifdef TWIN_HOST
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
#else
    return spu_extract(spu_gather(spu_cmpeq(a, b)), 0) == 15;
#endif
}

static inline int same4(const V* a, const V* b)
{
#ifdef TWIN_HOST
    return memcmp(a, b, 64) == 0;
#else
    vec_uint4 e = spu_and(spu_and(spu_cmpeq((vec_uint4) a[0], (vec_uint4) b[0]), spu_cmpeq((vec_uint4) a[1], (vec_uint4) b[1])),
                          spu_and(spu_cmpeq((vec_uint4) a[2], (vec_uint4) b[2]), spu_cmpeq((vec_uint4) a[3], (vec_uint4) b[3])));

    return spu_extract(spu_gather(e), 0) == 15;
#endif
}

// Rows (xfgen.h).
#define R_MTX 0
#define R_TEX 30 // texture matrices in the position matrix memory
#define R_NRM 64
#define R_POST 96
#define R_LIGHT 160
#define R_PROJ 200
#define R_CHAN 204
#define R_DQ 208
#define R_MIDX 211
#define R_TEV 215
_Static_assert(TWIN_ROWS == R_TEV + 12, "xfgen.h");

#define WIN 4096 // words of each stream window
#define SPAN 2112 // words: more than the longest command, and than a draw setup's constants
#define LOGQ 512 // 16-byte units of each log window

static TwinJob j __attribute__((aligned(128)));
static TwinResult res __attribute__((aligned(128)));
static TwinRec recs[TWIN_MAX_RECS + 2] __attribute__((aligned(128)));
static uint32_t old_key[TWIN_MAX_RECS + 4];
static uint32_t old_pos[TWIN_MAX_RECS + 4] __attribute__((aligned(128)));
static uint32_t new_pos[TWIN_MAX_RECS + 4] __attribute__((aligned(128)));
#define HASH 1024
static uint16_t head[HASH], next[TWIN_MAX_RECS + 2];
// Of each draw setup of the last picture: TAKEN by a match, MAIN when under its main camera, and from bit OLD_VIEW up the
// number of its camera.
enum { TAKEN = 1, MAIN = 2, OLD_VIEW = 2 };
_Static_assert(TWIN_VIEWS <= 64, "old_flags");
static uint8_t old_flags[TWIN_MAX_RECS + 2];

// The constants: this frame's (A), the last one's at the matching draw (B), what the RSX will have (R), and what blend
// makes for the draw at work (M).
static V A[TWIN_ROWS] __attribute__((aligned(128))), B[TWIN_ROWS] __attribute__((aligned(128)));
static V R[TWIN_ROWS], M[TWIN_ROWS];
static int r_valid;

static uint32_t in[WIN] __attribute__((aligned(128)));
static uint32_t in_base; // the place of in[0] in the stream
static uint32_t out[WIN + 64] __attribute__((aligned(128)));
static uint32_t out_n, out_done; // words in the window, words written
static V lo[LOGQ] __attribute__((aligned(128)));
static uint32_t lo_n, lo_done;
static V lb[LOGQ] __attribute__((aligned(128)));
static uint32_t lb_base, lb_n;

static float D[3][4] __attribute__((aligned(16))), H[3][4]; // from this camera's space to the last one's; half way
static float back[3][4] __attribute__((aligned(16))); // from half way to this camera's space
static float views[2][TWIN_VIEWS][3][4] __attribute__((aligned(16))); // this picture's cameras, the last one's
// For the draw at work. under: MAIN when it is under the main camera, else 0. F: the camera's move, D under the main one,
// else none.
static uint32_t under;
static const float I[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
static const float (*F)[4] = I;
static uint32_t failed;

static uint32_t word(uint32_t at)
{
    if (at - in_base >= WIN) {
        uint32_t n;

        in_base = at & ~3u;
        n = j.words - in_base;
        n = n < WIN ? n : WIN;
        job_get(in, j.stream_ea + in_base * 4, (n * 4 + 15) & ~15u);
    }
    return in[at - in_base];
}

// Makes the window hold the SPAN words from `at` (or up to the stream's end).
static inline void ensure(uint32_t at)
{
    if (at - in_base > WIN - SPAN) {
        uint32_t n;

        in_base = at & ~3u;
        n = j.words - in_base;
        n = n < WIN ? n : WIN;
        job_get(in, j.stream_ea + in_base * 4, (n * 4 + 15) & ~15u);
    }
}

// The four words from p on, which need not be aligned.
static inline V load4(const uint32_t* p)
{
#ifdef TWIN_HOST
    V v;

    memcpy(&v, p, 16);
    return v;
#else
    const vec_uchar16* q = (const vec_uchar16*) ((uint32_t) p & ~15u);
    const uint32_t by = (uint32_t) p & 15;

    return (V) spu_or(spu_slqwbyte(q[0], by), spu_rlmaskqwbyte(q[1], (int) by - 16));
#endif
}

// Stores v at p, which need not be aligned.
static inline void store4(uint32_t* p, V v)
{
#ifdef TWIN_HOST
    memcpy(p, &v, 16);
#else
    vec_uchar16* q = (vec_uchar16*) ((uint32_t) p & ~15u);
    const int by = (int) ((uint32_t) p & 15);
    const vec_uchar16 turned = spu_rlqwbyte((vec_uchar16) v, -by);
    const vec_uchar16 behind = spu_rlmaskqwbyte(spu_splats((unsigned char) 0xFF), -by);

    q[0] = spu_sel(q[0], turned, behind);
    q[1] = spu_sel(turned, q[1], behind);
#endif
}

static uint32_t first[4] __attribute__((aligned(16))); // the output's first words, written last: the RSX waits for them
static void out_flush(int all)
{
    uint32_t n = all ? out_n : out_n & ~3u;

    if ((out_done + out_n) * 4 + 64 > j.out_bytes) {
        failed = TWIN_E_OUT;
        out_n = 0;
        return;
    }
    if (out_done == 0) {
        memcpy(first, out, 16);
        out[0] = 0x20000000u | j.out_io;
    }
    job_put(out, j.out_ea + out_done * 4, (n * 4 + 15) & ~15u);
    out_done += n;
    out_n -= n;
    if (out_n != 0) {
        memmove(out, out + n, out_n * 4);
    }
}

static inline void emit(uint32_t w)
{
    out[out_n++] = w;
    if (out_n >= WIN) {
        out_flush(0);
    }
}

// Copies n words from `at` to the output as they are. The window must have them already.
static void copy_words(uint32_t at, uint32_t n)
{
    const uint32_t* s = in + (at - in_base);

    while (n != 0) {
        uint32_t k = WIN - out_n, i = 0;
        uint32_t* d = out + out_n;

        k = k < n ? k : n;
        for (; i < k && ((uintptr_t) (d + i) & 15) != 0; i++) {
            d[i] = s[i];
        }
        for (; i + 4 <= k; i += 4) {
            *(V*) (d + i) = load4(s + i);
        }
        for (; i < k; i++) {
            d[i] = s[i];
        }
        out_n += k;
        s += k;
        n -= k;
        if (out_n >= WIN) {
            out_flush(0);
        }
    }
}

static void log_flush(void)
{
    if ((lo_done + lo_n) * 16 > TWIN_LOG_BYTES) {
        failed = TWIN_E_LOG;
        lo_n = 0;
        return;
    }
    job_put(lo, j.now.log_ea + lo_done * 16, lo_n * 16);
    lo_done += lo_n;
    lo_n = 0;
}

static void log_rows(const uint8_t* rows, uint32_t n)
{
    while (n != 0) {
        uint32_t k = n < 15 ? n : 15, i;
        uint8_t h[16] __attribute__((aligned(16)));

        if (lo_n + 16 > LOGQ) {
            log_flush();
        }
        memset(h, 0, 16);
        h[0] = (uint8_t) k;
        memcpy(h + 1, rows, k);
        memcpy(&lo[lo_n++], h, 16);
        for (i = 0; i < k; i++) {
            lo[lo_n++] = A[rows[i]];
        }
        rows += k;
        n -= k;
    }
}

static V log_at(uint32_t q)
{
    if (q - lb_base >= lb_n) {
        uint32_t end = old_pos[j.before.count];

        lb_base = q;
        lb_n = end - q < LOGQ ? end - q : LOGQ;
        job_get(lb, j.before.log_ea + q * 16, lb_n * 16);
    }
    return lb[q - lb_base];
}

static int cur = -1; // the last frame's record that B is at, -1 for none
// B becomes the last frame's constants at its record `to`.
static void seek(int to)
{
    uint32_t q, end;

    if (to == cur) {
        return;
    }
    if (to < cur || cur < 0 || to - cur > TWIN_CKPT) {
        job_get(B, j.before.ckpt_ea + (uint32_t) (to / TWIN_CKPT) * TWIN_ROWS * 16, TWIN_ROWS * 16);
        cur = to - to % TWIN_CKPT;
        res.seeks++;
    }
    q = old_pos[cur + 1];
    end = old_pos[to + 1];
    while (q < end) {
        V hv = log_at(q++);
        uint8_t h[16] __attribute__((aligned(16)));
        uint32_t i;

        memcpy(h, &hv, 16);
        for (i = 0; i < h[0] && i < 15; i++) {
            V v = log_at(q++);

            if (h[i + 1] < TWIN_ROWS) {
                B[h[i + 1]] = v;
            }
        }
    }
    cur = to;
}

static inline float el(V v, int i)
{
#ifdef TWIN_HOST
    return v[i];
#else
    return spu_extract(v, i);
#endif
}

static inline V w_only(float f)
{
    return (V) { 0, 0, 0, f };
}

// M gets the three rows at r of A, taken from this camera's space to half way to the last one's. translate: 0 for
// normals, which only turn.
static void to_half(int r, int translate)
{
    V a = A[r], b = A[r + 1], c = A[r + 2];
    int i;

    for (i = 0; i < 3; i++) {
        M[r + i] = a * splat(H[i][0]) + b * splat(H[i][1]) + c * splat(H[i][2]) + w_only(translate ? H[i][3] : 0.0f);
    }
}

static V point_half(V p, int translate)
{
    float x = el(p, 0), y = el(p, 1), z = el(p, 2), o[3];
    int i;

    for (i = 0; i < 3; i++) {
        o[i] = H[i][0] * x + H[i][1] * y + H[i][2] * z + (translate ? H[i][3] : 0.0f);
    }
    return (V) { o[0], o[1], o[2], el(p, 3) };
}

// The sprites' camera is a perspective one with a negative aspect (game/screen.c): it does not follow the scene's.
static inline int persp(void)
{
    V p = A[R_PROJ + 3];

    return el(p, 2) == -1.0f && el(p, 3) == 0.0f && el(A[R_PROJ], 0) > 0.0f;
}

static int last_match = -1;

static inline float sum3(V v)
{
    return el(v, 0) + el(v, 1) + el(v, 2);
}

// The first row of the position matrix that stands for the draw at work. A skinned one always sets the first matrix; the
// selected one can be left over from the 2D pictures, and its identity matrix would make the part look like a particle.
static int skinned;
static inline int matrix_row(void)
{
    const int r = skinned ? 0 : (int) el(A[R_MIDX], 0);

    return r >= 0 && r <= 27 ? r : 0;
}

// A record's signature, as in TWIN_SIG_ROWS.
#define SIG_COLOR 3
#define SIG_ROW 19
typedef V Sig[TWIN_SIG_ROWS];
_Static_assert(SIG_COLOR + 16 == SIG_ROW && SIG_ROW + 1 == TWIN_SIG_ROWS, "signature");
#define SIGS 16
static Sig made[SIGS] __attribute__((aligned(128))), found[12] __attribute__((aligned(128)));

static void sig_flush(uint32_t recs_done)
{
    const uint32_t n = recs_done % SIGS != 0 ? recs_done % SIGS : SIGS;

    job_put(made, j.now.sig_ea + (recs_done - n) * sizeof(Sig), n * sizeof(Sig));
}

static void sig_make(uint32_t rec)
{
    V* s = made[rec % SIGS];
    const int r = matrix_row();
    int i;

    for (i = 0; i < 3; i++) {
        s[i] = A[r + i];
    }
    for (i = 0; i < 4; i++) {
        s[SIG_COLOR + i] = A[R_CHAN + i];
    }
    for (i = 0; i < 12; i++) {
        s[SIG_COLOR + 4 + i] = A[R_TEV + i];
    }
    s[SIG_ROW] = splat((float) r);
    if (rec % SIGS == SIGS - 1) {
        sig_flush(rec + 1);
    }
}

// How far the draw in A is from an old one with the position matrix b, had only the camera moved (F): the squared
// distance of its position, and in *turn how differently it is turned or scaled (0: the same; 30 degrees: about 0.18).
static float match_error(const V* b, float* turn)
{
    const V* a = &A[matrix_row()];
    V diff = splat(0.0f), size = splat(0.0f);
    float n;
    int i;

    for (i = 0; i < 3; i++) {
        const V e = a[0] * splat(F[i][0]) + a[1] * splat(F[i][1]) + a[2] * splat(F[i][2]) + w_only(F[i][3]) - b[i];

        diff = diff + e * e;
        size = size + a[i] * a[i];
    }
    n = sum3(size);
    *turn = n > 0.0f ? sum3(diff) / n : 0.0f;
    return el(diff, 3);
}

// How differently A and a signature colour their draws: lighting channels and TEV registers, summed over all lanes.
static float color_distance(const V* sig)
{
    V sum = splat(0.0f);
    int i;

    for (i = 0; i < 4; i++) {
        sum = sum + vabs(A[R_CHAN + i] - sig[SIG_COLOR + i]);
    }
    for (i = 0; i < 12; i++) {
        sum = sum + vabs(A[R_TEV + i] - sig[SIG_COLOR + 4 + i]);
    }
    return sum3(sum) + el(sum, 3);
}

// The next draw of the chain at *i that no match took, with this key and under the same kind of camera as the draw at
// work. -1: none. Matched ones leave the chain as the walk passes; *prev is the last one that stayed.
static int chain(uint32_t h, uint32_t key, uint32_t* i, uint32_t* prev)
{
    while (*i != 0xFFFF) {
        const uint32_t k = *i;

        *i = next[k];
        if (old_flags[k] & TAKEN) {
            if (*prev == 0xFFFF) {
                head[h] = next[k];
            } else {
                next[*prev] = next[k];
            }
            continue;
        }
        *prev = k;
        if (old_key[k] == key && (old_flags[k] & MAIN) == under) {
            return (int) k;
        }
    }
    return -1;
}

// The last picture's draw this one continues, or -1. Draws with one key can come in another order: the next after the
// last match when it is close enough and none is far closer, else the closest of the first twelve.
static int pick(uint32_t key)
{
    const uint32_t h = key * 2654435769u >> 22;
    // The most that an object without a name moves (match_error's squared distance).
    const float near = j.far_other;
    uint32_t i = head[h], prev = 0xFFFF, n = 0;
    int cand[12], best = -1, first = -1, k;
    float best_e = 0.0f, best_c = 0.0f, best_way = 0.0f, first_way, c, turn, e;
    int next_fits, fits;

    while (n < 12 && (k = chain(h, key, &i, &prev)) >= 0) {
        cand[n++] = k;
        if (first < 0 && k > last_match) {
            first = k;
        }
    }
    if (n == 0) {
        return -1;
    }
    if (n == 12 && first < 0) {
        // The next one after the last match may lie behind the first twelve.
        while ((k = chain(h, key, &i, &prev)) >= 0 && k <= last_match) {
        }
        first = k;
    }
    first = first < 0 ? cand[0] : first;
    if (n > 1) {
        const float row = (float) matrix_row();
        VxGather list[12];
        uint32_t at = n;
        const V* s;

        for (k = 0; k < (int) n; k++) {
            list[k].size = sizeof(Sig);
            list[k].ea = j.before.sig_ea + (uint32_t) cand[k] * sizeof(Sig);
            at = cand[k] == first ? (uint32_t) k : at;
        }
        // Most draws come in the same order, so the next one after the last match is tested first.
        if (at == n) {
            job_get(found[0], j.before.sig_ea + (uint32_t) first * sizeof(Sig), sizeof(Sig));
            at = 0;
        } else {
            vxio_gather(found, list, n);
            at++;
        }
        s = found[at != 0 ? at - 1 : 0];
        e = match_error(s, &turn);
        next_fits = turn < 0.02f && el(s[SIG_ROW], 0) == row && color_distance(s) < 0.15f && e < near;
        first_way = e / near + turn * 10.0f;
        // Under 0.1 units: it did not move, so there is no closer one to look for.
        if (!next_fits || e >= 0.01f) {
            if (at == 0) {
                vxio_gather(found, list, n);
            }
            for (k = 0; k < (int) n; k++) {
                // Its matrix is at other rows: blend takes rows by number and would mix two matrices.
                if (el(found[k][SIG_ROW], 0) != row) {
                    continue;
                }
                const float way = match_error(found[k], &turn) / near + turn * 10.0f;

                c = color_distance(found[k]);
                // One part drawn in several places (named) is told apart by its place; colours change with the light.
                e = way + ((key & TWIN_KEY_NAMED) ? c * 0.01f : c);
                if (best < 0 || e < best_e) {
                    best = cand[k];
                    best_e = e;
                    best_c = c;
                    best_way = way;
                }
            }
            res.picks++;
            // A layer that just appeared has no partner: the closest one is another layer, far brighter or darker.
            fits = best >= 0 && ((key & TWIN_KEY_NAMED) || best_c <= 0.3f);
            // Copies in a row that all move keep their order: a neighbour's old place can be a little closer.
            if (!next_fits && !fits) {
                return -1;
            }
            if (!next_fits || (fits && best_way * 16.0f < first_way)) {
                first = best;
            }
        }
    }
    last_match = first > last_match ? first : last_match;
    return first;
}

static V half_row(V a, V b)
{
    return a + (b - a) * splat(0.5f);
}

// A texture matrix row half way. A texture repeats every 1.0: a scroll that started again jumped by a whole number, and
// goes on in its own direction. After another jump the new place stays, as half way it could show two pictures at once.
static V half_tex(V a, V b)
{
    const V e = a - b;
    const float d = el(e, 3);
    const float n = (float) (int) (d + (d > 0.0f ? 0.5f : -0.5f));
    const int shift = el(e, 0) == 0.0f && el(e, 1) == 0.0f && el(e, 2) == 0.0f;
    // Scrolls on the disc move 0.05 a frame. Textures with many pictures (eyes, the ball on a Pokemon
    // Center) jump by 1/16 or more.
    const float most = shift ? 0.06f : 0.5f, wrapped = shift ? 0.06f : 0.25f;

    if (n != 0.0f && d - n < wrapped && d - n > -wrapped) {
        b = b + w_only(n);
    } else if (d > most || d < -most) {
        return a;
    }
    return half_row(a, b);
}

// The first row of row i's texture matrix.
static inline int tex_first(int i)
{
    const int base = i < R_NRM ? R_TEX : R_POST;

    return base + (i - base) / 3 * 3;
}

// Does the texture matrix at g project (a copy of the screen, shadows, lights)? Its numbers move with the camera by any
// amount, so it blends as the positions do, without half_tex. A scroll's third row is (0 0 1 0) or never set.
static int tex_projects(int g)
{
    const V q = A[g + 2];

    return !equal(q, (V) { 0, 0, 1, 0 }) && !equal(q, (V) { 0, 0, 0, 0 });
}

// A projection that jumped (a shadow whose caster went away) keeps its new place: half way it can cover the whole scene.
static int tex_jumps(int g)
{
    V d = splat(0.0f), a = d, b = d;
    float x, y;
    int r;

    for (r = g; r < g + 3; r++) {
        const V e = A[r] - B[r];

        d = d + e * e;
        a = a + A[r] * A[r];
        b = b + B[r] * B[r];
    }
    x = sum3(a) + el(a, 3);
    y = sum3(b) + el(b, 3);
    return !(sum3(d) + el(d, 3) < 0.25f * (x > y ? x : y));
}

static inline float dot(const float* a, const float* b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static inline void cross(float* o, const float* a, const float* b)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static inline float fmost(float a, float b)
{
    b = b < 0.0f ? -b : b;
    return a > b ? a : b;
}

// A shadow texture covers the box around its people, and the game hands the textures out anew in each picture. A box that
// moved by over 0.15 of its width, and further than a runner does (4 units), is another one's or has other people in it.
static inline int other_box(float err, float width)
{
    return !(err <= 0.15f || err * width <= 4.0f);
}

// The shadows on the ground of this picture and of the last one, matched by their boxes: a ground piece may have no
// partner (one shadow more or less gives all pieces another program), and a shadow's matrix may be at other rows.
#define SHADOWS 24
#define POSTS ((R_LIGHT - R_POST) / 3)
typedef struct {
    float world[3][4]; // the texture matrix from the world's space
    V row[3];          // as the game set it, from the camera's
    V half[3];         // the row for the in-between picture, from its camera's
    int unused;        // it stayed the same while the camera moved: left over from an earlier picture
} Shadow;
static Shadow shadows[2][SHADOWS] __attribute__((aligned(16)));
static uint32_t nshadows[2], shadows_now, shadows_ea; // shadows_ea: the recording that shadows[shadows_now] is from
static V post_set[POSTS][3], post_half[POSTS][3];
static uint8_t post_on[POSTS]; // post_half has the matrix half way
static int posts_new;

// How far a's box is from b's, in parts of b's width, for other_box. s: from the light to the ground. -1: a is no shadow;
// 1e9: a corner is behind b's light. *width gets the box's longest side.
static float box_error(const float a[3][4], const float b[3][4], float s, float* width)
{
    const int flat = a[2][0] == 0.0f && a[2][1] == 0.0f && a[2][2] == 0.0f;
    float x[3][3], p[2][3], det = 1.0f, err = 0.0f;
    int i, k;

    if (flat) {
        const float aa = dot(a[0], a[0]), bb = dot(a[1], a[1]), ab = dot(a[0], a[1]);

        // A parallel light. Larger rows are no shadow (its box is at least 2 units wide), nor are two rows with one
        // direction: a highlight, which turns normals too.
        if (!(aa < 0.25f && aa > 0.0f && bb > 0.0f && ab * ab < 0.5f * aa * bb)) {
            return -1.0f;
        }
    } else {
        cross(x[0], a[1], a[2]);
        cross(x[1], a[2], a[0]);
        cross(x[2], a[0], a[1]);
        det = dot(a[0], x[0]);
        if (det == 0.0f) {
            return -1.0f;
        }
    }
    // Two opposite corners of a's box in the world: where are they in b's box?
    for (k = 0; k < 2; k++) {
        const float u = (float) k;
        float q;

        for (i = 0; i < 3; i++) {
            p[k][i] = flat ? a[0][i] * (u - a[0][3]) / dot(a[0], a[0]) + a[1][i] * (u - a[1][3]) / dot(a[1], a[1])
                           : (x[0][i] * (u * s - a[0][3]) + x[1][i] * (u * s - a[1][3]) + x[2][i] * (s - a[2][3])) / det;
        }
        q = dot(b[2], p[k]) + b[2][3];
        if (!(q > 0.0f)) {
            return 1e9f;
        }
        err = fmost(err, (dot(b[0], p[k]) + b[0][3]) / q - u);
        err = fmost(err, (dot(b[1], p[k]) + b[1][3]) / q - u);
    }
    *width = 0.0f;
    for (i = 0; i < 3; i++) {
        *width = fmost(*width, p[1][i] - p[0][i]);
    }
    return err;
}

static void shadows_start(void)
{
    shadows_now ^= 1;
    nshadows[shadows_now] = 0;
    if (shadows_ea != j.before.recs_ea) {
        nshadows[shadows_now ^ 1] = 0;
    }
    shadows_ea = j.now.recs_ea;
    memset(post_set, 0, sizeof(post_set));
    memset(post_on, 0, sizeof(post_on));
    posts_new = 0;
}

static inline int same3(const V* a, const V* b)
{
    return same(a[0], b[0]) && same(a[1], b[1]) && same(a[2], b[2]);
}

// Texture matrix p of the scene has changed. When it is a shadow's, adds it to this picture's shadows and puts its half
// way matrix in post_half[p].
static void shadow_half(int p, int making)
{
    const V* a = &A[R_POST + 3 * p];
    const float (*t)[4] = (const float (*)[4]) j.now.view;
    const Shadow* old = shadows[shadows_now ^ 1];
    const uint32_t n = nshadows[shadows_now ^ 1];
    const int r = matrix_row();
    const float at[3] = { el(A[r], 3), el(A[r + 1], 3), el(A[r + 2], 3) };
    Shadow* w = shadows[shadows_now];
    float s, err, width, best_err = 0.0f;
    int i, k, best = -1;
    uint32_t o;

    post_on[p] = 0;
    // A reflection (no third column) turns normals: the camera's place would shift it over its texture.
    if (!tex_projects(R_POST + 3 * p) || (el(a[0], 2) == 0.0f && el(a[1], 2) == 0.0f)) {
        return;
    }
    // The ground's materials set the same few matrices again and again: this one is done already.
    for (o = 0; o < nshadows[shadows_now]; o++, w++) {
        if (same3(a, w->row)) {
            post_on[p] = making && !res.cut;
            memcpy(post_half[p], w->half, sizeof(post_half[p]));
            return;
        }
    }
    if (o == SHADOWS) {
        return;
    }
    for (i = 0; i < 3; i++) {
        w->row[i] = a[i];
        for (k = 0; k < 4; k++) {
            w->world[i][k] = el(a[i], 0) * t[0][k] + el(a[i], 1) * t[1][k] + el(a[i], 2) * t[2][k] + (k == 3 ? el(a[i], 3) : 0.0f);
        }
    }
    s = el(a[2], 0) * at[0] + el(a[2], 1) * at[1] + el(a[2], 2) * at[2] + el(a[2], 3);
    s = s > 1.0f ? s : 100.0f;
    if (box_error(w->world, w->world, s, &width) < 0.0f) {
        return;
    }
    w->unused = 0;
    for (o = 0; o < n && !same3(a, old[o].row); o++) {
    }
    if (o < n) {
        w->unused = memcmp(j.now.view, j.before.view, sizeof(j.now.view)) != 0;
    }
    nshadows[shadows_now]++;
    if (!making || res.cut) {
        return;
    }
    post_on[p] = 1;
    if (o < n) {
        memcpy(w->half, a, sizeof(w->half));
        memcpy(post_half[p], a, sizeof(post_half[p]));
        return;
    }
    for (o = 0; o < n; o++) {
        if (old[o].unused) {
            continue;
        }
        err = box_error(w->world, old[o].world, s, &width);
        if (!other_box(err, width) && (best < 0 || err < best_err)) {
            best = (int) o;
            best_err = err;
        }
    }
    // Half way in the world's space, then from the space of the camera half way. A shadow without a partner stays where
    // it is.
    for (i = 0; i < 3; i++) {
        float h[4], v[3];

        for (k = 0; k < 4; k++) {
            h[k] = best < 0 ? w->world[i][k] : (w->world[i][k] + old[best].world[i][k]) * 0.5f;
        }
        for (k = 0; k < 3; k++) {
            v[k] = h[0] * t[k][0] + h[1] * t[k][1] + h[2] * t[k][2];
        }
        w->half[i] = splat(v[0]) * *(const V*) back[0] + splat(v[1]) * *(const V*) back[1] +
                     splat(v[2]) * *(const V*) back[2] +
                     w_only(h[3] - v[0] * t[0][3] - v[1] * t[1][3] - v[2] * t[2][3]);
    }
    memcpy(post_half[p], w->half, sizeof(post_half[p]));
}

static void shadows_look(int making)
{
    int p;

    for (p = 0; p < POSTS; p++) {
        const V* a = &A[R_POST + 3 * p];

        if (!same3(a, post_set[p])) {
            memcpy(post_set[p], a, sizeof(post_set[p]));
            shadow_half(p, making);
        }
    }
    posts_new = 0;
}

// For the people drawn into a shadow texture: is the box of this picture's camera `now` another one than that of the last
// picture's `old`, as other_box? A and B have the draw's constants.
static int box_moved(uint32_t now, uint32_t old)
{
    static uint32_t last_now, last_old;
    static int last;
    float (*a)[4] = views[0][now], (*b)[4] = views[1][old], err = 0.0f, width = 0.0f;
    float s = -el(A[matrix_row() + 2], 3);
    int i, k;

    if (now >= TWIN_VIEWS - 1 || old >= TWIN_VIEWS - 1) {
        return 0;
    }
    // s depends on the part at work, so the first part's answer stays for the whole pass.
    if (res.boxes != 0 && now == last_now && old == last_old) {
        return last;
    }
    s = s > 1.0f ? s : 100.0f;
    for (k = 0; k < 2; k++) {
        const float n = k == 0 ? -1.0f : 1.0f;
        float e[3], w[3], q[3];

        for (i = 0; i < 2; i++) {
            const V row = A[R_PROJ + i];

            e[i] = (n * s + el(row, 2) * s - el(row, 3)) / el(row, i) - a[i][3];
            width = fmost(width, 2.0f * s / el(row, i));
        }
        e[2] = -s - a[2][3];
        for (i = 0; i < 3; i++) {
            w[i] = a[0][i] * e[0] + a[1][i] * e[1] + a[2][i] * e[2];
        }
        for (i = 0; i < 3; i++) {
            q[i] = dot(b[i], w) + b[i][3];
        }
        for (i = 0; i < 2; i++) {
            const V row = B[R_PROJ + i];

            err = q[2] < 0.0f ? fmost(err, ((el(row, i) * q[i] + el(row, 2) * q[2] + el(row, 3)) / -q[2] - n) * 0.5f)
                              : 1e9f;
        }
    }
    last_now = now;
    last_old = old;
    last = other_box(err, width);
    res.boxes++;
    res.new_boxes += (uint32_t) last;
    return last;
}

// Vertices already in the camera's space have an identity matrix in both pictures; what moved is the camera.
static void baked_half(void)
{
    const V x = (V) { 1, 0, 0, 0 }, y = (V) { 0, 1, 0, 0 }, z = (V) { 0, 0, 1, 0 };
    int i;

    for (i = 0; i < R_TEX; i += 3) {
        if (equal(A[i], x) && equal(A[i + 1], y) && equal(A[i + 2], z)) {
            to_half(i, 1);
            to_half(R_NRM + i, 0);
        }
    }
}

static void shadows_place(void)
{
    int p;

    for (p = 0; p < POSTS; p++) {
        if (post_on[p]) {
            memcpy(&M[R_POST + 3 * p], post_half[p], sizeof(post_half[p]));
        }
    }
}

static void blend(uint32_t rec)
{
    const uint32_t key = recs[rec].key;
    const V x = (V) { 1, 0, 0, 0 }, y = (V) { 0, 1, 0, 0 }, z = (V) { 0, 0, 1, 0 };
    int i, m, r, tex_at = -1, tex_way = 0; // the texture matrix looked at last: 0 a scroll, 1 projects, 2 jumped
    uint32_t t;

    for (i = 0; i < TWIN_ROWS; i++) {
        M[i] = A[i];
    }
    under = recs[rec].at >> TWIN_VIEW_SHIFT == j.now.main_view ? MAIN : 0;
    F = under ? (const float (*)[4]) D : I;
    // An effect that samples this picture's copy of the screen stays where this picture has it: half way it would show
    // the copy half a step off.
    if (res.cut || !persp() || (key & (TWIN_KEY_COPY | TWIN_KEY_NAMED)) == TWIN_KEY_COPY) {
        res.still++;
        return;
    }
    // Draws in the camera's space (particles) all have the identity matrix: a match could take another one's colour, so
    // they get none.
    r = matrix_row();
    t = TICKS();
    m = equal(A[r], x) && equal(A[r + 1], y) && equal(A[r + 2], z) ? -1 : pick(key);
    res.pick_ticks += t - TICKS();
    if (m >= 0) {
        float turn, off;

        seek(m);
        off = match_error(&B[r], &turn);
        // A named part may turn up to about 75 degrees (1.0), another up to 35 (0.25): left behind, it would come off its
        // body.
        if (off < ((key & TWIN_KEY_NAMED) ? j.far_named : j.far_other) && turn < ((key & TWIN_KEY_NAMED) ? 1.0f : 0.25f) &&
            el(B[R_PROJ + 3], 2) == -1.0f) {
            const uint32_t old = old_flags[m] >> OLD_VIEW;

            old_flags[m] |= TAKEN;
            if (!under && box_moved(recs[rec].at >> TWIN_VIEW_SHIFT, old)) {
                res.still++;
                return;
            }
            // Equal rows stay exactly as they are, also those that were never set.
            for (i = 0; i < TWIN_ROWS; i++) {
                if ((i & 3) == 0 && i + 4 <= TWIN_ROWS && same4(&A[i], &B[i])) {
                    i += 3;
                } else if ((i < R_DQ || i >= R_TEV) && !same(A[i], B[i])) {
                    const int tex = (i >= R_TEX && i < R_NRM) || (i >= R_POST && i < R_LIGHT);

                    if (tex && tex_first(i) != tex_at) {
                        tex_at = tex_first(i);
                        tex_way = !tex_projects(tex_at) ? 0 : !tex_jumps(tex_at) ? 1 : 2;
                    }
                    if (tex && tex_way == 0) {
                        M[i] = half_tex(A[i], B[i]);
                    } else if (!tex || tex_way == 1) {
                        M[i] = half_row(A[i], B[i]);
                    }
                }
            }
            if (under) {
                baked_half();
                shadows_place();
            }
            res.moved++;
            return;
        }
    }
    if (!under) {
        res.still++;
        return;
    }
    for (i = 0; i < R_TEX; i += 3) {
        to_half(i, 1);
    }
    for (i = R_NRM; i < R_NRM + 30; i += 3) {
        to_half(i, 0);
    }
    shadows_place();
    for (i = 0; i < 8; i++) {
        M[R_LIGHT + 5 * i + 3] = point_half(A[R_LIGHT + 5 * i + 3], 1);
        M[R_LIGHT + 5 * i + 4] = point_half(A[R_LIGHT + 5 * i + 4], 0);
    }
    res.camera++;
}

#define M_CONST 0x1EFCu
#define ROWS_WORDS (TWIN_ROWS * 6) // more than all rows with their headers

static void emit_rows(void)
{
    uint32_t* to;
    int i = 0;

    if (out_n > WIN - ROWS_WORDS) {
        out_flush(0);
    }
    to = out + out_n;
    while (i < TWIN_ROWS) {
        int n = 0, k;

        if (r_valid && i + 4 <= TWIN_ROWS && same4(&M[i], &R[i])) {
            i += 4;
            continue;
        }

        if (r_valid && same(M[i], R[i])) {
            i++;
            continue;
        }
        while (n < 8 && i + n < TWIN_ROWS && !(r_valid && same(M[i + n], R[i + n]))) {
            n++;
        }
        *to++ = (uint32_t) (n * 4 + 1) << 18 | M_CONST;
        *to++ = (uint32_t) i;
        for (k = 0; k < n; k++, to += 4) {
            R[i + k] = M[i + k];
            store4(to, M[i + k]);
        }
        i += n;
    }
    out_n = (uint32_t) (to - out);
    r_valid = 1;
}

// A command's word for the in-between picture. method has the subchannel (bits 13-15).
static uint32_t remap(uint32_t method, uint32_t v)
{
    static uint32_t wait; // the byte offset of the label that the next wait is for

    // The antialiasing's blit from the picture: more than 1024 lines go in parts, so v can lie inside it.
    if (method == 0xC408) {
        if (v - j.from0 < TWIN_SURFACE_BYTES) {
            res.targets++;
            return v - j.from0 + j.to0;
        }
        if (j.from1 != ~0u && v - j.from1 < TWIN_SURFACE_BYTES) {
            res.targets++;
            return v - j.from1 + j.to1;
        }
    // The colour target and the texture units' memory.
    } else if (method == 0x0210 || (method >= 0x1A00 && method < 0x1C00 && (method & 0x1F) == 0)) {
        if (v == j.from0) {
            res.targets++;
            return j.to0;
        }
        if (v == j.from1) {
            res.targets++;
            return j.to1;
        }
    } else if (method == 0x1D6C && (v == TWIN_LABEL_RING * 16 || v == TWIN_LABEL_FENCE * 16)) {
        res.labels++;
        return v + TWIN_LABEL_AWAY * 16;
    } else if (method == 0x0064) {
        wait = v;
    } else if (method == 0x0068 && wait == TWIN_LABEL_SMOOTH * 16 && v == j.smooth_number) {
        return v - 1;
    } else if (method == 0x230C && v == j.smooth_io && j.smooth_number != 0) {
        return v - 16;
    }
    return v;
}

// Does a command from method on have a word for remap? The ones after == count only as its first method.
static inline int changes(uint32_t method, uint32_t bytes)
{
    const uint32_t end = method + bytes;

    return (method <= 0x0210 && end > 0x0210) || (method < 0x1C00 && end > 0x1A00) || method == 0x1D6C ||
           method == 0x0064 || method == 0x0068 || method == 0x230C || method == 0xC400;
}

static void camera(void)
{
    float (*t)[4] = j.now.view, (*p)[4] = j.before.view, trace, x[3][3], det;
    int r, c;

    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            D[r][c] = p[r][0] * t[c][0] + p[r][1] * t[c][1] + p[r][2] * t[c][2];
        }
    }
    for (r = 0; r < 3; r++) {
        D[r][3] = p[r][3] - (D[r][0] * t[0][3] + D[r][1] * t[1][3] + D[r][2] * t[2][3]);
        for (c = 0; c < 4; c++) {
            H[r][c] = (D[r][c] + (r == c ? 1.0f : 0.0f)) * 0.5f;
        }
    }
    cross(x[0], H[1], H[2]);
    cross(x[1], H[2], H[0]);
    cross(x[2], H[0], H[1]);
    det = dot(H[0], x[0]);
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            back[r][c] = det != 0.0f ? x[c][r] / det : r == c ? 1.0f : 0.0f;
        }
        back[r][3] = -(back[r][0] * H[0][3] + back[r][1] * H[1][3] + back[r][2] * H[2][3]);
    }
    // A turn over 20 degrees (the trace is 1 + 2 cos, and cos 20 is 0.94) or a long jump is a new shot.
    trace = D[0][0] + D[1][1] + D[2][2];
    res.turn = trace;
    res.shift = D[0][3] * D[0][3] + D[1][3] * D[1][3] + D[2][3] * D[2][3];
    res.cut = !(trace >= 1.0f + 2.0f * 0.94f && res.shift <= j.cut);
}

static void history(uint32_t rec)
{
    if (rec % TWIN_CKPT == 0) {
        job_put(A, j.now.ckpt_ea + rec / TWIN_CKPT * TWIN_ROWS * 16, TWIN_ROWS * 16);
    }
    sig_make(rec);
}

static uint32_t bad_recs; // recs_ea of the recording whose history is not there, as its job failed; else 0
// Writes the result, then the output's first words. They let the RSX go on: into the picture, or to fail_io after a
// failure.
static void finish(uint32_t res_ea, uint32_t status)
{
    if (status != TWIN_OK) {
        first[0] = 0x20000000u | j.fail_io;
        first[1] = first[2] = first[3] = 0;
    }
    res.status = status;
    job_put(&res, res_ea, sizeof(res));
    if (j.out_ea != 0) {
        job_put(first, j.out_ea, 16);
    }
}

static void bad_stream(uint32_t at)
{
    failed = TWIN_E_STREAM;
    res.failed_at = at;
    res.failed_word = at < j.words ? word(at) : 0;
}

void twin_job(uint32_t job_ea, uint32_t res_ea)
{
    uint32_t at = 0, from = 0, rec = 0, i, making; // from: copied up to there
    uint8_t rows[256];
    const uint32_t start = TICKS();

    memset(&res, 0, sizeof(res));
    job_get(&j, job_ea, sizeof(j));
    failed = 0;
    out_n = out_done = lo_n = lo_done = lb_n = lb_base = 0;
    in_base = 0x80000000u;
    cur = last_match = -1;
    r_valid = 0;
    if (j.now.count > TWIN_MAX_RECS || j.before.count > TWIN_MAX_RECS || j.now.count == 0) {
        bad_recs = j.now.recs_ea;
        finish(res_ea, TWIN_E_RECS);
        return;
    }
    // Without an output or the last picture's history, the job makes only this picture's history.
    making = j.out_ea != 0 && j.before.count != 0 && j.before.recs_ea != bad_recs;
    memset(A, 0, sizeof(A));
    if (making) {
        job_get(recs, j.before.recs_ea, (j.before.count * 8 + 15) & ~15u);
        job_get(old_pos, j.before.pos_ea, ((j.before.count + 1) * 4 + 15) & ~15u);
        memset(head, 0xFF, sizeof(head));
        for (i = j.before.count; i-- != 0;) {
            const uint32_t h = recs[i].key * 2654435769u >> 22, view = recs[i].at >> TWIN_VIEW_SHIFT;

            old_key[i] = recs[i].key;
            old_flags[i] = (uint8_t) ((view == j.before.main_view ? MAIN : 0) | view << OLD_VIEW);
            next[i] = head[h];
            head[h] = (uint16_t) i;
        }
        job_get(views[0], j.now.views_ea, sizeof(views[0]));
        job_get(views[1], j.before.views_ea, sizeof(views[1]));
        camera();
    }
    shadows_start();
    job_get(recs, j.now.recs_ea, (j.now.count * 8 + 15) & ~15u);
    recs[j.now.count].at = TWIN_AT;

    while (!failed) {
        uint32_t h, n, method, step, k;

        if (at - in_base > WIN - SPAN) {
            if (making && at != from) {
                copy_words(from, at - from);
            }
            from = at;
            ensure(at);
        }
        if (at >= (recs[rec].at & TWIN_AT)) {
            // A draw setup: its constants, all in one place.
            uint32_t nrows = 0;

            if (making && at != from) {
                copy_words(from, at - from);
            }
            new_pos[rec] = lo_done + lo_n;
            skinned = (recs[rec].key & TWIN_KEY_SKINNED) != 0;
            while (at < j.words && at < (recs[rec + 1].at & TWIN_AT) && (word(at) & 0x3FFFF) == M_CONST) {
                uint32_t count = (word(at) >> 18) & 0x7FF, row = word(at + 1);

                if (count % 4 != 1 || row + count / 4 > TWIN_ROWS || nrows + count / 4 > sizeof(rows)) {
                    bad_stream(at);
                    break;
                }
                for (k = 0; k < count / 4; k++) {
                    A[row + k] = load4(in + (at + 2 + k * 4 - in_base));
                    rows[nrows++] = (uint8_t) (row + k);
                }
                posts_new |= row < R_LIGHT && row + count / 4 > R_POST;
                at += count + 1;
            }
            log_rows(rows, nrows);
            history(rec);
            if (posts_new && recs[rec].at >> TWIN_VIEW_SHIFT == j.now.main_view && persp()) {
                shadows_look(making);
            }
            if (making) {
                const uint32_t t0 = TICKS();
                uint32_t t1;

                blend(rec);
                t1 = TICKS();
                res.blend_ticks += t0 - t1;
                emit_rows();
                res.emit_ticks += t1 - TICKS();
            }
            rec++;
            from = at;
            continue;
        }
        if (at >= j.words) {
            break;
        }
        h = word(at);
        if ((h & 0xA0000003u) != 0 || (h & 0x3FFFF) == M_CONST) {
            bad_stream(at); // a jump or call, or constants outside a draw setup
            break;
        }
        n = (h >> 18) & 0x7FF;
        method = h & 0xFFFC;
        step = (h & 0x40000000u) ? 0 : 4;
        if (making && changes(method, step != 0 ? n * 4 : 4)) {
            copy_words(from, at - from);
            emit(h);
            for (k = 1; k <= n; k++, method += step) {
                emit(remap(method, word(at + k)));
            }
            from = at + n + 1;
        }
        at += n + 1;
    }
    if (!failed && rec != j.now.count) {
        failed = TWIN_E_RECS;
    }
    if (!failed) {
        new_pos[rec] = lo_done + lo_n;
        log_flush();
        if (rec % SIGS != 0) {
            sig_flush(rec);
        }
    }
    if (!failed) {
        job_put(new_pos, j.now.pos_ea, ((j.now.count + 1) * 4 + 15) & ~15u);
    }
    bad_recs = failed ? j.now.recs_ea : bad_recs == j.now.recs_ea ? 0 : bad_recs;
    if (!failed && making) {
        copy_words(from, at - from);
        res.out_words = out_done + out_n;
        emit(0x00020000u); // return
        out_flush(1);
    }
    res.log_units = lo_done;
    res.ticks = start - TICKS();
    finish(res_ea, failed ? failed : j.out_ea != 0 && !making ? TWIN_E_RECS : TWIN_OK);
}

#ifndef TWIN_HOST
// Runs under vxspu_cell.c's main until the PPE asks for the SPU back and all jobs are done.
void vx_spu_main(uint32_t shared_ea)
{
    static uint32_t line[32] __attribute__((aligned(128)));
    uint32_t done;

    vxio_get(line, shared_ea + offsetof(TwinShared, done), 16);
    done = line[0];
    for (;;) {
        vxio_get(line, shared_ea, sizeof(line));
        if (line[0] == done) {
            if (line[1] != 0) {
                return;
            }
            vxio_wait_us(20);
            continue;
        }
        done++;
        twin_job(shared_ea + offsetof(TwinShared, job) + done % TWIN_JOBS * sizeof(TwinJob),
                 shared_ea + offsetof(TwinShared, result) + done % TWIN_JOBS * sizeof(TwinResult));
        line[0] = done;
        vxio_put(line, shared_ea + offsetof(TwinShared, done), 16);
    }
}
#endif
