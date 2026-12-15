#include "render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

bool RendererInit(Renderer *r) {
    memset(r, 0, sizeof(*r));
    r->pixels = malloc(sizeof(Color) * FIELD_TILES);
    if (!r->pixels) return false;
    Image img = { r->pixels, FIELD_W, FIELD_H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    memset(r->pixels, 0, sizeof(Color) * FIELD_TILES);
    r->tex = LoadTextureFromImage(img);
    SetTextureFilter(r->tex, TEXTURE_FILTER_POINT);
    for (int f = 0; f < FIELD_COUNT; f++) r->fieldMax[f] = (float)ENV_INITIAL_NUTRIENT;
    return r->tex.id != 0;
}

void RendererFree(Renderer *r) {
    if (r->tex.id) UnloadTexture(r->tex);
    free(r->pixels);
    memset(r, 0, sizeof(*r));
}

static inline unsigned char U8(float v) {
    return (unsigned char)(v <= 0.0f ? 0 : (v >= 255.0f ? 255 : v));
}

/* Normalized, perceptually boosted amount in [0,1] */
static inline float Norm(int32_t a, float invMax) {
    float t = (float)a * invMax;
    return t >= 1.0f ? 1.0f : sqrtf(t > 0.0f ? t : 0.0f);
}

/* Fill the pixel buffer for the current view mode. Parallel over rows. */
static void FillPixels(Renderer *r, const Simulation *s, int mode, float nightShade) {
    const Env *e = &s->env;
    const ChainSys *cs = &s->chains;
    const VesSys *vs = &s->ves;
    float inv[FIELD_COUNT];
    for (int f = 0; f < FIELD_COUNT; f++) inv[f] = 1.0f / fmaxf(r->fieldMax[f], 1.0f);

    int32_t rowMax[FIELD_H][FIELD_COUNT];
    const float dayView = fminf(e->cyc.day, 1.0f), ventView = fminf(e->cyc.vent, 1.0f);
    /* Night shading of the whole view: darkness = nightShade × (1 - day), strongest
       near the lit surface (deep water is dark anyway), with a slight blue cast */
    const float dark = nightShade * (1.0f - dayView);
    int y;

#pragma omp parallel for schedule(static)
    for (y = 0; y < FIELD_H; y++) {
        int32_t mx[FIELD_COUNT] = { 0 };
        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            int32_t n = e->field[FIELD_N][c], m = e->field[FIELD_M][c], l = e->field[FIELD_L][c];
            if (n > mx[FIELD_N]) mx[FIELD_N] = n;
            if (m > mx[FIELD_M]) mx[FIELD_M] = m;
            if (l > mx[FIELD_L]) mx[FIELD_L] = l;

            float lt = e->light[c] * dayView, vt = e->vent[c] * ventView;   /* cycles darken/brighten */
            int   cs0 = cs->tileStart[c], ncs = cs->tileStart[c + 1] - cs0;
            int   vs0 = vs->tileStart[c], nvs = vs->tileStart[c + 1] - vs0;
            Color px;
            switch (mode) {
            case VIEW_NUTRIENT: { float t = Norm(n, inv[FIELD_N]); px = (Color){ U8(200 * t), U8(150 * t), U8(100 * t), 255 }; } break;
            case VIEW_MONOMER:  { float t = Norm(m, inv[FIELD_M]); px = (Color){ U8(60 * t),  U8(230 * t), U8(90 * t),  255 }; } break;
            case VIEW_LIPID:    { float t = Norm(l, inv[FIELD_L]); px = (Color){ U8(240 * t), U8(210 * t), U8(50 * t),  255 }; } break;
            case VIEW_ENVIRONMENT: {
                int xw = x == 0 ? FIELD_W - 1 : x - 1;
                float u = 0.5f * (e->faceE[c] + e->faceE[y * FIELD_W + xw]);
                float v = 0.5f * (e->faceS[c] + (y > 0 ? e->faceS[c - FIELD_W] : 0.0f));
                float sp = sqrtf(u * u + v * v);
                px = (Color){ U8(255 * vt), U8(180 * sp), U8(255 * sqrtf(lt)), 255 };
            } break;
            case VIEW_CHAINS: {
                /* Dim backdrop; chain count → brightness, abilities → hue */
                float sl = sqrtf(lt);
                float R = 4 + 14 * sl, G = 8 + 30 * sl, B = 18 + 45 * sl;
                if (ncs > 0) {
                    int rep = 0, syn = 0, stab = 0, lig = 0, pig = 0;
                    for (int k = cs0; k < cs0 + ncs; k++) {
                        AbilBits ab = cs->a.abil[k];
                        rep  += ABIL_Q(ab, ABIL_REPLICASE)  != 0;
                        syn  += ABIL_Q(ab, ABIL_SYNTHASE)   != 0;
                        stab += ABIL_Q(ab, ABIL_STABILIZER) != 0;
                        lig  += ABIL_Q(ab, ABIL_LIGASE)     != 0;
                        pig  += ABIL_Q(ab, ABIL_PIGMENT)    != 0;
                    }
                    float t = fminf(sqrtf((float)ncs / 6.0f), 1.0f);
                    R += 150 * t; G += 150 * t; B += 150 * t;           /* plain chains: grey-white */
                    float invN = 1.0f / (float)ncs;
                    R += 255 * fminf(rep * invN * 2.0f, 1.0f);           /* replicase: red */
                    G -= 120 * fminf(rep * invN * 2.0f, 1.0f);
                    R += 200 * syn * invN; G += 180 * syn * invN;         /* synthase: yellow */
                    B += 255 * stab * invN;                              /* stabilizer: blue */
                    G += 220 * lig * invN; R -= 80 * lig * invN;          /* ligase: green */
                    R += 140 * pig * invN; B += 220 * pig * invN; G -= 60 * pig * invN;   /* pigment: violet */
                }
                px = (Color){ U8(R), U8(G), U8(B), 255 };
            } break;
            case VIEW_VESICLES: {
                /* Dim backdrop; vesicles: membrane yellow, contents tint the hue */
                float sl = sqrtf(lt);
                float R = 4 + 14 * sl, G = 8 + 30 * sl, B = 18 + 45 * sl;
                float tc = fminf(sqrtf((float)ncs / 8.0f), 1.0f) * 30.0f;   /* faint free chains */
                R += tc; G += tc; B += tc;
                if (nvs > 0) {
                    AbilBits ab = 0;
                    int filled = 0;
                    for (int v = vs0; v < vs0 + nvs; v++) {
                        ab |= vs->a.abil[v];
                        filled += vs->a.nChains[v] > 0;
                    }
                    R = 150; G = 130; B = 60;                               /* empty: dull yellow */
                    if (filled) { R = 230; G = 210; B = 120; }
                    if (ABIL_Q(ab, ABIL_STABILIZER)) { B = 255; }
                    if (ABIL_Q(ab, ABIL_LIGASE))     { R = 80; G = 230; B = 140; }
                    if (ABIL_Q(ab, ABIL_PIGMENT))    { R = 190; G = 110; B = 255; }
                    if (ABIL_Q(ab, ABIL_SYNTHASE))   { R = 255; G = 240; B = 40; }
                    if (ABIL_Q(ab, ABIL_REPLICASE))  { R = 255; G = 70;  B = 70; }
                }
                px = (Color){ U8(R), U8(G), U8(B), 255 };
            } break;
            case VIEW_HEAT: {
                /* 0.5 → deep blue, 1 → grey-violet, 2+ → red/yellow */
                float h = EnvHeat(e, c);
                float t = fminf(fmaxf((h - 0.5f) / 1.5f, 0.0f), 1.0f);
                float hot = fmaxf(h - 2.0f, 0.0f);
                px = (Color){ U8(30 + 225 * t), U8(40 + 60 * t * (1.0f - t) * 2.0f + 120 * fminf(hot, 1.0f)),
                              U8(200 * (1.0f - t) + 30), 255 };
            } break;
            default: {  /* composite */
                float tn = Norm(n, inv[FIELD_N]), tm = Norm(m, inv[FIELD_M]), tl = Norm(l, inv[FIELD_L]);
                float sl = sqrtf(lt);
                float R = 6  + 20 * sl + 45 * tn + 40  * tm + 230 * tl + 200 * vt;
                float G = 12 + 55 * sl + 35 * tn + 210 * tm + 190 * tl + 60  * vt;
                float B = 28 + 80 * sl + 25 * tn + 70  * tm + 30  * tl + 20  * vt;
                float tc = fminf(sqrtf((float)ncs / 8.0f), 1.0f) * 90.0f;   /* chains: faint white */
                R += tc; G += tc; B += tc;
                if (nvs > 0) { R += 120; G += 90; B -= 10; }                 /* vesicles: warm tint */
                px = (Color){ U8(R), U8(G), U8(B), 255 };
            } break;
            }
            if (dark > 0.0f && mode != VIEW_ENVIRONMENT) {
                float k = 1.0f - dark * (0.55f + 0.45f * e->light[c]);
                px.r = U8(px.r * k * 0.85f);
                px.g = U8(px.g * k * 0.92f);
                px.b = U8(px.b * k + 18.0f * dark);
            }
            r->pixels[c] = px;
        }
        for (int f = 0; f < FIELD_COUNT; f++) rowMax[y][f] = mx[f];
    }

    /* Next frame normalizes by a robust, smoothed maximum: the 90th percentile of
       the row maxima (a few spiking tiles saturate instead of darkening the whole
       view), eased over ~20 frames. Avoids brief darkening flashes. */
    for (int f = 0; f < FIELD_COUNT; f++) {
        int32_t v[FIELD_H];
        for (int yy = 0; yy < FIELD_H; yy++) v[yy] = rowMax[yy][f];
        int k = (FIELD_H * 9) / 10;
        /* partial selection: k-th smallest (quickselect) */
        int lo = 0, hi = FIELD_H - 1;
        while (lo < hi) {
            int32_t piv = v[(lo + hi) / 2];
            int i = lo, j = hi;
            while (i <= j) {
                while (v[i] < piv) i++;
                while (v[j] > piv) j--;
                if (i <= j) { int32_t tmp = v[i]; v[i] = v[j]; v[j] = tmp; i++; j--; }
            }
            if (k <= j) hi = j; else if (k >= i) lo = i; else break;
        }
        float nm = (float)(v[k] > 1 ? v[k] : 1);
        float cur = r->fieldMax[f];
        r->fieldMax[f] = cur <= 1.0f ? nm : cur + 0.05f * (nm - cur);
    }
}

