#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "ui.h"
#include "config.h"
#include "history.h"
#include "params.h"
#include "render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PRESET_DIR      "presets"
#define SCROLL_STEP     40.0f
#define STATUS_SECONDS  4.0

/* Panel layout cursor. Content between `top` and `bottom` is visible
   (scissored); interactive controls are only created when fully visible,
   so a control scrolled under the header can't be clicked by accident. */
typedef struct {
    int px, py;            /* cursor: left edge, current y */
    int panelX, panelW;
    int top, bottom;       /* visible content range, screen y */
    SimSettings *st;
} Lay;

static bool FullyVisible(const Lay *L, int h) { return L->py >= L->top && L->py + h <= L->bottom; }
static bool PartlyVisible(const Lay *L, int h) { return L->py + h > L->top && L->py < L->bottom; }

static void Text(Lay *L, const char *t, int size, Color c, int advance) {
    if (PartlyVisible(L, advance)) DrawText(t, L->px, L->py, size, c);
    L->py += advance;
}

static void SetStatus(UiState *ui, const char *msg) {
    snprintf(ui->status, sizeof(ui->status), "%s", msg);
    ui->statusTime = GetTime();
}

/* ── Widgets ─────────────────────────────────────────────────── */

/* Line chart of several history series sharing one auto-scaled y axis. */
static void Chart(Lay *L, const History *hist, const int *series, const Color *colors, int n,
                  const char *label) {
    const int w = L->panelW - 16, h = 56;
    if (PartlyVisible(L, h)) {
        int x = L->px, y = L->py;
        DrawRectangle(x, y, w, h, (Color){ 10, 10, 20, 240 });
        DrawRectangleLines(x, y, w, h, (Color){ 60, 60, 80, 200 });
        int count = hist->count;
        int start = (count < HISTORY_LEN) ? 0 : hist->head;
        float maxV = 1e-4f;
        for (int k = 0; k < n; k++)
            for (int i = 0; i < count; i++) {
                float v = hist->data[series[k]][(start + i) % HISTORY_LEN];
                if (v > maxV) maxV = v;
            }
        for (int k = 0; k < n && count >= 2; k++) {
            float prevX = 0, prevY = 0;
            for (int i = 0; i < count; i++) {
                float v  = hist->data[series[k]][(start + i) % HISTORY_LEN];
                float cx = (float)x + (float)i / (float)(HISTORY_LEN - 1) * (float)(w - 1);
                float cy = (float)(y + h - 1) - (v / maxV) * (float)(h - 14);
                if (i > 0) DrawLine((int)prevX, (int)prevY, (int)cx, (int)cy, colors[k]);
                prevX = cx; prevY = cy;
            }
        }
        DrawText(TextFormat("%s  (max %.3g)", label, maxV), x + 3, y + 2, 10, (Color){ 160, 160, 180, 255 });
    }
    L->py += h + 3;
}

/* Labeled slider; returns the new value. */
static float Slider(Lay *L, const char *name, const char *valueText, float value, float minV, float maxV) {
    if (FullyVisible(L, 14))
        GuiSliderBar((Rectangle){ (float)(L->px + 70), (float)L->py, (float)(L->panelW - 134), 14.0f },
                     name, valueText, &value, minV, maxV);
    L->py += 17;
    return value;
}

/* Slider for a registry parameter (log scale and integer aware). */
static void ParamSlider(Lay *L, Simulation *s, const ParamDef *d) {
    float *v = ParamPtr(s, d);
    if (d->flags & PARAM_LOG) {
        float lv = log10f(*v > d->min ? *v : d->min);
        lv = Slider(L, d->label, TextFormat("%.2g", *v), lv, log10f(d->min), log10f(d->max));
        *v = powf(10.0f, lv);
    } else if (d->flags & PARAM_INT) {
        float r = Slider(L, d->label, TextFormat("%d", (int)*v), *v, d->min, d->max + 0.99f);
        *v = (float)(int)r;
    } else {
        *v = Slider(L, d->label, TextFormat("%.3g", *v), *v, d->min, d->max);
    }
}

