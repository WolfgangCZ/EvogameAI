#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "ui.h"
#include "config.h"
#include "history.h"

#define MAX_CHART_SERIES 3

/* Line chart of up to 3 history series sharing one auto-scaled y axis. */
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
    GuiSliderBar((Rectangle){ (float)(px + 66), (float)py, (float)(panelW - 130), 14.0f },
                 name, valueText, &value, minV, maxV);
    return value;
}

static void Separator(int panelX, int panelW, int *py) {
    *py += 4;
    DrawLine(panelX, *py, panelX + panelW, *py, (Color){ 60, 60, 80, 180 });
    *py += 6;
}

void UIDraw(Simulation *s, SimSettings *st, const PerfStats *perf) {
    const int panelX = GetScreenWidth() - UI_PANEL_WIDTH;
    const int panelW = UI_PANEL_WIDTH;
    const int lineH  = 15;
    const Env *e     = &s->env;
    EnvParams *p     = &s->env.p;

    DrawRectangle(panelX, 0, panelW, GetScreenHeight(), (Color){ 20, 20, 30, 255 });
    DrawLine(panelX, 0, panelX, GetScreenHeight(), (Color){ 60, 60, 80, 255 });

    int px = panelX + 8, py = 8;
    DrawText("PRIMORDIAL SOUP", px, py, 16, (Color){ 180, 220, 180, 255 });
    py += 22;

    /* ── Stats ───────────────────────────────────────────────── */
    double total = (double)e->initialMatter;
    DrawText(TextFormat("Tick %lld   t=%.0fs   FPS %d", s->tick, s->tick * FIXED_DT, GetFPS()),
             px, py, 12, LIGHTGRAY); py += lineH;
    const Color fieldCol[FIELD_COUNT] = { { 200, 150, 100, 255 }, { 80, 230, 110, 255 }, { 240, 210, 60, 255 } };
    for (int f = 0; f < FIELD_COUNT; f++) {
        DrawText(TextFormat("%-9s %11lld  %5.1f%%", FieldName((FieldId)f), (long long)e->total[f],
                            100.0 * (double)e->total[f] / total),
                 px, py, 12, fieldCol[f]);
        py += lineH;
    }
    bool ok = e->matterError == 0;
    DrawText(ok ? "Matter conserved: OK" : TextFormat("MATTER ERROR: %lld", (long long)e->matterError),
             px, py, 12, ok ? (Color){ 120, 200, 120, 255 } : RED); py += lineH;
    DrawText(TextFormat("Energy in %.0f/s   out %.0f/s",
                        e->energyIn / FIXED_DT, e->energyOut / FIXED_DT),
             px, py, 12, (Color){ 150, 200, 255, 255 }); py += lineH;

    /* ── Performance ─────────────────────────────────────────── */
    DrawText(TextFormat("Sim %.3f ms/tick  %.0f ticks/s", perf->msPerTick, perf->ticksPerSec),
             px, py, 12, (Color){ 255, 220, 120, 255 }); py += lineH;
    DrawText(TextFormat("transport %.3f  react %.3f  render %.2f",
                        perf->phaseMs[PHASE_TRANSPORT], perf->phaseMs[PHASE_REACT], perf->renderMs),
             px, py, 10, (Color){ 180, 170, 130, 255 }); py += 13;

    Separator(panelX, panelW, &py);

    /* ── Controls ────────────────────────────────────────────── */
    if (GuiButton((Rectangle){ (float)px, (float)py, (float)(panelW - 16), 20.0f },
                  st->paused ? "RESUME [SPACE]" : "PAUSE [SPACE]"))
        st->paused = !st->paused;
    py += 25;

    GuiCheckBox((Rectangle){ (float)px, (float)py, 12, 12 }, "Turbo[T]", &st->turbo);
    GuiCheckBox((Rectangle){ (float)(px + 80), (float)py, 12, 12 }, "Render[R]", &st->renderWorld);
    GuiCheckBox((Rectangle){ (float)(px + 165), (float)py, 12, 12 }, "Currents[C]", &st->showCurrents);
    py += 19;

    float tw = (float)(panelW - 16 - 4 * 2) / VIEW_COUNT;
    GuiToggleGroup((Rectangle){ (float)px, (float)py, tw, 18.0f }, "MIX;N;M;L;ENV", &st->viewMode);
    py += 24;

    float steps = Slider(px, py, panelW, "Steps", TextFormat("x%d", st->stepsPerFrame),
                         (float)st->stepsPerFrame, 1.0f, (float)SETTINGS_MAX_STEPS);
    st->stepsPerFrame = (int)(steps + 0.5f);
    if (st->stepsPerFrame < 1) st->stepsPerFrame = 1;
    py += 18;

    Separator(panelX, panelW, &py);

    /* ── Environment parameters ──────────────────────────────── */
    p->lightIntensity  = Slider(px, py, panelW, "Light",   TextFormat("%.2f", p->lightIntensity),  p->lightIntensity, 0.0f, 3.0f);  py += 18;
    p->ventIntensity   = Slider(px, py, panelW, "Vents",   TextFormat("%.2f", p->ventIntensity),   p->ventIntensity, 0.0f, 3.0f);   py += 18;
    p->currentStrength = Slider(px, py, panelW, "Current", TextFormat("%.1f", p->currentStrength), p->currentStrength, 0.0f, 10.0f); py += 18;
    for (int r = 0; r < RX_COUNT; r++) {
        EnvReaction *rx = &p->reactions[r];
        rx->rate = Slider(px, py, panelW, rx->name, TextFormat("%.3f/s", rx->rate), rx->rate, 0.0f, rx->rateMax);
        py += 18;
    }
    const char *diffNames[FIELD_COUNT] = { "Diff N", "Diff M", "Diff L" };
    for (int f = 0; f < FIELD_COUNT; f++) {
        p->diffusion[f] = Slider(px, py, panelW, diffNames[f], TextFormat("%.2f", p->diffusion[f]),
                                 p->diffusion[f], 0.0f, 3.0f);
        py += 18;
    }

    Separator(panelX, panelW, &py);

    /* ── Charts ──────────────────────────────────────────────── */
    const int chartW = panelW - 16, chartH = 52;
    const History *h = &s->history;
    int sN[] = { HS_NUTRIENT }, sM[] = { HS_MONOMER }, sL[] = { HS_LIPID };
    int sE[] = { HS_ENERGY_IN, HS_ENERGY_OUT };
    Color cE[] = { { 150, 200, 255, 255 }, { 255, 120, 100, 255 } };
    DrawChart(px, py, chartW, chartH, h, sN, &fieldCol[FIELD_N], 1, "Nutrient"); py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sM, &fieldCol[FIELD_M], 1, "Monomer");  py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sL, &fieldCol[FIELD_L], 1, "Lipid");    py += chartH + 3;
    DrawChart(px, py, chartW, chartH, h, sE, cE, 2, "Energy in (blue) / out (red)");
}