/* Arrows showing current direction/speed on a coarse lattice */
static void DrawCurrents(const Env *e, float strength) {
    const int step = 12;
    const float scale = (float)TILE_PX * step * 0.8f;
    for (int y = step / 2; y < FIELD_H; y += step) {
        for (int x = step / 2; x < FIELD_W; x += step) {
            int c = y * FIELD_W + x;
            float u = e->faceE[c], v = e->faceS[c];
            float len = sqrtf(u * u + v * v);
            if (len < 0.02f) continue;
            Vector2 p = { ((float)x + 0.5f) * TILE_PX, ((float)y + 0.5f) * TILE_PX };
            Vector2 q = { p.x + u * scale, p.y + v * scale };
            unsigned char a = (unsigned char)(80 + 150 * fminf(len * fmaxf(strength, 0.5f) / 3.0f, 1.0f));
            DrawLineV(p, q, (Color){ 220, 240, 255, a });
            DrawCircleV(q, 1.5f, (Color){ 220, 240, 255, a });
        }
    }
}

Color GlyphColor(AbilBits abil, int len, bool *exact) {
    static const Color abCol[ABIL_COUNT] = {
        { 255, 70, 70, 255 }, { 245, 215, 60, 255 }, { 90, 140, 255, 255 }, { 70, 220, 130, 255 }, { 190, 110, 255, 255 }
    };
    for (int ab = 0; ab < ABIL_COUNT; ab++) {   /* priority: registry order */
        uint32_t q = ABIL_Q(abil, ab);
        if (!q) continue;
        if (exact) *exact = q == 2;
        Color c = abCol[ab];
        if (q == 1) { c.r = (unsigned char)(c.r * 6 / 10); c.g = (unsigned char)(c.g * 6 / 10); c.b = (unsigned char)(c.b * 6 / 10); }
        return c;
    }
    if (exact) *exact = false;
    unsigned char g = (unsigned char)(120 + (len > 16 ? 16 : len) * 6);
    return (Color){ g, g, g, 255 };
}

