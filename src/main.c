#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "config.h"
#include "simulation.h"
#include "settings.h"
#include "render.h"
#include "ui.h"
#include "nn_view.h"
#include "bench.h"
#include "timer.h"

#ifdef _OPENMP
#include <omp.h>
#endif

#define PERF_WINDOW_SEC  0.5    /* perf stats refresh interval */
#define TURBO_BUDGET     0.75   /* fraction of a frame spent simulating in turbo */

static void PrintUsage(void) {
    printf("Usage: evo_sim [options]\n"
           "  --cap N        creature capacity (default %d)\n"
           "  --food N       food capacity (default %d)\n"
           "  --init N       initial creatures (default %d)\n"
           "  --seed N       RNG seed (default 42)\n"
           "  --threads N    worker threads for sensing (default: all cores)\n"
           "  --bench N      headless benchmark holding N creatures, then exit\n"
           "  --ticks N      benchmark ticks (default 1000)\n",
           DEFAULT_CREATURE_CAP, DEFAULT_FOOD_CAP, INITIAL_CREATURES);
}

/* Parse "--name value" integer argument; returns 1 if consumed. */
static int ArgInt(int argc, char **argv, int *i, const char *name, long long *out) {
    if (strcmp(argv[*i], name) != 0) return 0;
    if (*i + 1 >= argc) {
        fprintf(stderr, "missing value for %s\n", name);
        exit(2);
    }
    *out = atoll(argv[++*i]);
    return 1;
}

