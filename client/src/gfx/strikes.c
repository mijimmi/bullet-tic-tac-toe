#include "gfx/strikes.h"

#include <math.h>
#include <string.h>

#include "rlgl.h"

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/fx.h"

#define PIX 3.0f   /* the same chunky grid as the intro and the lightning */

#define MAX_PARTS   420
#define MAX_MARKS   9
#define MARK_CRACKS 5
#define CRACK_PTS   33
#define MAX_SHARDS  40
#define SHARD_PTS   12
#define FIN_CUTS    5                    /* O: extra break lines across the winning one */
#define FIN_CRACKS  (1 + 2 * FIN_CUTS)

/* ---- Timeline (seconds) ----------------------------------------------------- */

/* A move. */
#define MARK_SWEEP   0.05f   /* one cut crossing the cell */
#define MARK_GAP     0.06f   /* the second cut follows */
#define MARK_LIFE    1.2f
#define MARK_VOLUME  0.45f   /* a move is a light tap next to the finish */

/* The finish, from when the round ended. The last mark lands first. */
#define FIN_DELAY    0.16f
#define FIN_SWEEP    0.10f
#define X_SPLIT      (FIN_DELAY + FIN_SWEEP + 0.04f)    /* the halves start to part */
#define O_SMASH      (FIN_DELAY + 0.04f)
#define O_SHATTER    (O_SMASH + 0.30f)                  /* the pieces fly */

/* ---- Palette (the intro's) ----------------------------------------------------- */

static const Color RED_DEEP  = { 60, 4, 18, 255 };
static const Color BLADE     = { 232, 40, 70, 255 };
static const Color RED_EMBER = { 130, 16, 34, 255 };
static const Color RED_HOT   = { 255, 150, 130, 255 };
static const Color VIO_DEEP  = { 20, 12, 60, 255 };
static const Color VIO       = { 106, 88, 240, 255 };
static const Color VIO_SHADE = { 60, 44, 170, 255 };
static const Color VIO_LIGHT = { 200, 192, 255, 255 };
static const Color VIO_COLD  = { 50, 34, 120, 255 };
static const Color GAP       = { 8, 4, 20, 255 };
static const Color INK       = { 30, 22, 38, 255 };
static const Color STONE[3]  = { { 110, 99, 130, 255 }, { 74, 66, 99, 255 }, { 52, 45, 69, 255 } };

/* ---- State ----------------------------------------------------------------------- */

typedef struct { Vector2 a, ctrl, b; float at, sweep; } slash;

/* A crack, widest at its root (p[0]) unless it's a seam (widest mid-way). */
typedef struct { Vector2 p[CRACK_PTS]; int n; float w0, delay, dur; int seam; } crack;

typedef enum { P_RED, P_VIO, P_DEBRIS, P_EMBER } part_kind;
typedef struct { Vector2 pos, vel; float age, life, size; part_kind kind; int shade; } particle;

/* One move's effect. */
typedef struct {
    int     on;
    char    side;
    Vector2 c;
    float   r;          /* the mark's radius */
    float   at;
    slash   cut[2];
    int     landed[2], smashed;
    crack   cracks[MARK_CRACKS];
} mark_fx;

/* A piece of the broken board: a convex polygon where it was on the board,
 * then moved by off and turned by ang about its middle. */
typedef struct {
    Vector2 p[SHARD_PTS];
    int     n;
    Vector2 home;       /* its middle */
    Vector2 off, vel, away;
    float   ang, spin;
} shard;

static struct {
    int       on;
    char      side;
    Rectangle board;
    Vector2   a, b;     /* the winning line, cell center to cell center */
    float     at;
    slash     cut;
    int       swung, landed, smashed, broke;
    crack     cracks[FIN_CRACKS];
    int       crack_n;
    shard     shards[MAX_SHARDS];
    int       shard_n;
} fin;

static mark_fx  marks[MAX_MARKS];
static particle parts[MAX_PARTS];
static float    t;
static float    shake_amp, shake_until, shake_len;
static float    flash_red, flash_white;
static fx_layer layer;

/* ---- Helpers ----------------------------------------------------------------------- */

static float ease_out(float p) { p = 1.0f - fx_clamp01(p); return 1.0f - p * p * p; }

static Vector2 add(Vector2 a, Vector2 b) { return (Vector2){ a.x + b.x, a.y + b.y }; }
static Vector2 sub(Vector2 a, Vector2 b) { return (Vector2){ a.x - b.x, a.y - b.y }; }
static Vector2 mul(Vector2 a, float k) { return (Vector2){ a.x * k, a.y * k }; }
static float   dot(Vector2 a, Vector2 b) { return a.x * b.x + a.y * b.y; }
static Vector2 norm(Vector2 a)
{
    float l = sqrtf(a.x * a.x + a.y * a.y);
    return l > 0.0001f ? (Vector2){ a.x / l, a.y / l } : (Vector2){ 0.0f, -1.0f };
}

