#include "inspector.h"
#include "raygui.h"
#include "render.h"

#include <math.h>
#include <stdio.h>

#define INSP_W        330
#define INSP_H        450
#define INSP_TITLE_H  24
#define INSP_ROWS     14     /* list rows visible */
#define INSP_ROW_H    13
#define LETTER_W      7      /* fixed advance per sequence letter, px */
#define MAX_ROWS      4096   /* list entries built per frame */

static const Color kAbilCol[ABIL_COUNT] = {
    { 255, 80, 80, 255 }, { 245, 215, 60, 255 }, { 110, 150, 255, 255 }, { 80, 220, 140, 255 }
};
static const Color kMembrane = { 240, 210, 110, 255 };

void InspectorInit(Inspector *in) {
    *in = (Inspector){ 0 };
    in->win = (Rectangle){ 12, 40, INSP_W, INSP_H };
    in->vesIdx = -1;
}

/* Wrap-aware squared distance in tiles */
static float Dist2(float ax, float ay, float bx, float by) {
    float dx = ax - bx;
    if (dx >  FIELD_W * 0.5f) dx -= FIELD_W;
    if (dx < -FIELD_W * 0.5f) dx += FIELD_W;
    float dy = ay - by;
    return dx * dx + dy * dy;
}

static inline int WrapTile(int x, int y) {
    return y * FIELD_W + ((x % FIELD_W) + FIELD_W) % FIELD_W;
}

/* Nearest chain around (x, y) within `radius` tiles of search; optionally only
   chains with the given sequence. Returns its index in the chain arrays or -1. */
static int FindChain(const ChainSys *cs, float x, float y, int radius, float maxD2,
                     bool matchSeq, uint64_t seq, int len) {
    int cx = (int)floorf(x), cy = (int)floorf(y), best = -1;
    float bestD2 = maxD2;
    for (int dy = -radius; dy <= radius; dy++) {
        int yy = cy + dy;
        if (yy < 0 || yy >= FIELD_H) continue;
        for (int dx = -radius; dx <= radius; dx++) {
            int c = WrapTile(cx + dx, yy);
            for (int k = cs->tileStart[c]; k < cs->tileStart[c + 1]; k++) {
                if (matchSeq && (cs->a.len[k] != len || cs->a.seq[k] != seq)) continue;
                float d2 = Dist2(cs->a.x[k], cs->a.y[k], x, y);
                if (d2 < bestD2) { bestD2 = d2; best = k; }
            }
        }
    }
    return best;
}

/* Vesicle around (x, y): with id = 0, the one whose membrane contains the point
   (nearest center); otherwise the one with that id. Searches home tiles within
   `radius`. Returns its index or -1. */
static int FindVes(const VesSys *vs, float x, float y, int radius, uint64_t id) {
    int cx = (int)floorf(x), cy = (int)floorf(y), best = -1;
    float bestD2 = 1e30f;
    for (int dy = -radius; dy <= radius; dy++) {
        int yy = cy + dy;
        if (yy < 0 || yy >= FIELD_H) continue;
        for (int dx = -radius; dx <= radius; dx++) {
            int c = WrapTile(cx + dx, yy);
            for (int v = vs->tileStart[c]; v < vs->tileStart[c + 1]; v++) {
                if (id && vs->a.id[v] != id) continue;
                float d2 = Dist2(vs->a.x[v], vs->a.y[v], x, y);
                if (!id && d2 > vs->a.r[v] * vs->a.r[v]) continue;
                if (d2 < bestD2) { bestD2 = d2; best = v; }
            }
        }
    }
    return best;
}

static void SelectChain(Inspector *in, const ChainSys *cs, int k) {
    in->hasChain = true;
    in->lost     = false;
    in->seq      = cs->a.seq[k];
    in->len      = cs->a.len[k];
    in->x        = cs->a.x[k];
    in->y        = cs->a.y[k];
}