static void GroupSliders(Lay *L, Simulation *s, ParamGroup g) {
    for (int i = 0; i < ParamCount(); i++) {
        const ParamDef *d = ParamGet(i);
        if (d->group == g) ParamSlider(L, s, d);
    }
}

/* Collapsible section header; returns true if the section is expanded. */
static bool Section(Lay *L, int id, const char *name) {
    L->py += 2;
    bool *col = &L->st->collapsed[id];
    if (PartlyVisible(L, 16)) {
        Rectangle r = { (float)L->panelX + 4, (float)L->py, (float)L->panelW - 8, 15.0f };
        bool hover = FullyVisible(L, 16) && CheckCollisionPointRec(GetMousePosition(), r);
        DrawRectangleRec(r, hover ? (Color){ 45, 50, 75, 255 } : (Color){ 32, 36, 54, 255 });
        DrawText(TextFormat("%s %s", *col ? "+" : "-", name), L->px, L->py + 2, 10, (Color){ 190, 200, 230, 255 });
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) *col = !*col;
    }
    L->py += 19;
    return !*col;
}

/* ── Tabs ────────────────────────────────────────────────────── */

static const Color kFieldCol[FIELD_COUNT] = {
    { 200, 150, 100, 255 }, { 80, 230, 110, 255 }, { 240, 210, 60, 255 }
};
static const Color kAbilCol[ABIL_COUNT] = {
    { 255, 90, 90, 255 }, { 240, 210, 60, 255 }, { 110, 150, 255, 255 }, { 80, 220, 140, 255 }
};

static void WorldTab(Lay *L, Simulation *s) {
    if (Section(L, 0, ParamGroupName(PG_ENVIRONMENT))) GroupSliders(L, s, PG_ENVIRONMENT);
    if (Section(L, 1, ParamGroupName(PG_REACTIONS)))   GroupSliders(L, s, PG_REACTIONS);
    if (Section(L, 2, ParamGroupName(PG_DIFFUSION)))   GroupSliders(L, s, PG_DIFFUSION);
    if (Section(L, 15, ParamGroupName(PG_CYCLES))) {
        const EnvCycle *cy = &s->env.cyc;
        Text(L, TextFormat("now: day %.2f  vent %.2f  heat %.2f  dry %.2f", cy->day, cy->vent, cy->heat, cy->conc),
             10, (Color){ 170, 190, 210, 255 }, 13);
        Text(L, "factor = 1 + amp*sin(2pi t/len); len 0 = off", 10, GRAY, 13);
        GroupSliders(L, s, PG_CYCLES);
        int sCy[] = { HS_CYC_DAY, HS_CYC_VENT, HS_CYC_HEAT, HS_CYC_CONC };
        Color cCy[] = { { 255, 230, 120, 255 }, { 255, 140, 60, 255 }, { 255, 80, 80, 255 }, { 120, 180, 255, 255 } };
        Chart(L, &s->history, sCy, cCy, 4, "Day (yellow) / vent (orange) / heat (red) / dry (blue)");
    }
    if (Section(L, 3, "Charts")) {
        const History *h = &s->history;
        int sF[] = { HS_NUTRIENT, HS_MONOMER, HS_LIPID }, sM[] = { HS_MONOMER }, sL[] = { HS_LIPID };
        int sE[] = { HS_ENERGY_IN, HS_ENERGY_OUT };
        Color cE[] = { { 150, 200, 255, 255 }, { 255, 120, 100, 255 } };
        Chart(L, h, sF, kFieldCol, 3, "N / M / L");
        Chart(L, h, sM, &kFieldCol[FIELD_M], 1, "Monomer");
        Chart(L, h, sL, &kFieldCol[FIELD_L], 1, "Lipid");
        Chart(L, h, sE, cE, 2, "Energy in (blue) / out (red)");
    }
}