static Vector2 bez(const slash *s, float u)
{
    float v = 1.0f - u;
    return (Vector2){ v * v * s->a.x + 2 * v * u * s->ctrl.x + u * u * s->b.x,
                      v * v * s->a.y + 2 * v * u * s->ctrl.y + u * u * s->b.y };
}

static Vector2 bez_tangent(const slash *s, float u)
{
    return norm((Vector2){ 2 * (1 - u) * (s->ctrl.x - s->a.x) + 2 * u * (s->b.x - s->ctrl.x),
                           2 * (1 - u) * (s->ctrl.y - s->a.y) + 2 * u * (s->b.y - s->ctrl.y) });
}

static void make_slash(slash *s, Vector2 a, Vector2 b, float bow, float at, float sweep)
{
    Vector2 d = norm(sub(b, a));
    s->a = a;
    s->b = b;
    s->ctrl = (Vector2){ (a.x + b.x) / 2 - d.y * bow, (a.y + b.y) / 2 + d.x * bow };
    s->at = at;
    s->sweep = sweep;
}

static void shake(float amp, float len)
{
    if (t < shake_until && shake_amp * (shake_until - t) / shake_len > amp)
        return;   /* a bigger one is still going */
    shake_amp = amp;
    shake_len = len;
    shake_until = t + len;
}

static void spawn(part_kind kind, Vector2 pos, Vector2 vel, float life, float size)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++)
        if (parts[i].age >= parts[i].life) {
            particle *p = &parts[i];
            p->kind = kind;
            p->pos = pos;
            p->vel = vel;
            p->age = 0.0f;
            p->life = life;
            p->size = size;
            p->shade = (int)(fx_rand() * 3.0f) % 3;
            return;
        }
}

static void add_crack(crack *c, Vector2 from, Vector2 to, float w0, float delay, float dur, int seam)
{
    float len = sqrtf(dot(sub(to, from), sub(to, from)));
    c->p[0] = from;
    c->p[1] = to;
    c->n = fx_displace(c->p, 2, CRACK_PTS, len * 0.10f, 6.0f, 0.45f);
    c->w0 = w0;
    c->delay = delay;
    c->dur = dur;
    c->seam = seam;
}

/* Half-width of crack c at point k, in layer pixels. */
static float crack_r(const crack *c, int k)
{
    float u = (float)k / (float)(c->n - 1);
    return c->seam ? c->w0 * powf(sinf(PI * u), 0.5f) + 0.3f : c->w0 * powf(1.0f - u, 1.1f);
}

/* How far a ray from p along d (unit) goes before leaving r. */
static float ray_exit(Vector2 p, Vector2 d, Rectangle r)
{
    float best = 1e9f;
    if (d.x > 0.0001f) best = fminf(best, (r.x + r.width - p.x) / d.x);
    if (d.x < -0.0001f) best = fminf(best, (r.x - p.x) / d.x);
    if (d.y > 0.0001f) best = fminf(best, (r.y + r.height - p.y) / d.y);
    if (d.y < -0.0001f) best = fminf(best, (r.y - p.y) / d.y);
    return best;
}

/* ---- Shards ------------------------------------------------------------------- */

/* Keeps the part of polygon in[0..n) on the given side of the line through
 * p with normal nrm (sign +1: dot(v - p, nrm) >= 0). Returns the count. */
static int clip(const Vector2 *in, int n, Vector2 p, Vector2 nrm, float sign, Vector2 *out, int max)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        Vector2 a = in[i], b = in[(i + 1) % n];
        float da = sign * dot(sub(a, p), nrm), db = sign * dot(sub(b, p), nrm);
        if (da >= 0.0f) {
            if (m >= max) return 0;
            out[m++] = a;
        }
        if ((da >= 0.0f) != (db >= 0.0f)) {
            float k = da / (da - db);
            if (m >= max) return 0;
            out[m++] = add(a, mul(sub(b, a), k));
        }
    }
    return m;
}

/* Splits every piece the line through p (along dir) crosses. */
static void cut_board(Vector2 p, Vector2 dir)
{
    Vector2 nrm = { -dir.y, dir.x };
    int i, count = fin.shard_n;
    for (i = 0; i < count; i++) {
        Vector2 a[SHARD_PTS], b[SHARD_PTS];
        int na = clip(fin.shards[i].p, fin.shards[i].n, p, nrm, 1.0f, a, SHARD_PTS);
        int nb = clip(fin.shards[i].p, fin.shards[i].n, p, nrm, -1.0f, b, SHARD_PTS);
        if (na < 3 || nb < 3 || fin.shard_n >= MAX_SHARDS)
            continue;
        memcpy(fin.shards[i].p, a, sizeof(Vector2) * (size_t)na);
        fin.shards[i].n = na;
        memcpy(fin.shards[fin.shard_n].p, b, sizeof(Vector2) * (size_t)nb);
        fin.shards[fin.shard_n].n = nb;
        fin.shard_n++;
    }
}