static void SelectVes(Inspector *in, const VesSys *vs, int v) {
    in->hasVes  = true;
    in->vesLost = false;
    in->vesIdx  = v;
    in->vesId   = vs->a.id[v];
    in->vx      = vs->a.x[v];
    in->vy      = vs->a.y[v];
    in->listScroll = 0;
}

void InspectorPick(Inspector *in, const Simulation *s, Vector2 worldPx, float zoom) {
    float x = worldPx.x / TILE_PX, y = worldPx.y / TILE_PX;
    if (y < 0.0f || y >= (float)FIELD_H) return;
    x = fmodf(x, (float)FIELD_W);
    if (x < 0.0f) x += FIELD_W;

    in->open       = true;
    in->tile       = (int)y * FIELD_W + (int)x;
    in->hasChain   = false;
    in->lost       = false;
    in->hasVes     = false;
    in->vesIdx     = -1;
    in->listScroll = 0;
    in->lastTick   = s->tick;

    /* Chain under the cursor (its glyph plus a few screen pixels) */
    if (zoom >= GLYPH_MIN_ZOOM) {
        float tol = (GlyphRadius(8) + 3.0f / zoom) / TILE_PX;
        int k = FindChain(&s->chains, x, y, 1, tol * tol, false, 0, 0);
        if (k >= 0) {
            SelectChain(in, &s->chains, k);
            int v = s->chains.a.ves[k];
            if (v >= 0) SelectVes(in, &s->ves, v);
            return;
        }
    }
    /* Otherwise a vesicle whose membrane contains the click */
    if (zoom >= VES_MIN_ZOOM) {
        int v = FindVes(&s->ves, x, y, 2, 0);
        if (v >= 0) SelectVes(in, &s->ves, v);
    }
}

void InspectorFollow(Inspector *in, const Simulation *s) {
    long long dt = s->tick - in->lastTick;
    if (!in->open || dt <= 0) { in->lastTick = s->tick; return; }
    in->lastTick = s->tick;
    /* Search radius grows with the ticks since the last frame (turbo). */
    int radius = 1 + (int)(dt * 0.12f);
    if (radius > 8) radius = 8;

    if (in->hasVes && !in->vesLost) {
        int v = FindVes(&s->ves, in->vx, in->vy, radius + 1, in->vesId);
        if (v < 0) {
            in->vesLost = true;
            in->vesIdx = -1;
        } else {
            in->vesIdx = v;
            in->vx = s->ves.a.x[v];
            in->vy = s->ves.a.y[v];
            in->tile = (int)in->vy * FIELD_W + (int)in->vx;
        }
    }
    if (in->hasChain && !in->lost) {
        float maxD = (float)radius;
        int k = FindChain(&s->chains, in->x, in->y, radius, maxD * maxD, true, in->seq, in->len);
        if (k < 0) { in->lost = true; return; }
        in->x = s->chains.a.x[k];
        in->y = s->chains.a.y[k];
        if (!in->hasVes || in->vesLost) in->tile = (int)in->y * FIELD_W + (int)in->x;
    }
}

bool InspectorHovered(const Inspector *in, Vector2 mouse) {
    return in->open && CheckCollisionPointRec(mouse, in->win);
}

int DrawSequence(int x, int y, uint64_t seq, int len, int fontSize) {
    uint32_t mask[ABIL_COUNT];
    int q[ABIL_COUNT];
    for (int ab = 0; ab < ABIL_COUNT; ab++)
        mask[ab] = ChainMotifPositions(seq, len, (AbilityId)ab, &q[ab]);
    for (int i = 0; i < len; i++) {
        Color c = { 150, 150, 160, 255 };
        for (int ab = 0; ab < ABIL_COUNT; ab++) {
            if (mask[ab] & (1u << i)) {
                c = kAbilCol[ab];
                if (q[ab] == 1) { c.r = (unsigned char)(c.r * 6 / 10); c.g = (unsigned char)(c.g * 6 / 10); c.b = (unsigned char)(c.b * 6 / 10); }
                break;
            }
        }
        char letter[2] = { (char)('A' + ((seq >> (2 * i)) & 3)), 0 };
        DrawText(letter, x + i * LETTER_W, y, fontSize, c);
    }
    return len * LETTER_W;
}