/* Visible tile range (with one tile margin); false when the view spans too much. */
static bool VisibleTiles(Camera2D cam, int vpW, int vpH, Vector2 *w0, Vector2 *w1,
                         int *cx0, int *cx1, int *cy0, int *cy1) {
    *w0 = GetScreenToWorld2D((Vector2){ 0, 0 }, cam);
    *w1 = GetScreenToWorld2D((Vector2){ (float)vpW, (float)vpH }, cam);
    *cx0 = (int)floorf(w0->x / TILE_PX) - 1; *cx1 = (int)floorf(w1->x / TILE_PX) + 1;
    *cy0 = (int)floorf(w0->y / TILE_PX) - 1; *cy1 = (int)floorf(w1->y / TILE_PX) + 1;
    if (*cy0 < 0) *cy0 = 0;
    if (*cy1 > FIELD_H - 1) *cy1 = FIELD_H - 1;
    return *cx1 - *cx0 <= 3 * FIELD_W;
}

/* Glyph-mode backdrop: darkened field and tile grid (drawn under vesicles and glyphs). */
static void DrawGlyphBackdrop(Camera2D cam, int vpW, int vpH) {
    Vector2 w0, w1;
    int cx0, cx1, cy0, cy1;
    if (!VisibleTiles(cam, vpW, vpH, &w0, &w1, &cx0, &cx1, &cy0, &cy1)) return;

    /* Darken the field so glyphs read clearly */
    DrawRectangleRec((Rectangle){ w0.x, w0.y, w1.x - w0.x, w1.y - w0.y }, (Color){ 0, 0, 0, 140 });

    /* Tile grid when tiles are large */
    if (cam.zoom * TILE_PX >= 24.0f) {
        Color gc = { 120, 140, 170, 40 };
        float thick = 1.0f / cam.zoom;
        for (int cx = cx0; cx <= cx1 + 1; cx++)
            DrawLineEx((Vector2){ (float)(cx * TILE_PX), (float)(cy0 * TILE_PX) },
                       (Vector2){ (float)(cx * TILE_PX), (float)((cy1 + 1) * TILE_PX) }, thick, gc);
        for (int cy = cy0; cy <= cy1 + 1; cy++)
            DrawLineEx((Vector2){ (float)(cx0 * TILE_PX), (float)(cy * TILE_PX) },
                       (Vector2){ (float)((cx1 + 1) * TILE_PX), (float)(cy * TILE_PX) }, thick, gc);
    }
}