/* Where each piece sits, and which way it leaves: straight off the line. */
static void settle_shards(void)
{
    Vector2 d = norm(sub(fin.b, fin.a));
    int i, k;
    for (i = 0; i < fin.shard_n; i++) {
        shard *s = &fin.shards[i];
        Vector2 c = { 0, 0 }, foot, away;
        for (k = 0; k < s->n; k++)
            c = add(c, s->p[k]);
        c = mul(c, 1.0f / (float)s->n);
        foot = add(fin.a, mul(d, dot(sub(c, fin.a), d)));
        away = sub(c, foot);
        if (dot(away, away) < 4.0f)
            away = (Vector2){ -d.y, d.x };
        s->home = c;
        s->away = norm(away);
        s->off = s->vel = (Vector2){ 0, 0 };
        s->ang = s->spin = 0.0f;
    }
}

/* ---- Events ------------------------------------------------------------------- */

static void cut_lands(const slash *s, int sparks, int embers, float speed)
{
    int i;
    for (i = 0; i < sparks; i++) {
        float u = fx_range(0.05f, 0.95f);
        Vector2 p = bez(s, u), tg = bez_tangent(s, u), n = { -tg.y, tg.x };
        float side = fx_sign(), sp = fx_range(0.3f, 1.0f) * speed, along = fx_range(-0.6f, 0.9f);
        spawn(P_RED, p, (Vector2){ (n.x * side + tg.x * along) * sp, (n.y * side + tg.y * along) * sp },
              fx_range(0.2f, 0.55f), 1.0f);
    }
    for (i = 0; i < embers; i++)
        spawn(P_EMBER, bez(s, fx_range(0.1f, 0.9f)), (Vector2){ fx_range(-25.0f, 25.0f), fx_range(-70.0f, -20.0f) },
              fx_range(0.6f, 1.2f), 1.0f);
}

static void burst(Vector2 c, float r, int debris, int sparks, float speed)
{
    int i;
    for (i = 0; i < debris; i++) {
        float a = fx_range(0.0f, 2.0f * PI), sp = fx_range(0.3f, 1.0f) * speed;
        spawn(P_DEBRIS, (Vector2){ c.x + cosf(a) * r, c.y + sinf(a) * r },
              (Vector2){ cosf(a) * sp, sinf(a) * sp - fx_range(40.0f, 160.0f) }, fx_range(0.4f, 0.9f),
              fx_rand() < 0.3f ? 2.0f : 1.0f);
    }
    for (i = 0; i < sparks; i++) {
        float a = fx_range(0.0f, 2.0f * PI), sp = fx_range(0.35f, 1.0f) * speed * 1.2f;
        spawn(P_VIO, (Vector2){ c.x + cosf(a) * r * 0.9f, c.y + sinf(a) * r * 0.9f },
              (Vector2){ cosf(a) * sp, sinf(a) * sp }, fx_range(0.2f, 0.5f), 1.0f);
    }
}

static void mark_smash(mark_fx *m)
{
    int i;
    m->smashed = 1;
    sfx_play_at(SFX_SMASH, MARK_VOLUME, fx_range(1.25f, 1.35f));
    shake(4.0f, 0.15f);
    flash_white = fmaxf(flash_white, 0.18f);
    burst(m->c, m->r, 10, 12, 260.0f);
    for (i = 0; i < MARK_CRACKS; i++) {
        float a = ((float)i + fx_range(-0.3f, 0.3f)) / MARK_CRACKS * 2.0f * PI;
        float r0 = m->r * 0.9f, len = fx_range(14.0f, 28.0f);
        add_crack(&m->cracks[i], (Vector2){ m->c.x + cosf(a) * r0, m->c.y + sinf(a) * r0 },
                  (Vector2){ m->c.x + cosf(a) * (r0 + len), m->c.y + sinf(a) * (r0 + len) },
                  fx_range(1.0f, 1.5f), fx_range(0.0f, 0.03f), fx_range(0.07f, 0.12f), 0);
    }
}

static void fin_smash(void)
{
    Vector2 mid = mul(add(fin.a, fin.b), 0.5f);
    fin.smashed = 1;
    sfx_play(SFX_SMASH);
    shake(14.0f, 0.45f);
    flash_white = fmaxf(flash_white, 0.75f);
    burst(mid, 60.0f, 36, 34, 520.0f);
}