/* "Replicase exact, Stabilizer ~1" */
static const char *AbilityText(uint8_t abil) {
    static char buf[96];
    int n = 0;
    buf[0] = 0;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        uint32_t q = ABIL_Q(abil, ab);
        if (!q) continue;
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s%s %s", n ? ", " : "",
                      AbilityName((AbilityId)ab), q == 2 ? "exact" : "~1");
    }
    return n ? buf : "no ability";
}

/* List entry: a vesicle (kind 1) or a chain (kind 0), by index */
typedef struct { int kind, idx; } Row;

void InspectorDraw(Inspector *in, const Simulation *s) {
    if (!in->open) return;
    Vector2 mouse = GetMousePosition();

    /* Drag by the title bar (excluding the close button on the right) */
    Rectangle title = { in->win.x, in->win.y, in->win.width - 26, INSP_TITLE_H };
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, title)) {
        in->dragging   = true;
        in->dragOffset = (Vector2){ mouse.x - in->win.x, mouse.y - in->win.y };
    }
    if (in->dragging) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            in->win.x = mouse.x - in->dragOffset.x;
            in->win.y = mouse.y - in->dragOffset.y;
        } else {
            in->dragging = false;
        }
    }

    const Env *e = &s->env;
    const ChainSys *cs = &s->chains;
    const VesSys *vs = &s->ves;
    bool vesMode = in->hasVes && !in->vesLost && in->vesIdx >= 0 && in->vesIdx < vs->count;
    int v = vesMode ? in->vesIdx : -1;
    int cx = in->tile % FIELD_W, cy = in->tile / FIELD_W;
    const char *ttl = vesMode
        ? TextFormat("Vesicle  gen %d  at (%d, %d)", vs->a.gen[v], cx, cy)
        : TextFormat("Tile (%d, %d)  depth %.0f%%", cx, cy, 100.0f * cy / (FIELD_H - 1));
    if (GuiWindowBox(in->win, ttl)) { in->open = false; return; }

    int px = (int)in->win.x + 8, py = (int)in->win.y + INSP_TITLE_H + 6;
    const Color txt = { 200, 205, 215, 255 }, dim = { 140, 150, 165, 255 };
    int c = in->tile;
    int cw = cy * FIELD_W + (cx == 0 ? FIELD_W - 1 : cx - 1);
    float u  = 0.5f * (e->faceE[c] + e->faceE[cw]) * e->p.currentStrength;
    float vv = 0.5f * (e->faceS[c] + (cy > 0 ? e->faceS[c - FIELD_W] : 0.0f)) * e->p.currentStrength;

    DrawText(TextFormat("Tile: N %d  M %d  L %d", e->field[FIELD_N][c], e->field[FIELD_M][c], e->field[FIELD_L][c]),
             px, py, 10, txt); py += INSP_ROW_H;
    DrawText(TextFormat("light %.2f  vent %.2f  heat %.2f  current (%+.2f, %+.2f)/s",
                        e->light[c] * e->p.lightIntensity, e->vent[c] * e->p.ventIntensity, EnvHeat(e, c), u, vv),
             px, py, 10, dim); py += INSP_ROW_H + 2;

    /* Build the list */
    static Row rows[MAX_ROWS];
    int nRows = 0;
    if (vesMode) {
        DrawText(TextFormat("Membrane %d   inner M %d  N %d   radius %.2f   chains %d",
                            vs->a.lipid[v], vs->a.m[v], vs->a.n[v], vs->a.r[v], vs->a.nChains[v]),
                 px, py, 10, kMembrane); py += INSP_ROW_H;
        DrawText(TextFormat("Permeability  N %.2f   M %.2f   L %.2f   (gen %d)",
                            vs->a.pN[v], vs->a.pM[v], vs->a.pL[v], vs->a.gen[v]),
                 px, py, 10, kMembrane); py += INSP_ROW_H;
        DrawText(TextFormat("divide at %.0f, burst below %.0f   contents: %s",
                            vs->p.divide * vs->p.formLipid, vs->p.burst * vs->p.formLipid,
                            AbilityText(vs->a.abil[v])),
                 px, py, 10, dim); py += INSP_ROW_H + 2;
        int h = vs->a.home[v];
        for (int k = cs->tileStart[h]; k < cs->tileStart[h + 1] && nRows < MAX_ROWS; k++)
            if (cs->a.ves[k] == v) rows[nRows++] = (Row){ 0, k };
        DrawText(TextFormat("Chains inside: %d   (click a row to select)", nRows), px, py, 10, txt);
    } else {
        for (int w = vs->tileStart[c]; w < vs->tileStart[c + 1] && nRows < MAX_ROWS; w++)
            rows[nRows++] = (Row){ 1, w };
        int nv = nRows;
        for (int k = cs->tileStart[c]; k < cs->tileStart[c + 1] && nRows < MAX_ROWS; k++)
            rows[nRows++] = (Row){ 0, k };
        DrawText(TextFormat("Vesicles %d, chains %d here   (click a row)", nv, nRows - nv), px, py, 10, txt);
    }
    py += INSP_ROW_H + 2;

    Rectangle list = { (float)px - 2, (float)py - 1, in->win.width - 12, INSP_ROWS * INSP_ROW_H + 2 };
    DrawRectangleRec(list, (Color){ 12, 14, 22, 255 });
    if (CheckCollisionPointRec(mouse, list)) in->listScroll -= (int)GetMouseWheelMove() * 3;
    int maxScroll = nRows - INSP_ROWS;
    if (in->listScroll > maxScroll) in->listScroll = maxScroll;
    if (in->listScroll < 0) in->listScroll = 0;

    for (int r = 0; r < INSP_ROWS && in->listScroll + r < nRows; r++) {
        Row row = rows[in->listScroll + r];
        int ry = py + r * INSP_ROW_H;
        Rectangle rr = { list.x, (float)ry - 1, list.width, INSP_ROW_H };
        bool hover = CheckCollisionPointRec(mouse, rr);
        if (row.kind == 1) {
            int w = row.idx;
            if (hover) DrawRectangleRec(rr, (Color){ 40, 38, 25, 255 });
            DrawText(TextFormat("vesicle gen %d  membrane %d  M %d  chains %d", vs->a.gen[w],
                                vs->a.lipid[w], vs->a.m[w], vs->a.nChains[w]), px, ry, 10, kMembrane);
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) SelectVes(in, vs, w);
        } else {
            int k = row.idx;
            bool sel = in->hasChain && !in->lost && cs->a.seq[k] == in->seq && cs->a.len[k] == in->len &&
                       Dist2(cs->a.x[k], cs->a.y[k], in->x, in->y) < 1e-6f;
            if (sel) DrawRectangleRec(rr, (Color){ 50, 60, 90, 255 });
            else if (hover) DrawRectangleRec(rr, (Color){ 30, 36, 52, 255 });
            if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) SelectChain(in, cs, k);
            if (!vesMode && cs->a.ves[k] >= 0) DrawText("v", px - 1, ry, 10, kMembrane);
            DrawText(TextFormat("%2d", cs->a.len[k]), px + 6, ry, 10, dim);
            if (cs->a.dup[k]) DrawText("=", px + 19, ry, 10, (Color){ 200, 170, 255, 255 });
            DrawSequence(px + 26, ry, cs->a.seq[k], cs->a.len[k], 10);
        }
    }
    if (nRows > INSP_ROWS)
        DrawText(TextFormat("%d-%d of %d (wheel)", in->listScroll + 1, in->listScroll + INSP_ROWS, nRows),
                 px + (int)list.width - 110, py + INSP_ROWS * INSP_ROW_H + 2, 10, dim);
    py += INSP_ROWS * INSP_ROW_H + 16;

    /* Selected chain */
    if (in->hasChain) {
        DrawText(TextFormat("Selected chain: %d letters, tag %c%c%c", in->len,
                            'A' + (int)(in->seq & 3), 'A' + (int)((in->seq >> 2) & 3),
                            'A' + (int)((in->seq >> 4) & 3)),
                 px, py, 10, txt); py += INSP_ROW_H + 2;
        DrawSequence(px, py, in->seq, in->len, 10); py += INSP_ROW_H + 2;
        DrawText(AbilityText(ChainAbilities(in->seq, in->len)), px, py, 10, txt); py += INSP_ROW_H;
        uint8_t cab = ChainAbilities(ChainComplement(in->seq, in->len), in->len);
        if (cab) {   /* a minus strand: its copy would carry these */
            DrawText(TextFormat("minus strand of: %s", AbilityText(cab)), px, py, 10, (Color){ 200, 170, 255, 255 });
            py += INSP_ROW_H;
        }
        if (in->lost) DrawText("LOST: it broke, frayed, grew, or moved too far", px, py, 10, ORANGE);
        else DrawText(TextFormat("following at (%.1f, %.1f)", in->x, in->y), px, py, 10, (Color){ 120, 200, 120, 255 });
        py += INSP_ROW_H;
    } else if (in->hasVes && in->vesLost) {
        DrawText("Vesicle LOST: it burst or moved too far.", px, py, 10, ORANGE);
        py += INSP_ROW_H;
    } else {
        DrawText("Zoom in and click a vesicle or a chain to select it.", px, py, 10, dim);
        py += INSP_ROW_H;
    }

    /* Legend */
    py = (int)(in->win.y + in->win.height) - 18;
    int lx = px;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        const Motif *m = MotifGet(ab);
        const char *t = TextFormat("%s %s", AbilityName((AbilityId)ab), m ? m->pattern : "");
        DrawText(t, lx, py, 10, kAbilCol[ab]);
        lx += MeasureText(t, 10) + 10;
    }
}