static void ChainsTab(Lay *L, Simulation *s) {
    const ChainSys *cs = &s->chains;
    if (Section(L, 4, "Chain statistics")) {
        Text(L, TextFormat("Chains %d / %d   avg len %.2f", cs->count, cs->capacity,
                           cs->count ? (double)cs->letters / cs->count : 0.0), 11, LIGHTGRAY, 14);
        for (int ab = 0; ab < ABIL_COUNT; ab++) {
            const Motif *m = MotifGet(ab);
            Text(L, TextFormat("%-10s %-8s exact %6d  ~1 %6d", AbilityName((AbilityId)ab),
                               m ? m->pattern : "", cs->withAbility[ab][1], cs->withAbility[ab][0]),
                 10, kAbilCol[ab], 13);
        }
        float inv = 1.0f / FIXED_DT;
        Color c = { 170, 190, 210, 255 };
        Text(L, TextFormat("per s: new %.0f  break %.0f  repaired %.0f  fray %.0f",
                           cs->ev.dimers * inv, cs->ev.breaks * inv, cs->ev.repairs * inv,
                           cs->ev.frays * inv), 10, c, 13);
        Text(L, TextFormat("paired %lld (%.1f%%)  separated %.0f/s",
                           (long long)cs->duplexed, cs->count ? 100.0 * (double)cs->duplexed / cs->count : 0.0,
                           cs->ev.melts * inv), 10, c, 13);
        Text(L, TextFormat("copies/s: replicase %.0f / other %.0f",
                           cs->ev.copiesReplicase * inv, cs->ev.copiesOther * inv), 10, c, 13);
        if (cs->ev.dropped)
            Text(L, TextFormat("CAPACITY FULL: %lld births blocked", (long long)cs->ev.dropped), 10, ORANGE, 13);
    }
    if (Section(L, 5, ParamGroupName(PG_CHAIN_LIFE)))  GroupSliders(L, s, PG_CHAIN_LIFE);
    if (Section(L, 6, ParamGroupName(PG_CHAIN_COPY)))  GroupSliders(L, s, PG_CHAIN_COPY);
    if (Section(L, 7, ParamGroupName(PG_CHAIN_OTHER))) GroupSliders(L, s, PG_CHAIN_OTHER);
    if (Section(L, 8, "Charts")) {
        const History *h = &s->history;
        int sC[] = { HS_CHAINS }, sLen[] = { HS_AVG_LEN }, sRx[] = { HS_REP_EXACT };
        int sA[] = { HS_REPLICASES, HS_SYNTHASES, HS_STABILIZERS, HS_LIGASES };
        int sP[] = { HS_COPY_REP, HS_COPY_OTHER };
        Color cC[] = { { 200, 200, 210, 255 } }, cP[] = { { 255, 90, 90, 255 }, { 170, 170, 170, 255 } };
        Chart(L, h, sC, cC, 1, "Chains");
        Chart(L, h, sLen, cC, 1, "Average length");
        Chart(L, h, sA, kAbilCol, 4, "With motif: replicase / synthase / stabilizer / ligase");
        Chart(L, h, sRx, kAbilCol, 1, "Exact replicases");
        Chart(L, h, sP, cP, 2, "Copies/s: replicases (red) / others (grey)");
        int sDu[] = { HS_DUPLEX };
        Color cDu[] = { { 200, 160, 255, 255 } };
        Chart(L, h, sDu, cDu, 1, "Paired strands (% of chains)");
    }
}