static void fin_shatter(void)
{
    int i;
    fin.broke = 1;
    shake(9.0f, 0.3f);
    for (i = 0; i < fin.shard_n; i++) {
        shard *s = &fin.shards[i];
        float near = 1.0f - fx_clamp01(sqrtf(dot(sub(s->home, mul(add(fin.a, fin.b), 0.5f)),
                                               sub(s->home, mul(add(fin.a, fin.b), 0.5f)))) / 260.0f);
        float sp = fx_range(140.0f, 220.0f) + 260.0f * near;
        s->vel = (Vector2){ s->away.x * sp + fx_range(-40.0f, 40.0f), s->away.y * sp - fx_range(120.0f, 260.0f) };
        s->spin = fx_sign() * fx_range(1.5f, 5.0f);
    }
    /* Grit off the break, all along the line. */
    for (i = 0; i < 40; i++) {
        Vector2 p = add(fin.a, mul(sub(fin.b, fin.a), fx_range(-0.2f, 1.2f)));
        float a = fx_range(0.0f, 2.0f * PI), sp = fx_range(120.0f, 420.0f);
        spawn(i % 3 ? P_DEBRIS : P_VIO, p, (Vector2){ cosf(a) * sp, sinf(a) * sp - 120.0f }, fx_range(0.4f, 0.9f),
              fx_rand() < 0.3f ? 2.0f : 1.0f);
    }
}

/* ---- Public ----------------------------------------------------------------------- */

void strikes_reset(void)
{
    memset(marks, 0, sizeof marks);
    memset(parts, 0, sizeof parts);
    memset(&fin, 0, sizeof fin);
    shake_amp = shake_until = shake_len = 0.0f;
    flash_red = flash_white = 0.0f;
}

void strikes_unload(void) { fx_layer_unload(&layer); }

void strikes_mark(char side, Rectangle cell)
{
    mark_fx *m = &marks[0];
    int i;
    float h;

    for (i = 0; i < MAX_MARKS; i++) {   /* a free slot, or the oldest */
        if (!marks[i].on) { m = &marks[i]; break; }
        if (marks[i].at < m->at) m = &marks[i];
    }
    memset(m, 0, sizeof *m);
    m->on = 1;
    m->side = side;
    m->c = (Vector2){ cell.x + cell.width / 2.0f, cell.y + cell.height / 2.0f };
    m->r = fminf(cell.width, cell.height) * 0.34f;
    m->at = t;
    h = fminf(cell.width, cell.height) * 0.42f;
    if (side == 'X') {
        sfx_play_at(SFX_SLASH, MARK_VOLUME, fx_range(1.2f, 1.3f));
        make_slash(&m->cut[0], (Vector2){ m->c.x - h, m->c.y - h }, (Vector2){ m->c.x + h, m->c.y + h }, 6.0f, t, MARK_SWEEP);
        make_slash(&m->cut[1], (Vector2){ m->c.x + h, m->c.y - h }, (Vector2){ m->c.x - h, m->c.y + h }, -6.0f,
                   t + MARK_GAP, MARK_SWEEP);
    } else {
        mark_smash(m);
    }
}

void strikes_finish(char side, Vector2 from, Vector2 to, Rectangle board)
{
    Vector2 d = norm(sub(to, from)), n = { -d.y, d.x };
    float reach = ray_exit(from, mul(d, -1.0f), board) + 46.0f;   /* past the board's edge */
    float reach2 = ray_exit(to, d, board) + 46.0f;
    int i;

    memset(&fin, 0, sizeof fin);
    fin.on = 1;
    fin.side = side;
    fin.board = board;
    fin.a = from;
    fin.b = to;
    fin.at = t;

    /* The board as one piece, then cut. */
    fin.shards[0].p[0] = (Vector2){ board.x, board.y };
    fin.shards[0].p[1] = (Vector2){ board.x + board.width, board.y };
    fin.shards[0].p[2] = (Vector2){ board.x + board.width, board.y + board.height };
    fin.shards[0].p[3] = (Vector2){ board.x, board.y + board.height };
    fin.shards[0].n = 4;
    fin.shard_n = 1;
    cut_board(from, d);

    if (side == 'X') {
        make_slash(&fin.cut, sub(from, mul(d, reach)), add(to, mul(d, reach2)), 10.0f, t + FIN_DELAY, FIN_SWEEP);
    } else {
        /* A seam along the line, then breaks running out across it both ways. */
        Vector2 e0 = add(from, mul(d, -ray_exit(from, mul(d, -1.0f), board)));
        Vector2 e1 = add(to, mul(d, ray_exit(to, d, board)));
        add_crack(&fin.cracks[fin.crack_n++], e0, e1, 2.2f, 0.0f, 0.10f, 1);
        for (i = 0; i < FIN_CUTS; i++) {
            Vector2 p = add(from, mul(sub(to, from), ((float)i + 0.5f) / FIN_CUTS + fx_range(-0.06f, 0.06f)));
            float ang = atan2f(n.y, n.x) + fx_range(-0.8f, 0.8f);
            Vector2 cd = { cosf(ang), sinf(ang) };
            cut_board(p, cd);
            add_crack(&fin.cracks[fin.crack_n++], p, add(p, mul(cd, ray_exit(p, cd, board))),
                      fx_range(1.8f, 2.6f), 0.04f + fx_range(0.0f, 0.06f), fx_range(0.12f, 0.2f), 0);
            add_crack(&fin.cracks[fin.crack_n++], p, sub(p, mul(cd, ray_exit(p, mul(cd, -1.0f), board))),
                      fx_range(1.8f, 2.6f), 0.04f + fx_range(0.0f, 0.06f), fx_range(0.12f, 0.2f), 0);
        }
    }
    settle_shards();
}

