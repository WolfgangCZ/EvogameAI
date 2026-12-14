#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "ui.h"
#include "config.h"
#include "history.h"

/* ── Internal chart helper ───────────────────────────────────── */

/* Line chart of a ring buffer, auto-scaled to [0, max(data)]. */
static void DrawLineChart(int x, int y, int w, int h, const float *data,
                          int count, int head, Color lineColor, const char *label) {
    DrawRectangle(x, y, w, h, (Color){ 10, 10, 20, 240 });
    DrawRectangleLines(x, y, w, h, (Color){ 60, 60, 80, 200 });
    if (count < 2) {
        DrawText(label, x + 3, y + 2, 10, (Color){ 160, 160, 180, 255 });
        return;
    }

    int start = (count < HISTORY_LEN) ? 0 : head;   /* oldest sample */
    float maxV = 0.0f;
    for (int i = 0; i < count; i++) {
        float v = data[(start + i) % HISTORY_LEN];
        if (v > maxV) maxV = v;
    }
    if (maxV < 1e-4f) maxV = 1e-4f;

    float prevX = 0.0f, prevY = 0.0f;
    for (int i = 0; i < count; i++) {
        float v  = data[(start + i) % HISTORY_LEN];
        float px = (float)x + (float)i / (float)(HISTORY_LEN - 1) * (float)(w - 1);
        float py = (float)(y + h - 1) - (v / maxV) * (float)(h - 14);
        if (i > 0) DrawLine((int)prevX, (int)prevY, (int)px, (int)py, lineColor);
        prevX = px;
        prevY = py;
    }
    DrawText(TextFormat("%s  (max %.4g)", label, maxV), x + 3, y + 2, 10,
             (Color){ 160, 160, 180, 255 });
}

/* Labeled slider bar returning the new value. */
static float Slider(int px, int py, int panelW, const char *name, const char *valueText,
                    float value, float minV, float maxV) {
    GuiSliderBar((Rectangle){ (float)(px + 56), (float)py, (float)(panelW - 122), 16.0f },
                 name, valueText, &value, minV, maxV);
    return value;
}

/* ── Public API ──────────────────────────────────────────────── */

