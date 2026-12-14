#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "ui.h"
#include "config.h"
#include "history.h"

/* Line chart of several history series sharing one auto-scaled y axis. */
static void DrawChart(int x, int y, int w, int h, const History *hist,
                      const int *series, const Color *colors, int n, const char *label) {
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
            float px = (float)x + (float)i / (float)(HISTORY_LEN - 1) * (float)(w - 1);
            float py = (float)(y + h - 1) - (v / maxV) * (float)(h - 14);
            if (i > 0) DrawLine((int)prevX, (int)prevY, (int)px, (int)py, colors[k]);
            prevX = px; prevY = py;
        }
    }
    DrawText(TextFormat("%s  (max %.3g)", label, maxV), x + 3, y + 2, 10,
             (Color){ 160, 160, 180, 255 });
}

/* Labeled slider; returns the new value. */
static float Slider(int px, int py, int panelW, const char *name, const char *valueText,
                    float value, float minV, float maxV) {
    GuiSliderBar((Rectangle){ (float)(px + 70), (float)py, (float)(panelW - 134), 14.0f },
                 name, valueText, &value, minV, maxV);
    return value;
}

/* Slider on a log10 scale for rates spanning orders of magnitude. */
static float LogSlider(int px, int py, int panelW, const char *name, float value,
                       float minV, float maxV) {
    float lv = log10f(value > minV ? value : minV);
    lv = Slider(px, py, panelW, name, TextFormat("%.2g", value), lv, log10f(minV), log10f(maxV));
    return powf(10.0f, lv);
}

static void Separator(int panelX, int panelW, int *py) {
    *py += 3;
    DrawLine(panelX, *py, panelX + panelW, *py, (Color){ 60, 60, 80, 180 });
    *py += 6;
}

static const Color kFieldCol[FIELD_COUNT] = {
    { 200, 150, 100, 255 }, { 80, 230, 110, 255 }, { 240, 210, 60, 255 }
};

static void DrawWorldTab(Simulation *s, int px, int py, int panelX, int panelW) {
    EnvParams *p = &s->env.p;
    p->lightIntensity  = Slider(px, py, panelW, "Light",   TextFormat("%.2f", p->lightIntensity),  p->lightIntensity, 0.0f, 3.0f);  py += 17;
    p->ventIntensity   = Slider(px, py, panelW, "Vents",   TextFormat("%.2f", p->ventIntensity),   p->ventIntensity, 0.0f, 3.0f);   py += 17;
    p->currentStrength = Slider(px, py, panelW, "Current", TextFormat("%.1f", p->currentStrength), p->currentStrength, 0.0f, 10.0f); py += 17;
    for (int r = 0; r < RX_COUNT; r++) {
        EnvReaction *rx = &p->reactions[r];
        rx->rate = Slider(px, py, panelW, rx->name, TextFormat("%.3f/s", rx->rate), rx->rate, 0.0f, rx->rateMax);
        py += 17;
    }
    const char *diffNames[FIELD_COUNT] = { "Diff N", "Diff M", "Diff L" };
    for (int f = 0; f < FIELD_COUNT; f++) {
        p->diffusion[f] = Slider(px, py, panelW, diffNames[f], TextFormat("%.2f", p->diffusion[f]),
                                 p->diffusion[f], 0.0f, 3.0f);
        py += 17;
    }
    Separator(panelX, panelW, &py);

    const int chartW = panelW - 16, chartH = 56;
    const History *h = &s->history;
    int sF[] = { HS_NUTRIENT, HS_MONOMER, HS_LIPID };
    int sE[] = { HS_ENERGY_IN, HS_ENERGY_OUT };
    Color cE[] = { { 150, 200, 255, 255 }, { 255, 120, 100, 255 } };
    int sM[] = { HS_MONOMER }, sL[] = { HS_LIPID };
    DrawChart(px, py, chartW, chartH, h, sF, kFieldCol, 3, "N / M / L");          py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sM, &kFieldCol[FIELD_M], 1, "Monomer");  py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sL, &kFieldCol[FIELD_L], 1, "Lipid");    py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sE, cE, 2, "Energy in (blue) / out (red)");
}