static void VesiclesTab(Lay *L, Simulation *s) {
    const VesSys *vs = &s->ves;
    const ChainSys *cs = &s->chains;
    const Color kMem = { 240, 210, 110, 255 }, c = { 170, 190, 210, 255 };
    if (Section(L, 12, "Vesicle statistics")) {
        Text(L, TextFormat("Vesicles %d / %d   enclosed chains %lld", vs->count, vs->capacity,
                           (long long)vs->enclosed), 11, LIGHTGRAY, 14);
        Text(L, TextFormat("membrane %lld  inner M+N %lld  (%.2f%% of matter)", (long long)vs->lipidTotal,
                           (long long)vs->mTotal,
                           100.0 * (double)(vs->lipidTotal + vs->mTotal) / (double)s->env.initialMatter),
             10, kMem, 13);
        for (int ab = 0; ab < ABIL_COUNT; ab++)
            Text(L, TextFormat("containing %-10s exact %6d  ~1 %6d", AbilityName((AbilityId)ab),
                               vs->withAbility[ab][1], vs->withAbility[ab][0]), 10, kAbilCol[ab], 13);
        Text(L, TextFormat("perm. N/M/L  all %.2f %.2f %.2f", vs->avgP[0], vs->avgP[1], vs->avgP[2]),
             10, c, 13);
        Text(L, TextFormat("      with synthase %.2f %.2f %.2f", vs->avgPSyn[0], vs->avgPSyn[1], vs->avgPSyn[2]),
             10, kAbilCol[ABIL_SYNTHASE], 13);
        float inv = 1.0f / FIXED_DT;
        Text(L, TextFormat("per s: formed %.0f  divided %.0f  burst %.0f",
                           cs->ev.vesFormed * inv, cs->ev.vesDivided * inv, cs->ev.vesBurst * inv), 10, c, 13);
        if (cs->ev.vesDropped)
            Text(L, TextFormat("CAPACITY FULL: %lld vesicle births blocked", (long long)cs->ev.vesDropped), 10, ORANGE, 13);
    }
    if (Section(L, 13, ParamGroupName(PG_VESICLE))) GroupSliders(L, s, PG_VESICLE);
    if (Section(L, 14, "Charts")) {
        const History *h = &s->history;
        int sV[] = { HS_VESICLES }, sE[] = { HS_ENCLOSED }, sA[] = { HS_VES_REP, HS_VES_SYN }, sD[] = { HS_VES_DIV },
            sP[] = { HS_VES_PN, HS_VES_PM, HS_VES_PL };
        Color cP[] = { { 120, 200, 120, 255 }, { 110, 170, 255, 255 }, kMem };
        Color cV[] = { kMem }, cE[] = { { 200, 200, 210, 255 } };
        Chart(L, h, sV, cV, 1, "Vesicles");
        Chart(L, h, sE, cE, 1, "Chains inside vesicles");
        Chart(L, h, sA, kAbilCol, 2, "Vesicles with exact replicase / synthase");
        Chart(L, h, sD, cV, 1, "Divisions per second");
        Chart(L, h, sP, cP, 3, "Mean permeability N / M / L");
    }
}

static void RescanPresets(UiState *ui) {
    ui->presetCount = 0;
    ui->presetsDirty = false;
    if (!DirectoryExists(PRESET_DIR)) return;
    FilePathList files = LoadDirectoryFilesEx(PRESET_DIR, ".txt", false);
    for (unsigned i = 0; i < files.count && ui->presetCount < UI_MAX_PRESETS; i++)
        snprintf(ui->presets[ui->presetCount++], sizeof(ui->presets[0]), "%s",
                 GetFileNameWithoutExt(files.paths[i]));
    UnloadDirectoryFiles(files);
}

static void LoadPreset(UiState *ui, Simulation *s, const char *name) {
    const char *path = TextFormat("%s/%s.txt", PRESET_DIR, name);
    int n = ParamLoadPreset(s, path);
    SetStatus(ui, n < 0 ? TextFormat("Cannot read %s", path) : TextFormat("Loaded '%s' (%d values)", name, n));
    if (n >= 0) snprintf(ui->presetName, sizeof(ui->presetName), "%s", name);
}