int strikes_board_live(void)
{
    return !fin.on || t < fin.at + (fin.side == 'X' ? X_SPLIT : O_SHATTER);
}

void strikes_update(float dt)
{
    int i, j;

    t += dt;
    flash_red = fmaxf(0.0f, flash_red - dt / 0.16f);
    flash_white = fmaxf(0.0f, flash_white - dt / 0.3f);

    for (i = 0; i < MAX_MARKS; i++) {
        mark_fx *m = &marks[i];
        if (!m->on)
            continue;
        if (m->side == 'X')
            for (j = 0; j < 2; j++)
                if (!m->landed[j] && t >= m->cut[j].at + m->cut[j].sweep) {
                    m->landed[j] = 1;
                    shake(3.0f, 0.12f);
                    flash_red = fmaxf(flash_red, 0.22f);
                    cut_lands(&m->cut[j], 10, 2, 300.0f);
                }
        if (t - m->at > MARK_LIFE)
            m->on = 0;
    }

    if (fin.on) {
        float f = t - fin.at;
        if (fin.side == 'X' && !fin.swung && t >= fin.cut.at) {
            fin.swung = 1;
            sfx_play_at(SFX_SLASH, 1.2f, 0.9f);
        }
        if (fin.side == 'X' && !fin.landed && t >= fin.cut.at + fin.cut.sweep) {
            fin.landed = 1;
            shake(10.0f, 0.35f);
            flash_red = 1.0f;
            cut_lands(&fin.cut, 46, 12, 520.0f);
        }
        if (fin.side == 'O' && !fin.smashed && f >= O_SMASH)
            fin_smash();
        if (fin.side == 'O' && !fin.broke && f >= O_SHATTER)
            fin_shatter();
        if (fin.side == 'X' && !fin.broke && f >= X_SPLIT)
            fin.broke = 1;

        for (i = 0; i < fin.shard_n; i++) {
            shard *s = &fin.shards[i];
            if (!fin.broke)
                break;
            if (fin.side == 'X') {
                /* The two halves part along the cut and sag a little. */
                float k = f - X_SPLIT, e = ease_out(k / 0.45f);
                s->off = add(mul(s->away, 26.0f * e + 12.0f * k), (Vector2){ 0.0f, 22.0f * k * k });
                s->ang = (dot(s->away, (Vector2){ 1.0f, 0.0f }) >= 0.0f ? 1.0f : -1.0f) * 0.07f * e;
            } else {
                s->vel.y += 1300.0f * dt;
                s->vel.x /= 1.0f + 0.4f * dt;
                s->off = add(s->off, mul(s->vel, dt));
                s->ang += s->spin * dt;
            }
        }
    }

    for (i = 0; i < MAX_PARTS; i++) {
        particle *p = &parts[i];
        float g = p->kind == P_DEBRIS ? 1100.0f : (p->kind == P_EMBER ? -20.0f : 380.0f);
        float drag = p->kind == P_DEBRIS ? 0.6f : 2.4f;
        if (p->age >= p->life)
            continue;
        p->age += dt;
        p->vel.y += g * dt;
        p->vel.x /= 1.0f + drag * dt;
        p->vel.y /= 1.0f + drag * dt;
        p->pos = add(p->pos, mul(p->vel, dt));
    }
}

Vector2 strikes_shake(void)
{
    float amp = t < shake_until ? shake_amp * (shake_until - t) / shake_len : 0.0f;
    return (Vector2){ sinf(t * 97.0f) * amp, cosf(t * 71.0f) * amp };
}

/* ---- Pixel layer ----------------------------------------------------------------- */

/* One cut, inked as far as the blade has got: dark outline, body cooling
 * from blade red to ember, a hot edge and a white core while it's fresh. */