static void DrawChainsTab(Simulation *s, int px, int py, int panelX, int panelW) {
    ChainSys *cs = &s->chains;
    ChainParams *p = &cs->p;
    const int lineH = 14;

    /* Chain stats */
    DrawText(TextFormat("Chains %d / %d   avg len %.2f", cs->count, cs->capacity,
                        cs->count ? (double)cs->letters / cs->count : 0.0),
             px, py, 11, LIGHTGRAY); py += lineH;
    const Color abilCol[ABIL_COUNT] = { { 255, 90, 90, 255 }, { 240, 210, 60, 255 }, { 110, 150, 255, 255 } };
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        const Motif *m = MotifGet(ab);
        DrawText(TextFormat("%-10s %-8s exact %6d  ~1 %6d", AbilityName((AbilityId)ab),
                            m ? m->pattern : "", cs->withAbility[ab][1], cs->withAbility[ab][0]),
                 px, py, 10, abilCol[ab]);
        py += 13;
    }
    float inv = 1.0f / FIXED_DT;
    DrawText(TextFormat("per s: new %.0f  break %.0f  fray %.0f",
                        cs->ev.dimers * inv, cs->ev.breaks * inv, cs->ev.frays * inv),
             px, py, 10, (Color){ 170, 190, 210, 255 }); py += 13;
    DrawText(TextFormat("copies/s: replicase %.0f / other %.0f",
                        cs->ev.copiesReplicase * inv, cs->ev.copiesOther * inv),
             px, py, 10, (Color){ 170, 190, 210, 255 }); py += 13;
    if (cs->ev.dropped)
        DrawText(TextFormat("CAPACITY FULL: %lld births blocked", (long long)cs->ev.dropped), px, py, 10, ORANGE);
    py += 13;
    Separator(panelX, panelW, &py);

    /* Parameters (log sliders for rates spanning decades) */
    p->polyRate   = LogSlider(px, py, panelW, "Form M^2",  p->polyRate,  1e-9f, 1e-4f); py += 17;
    p->elongRate  = LogSlider(px, py, panelW, "Grow /M",   p->elongRate, 1e-6f, 1e-2f); py += 17;
    p->breakRate  = LogSlider(px, py, panelW, "Break",     p->breakRate, 1e-4f, 1e-1f); py += 17;
    p->lightBreak = Slider(px, py, panelW, "UV break", TextFormat("%.1fx", p->lightBreak), p->lightBreak, 0.0f, 10.0f); py += 17;
    p->fray       = LogSlider(px, py, panelW, "Fray",      p->fray,      1e-4f, 1e-1f); py += 17;
    p->copyRate   = LogSlider(px, py, panelW, "Copy",      p->copyRate,  0.01f, 50.0f);  py += 17;
    p->selfCopy   = Slider(px, py, panelW, "Self copy", TextFormat("%.2f", p->selfCopy), p->selfCopy, 0.0f, 1.0f); py += 17;
    p->mutation   = LogSlider(px, py, panelW, "Mutation",  p->mutation,  1e-4f, 0.3f);   py += 17;
    p->synthRate  = LogSlider(px, py, panelW, "Synthase",  p->synthRate, 0.01f, 20.0f);  py += 17;
    p->tagLen     = (float)(int)Slider(px, py, panelW, "Tag len", TextFormat("%d", (int)p->tagLen), p->tagLen, 0.0f, 6.99f); py += 17;
    p->tagMiss    = LogSlider(px, py, panelW, "Tag miss",  p->tagMiss,   1e-3f, 1.0f);   py += 17;
    p->jiggle     = Slider(px, py, panelW, "Jiggle", TextFormat("%.2f", p->jiggle), p->jiggle, 0.0f, 3.0f); py += 17;
    p->sink       = Slider(px, py, panelW, "Sink", TextFormat("%.2f", p->sink), p->sink, -1.0f, 1.0f); py += 17;
    Separator(panelX, panelW, &py);

    const int chartW = panelW - 16, chartH = 56;
    const History *h = &s->history;
    int sC[] = { HS_CHAINS }, sR[] = { HS_REPLICASES }, sP[] = { HS_COPY_REP, HS_COPY_OTHER };
    Color cC[] = { { 200, 200, 210, 255 } }, cR[] = { { 255, 90, 90, 255 } };
    Color cP[] = { { 255, 90, 90, 255 }, { 170, 170, 170, 255 } };
    DrawChart(px, py, chartW, chartH, h, sC, cC, 1, "Chains");          py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sR, cR, 1, "Replicase chains"); py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sP, cP, 2, "Copies/s: replicases (red) / others (grey)");
}