static void ToolsTab(Lay *L, Simulation *s, UiState *ui) {
    const Color dim = { 150, 160, 180, 255 };
    if (Section(L, 9, "Click tool")) {
        if (FullyVisible(L, 20)) {
            float tw = (float)(L->panelW - 18) / 2.0f;
            GuiToggleGroup((Rectangle){ (float)L->px, (float)L->py, tw, 18.0f }, "INSPECT;SEED", &L->st->tool);
        }
        L->py += 24;
        Text(L, L->st->tool == TOOL_INSPECT
                    ? "Left click: inspect a tile; zoomed in: pick a chain."
                    : "Left click: inject copies of the sequence below.", 10, dim, 15);

        /* Seed sequence */
        if (FullyVisible(L, 20) &&
            GuiTextBox((Rectangle){ (float)L->px + 70, (float)L->py, (float)L->panelW - 86, 18.0f },
                       ui->seedText, (int)sizeof(ui->seedText) - 1, ui->editSeed))
            ui->editSeed = !ui->editSeed;
        if (PartlyVisible(L, 20)) DrawText("Sequence", L->px, L->py + 4, 10, LIGHTGRAY);
        L->py += 22;
        if (FullyVisible(L, 16))
            GuiCheckBox((Rectangle){ (float)L->px, (float)L->py, 12, 12 }, "Wrap in a new vesicle (protocell)",
                        &L->st->seedVesicle);
        L->py += 18;
        uint64_t seq;
        int len = ChainParseSeq(ui->seedText, &seq);
        if (len) {
            if (PartlyVisible(L, 13)) DrawSequence(L->px + 70, L->py, seq, len, 10);
            L->py += 14;
            uint8_t ab = ChainAbilities(seq, len);
            const char *t = "no ability";
            static char buf[96];
            int n = 0;
            for (int a = 0; a < ABIL_COUNT; a++)
                if (ABIL_Q(ab, a))
                    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s%s %s", n ? ", " : "",
                                  AbilityName((AbilityId)a), ABIL_Q(ab, a) == 2 ? "exact" : "~1");
            if (n) t = buf;
            Text(L, TextFormat("%d letters: %s", len, t), 10, dim, 14);
        } else {
            Text(L, TextFormat("Invalid: %d-%d letters A-D", CHAIN_MIN_LEN, CHAIN_MAX_LEN), 10, ORANGE, 14);
        }
        ui->seedCount = Slider(L, "Copies", TextFormat("%d", (int)ui->seedCount), ui->seedCount, 1.0f, 200.0f);
    }

    if (Section(L, 10, "Presets")) {
        if (ui->presetsDirty) RescanPresets(ui);
        if (FullyVisible(L, 20) &&
            GuiTextBox((Rectangle){ (float)L->px + 70, (float)L->py, (float)L->panelW - 86, 18.0f },
                       ui->presetName, (int)sizeof(ui->presetName) - 1, ui->editPreset))
            ui->editPreset = !ui->editPreset;
        if (PartlyVisible(L, 20)) DrawText("Name", L->px, L->py + 4, 10, LIGHTGRAY);
        L->py += 24;
        if (FullyVisible(L, 20)) {
            float bw = (float)(L->panelW - 24) / 3.0f;
            if (GuiButton((Rectangle){ (float)L->px, (float)L->py, bw, 18.0f }, "Save")) {
                MakeDirectory(PRESET_DIR);
                const char *path = TextFormat("%s/%s.txt", PRESET_DIR, ui->presetName);
                SetStatus(ui, ParamSavePreset(s, path) ? TextFormat("Saved %s", path)
                                                        : TextFormat("Cannot write %s", path));
                ui->presetsDirty = true;
            }
            if (GuiButton((Rectangle){ (float)L->px + bw + 4, (float)L->py, bw, 18.0f }, "Load"))
                LoadPreset(ui, s, ui->presetName);
            if (GuiButton((Rectangle){ (float)L->px + 2 * (bw + 4), (float)L->py, bw, 18.0f }, "Defaults")) {
                ParamResetDefaults(s);
                SetStatus(ui, "Parameters reset to defaults");
            }
        }
        L->py += 24;
        if (ui->presetCount == 0) Text(L, "No presets saved yet (presets/*.txt).", 10, dim, 14);
        for (int i = 0; i < ui->presetCount; i++) {
            if (FullyVisible(L, 18) &&
                GuiButton((Rectangle){ (float)L->px, (float)L->py, (float)L->panelW - 16, 16.0f }, ui->presets[i]))
                LoadPreset(ui, s, ui->presets[i]);
            L->py += 19;
        }
    }

    if (Section(L, 11, "Display")) {
        if (FullyVisible(L, 16))
            GuiCheckBox((Rectangle){ (float)L->px, (float)L->py, 12, 12 }, "Chain glyphs when zoomed in", &L->st->showGlyphs);
        L->py += 18;
        if (FullyVisible(L, 16))
            GuiCheckBox((Rectangle){ (float)L->px, (float)L->py, 12, 12 }, "Vesicle membranes when zoomed in", &L->st->showVesicles);
        L->py += 18;
        if (FullyVisible(L, 16)) {
            DrawText("Night", L->px, L->py + 2, 10, LIGHTGRAY);
            GuiSliderBar((Rectangle){ (float)(L->px + 70), (float)L->py, (float)(L->panelW - 134), 14.0f },
                         NULL, TextFormat("%.2f", L->st->nightShade), &L->st->nightShade, 0.0f, 1.0f);
        }
        L->py += 18;
        Text(L, TextFormat("Membranes appear at zoom >= %.1fx.", VES_MIN_ZOOM), 10, dim, 13);
        Text(L, TextFormat("Glyphs appear at zoom >= %.0fx (wheel).", GLYPH_MIN_ZOOM), 10, dim, 13);
        Text(L, "Size = length; red replicase, yellow synthase,", 10, dim, 13);
        Text(L, "blue stabilizer, green ligase, grey none;", 10, dim, 13);
        Text(L, "ring = exact motif; dark with a bar = paired.", 10, dim, 13);
    }
}

