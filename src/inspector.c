#include "inspector.h"
#include "raygui.h"
#include "render.h"

#include <math.h>
#include <stdio.h>

#define INSP_W        330
#define INSP_H        430
#define INSP_TITLE_H  24
#define INSP_ROWS     14     /* chain rows visible in the list */
#define INSP_ROW_H    13
#define LETTER_W      7      /* fixed advance per sequence letter, px */

static const Color kAbilCol[ABIL_COUNT] = {
    { 255, 80, 80, 255 }, { 245, 215, 60, 255 }, { 110, 150, 255, 255 }
};

void InspectorInit(Inspector *in) {
    *in = (Inspector){ 0 };
    in->win = (Rectangle){ 12, 40, INSP_W, INSP_H };
}

/* Wrap-aware squared distance in tiles */
static float Dist2(float ax, float ay, float bx, float by) {
    float dx = ax - bx;
    if (dx >  FIELD_W * 0.5f) dx -= FIELD_W;
    if (dx < -FIELD_W * 0.5f) dx += FIELD_W;
    float dy = ay - by;
    return dx * dx + dy * dy;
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
            int xx = ((cx + dx) % FIELD_W + FIELD_W) % FIELD_W;
            int c = yy * FIELD_W + xx;
            for (int k = cs->tileStart[c]; k < cs->tileStart[c + 1]; k++) {
                if (matchSeq && (cs->a.len[k] != len || cs->a.seq[k] != seq)) continue;
                float d2 = Dist2(cs->a.x[k], cs->a.y[k], x, y);
                if (d2 < bestD2) { bestD2 = d2; best = k; }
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

void InspectorPick(Inspector *in, const Simulation *s, Vector2 worldPx, float zoom) {
    float x = worldPx.x / TILE_PX, y = worldPx.y / TILE_PX;
    if (y < 0.0f || y >= (float)FIELD_H) return;
    x = fmodf(x, (float)FIELD_W);
    if (x < 0.0f) x += FIELD_W;

    in->open       = true;
    in->tile       = (int)y * FIELD_W + (int)x;
    in->hasChain   = false;
    in->lost       = false;
    in->listScroll = 0;
    in->lastTick   = s->tick;

    if (zoom >= GLYPH_MIN_ZOOM) {
        /* Click tolerance: the largest glyph plus a few screen pixels, in tiles */
        float tol = (GlyphRadius(CHAIN_MAX_LEN) + 4.0f / zoom) / TILE_PX;
        int k = FindChain(&s->chains, x, y, 1, tol * tol, false, 0, 0);
        if (k >= 0) {
            /* Prefer a chain whose glyph actually contains the click */
            SelectChain(in, &s->chains, k);
        }
    }
}

void InspectorFollow(Inspector *in, const Simulation *s) {
    if (!in->open || !in->hasChain || in->lost) { in->lastTick = s->tick; return; }
    long long dt = s->tick - in->lastTick;
    if (dt <= 0) return;
    in->lastTick = s->tick;

    /* Search radius grows with the ticks since the last frame (turbo). */
    int radius = 1 + (int)(dt * 0.12f);
    if (radius > 8) radius = 8;
    float maxD = (float)radius;
    int k = FindChain(&s->chains, in->x, in->y, radius, maxD * maxD, true, in->seq, in->len);
    if (k < 0) { in->lost = true; return; }
    in->x = s->chains.a.x[k];
    in->y = s->chains.a.y[k];
    in->tile = (int)in->y * FIELD_W + (int)in->x;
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
    int cx = in->tile % FIELD_W, cy = in->tile / FIELD_W;
    if (GuiWindowBox(in->win, TextFormat("Tile (%d, %d)  depth %.0f%%", cx, cy, 100.0f * cy / (FIELD_H - 1)))) {
        in->open = false;
        return;
    }

    int px = (int)in->win.x + 8, py = (int)in->win.y + INSP_TITLE_H + 6;
    const Color txt = { 200, 205, 215, 255 }, dim = { 140, 150, 165, 255 };
    int c = in->tile;
    int cw = cy * FIELD_W + (cx == 0 ? FIELD_W - 1 : cx - 1);
    float u = 0.5f * (e->faceE[c] + e->faceE[cw]) * e->p.currentStrength;
    float v = 0.5f * (e->faceS[c] + (cy > 0 ? e->faceS[c - FIELD_W] : 0.0f)) * e->p.currentStrength;

    DrawText(TextFormat("N %d   M %d   L %d", e->field[FIELD_N][c], e->field[FIELD_M][c], e->field[FIELD_L][c]),
             px, py, 10, txt); py += INSP_ROW_H;
    DrawText(TextFormat("light %.2f   vent %.2f   current (%+.2f, %+.2f) tiles/s",
                        e->light[c] * e->p.lightIntensity, e->vent[c] * e->p.ventIntensity, u, v),
             px, py, 10, dim); py += INSP_ROW_H + 4;

    /* Chain list of this tile */
    int k0 = cs->tileStart[c], n = cs->tileStart[c + 1] - k0;
    DrawText(TextFormat("Chains in tile: %d   (click a row to select)", n), px, py, 10, txt);
    py += INSP_ROW_H + 2;
    Rectangle list = { (float)px - 2, (float)py - 1, in->win.width - 12, INSP_ROWS * INSP_ROW_H + 2 };
    DrawRectangleRec(list, (Color){ 12, 14, 22, 255 });
    if (CheckCollisionPointRec(mouse, list)) {
        float wheel = GetMouseWheelMove();
        in->listScroll -= (int)wheel * 3;
    }
    int maxScroll = n - INSP_ROWS;
    if (in->listScroll > maxScroll) in->listScroll = maxScroll;
    if (in->listScroll < 0) in->listScroll = 0;

    for (int r = 0; r < INSP_ROWS && in->listScroll + r < n; r++) {
        int k = k0 + in->listScroll + r;
        int ry = py + r * INSP_ROW_H;
        Rectangle row = { list.x, (float)ry - 1, list.width, INSP_ROW_H };
        bool sel = in->hasChain && !in->lost && cs->a.seq[k] == in->seq && cs->a.len[k] == in->len &&
                   Dist2(cs->a.x[k], cs->a.y[k], in->x, in->y) < 1e-6f;
        if (sel) DrawRectangleRec(row, (Color){ 50, 60, 90, 255 });
        if (CheckCollisionPointRec(mouse, row)) {
            if (!sel) DrawRectangleRec(row, (Color){ 30, 36, 52, 255 });
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) SelectChain(in, cs, k);
        }
        DrawText(TextFormat("%2d", cs->a.len[k]), px, ry, 10, dim);
        DrawSequence(px + 20, ry, cs->a.seq[k], cs->a.len[k], 10);
    }
    if (n > INSP_ROWS)
        DrawText(TextFormat("%d-%d of %d (wheel)", in->listScroll + 1,
                            in->listScroll + (n < INSP_ROWS ? n : INSP_ROWS), n),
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
        if (in->lost)
            DrawText("LOST: it broke, frayed, grew, or moved too far", px, py, 10, ORANGE);
        else
            DrawText(TextFormat("following at (%.1f, %.1f)", in->x, in->y), px, py, 10, (Color){ 120, 200, 120, 255 });
        py += INSP_ROW_H;
    } else {
        DrawText("Zoom in until chains appear and click one to select it.", px, py, 10, dim);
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
        if (in->hasChain && !in->lost) {
            Vector2 p = { in->x * TILE_PX + off, in->y * TILE_PX };
            float r = GlyphRadius(in->len) + 6.0f / cam.zoom;
            DrawRing(p, r, r + w, 0.0f, 360.0f, 24, (Color){ 120, 255, 160, 255 });
            /* A marker that stays visible when zoomed out */
            DrawLineEx((Vector2){ p.x - 3 * r, p.y }, (Vector2){ p.x - r, p.y }, w, (Color){ 120, 255, 160, 200 });
            DrawLineEx((Vector2){ p.x + r, p.y }, (Vector2){ p.x + 3 * r, p.y }, w, (Color){ 120, 255, 160, 200 });
        }
    }
}