void UIDraw(Simulation *s, SimSettings *st, const PerfStats *perf) {
    const int panelX = GetScreenWidth() - UI_PANEL_WIDTH;
    const int panelW = UI_PANEL_WIDTH;
    const int lineH  = 14;
    const Env *e     = &s->env;

    DrawRectangle(panelX, 0, panelW, GetScreenHeight(), (Color){ 20, 20, 30, 255 });
    DrawLine(panelX, 0, panelX, GetScreenHeight(), (Color){ 60, 60, 80, 255 });

    int px = panelX + 8, py = 8;
    DrawText("PRIMORDIAL SOUP", px, py, 16, (Color){ 180, 220, 180, 255 });
    py += 21;

    /* ── Always-visible stats ────────────────────────────────── */
    double total = (double)e->initialMatter;
    DrawText(TextFormat("Tick %lld   t=%.0fs   FPS %d", s->tick, s->tick * FIXED_DT, GetFPS()),
             px, py, 11, LIGHTGRAY); py += lineH;
    DrawText(TextFormat("N %4.1f%%  M %4.1f%%  L %4.1f%%  chains %4.2f%%",
                        100.0 * e->total[FIELD_N] / total, 100.0 * e->total[FIELD_M] / total,
                        100.0 * e->total[FIELD_L] / total, 100.0 * s->chains.letters / total),
             px, py, 11, (Color){ 200, 200, 170, 255 }); py += lineH;
    bool ok = s->matterError == 0;
    DrawText(ok ? "Matter conserved: OK" : TextFormat("MATTER ERROR: %lld", (long long)s->matterError),
             px, py, 11, ok ? (Color){ 120, 200, 120, 255 } : RED); py += lineH;
    DrawText(TextFormat("Energy in %.0f/s  out %.0f/s", e->energyIn / FIXED_DT, e->energyOut / FIXED_DT),
             px, py, 11, (Color){ 150, 200, 255, 255 }); py += lineH;
    DrawText(TextFormat("Sim %.3f ms/tick  %.0f ticks/s  render %.2f ms",
                        perf->msPerTick, perf->ticksPerSec, perf->renderMs),
             px, py, 11, (Color){ 255, 220, 120, 255 }); py += lineH;
    DrawText(TextFormat("tr %.2f rx %.2f mv %.2f so %.2f cr %.2f cm %.2f",
                        perf->phaseMs[PHASE_TRANSPORT], perf->phaseMs[PHASE_REACT],
                        perf->phaseMs[PHASE_CH_MOVE], perf->phaseMs[PHASE_CH_SORT],
                        perf->phaseMs[PHASE_CH_REACT], perf->phaseMs[PHASE_CH_COMMIT]),
             px, py, 10, (Color){ 180, 170, 130, 255 }); py += 13;

    Separator(panelX, panelW, &py);

    /* ── Controls ────────────────────────────────────────────── */
    if (GuiButton((Rectangle){ (float)px, (float)py, (float)(panelW - 16), 20.0f },
                  st->paused ? "RESUME [SPACE]" : "PAUSE [SPACE]"))
        st->paused = !st->paused;
    py += 24;
    GuiCheckBox((Rectangle){ (float)px, (float)py, 12, 12 }, "Turbo[T]", &st->turbo);
    GuiCheckBox((Rectangle){ (float)(px + 80), (float)py, 12, 12 }, "Render[R]", &st->renderWorld);
    GuiCheckBox((Rectangle){ (float)(px + 165), (float)py, 12, 12 }, "Currents[C]", &st->showCurrents);
    py += 18;
    float tw = (float)(panelW - 16 - (VIEW_COUNT - 1) * 2) / VIEW_COUNT;
    GuiToggleGroup((Rectangle){ (float)px, (float)py, tw, 18.0f }, "MIX;N;M;L;ENV;CHN", &st->viewMode);
    py += 22;
    float steps = Slider(px, py, panelW, "Steps", TextFormat("x%d", st->stepsPerFrame),
                         (float)st->stepsPerFrame, 1.0f, (float)SETTINGS_MAX_STEPS);
    st->stepsPerFrame = (int)(steps + 0.5f);
    if (st->stepsPerFrame < 1) st->stepsPerFrame = 1;
    py += 20;

    float tabW = (float)(panelW - 16 - 2) / 2.0f;
    GuiToggleGroup((Rectangle){ (float)px, (float)py, tabW, 20.0f }, "WORLD;CHAINS", &st->uiTab);
    py += 26;

    if (st->uiTab == 0) DrawWorldTab(s, px, py, panelX, panelW);
    else                DrawChainsTab(s, px, py, panelX, panelW);
}