/* Individual chains in the visible tiles. Iterates tiles column by column
   (with wrap copies left/right of the world), using the tile-sorted chain
   ranges, so cost is proportional to what is on screen. With `dimFree`
   (membranes shown), free chains are faded hexagons and enclosed ones are
   round with a dark outline, so protocell contents stand out. */
static void DrawChainGlyphs(const Simulation *s, Camera2D cam, int vpW, int vpH, bool dimFree) {
    Vector2 w0, w1;
    int cx0, cx1, cy0, cy1;
    if (!VisibleTiles(cam, vpW, vpH, &w0, &w1, &cx0, &cx1, &cy0, &cy1)) return;

    const ChainSys *cs = &s->chains;
    const float ringW = 1.5f / cam.zoom;
    const float memW  = fmaxf(1.2f / cam.zoom, 0.08f * TILE_PX);   /* = membrane ring width in DrawVesicles */
    int drawn = 0;
    for (int cx = cx0; cx <= cx1; cx++) {
        int wx = ((cx % FIELD_W) + FIELD_W) % FIELD_W;
        float shift = (float)(cx - wx) * TILE_PX;   /* wrap copy offset */
        for (int cy = cy0; cy <= cy1; cy++) {
            int c = cy * FIELD_W + wx;
            for (int k = cs->tileStart[c]; k < cs->tileStart[c + 1]; k++) {
                if (drawn++ >= GLYPH_MAX_COUNT) return;
                int len = cs->a.len[k];
                bool exact;
                Color col = GlyphColor(cs->a.abil[k], len, &exact);
                Vector2 p = { cs->a.x[k] * TILE_PX + shift, cs->a.y[k] * TILE_PX };
                float r = GlyphRadius(len);
                int v = cs->a.ves[k];
                if (dimFree && v >= 0) {
                    /* Enclosed: round "organelle" with a dark outline. Display
                       only: long chains are drawn bigger than a young vesicle, so
                       cap the glyph at half the inner radius and pull its offset
                       in so glyph + outline stays inside the membrane ring. */
                    const VesArrays *va = &s->ves.a;
                    float inner = va->r[v] * TILE_PX - memW;
                    if (inner > 0.0f) {
                        r = fminf(r, 0.5f * inner);
                        float ox = cs->a.x[k] - va->x[v], oy = cs->a.y[k] - va->y[v];
                        if (ox >  FIELD_W * 0.5f) ox -= FIELD_W;
                        if (ox < -FIELD_W * 0.5f) ox += FIELD_W;
                        float room = inner - r - 1.5f * ringW;              /* max centre offset, px */
                        float k0 = room > 0.0f ? room / (0.7f * va->r[v] * TILE_PX) : 0.0f;
                        if (k0 > 1.0f) k0 = 1.0f;                           /* sim keeps offsets <= 0.7 r */
                        p.x -= ox * TILE_PX * (1.0f - k0);
                        p.y -= oy * TILE_PX * (1.0f - k0);
                    }
                    DrawCircleV(p, r + 1.5f * ringW, (Color){ 0, 0, 0, 220 });
                    DrawCircleV(p, r, col);
                    if (exact) DrawRing(p, r + 0.5f * ringW, r + 2.0f * ringW, 0.0f, 360.0f, 16, WHITE);
                } else {
                    /* Free: hexagon, faded while membranes are shown */
                    if (dimFree) col.a = 110;
                    DrawPoly(p, 6, r, 0.0f, col);
                    if (exact) DrawPolyLinesEx(p, 6, r + 2.0f * ringW, 0.0f, ringW, (Color){ 255, 255, 255, col.a });
                }
            }
        }
    }
}