/* ── Public ──────────────────────────────────────────────────── */

void UIStateInit(UiState *ui) {
    memset(ui, 0, sizeof(*ui));
    InspectorInit(&ui->inspector);
    snprintf(ui->seedText, sizeof(ui->seedText), "ACDBBACBDADB");   /* replicase + stabilizer */
    ui->seedCount = 20.0f;
    snprintf(ui->presetName, sizeof(ui->presetName), "my-preset");
    ui->presetsDirty = true;
}

bool UIWantsKeyboard(const UiState *ui) { return ui->editSeed || ui->editPreset; }

bool UIMouseCaptured(const UiState *ui, Vector2 mouse) {
    return mouse.x >= GetScreenWidth() - UI_PANEL_WIDTH || InspectorHovered(&ui->inspector, mouse) ||
           ui->inspector.dragging;
}

void UIWorldClick(UiState *ui, Simulation *s, const SimSettings *st, Vector2 worldPx, float zoom) {
    if (st->tool == TOOL_SEED) {
        float x = fmodf(worldPx.x / TILE_PX, (float)FIELD_W), y = worldPx.y / TILE_PX;
        if (x < 0.0f) x += FIELD_W;
        if (y < 0.0f || y >= (float)FIELD_H) return;
        uint64_t seq;
        int len = ChainParseSeq(ui->seedText, &seq);
        if (!len) { SetStatus(ui, "Seed: invalid sequence"); return; }
        int tile = (int)y * FIELD_W + (int)x;
        int want = (int)ui->seedCount;
        uint32_t seed = (uint32_t)s->tick ^ 0x5EEDu;
        if (st->seedVesicle) {
            int lipid = (int)(s->ves.p.formLipid * 1.5f);
            int got = VesInject(&s->ves, &s->chains, &s->env, tile, lipid, seq, len, want, seed);
            if (got < 0) SetStatus(ui, "Seed: not enough matter for a membrane here");
            else SetStatus(ui, TextFormat("Protocell with %d of %d copies at (%d, %d)", got, want, (int)x, (int)y));
        } else {
            int got = ChainInject(&s->chains, &s->env, tile, seq, len, want, seed);
            SetStatus(ui, got == want ? TextFormat("Seeded %d at (%d, %d)", got, (int)x, (int)y)
                                      : TextFormat("Seeded %d of %d (not enough matter or capacity)", got, want));
        }
    } else {
        InspectorPick(&ui->inspector, s, worldPx, zoom);
    }
}