static void draw_cut(const slash *s, float thick, float heat_time)
{
    enum { N = 32 };
    Vector2 pts[N + 1];
    float rad[N + 1], head, landed, k, a;
    Color body;
    int i;

    if (t < s->at)
        return;
    head = ease_out((t - s->at) / s->sweep);
    landed = t - (s->at + s->sweep);
    k = landed < 0.0f ? 1.0f : 1.0f - landed / heat_time;
    if (k <= 0.0f)
        return;
    a = fx_clamp01(k * 2.5f);
    body = fx_mix(RED_EMBER, BLADE, fx_clamp01((k - 0.2f) / 0.4f));
    for (i = 0; i <= N; i++) {
        float u = head * (float)i / (float)N;
        pts[i] = bez(s, u);
        rad[i] = thick * powf(sinf(PI * u), 0.7f) + 0.4f;
    }
    for (i = 0; i < N; i++) fx_ink(&layer, pts, i, i + 1, rad[i] + 1.4f, fx_alpha(RED_DEEP, a));
    for (i = 0; i < N; i++) fx_ink(&layer, pts, i, i + 1, rad[i], fx_alpha(body, a));
    if (k > 0.45f)
        for (i = 0; i < N; i++) fx_ink(&layer, pts, i, i + 1, rad[i] * 0.5f, RED_HOT);
    if (k > 0.6f)
        fx_ink(&layer, pts, N / 10, N - N / 10, 0.5f, WHITE);
    if (head < 1.0f) {
        DrawCircleV(fx_to(&layer, pts[N]), 2.0f, WHITE);   /* the blade's edge, racing ahead */
    } else if (landed < 0.12f) {
        /* The cut runs on past both ends for a moment, thin as a hair. */
        float p = landed / 0.12f, len = 60.0f * ease_out(p) * thick / 3.0f;
        Vector2 ta = bez_tangent(s, 0.0f), tb = bez_tangent(s, 1.0f);
        Vector2 ea[2] = { s->a, sub(s->a, mul(ta, len)) }, eb[2] = { s->b, add(s->b, mul(tb, len)) };
        fx_ink(&layer, ea, 0, 1, 0.5f, fx_alpha(WHITE, 1.0f - p));
        fx_ink(&layer, eb, 0, 1, 0.5f, fx_alpha(WHITE, 1.0f - p));
    }
}

/* Cracks opening, with a fade (a) and the violet heat still in them. */
static void draw_cracks(const crack *cs, int n, float since, float a)
{
    Vector2 tmp[CRACK_PTS];
    float heat = fmaxf(0.0f, 1.0f - since / 0.45f);
    int pass, i, k;

    if (a <= 0.0f)
        return;
    for (pass = 0; pass < 4; pass++)
        for (i = 0; i < n; i++) {
            const crack *c = &cs[i];
            float o = ease_out((since - c->delay) / c->dur);
            int upto = (int)(o * (float)(c->n - 1));
            Vector2 shift = pass == 0 ? (Vector2){ PIX, PIX } : (pass == 1 ? (Vector2){ -PIX, -PIX } : (Vector2){ 0, 0 });
            Color col = pass == 0 ? STONE[2] : (pass == 1 ? fx_mix(STONE[0], VIO_LIGHT, heat * 0.4f) : GAP);
            float scale = pass == 3 ? 0.45f : 1.0f, plus = pass < 2 ? 0.5f : 0.0f;
            if (upto < 1)
                continue;
            if (pass == 3) {
                if (heat <= 0.05f)
                    continue;
                col = heat > 0.6f ? VIO_LIGHT : (heat > 0.3f ? VIO : VIO_COLD);
            }
            for (k = 0; k <= upto; k++)
                tmp[k] = add(c->p[k], shift);
            for (k = 0; k < upto; k++) {
                float r = crack_r(c, k) * scale + plus;
                if (r > 0.15f)
                    fx_ink(&layer, tmp, k, k + 1, r, fx_alpha(col, a * (pass == 3 ? fx_clamp01(heat * 1.6f) : 1.0f)));
            }
            if (pass == 2 && o < 1.0f)   /* white tips racing out */
                fx_ink(&layer, c->p, upto > 2 ? upto - 2 : 0, upto, 0.5f, fx_alpha(WHITE, a));
        }
}

/* A hammer's ring: slams down from big, white-hot for an instant, then
 * violet with a light rim; a shockwave rolls out from it. */
static void draw_stamp(Vector2 c, float r, float thick, float since, float hold, float wave)
{
    Vector2 q = fx_to(&layer, c);
    float e = ease_out(since / 0.08f), s = 1.0f + 0.6f * (1.0f - e) * (1.0f - e) * (1.0f - e);
    float ro = r * s / PIX, ri = (r - thick) * s / PIX;
    float a = fx_clamp01(1.0f - (since - hold) / 0.2f);
    int i;

    if (since < 0.0f)
        return;
    if (a > 0.0f) {
        DrawRing(q, ri - 1.2f, ro + 1.2f, 0.0f, 360.0f, 64, fx_alpha(VIO_DEEP, a));
        DrawRing(q, ri, ro, 0.0f, 360.0f, 64, fx_alpha(since < 0.05f ? WHITE : fx_mix(VIO, VIO_LIGHT, 0.4f), a));
        DrawRing(q, ro - 1.4f, ro - 0.5f, 200.0f, 340.0f, 40, fx_alpha(VIO_LIGHT, a));
        DrawRing(q, ri, ri + 0.8f, 20.0f, 160.0f, 40, fx_alpha(VIO_SHADE, a));
    }
    for (i = 0; i < 2; i++) {
        float pi = (since - 0.06f * (float)i) / 0.32f;
        float rr = (r + wave * (1.0f + 0.3f * (float)i) * ease_out(pi)) / PIX, th = 3.0f * (1.0f - pi) + 0.8f;
        if (pi <= 0.0f || pi >= 1.0f)
            continue;
        DrawRing(q, rr - th, rr, 0.0f, 360.0f, 72, fx_alpha(fx_mix(WHITE, VIO_LIGHT, pi), 1.0f - pi));
    }
}