/* Membrane ring colour by mean permeability p: tight (cyan) → default 1 (amber) → leaky (red) */
static Color MembraneColor(float p) {
    float t = p / (p + 1.0f);   /* 0.5 at the default */
    Color tight = { 80, 200, 255, 230 }, mid = { 240, 210, 110, 230 }, leaky = { 255, 70, 50, 230 };
    if (t < 0.5f) return ColorLerp(tight, mid, t * 2.0f);
    return ColorLerp(mid, leaky, (t - 0.5f) * 2.0f);
}

/* Vesicle membranes as circles, fill tinted by contents, ring by membrane type.
   Drawn in two passes around the chain glyphs (fill under, ring over) so
   enclosed chains are not washed out. Culled to the view; vesicles are few
   compared to chains, so a linear pass is fine. */
static void DrawVesicles(const Simulation *s, Camera2D cam, int vpW, int vpH, bool ring) {
    const VesSys *vs = &s->ves;
    Vector2 w0 = GetScreenToWorld2D((Vector2){ 0, 0 }, cam);
    Vector2 w1 = GetScreenToWorld2D((Vector2){ (float)vpW, (float)vpH }, cam);
    float ringW = fmaxf(1.2f / cam.zoom, 0.08f * TILE_PX);
    int segs = cam.zoom * TILE_PX >= 12.0f ? 24 : 12;
    for (int i = 0; i < vs->count; i++) {
        float r = vs->a.r[i] * TILE_PX;
        float y = vs->a.y[i] * TILE_PX;
        if (y + r < w0.y || y - r > w1.y) continue;
        for (int k = -1; k <= 1; k++) {
            float x = vs->a.x[i] * TILE_PX + (float)k * WORLD_PX_W;
            if (x + r < w0.x || x - r > w1.x) continue;
            AbilBits ab = vs->a.abil[i];
            Color fill = { 200, 190, 120, 40 };
            if (ABIL_Q(ab, ABIL_STABILIZER)) fill = (Color){ 90, 140, 255, 70 };
            if (ABIL_Q(ab, ABIL_LIGASE))     fill = (Color){ 70, 220, 130, 75 };
            if (ABIL_Q(ab, ABIL_PIGMENT))    fill = (Color){ 190, 110, 255, 80 };
            if (ABIL_Q(ab, ABIL_SYNTHASE))   fill = (Color){ 245, 215, 60, 80 };
            if (ABIL_Q(ab, ABIL_REPLICASE))  fill = (Color){ 255, 70, 70, 90 };
            if (vs->a.nChains[i] == 0) fill.a = 15;
            Vector2 c = { x, y };
            if (!ring) DrawCircleSector(c, r, 0.0f, 360.0f, segs, fill);
            else DrawRing(c, r - ringW, r, 0.0f, 360.0f, segs,
                          MembraneColor((vs->a.pN[i] + vs->a.pM[i] + vs->a.pL[i]) * (1.0f / 3.0f)));
        }
    }
}