int main(int argc, char **argv) {
    SimConfig cfg;
    SimConfigDefault(&cfg);
    BenchArgs bench = { 0, 8000, 1000, 120, 0, 42 };
    long long v;

    for (int i = 1; i < argc; i++) {
        if      (ArgInt(argc, argv, &i, "--cap", &v))     cfg.creatureCap = (int)v;
        else if (ArgInt(argc, argv, &i, "--food", &v))    { cfg.foodCap = (int)v; bench.food = (int)v; }
        else if (ArgInt(argc, argv, &i, "--init", &v))    cfg.initialCreatures = (int)v;
        else if (ArgInt(argc, argv, &i, "--seed", &v))    { cfg.seed = (uint64_t)v; bench.seed = (uint64_t)v; }
        else if (ArgInt(argc, argv, &i, "--threads", &v)) bench.threads = (int)v;
        else if (ArgInt(argc, argv, &i, "--bench", &v))   bench.creatures = (int)v;
        else if (ArgInt(argc, argv, &i, "--ticks", &v))   bench.ticks = (int)v;
        else { PrintUsage(); return strcmp(argv[i], "--help") == 0 ? 0 : 2; }
    }

    if (bench.creatures > 0) return BenchRun(&bench);

#ifdef _OPENMP
    if (bench.threads > 0) omp_set_num_threads(bench.threads);
#endif
    if (cfg.creatureCap < 1 || cfg.foodCap < 1) { PrintUsage(); return 2; }

    Simulation *sim = SimulationCreate(&cfg);
    if (!sim) {
        fprintf(stderr, "Out of memory (cap=%d, food=%d)\n", cfg.creatureCap, cfg.foodCap);
        return 1;
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TITLE);
    SetTargetFPS(TARGET_FPS);
    SetExitKey(KEY_NULL);   /* ESC deselects; close the window to quit */

    SimSettings settings;
    SimSettingsDefault(&settings);

    /* Camera starts zoomed to fit the world */
    Camera2D camera = { 0 };
    camera.target = (Vector2){ WORLD_WIDTH * 0.5f, WORLD_HEIGHT * 0.5f };
    camera.zoom   = (float)(GetScreenWidth() - UI_PANEL_WIDTH) / WORLD_WIDTH;

    int selSlot = -1, selId = -1;   /* selection by genome slot + unique id */
    int lastVpW = 0, lastVpH = 0;

    PerfStats perf = { 0 };
    double perfStart = TimerNow();
    long long perfTicks = 0;
    double renderAccum = 0.0;
    int renderFrames = 0;

    while (!WindowShouldClose()) {
        int vpW = GetScreenWidth() - UI_PANEL_WIDTH;
        int vpH = GetScreenHeight();
        if (vpW != lastVpW || vpH != lastVpH) {
            camera.offset = (Vector2){ vpW * 0.5f, vpH * 0.5f };
            lastVpW = vpW;
            lastVpH = vpH;
        }

        /* ── Input ────────────────────────────────────────────── */
        if (IsKeyPressed(KEY_SPACE))  settings.paused = !settings.paused;
        if (IsKeyPressed(KEY_T))      settings.turbo = !settings.turbo;
        if (IsKeyPressed(KEY_R))      settings.renderWorld = !settings.renderWorld;
        if (IsKeyPressed(KEY_V))      settings.showVision = !settings.showVision;
        if (IsKeyPressed(KEY_ESCAPE)) selSlot = -1;

        Vector2 mouse = GetMousePosition();
        if (mouse.x < vpW) {
            float wheel = GetMouseWheelMove();
            if (wheel != 0.0f) {
                Vector2 mouseWorld = GetScreenToWorld2D(mouse, camera);
                camera.offset = mouse;
                camera.target = mouseWorld;
                camera.zoom  *= 1.0f + wheel * CAMERA_ZOOM_STEP;
                if (camera.zoom < CAMERA_ZOOM_MIN) camera.zoom = CAMERA_ZOOM_MIN;
                if (camera.zoom > CAMERA_ZOOM_MAX) camera.zoom = CAMERA_ZOOM_MAX;
            }
            if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
                Vector2 d = GetMouseDelta();
                camera.target.x -= d.x / camera.zoom;
                camera.target.y -= d.y / camera.zoom;
            }
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                Vector2 wp = GetScreenToWorld2D(mouse, camera);
                int idx = SimulationPick(sim, wp.x, wp.y, 20.0f / camera.zoom);
                selSlot = idx >= 0 ? sim->gslot[idx] : -1;
                selId   = idx >= 0 ? sim->slotId[selSlot] : -1;
            }
        }

        /* Drop selection if the creature died (slot freed or reused) */
        if (selSlot >= 0 && sim->slotId[selSlot] != selId) selSlot = -1;
        sim->inspectSlot = selSlot;

        /* ── Update: fixed dt, decoupled from frame time ─────── */
        if (!settings.paused) {
            double t0 = TimerNow();
            double budget = TURBO_BUDGET / TARGET_FPS;
            int maxSteps = settings.turbo ? 1000000 : settings.stepsPerFrame;
            for (int k = 0; k < maxSteps; k++) {
                SimulationStep(sim, &settings);
                perfTicks++;
                if (settings.turbo && TimerNow() - t0 > budget) break;
            }
        }
        if (selSlot >= 0 && sim->slotId[selSlot] != selId) selSlot = -1;
        int selIdx = selSlot >= 0 ? sim->slotToIndex[selSlot] : -1;

        /* ── Perf stats ───────────────────────────────────────── */
        double now = TimerNow();
        if (now - perfStart >= PERF_WINDOW_SEC) {
            double elapsed = now - perfStart;
            double simSec = 0.0;
            for (int p = 0; p < PHASE_COUNT; p++) simSec += sim->phaseSec[p];
            long long t = sim->phaseTicks > 0 ? sim->phaseTicks : 1;
            perf.msPerTick   = (float)(simSec * 1000.0 / (double)t);
            perf.ticksPerSec = (float)((double)perfTicks / elapsed);
            for (int p = 0; p < PHASE_COUNT; p++)
                perf.phaseMs[p] = (float)(sim->phaseSec[p] * 1000.0 / (double)t);
            perf.renderMs = renderFrames > 0 ? (float)(renderAccum * 1000.0 / renderFrames) : 0.0f;
            SimulationResetProfile(sim);
            perfStart = now; perfTicks = 0; renderAccum = 0.0; renderFrames = 0;
        }

        /* ── Draw ─────────────────────────────────────────────── */
        BeginDrawing();
            ClearBackground(BLACK);
            BeginScissorMode(0, 0, vpW, vpH);
                if (settings.renderWorld) {
                    double r0 = TimerNow();
                    BeginMode2D(camera);
                        RenderWorld(sim, camera, vpW, vpH, selIdx, settings.showVision);
                    EndMode2D();
                    renderAccum += TimerNow() - r0;
                    renderFrames++;
                } else {
                    DrawText("Rendering off  [R]", vpW / 2 - 90, vpH / 2 - 10, 20, GRAY);
                }
                if (selIdx >= 0) NNViewDraw(sim, selIdx);
            EndScissorMode();

            UIDraw(sim, &settings, &perf);

            if (settings.paused)
                DrawText("PAUSED  [SPACE]", vpW / 2 - 70, vpH / 2 + 20, 20, (Color){ 255, 220, 80, 200 });
        EndDrawing();
    }

    CloseWindow();
    SimulationDestroy(sim);
    return 0;
}