static void draw_particles(void)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        const particle *p = &parts[i];
        float k;
        if (p->age >= p->life)
            continue;
        k = 1.0f - p->age / p->life;
        if (p->kind == P_DEBRIS) {
            Vector2 q = fx_to_px(&layer, p->pos);
            DrawRectangle((int)q.x, (int)q.y, (int)p->size, (int)p->size, fx_alpha(STONE[p->shade], fx_clamp01(k * 3.0f)));
        } else if (p->kind == P_EMBER) {
            Vector2 q = fx_to_px(&layer, p->pos);
            if (fmodf(p->age * 13.0f + (float)i, 2.0f) < 1.4f)
                DrawPixelV((Vector2){ q.x - 0.5f, q.y - 0.5f }, fx_alpha(k > 0.5f ? RED_HOT : BLADE, k * 1.5f));
        } else {
            int red = p->kind == P_RED;
            float speed = fmaxf(0.001f, sqrtf(dot(p->vel, p->vel)));
            float len = fminf(7.0f, 1.0f + speed * 0.02f);
            Vector2 head = fx_to_px(&layer, p->pos), u = { p->vel.x / speed, p->vel.y / speed };
            Vector2 mid = { floorf(head.x - u.x * len * 0.45f) + 0.5f, floorf(head.y - u.y * len * 0.45f) + 0.5f };
            Vector2 tail = { floorf(head.x - u.x * len) + 0.5f, floorf(head.y - u.y * len) + 0.5f };
            DrawLineV(tail, mid, red ? RED_DEEP : VIO_SHADE);
            DrawLineV(mid, head, k > 0.6f ? WHITE : (k > 0.3f ? (red ? RED_HOT : VIO_LIGHT) : (red ? BLADE : VIO)));
        }
    }
}

void strikes_prerender(void)
{
    int i, j;

    fx_layer_begin(&layer, backdrop_view(), PIX, 1);

    for (i = 0; i < MAX_MARKS; i++) {
        const mark_fx *m = &marks[i];
        float since = t - m->at;
        if (!m->on)
            continue;
        if (m->side == 'X') {
            for (j = 0; j < 2; j++)
                draw_cut(&m->cut[j], 2.2f, 0.35f);
        } else {
            draw_cracks(m->cracks, MARK_CRACKS, since, fx_clamp01(1.0f - (since - 0.45f) / 0.45f));
            draw_stamp(m->c, m->r, m->r * 0.3f, since, 0.05f, 46.0f);
        }
    }

    if (fin.on) {
        float f = t - fin.at;
        if (fin.side == 'X') {
            /* The cut stays hot on the board until it splits, then the halves carry its edges. */
            if (!fin.broke)
                draw_cut(&fin.cut, 4.5f, 1.0f);
        } else if (f >= O_SMASH) {
            if (!fin.broke)
                draw_cracks(fin.cracks, fin.crack_n, f - O_SMASH, 1.0f);
            draw_stamp(mul(add(fin.a, fin.b), 0.5f), 64.0f, 18.0f, f - O_SMASH, O_SHATTER - O_SMASH, 260.0f);
        }
    }

    draw_particles();
    fx_layer_end(&layer);
}

/* ---- On screen ------------------------------------------------------------------- */

/* One piece's corner k, moved and turned. */
static Vector2 place(const shard *s, int k)
{
    Vector2 r = sub(s->p[k], s->home);
    float c = cosf(s->ang), sn = sinf(s->ang);
    return add(add(s->home, s->off), (Vector2){ r.x * c - r.y * sn, r.x * sn + r.y * c });
}

/* A triangle in the winding raylib draws (it culls the other one). */
static void tri_order(const Vector2 *v, int *a, int *b, int *c)
{
    float cross = (v[*b].x - v[*a].x) * (v[*c].y - v[*a].y) - (v[*b].y - v[*a].y) * (v[*c].x - v[*a].x);
    if (cross > 0.0f) {
        int tmp = *b;
        *b = *c;
        *c = tmp;
    }
}