void RenderWorld(Renderer *r, const Simulation *s, const SimSettings *st, Camera2D cam,
                 int vpW, int vpH) {
    FillPixels(r, s, st->viewMode, st->nightShade);
    UpdateTexture(r->tex, r->pixels);

    Rectangle src = { 0, 0, (float)FIELD_W, (float)FIELD_H };
    for (int k = -1; k <= 1; k++) {   /* horizontal wrap: neighbors left and right */
        Rectangle dst = { k * WORLD_PX_W, 0, WORLD_PX_W, WORLD_PX_H };
        Color tint = k == 0 ? WHITE : (Color){ 150, 150, 150, 255 };
        DrawTexturePro(r->tex, src, dst, (Vector2){ 0, 0 }, 0.0f, tint);
    }
    DrawRectangleLinesEx((Rectangle){ 0, 0, WORLD_PX_W, WORLD_PX_H }, 1.0f / cam.zoom,
                         (Color){ 90, 120, 140, 255 });

    /* Vent markers on the floor */
    for (int v = 0; v < ENV_VENT_COUNT; v++) {
        Vector2 p = { ((float)s->env.ventX[v] + 0.5f) * TILE_PX, WORLD_PX_H };
        DrawTriangle((Vector2){ p.x - 8, p.y }, (Vector2){ p.x + 8, p.y }, (Vector2){ p.x, p.y - 10 },
                     (Color){ 255, 110, 40, 255 });
    }

    bool glyphs = cam.zoom >= GLYPH_MIN_ZOOM && st->showGlyphs;
    bool ves    = cam.zoom >= VES_MIN_ZOOM && st->showVesicles;
    if (glyphs) DrawGlyphBackdrop(cam, vpW, vpH);
    if (ves)    DrawVesicles(s, cam, vpW, vpH, false);   /* fill under the chains */
    if (glyphs) DrawChainGlyphs(s, cam, vpW, vpH, ves);
    if (ves)    DrawVesicles(s, cam, vpW, vpH, true);    /* membrane ring on top */
    if (st->showCurrents) DrawCurrents(&s->env, s->env.p.currentStrength);
}