void UIDraw(Simulation *s, SimSettings *st, UiState *ui, const PerfStats *perf) {
    const int panelX = GetScreenWidth() - UI_PANEL_WIDTH;
    const int panelW = UI_PANEL_WIDTH;
    const int lineH  = 14;
    const Env *e     = &s->env;

    DrawRectangle(panelX, 0, panelW, GetScreenHeight(), (Color){ 20, 20, 30, 255 });
    DrawLine(panelX, 0, panelX, GetScreenHeight(), (Color){ 60, 60, 80, 255 });

    int px = panelX + 8, py = 8;
    DrawText("PRIMORDIAL SOUP", px, py, 16, (Color){ 180, 220, 180, 255 });
    py += 21;

    /* ── Always-visible header ───────────────────────────────── */
    double total = (double)e->initialMatter;
    DrawText(TextFormat("Tick %lld   t=%.0fs   FPS %d", s->tick, s->tick * FIXED_DT, GetFPS()),
             px, py, 11, LIGHTGRAY); py += lineH;
    DrawText(TextFormat("%s  day %.2f  vent %.2f  heat %.2f  dry %.2f", e->cyc.day < 0.3f ? "NIGHT" : "DAY  ",
                        e->cyc.day, e->cyc.vent, e->cyc.heat, e->cyc.conc),
             px, py, 11, e->cyc.day < 0.3f ? (Color){ 140, 150, 220, 255 } : (Color){ 255, 230, 140, 255 });
    py += lineH;
    DrawText(TextFormat("N %4.1f%%  M %4.1f%%  L %4.1f%%  chains %4.2f%%",
                        100.0 * e->total[FIELD_N] / total, 100.0 * e->total[FIELD_M] / total,
                        100.0 * e->total[FIELD_L] / total, 100.0 * s->chains.letters / total),
             px, py, 11, (Color){ 200, 200, 170, 255 }); py += lineH;
    bool ok = s->matterError == 0;
    DrawText(ok ? "Matter conserved: OK" : TextFormat("MATTER ERROR: %lld", (long long)s->matterError),
             px, py, 11, ok ? (Color){ 120, 200, 120, 255 } : RED);
    DrawText(TextFormat("E in %.0f out %.0f /s", e->energyIn / FIXED_DT, e->energyOut / FIXED_DT),
             px + 135, py, 11, (Color){ 150, 200, 255, 255 }); py += lineH;
    DrawText(TextFormat("Sim %.3f ms/tick  %.0f ticks/s  render %.2f ms",
                        perf->msPerTick, perf->ticksPerSec, perf->renderMs),
             px, py, 11, (Color){ 255, 220, 120, 255 }); py += lineH;
    DrawText(TextFormat("tr %.2f rx %.2f vm %.2f mv %.2f so %.2f cr %.2f vc %.2f cm %.2f",
                        perf->phaseMs[PHASE_TRANSPORT], perf->phaseMs[PHASE_REACT],
                        perf->phaseMs[PHASE_VES_MOVE], perf->phaseMs[PHASE_CH_MOVE], perf->phaseMs[PHASE_CH_SORT],
                        perf->phaseMs[PHASE_CH_REACT], perf->phaseMs[PHASE_VES_COMMIT], perf->phaseMs[PHASE_CH_COMMIT]),
             px, py, 10, (Color){ 180, 170, 130, 255 }); py += 16;

    if (GuiButton((Rectangle){ (float)px, (float)py, (float)(panelW - 16), 20.0f },
                  st->paused ? "RESUME [SPACE]" : "PAUSE [SPACE]"))
        st->paused = !st->paused;
    py += 24;
    GuiCheckBox((Rectangle){ (float)px, (float)py, 12, 12 }, "Turbo[T]", &st->turbo);
    GuiCheckBox((Rectangle){ (float)(px + 80), (float)py, 12, 12 }, "Render[R]", &st->renderWorld);
    GuiCheckBox((Rectangle){ (float)(px + 165), (float)py, 12, 12 }, "Currents[C]", &st->showCurrents);
    py += 18;
    float tw = (float)(panelW - 16 - (VIEW_COUNT - 1) * 2) / VIEW_COUNT;
    GuiToggleGroup((Rectangle){ (float)px, (float)py, tw, 18.0f }, "MIX;N;M;L;ENV;CHN;VES;HEAT", &st->viewMode);
    py += 22;
    {
        Lay hl = { px, py, panelX, panelW, 0, GetScreenHeight(), st };
        float steps = Slider(&hl, "Steps", TextFormat("x%d", st->stepsPerFrame),
                             (float)st->stepsPerFrame, 1.0f, (float)SETTINGS_MAX_STEPS);
        st->stepsPerFrame = (int)(steps + 0.5f);
        if (st->stepsPerFrame < 1) st->stepsPerFrame = 1;
        py = hl.py + 2;
    }
    float tabW = (float)(panelW - 16 - 2 * (TAB_COUNT - 1)) / TAB_COUNT;
    GuiToggleGroup((Rectangle){ (float)px, (float)py, tabW, 20.0f }, "WORLD;CHAINS;VESICLES;TOOLS", &st->uiTab);
    py += 24;
    DrawLine(panelX, py, panelX + panelW, py, (Color){ 60, 60, 80, 180 });
    py += 2;

    /* Status line (last tool/preset action) at the bottom */
    int bottom = GetScreenHeight();
    if (ui->status[0] && GetTime() - ui->statusTime < STATUS_SECONDS) {
        bottom -= 16;
        DrawRectangle(panelX + 1, bottom, panelW - 1, 16, (Color){ 30, 40, 30, 255 });
        DrawText(ui->status, px, bottom + 3, 10, (Color){ 170, 230, 170, 255 });
    }

    /* ── Scrollable tab content ──────────────────────────────── */
    int tab = st->uiTab;
    if (tab < 0 || tab >= TAB_COUNT) tab = st->uiTab = TAB_CHAINS;
    int top = py, viewH = bottom - top;
    Vector2 mouse = GetMousePosition();
    if (mouse.x >= panelX && mouse.y >= top && mouse.y < bottom && !InspectorHovered(&ui->inspector, mouse)) {
        float wheel = GetMouseWheelMove();
        st->scroll[tab] -= wheel * SCROLL_STEP;
    }
    float maxScroll = ui->contentH[tab] - (float)viewH;
    if (st->scroll[tab] > maxScroll) st->scroll[tab] = maxScroll;
    if (st->scroll[tab] < 0.0f) st->scroll[tab] = 0.0f;

    Lay L = { px, top + 4 - (int)st->scroll[tab], panelX, panelW, top, bottom, st };
    int startY = L.py;
    BeginScissorMode(panelX, top, panelW, viewH);
        if (tab == TAB_WORLD)       WorldTab(&L, s);
        else if (tab == TAB_CHAINS) ChainsTab(&L, s);
        else if (tab == TAB_VESICLES) VesiclesTab(&L, s);
        else                        ToolsTab(&L, s, ui);
    EndScissorMode();
    ui->contentH[tab] = (float)(L.py - startY + 8);

    /* Scrollbar hint */
    if (ui->contentH[tab] > viewH) {
        float frac = (float)viewH / ui->contentH[tab];
        float barH = fmaxf(20.0f, (float)viewH * frac);
        float barY = (float)top + (st->scroll[tab] / ui->contentH[tab]) * (float)viewH;
        DrawRectangle(panelX + panelW - 4, (int)barY, 3, (int)barH, (Color){ 100, 110, 140, 200 });
    }

    InspectorDraw(&ui->inspector, s);
}