void UIDraw(const Simulation *s, SimSettings *st, const PerfStats *perf) {
    const int panelX  = GetScreenWidth() - UI_PANEL_WIDTH;
    const int panelW  = UI_PANEL_WIDTH;
    const int screenH = GetScreenHeight();
    const int lineH   = 16;
    const int gap     = 6;
    const Color text  = LIGHTGRAY;

    DrawRectangle(panelX, 0, panelW, screenH, (Color){ 20, 20, 30, 255 });
    DrawLine(panelX, 0, panelX, screenH, (Color){ 60, 60, 80, 255 });

    int px = panelX + 8;
    int py = 8;

    DrawText("EVO SIM", px, py, 16, (Color){ 180, 220, 180, 255 });
    py += 22;

    /* ── Stats ───────────────────────────────────────────────── */
    DrawText(TextFormat("Tick: %lld   FPS: %d", s->tick, GetFPS()), px, py, 12, text); py += lineH;
    DrawText(TextFormat("Pop:  %d / %d", s->count, s->capacity), px, py, 12, text); py += lineH;
    DrawText(TextFormat("Food: %d / %d", s->world.count, s->world.target), px, py, 12, text); py += lineH;
    DrawText(TextFormat("Born: %lld   Dead: %lld", s->totalBirths, s->totalDeaths),
             px, py, 12, (Color){ 100, 210, 255, 255 }); py += lineH;

    /* ── Performance ─────────────────────────────────────────── */
    py += 2;
    DrawText(TextFormat("Sim: %.3f ms/tick  %.0f ticks/s", perf->msPerTick, perf->ticksPerSec),
             px, py, 12, (Color){ 255, 220, 120, 255 }); py += lineH;
    DrawText(TextFormat("Render: %.2f ms/frame", perf->renderMs),
             px, py, 12, (Color){ 255, 220, 120, 255 }); py += lineH;
    for (int p = 0; p < PHASE_COUNT; p += 2) {
        DrawText(TextFormat("%-7s %.3f   %-7s %.3f",
                            SimPhaseName((SimPhase)p), perf->phaseMs[p],
                            SimPhaseName((SimPhase)(p + 1)), perf->phaseMs[p + 1]),
                 px, py, 10, (Color){ 180, 170, 130, 255 });
        py += 13;
    }

    py += gap;
    DrawLine(panelX, py, panelX + panelW, py, (Color){ 60, 60, 80, 180 });
    py += gap + 2;

    /* ── Controls ────────────────────────────────────────────── */
    if (GuiButton((Rectangle){ (float)px, (float)py, (float)(panelW - 16), 22.0f },
                  st->paused ? "RESUME [SPACE]" : "PAUSE [SPACE]")) {
        st->paused = !st->paused;
    }
    py += 28;

    GuiCheckBox((Rectangle){ (float)px, (float)py, 14, 14 }, "Turbo [T]", &st->turbo);
    GuiCheckBox((Rectangle){ (float)(px + 95), (float)py, 14, 14 }, "Render [R]", &st->renderWorld);
    GuiCheckBox((Rectangle){ (float)(px + 195), (float)py, 14, 14 }, "Vision [V]", &st->showVision);
    py += 22;

    float steps = Slider(px, py, panelW, "Steps", TextFormat("x%d", st->stepsPerFrame),
                         (float)st->stepsPerFrame, 1.0f, (float)SETTINGS_MAX_STEPS);
    st->stepsPerFrame = (int)(steps + 0.5f);
    if (st->stepsPerFrame < 1) st->stepsPerFrame = 1;
    py += 22;

    float foodMax = Slider(px, py, panelW, "FoodMax", TextFormat("%d", st->foodTarget),
                           (float)st->foodTarget, 0.0f, (float)s->world.capacity);
    st->foodTarget = (int)(foodMax + 0.5f);
    py += 22;

    st->foodSpawnRate = Slider(px, py, panelW, "FoodRate", TextFormat("%.1f/s", st->foodSpawnRate),
                               st->foodSpawnRate, 0.0f, 2000.0f);
    py += 22;

    st->mutRateMult = Slider(px, py, panelW, "Mut", TextFormat("%.1fx", st->mutRateMult),
                             st->mutRateMult, 0.1f, 5.0f);
    py += 22;

    float popMax = (float)(s->capacity < 20000 ? s->capacity : 20000);
    float minPop = Slider(px, py, panelW, "MinPop", TextFormat("%d", st->minPopulation),
                          (float)st->minPopulation, 0.0f, popMax);
    st->minPopulation = (int)(minPop + 0.5f);
    py += 22;

    py += gap;
    DrawLine(panelX, py, panelX + panelW, py, (Color){ 60, 60, 80, 180 });
    py += gap + 2;

    /* ── Charts (auto-scaled) ────────────────────────────────── */
    const int chartW = panelW - 16;
    const int chartH = 56;
    const History *h = &s->history;

    DrawLineChart(px, py, chartW, chartH, h->population, h->count, h->head,
                  (Color){ 100, 210, 100, 255 }, "Population");
    py += chartH + 4;
    DrawLineChart(px, py, chartW, chartH, h->food, h->count, h->head,
                  (Color){ 80, 200, 80, 255 }, "Food");
    py += chartH + 4;
    DrawLineChart(px, py, chartW, chartH, h->avgSpeed, h->count, h->head,
                  (Color){ 100, 180, 255, 255 }, "Avg Speed");
    py += chartH + 4;
    DrawLineChart(px, py, chartW, chartH, h->avgMetabolism, h->count, h->head,
                  (Color){ 255, 160, 80, 255 }, "Avg Metabolism");
}