void InspectorDrawWorld(const Inspector *in, Camera2D cam) {
    if (!in->open) return;
    float w = 2.0f / cam.zoom;
    int cx = in->tile % FIELD_W, cy = in->tile / FIELD_W;
    for (int k = -1; k <= 1; k++) {   /* also on the wrap copies */
        float off = (float)k * FIELD_W * TILE_PX;
        DrawRectangleLinesEx((Rectangle){ cx * TILE_PX + off, (float)(cy * TILE_PX), TILE_PX, TILE_PX },
                             w, (Color){ 255, 255, 255, 200 });
        if (in->hasVes && !in->vesLost) {
            Vector2 p = { in->vx * TILE_PX + off, in->vy * TILE_PX };
            float r = 0.9f * TILE_PX + 8.0f / cam.zoom;
            DrawRing(p, r, r + w, 0.0f, 360.0f, 32, (Color){ 255, 230, 120, 255 });
        }
        if (in->hasChain && !in->lost) {
            Vector2 p = { in->x * TILE_PX + off, in->y * TILE_PX };
            float r = GlyphRadius(in->len) + 6.0f / cam.zoom;
            DrawRing(p, r, r + w, 0.0f, 360.0f, 24, (Color){ 120, 255, 160, 255 });
            DrawLineEx((Vector2){ p.x - 3 * r, p.y }, (Vector2){ p.x - r, p.y }, w, (Color){ 120, 255, 160, 200 });
            DrawLineEx((Vector2){ p.x + r, p.y }, (Vector2){ p.x + 3 * r, p.y }, w, (Color){ 120, 255, 160, 200 });
        }
    }
}