int strikes_draw_board(Texture2D tex)
{
    float f = t - fin.at;
    float a = fx_clamp01(1.0f - (f - 1.2f) / 0.4f);   /* fades once it's well apart */
    float heat = fx_clamp01(1.0f - (f - X_SPLIT) / 0.6f);
    Vector2 d = norm(sub(fin.b, fin.a));
    unsigned char alpha = (unsigned char)(255.0f * a);
    int i, k;

    if (!fin.on || strikes_board_live())
        return 0;

    for (i = 0; i < fin.shard_n; i++) {
        const shard *s = &fin.shards[i];
        Vector2 v[SHARD_PTS], sh[SHARD_PTS];
        for (k = 0; k < s->n; k++) {
            v[k] = place(s, k);
            sh[k] = add(v[k], (Vector2){ -5.0f, 5.0f });
        }
        /* Its shadow, then the piece of the board's picture. */
        for (k = 1; k < s->n - 1; k++) {
            int ia = 0, ib = k, ic = k + 1;
            tri_order(sh, &ia, &ib, &ic);
            DrawTriangle(sh[ia], sh[ib], sh[ic], fx_alpha(BLACK, 0.4f * a));
        }
        /* The picture is premultiplied (see game.c), so the fade goes on every channel. */
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        rlBegin(RL_TRIANGLES);
        rlSetTexture(tex.id);   /* after rlBegin: starting a new mode resets the texture */
        rlColor4ub(alpha, alpha, alpha, alpha);
        for (k = 1; k < s->n - 1; k++) {
            int idx[3] = { 0, k, k + 1 }, j;
            tri_order(v, &idx[0], &idx[1], &idx[2]);
            for (j = 0; j < 3; j++) {
                const Vector2 *home = &s->p[idx[j]];
                rlTexCoord2f((home->x - fin.board.x) / fin.board.width, 1.0f - (home->y - fin.board.y) / fin.board.height);
                rlVertex2f(v[idx[j]].x, v[idx[j]].y);
            }
        }
        rlEnd();
        rlSetTexture(0);
        EndBlendMode();

        /* Ink round the break; for X, the cut edge still glowing. */
        for (k = 0; k < s->n; k++) {
            int k2 = (k + 1) % s->n;
            Vector2 p0 = s->p[k], p1 = s->p[k2];
            float d0 = (p0.x - fin.a.x) * -d.y + (p0.y - fin.a.y) * d.x;
            float d1 = (p1.x - fin.a.x) * -d.y + (p1.y - fin.a.y) * d.x;
            int inside = !(fabsf(p0.x - p1.x) < 0.5f && (fabsf(p0.x - fin.board.x) < 0.5f || fabsf(p0.x - fin.board.x - fin.board.width) < 0.5f)) &&
                         !(fabsf(p0.y - p1.y) < 0.5f && (fabsf(p0.y - fin.board.y) < 0.5f || fabsf(p0.y - fin.board.y - fin.board.height) < 0.5f));
            if (!inside)
                continue;   /* the board's own edge */
            DrawLineEx(v[k], v[k2], 2.0f, fx_alpha(INK, a));
            if (fin.side == 'X' && fabsf(d0) < 0.5f && fabsf(d1) < 0.5f && heat > 0.0f) {
                DrawLineEx(v[k], v[k2], 4.0f, fx_alpha(BLADE, heat * a));
                DrawLineEx(v[k], v[k2], 1.5f, fx_alpha(RED_HOT, heat * a));
            }
        }
    }
    return 1;
}

void strikes_draw(void)
{
    Rectangle v = backdrop_view();
    Vector2 s = strikes_shake();

    rlPushMatrix();
    rlTranslatef(s.x, s.y, 0.0f);
    fx_layer_draw(&layer);

    /* Light from the finishing blow, smooth on top of the pixels. */
    if (fin.on) {
        float f = t - fin.at;
        BeginBlendMode(BLEND_ADDITIVE);
        if (fin.side == 'X' && fin.landed) {
            float k = fx_clamp01(1.0f - (t - fin.cut.at - fin.cut.sweep) / 0.6f);
            for (int i = 0; i <= 16 && k > 0.0f; i++) {
                Vector2 p = bez(&fin.cut, (float)i / 16.0f);
                DrawCircleGradient((int)p.x, (int)p.y, 26.0f, fx_alpha(BLADE, 0.3f * k), fx_alpha(BLADE, 0.0f));
            }
        } else if (fin.side == 'O' && f >= O_SMASH) {
            float k = fx_clamp01(1.0f - (f - O_SMASH) / 0.5f);
            Vector2 c = mul(add(fin.a, fin.b), 0.5f);
            if (k > 0.0f)
                DrawCircleGradient((int)c.x, (int)c.y, 140.0f, fx_alpha(VIO, 0.35f * k), fx_alpha(VIO, 0.0f));
        }
        EndBlendMode();
    }
    rlPopMatrix();

    if (flash_red > 0.0f)
        DrawRectangleRec(v, fx_alpha((Color){ 255, 60, 80, 255 }, 0.3f * flash_red));
    if (flash_white > 0.0f)
        DrawRectangleRec(v, fx_alpha(WHITE, 0.55f * flash_white));
}
