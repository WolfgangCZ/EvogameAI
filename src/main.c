#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "config.h"
#include "sim.h"
#include "params.h"
#include "settings.h"
#include "render.h"
#include "ui.h"
#include "bench.h"
#include "timer.h"

#ifdef _OPENMP
#include <omp.h>
#endif

#define PERF_WINDOW_SEC  0.5    /* perf stats refresh interval */
#define TURBO_BUDGET     0.75   /* fraction of a frame spent simulating in turbo */

static void PrintUsage(void) {
    printf("Usage: evo_sim [options]\n"
           "  --seed N      RNG seed for the world layout (default 42)\n"
           "  --threads N   worker threads (default: all cores)\n"
           "  --bench       headless benchmark, then exit\n"
           "  --ticks N     benchmark ticks (default 1000)\n"
           "  --warmup N    benchmark warmup ticks (default 600)\n"
           "  --chains N    chain capacity (default %d)\n"
           "  --vesicles N  vesicle capacity (default %d)\n"
           "  --report N    bench: print a progress line every N ticks\n"
           "  --protocells N  bench: seed N protocells at start (10 copies each)\n"
           "  --protoseq S  bench: their sequence (default replicase+synthase+stabilizer)\n"
           "  --preset FILE load a parameter preset (see presets/)\n"
           "  --set k=v     override a parameter, repeatable (e.g. --set copy=8)\n",
           DEFAULT_CHAIN_CAP, DEFAULT_VES_CAP);
}

/* Parse "--name value" integer argument; returns 1 if consumed. */
static int ArgInt(int argc, char **argv, int *i, const char *name, long long *out) {
    if (strcmp(argv[*i], name) != 0) return 0;
    if (*i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", name); exit(2); }
    *out = atoll(argv[++*i]);
    return 1;
}

int main(int argc, char **argv) {
#define MAX_SETS 32
    const char *sets[MAX_SETS];
    BenchArgs bench = { 1000, 600, 0, DEFAULT_CHAIN_CAP, DEFAULT_VES_CAP, 42, 0, NULL, sets, 0, 0, NULL };
    bool runBench = false;
    long long v;

    for (int i = 1; i < argc; i++) {
        if      (strcmp(argv[i], "--bench") == 0)          runBench = true;
        else if (ArgInt(argc, argv, &i, "--seed", &v))     bench.seed = (uint64_t)v;
        else if (ArgInt(argc, argv, &i, "--threads", &v))  bench.threads = (int)v;
        else if (ArgInt(argc, argv, &i, "--ticks", &v))    bench.ticks = (int)v;
        else if (ArgInt(argc, argv, &i, "--warmup", &v))   bench.warmup = (int)v;
        else if (ArgInt(argc, argv, &i, "--chains", &v))   bench.chainCap = (int)v;
        else if (ArgInt(argc, argv, &i, "--vesicles", &v)) bench.vesCap = (int)v;
        else if (ArgInt(argc, argv, &i, "--protocells", &v)) bench.protocells = (int)v;
        else if (strcmp(argv[i], "--protoseq") == 0 && i + 1 < argc) bench.protoSeq = argv[++i];
        else if (ArgInt(argc, argv, &i, "--report", &v))   bench.report = (int)v;
        else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc)
            bench.preset = argv[++i];
        else if (strcmp(argv[i], "--set") == 0 && i + 1 < argc && bench.setCount < MAX_SETS)
            sets[bench.setCount++] = argv[++i];
        else { PrintUsage(); return strcmp(argv[i], "--help") == 0 ? 0 : 2; }
    }
    if (runBench) return BenchRun(&bench);

#ifdef _OPENMP
    if (bench.threads > 0) omp_set_num_threads(bench.threads);
#endif

    if (bench.chainCap < 1 || bench.vesCap < 1) { PrintUsage(); return 2; }
    Simulation *sim = SimCreate(bench.seed, bench.chainCap, bench.vesCap);
    if (!sim) { fprintf(stderr, "Out of memory\n"); return 1; }
    if (bench.preset && ParamLoadPreset(sim, bench.preset) < 0) {
        fprintf(stderr, "cannot read preset '%s'\n", bench.preset);
        SimDestroy(sim);
        return 2;
    }
    for (int i = 0; i < bench.setCount; i++) {
        if (!ParamSet(sim, sets[i])) {
            fprintf(stderr, "bad --set '%s'\n", sets[i]);
            SimDestroy(sim);
            return 2;
        }
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TITLE);
    SetTargetFPS(TARGET_FPS);
    SetExitKey(KEY_NULL);

    Renderer renderer;
    if (!RendererInit(&renderer)) {
        fprintf(stderr, "Renderer init failed\n");
        CloseWindow();
        SimDestroy(sim);
        return 1;
    }

    SimSettings settings;
    SimSettingsDefault(&settings);
    UiState ui;
    UIStateInit(&ui);

    /* Camera fits the world into the viewport */
    Camera2D camera = { 0 };
    camera.target = (Vector2){ WORLD_PX_W * 0.5f, WORLD_PX_H * 0.5f };
    {
        float zx = (float)(GetScreenWidth() - UI_PANEL_WIDTH) / WORLD_PX_W;
        float zy = (float)GetScreenHeight() / WORLD_PX_H;
        camera.zoom = (zx < zy ? zx : zy) * 0.98f;
    }
    int lastVpW = 0, lastVpH = 0;

    PerfStats perf = { 0 };
    double perfStart = TimerNow(), renderAccum = 0.0;
    long long perfTicks = 0;
    int renderFrames = 0;

    while (!WindowShouldClose()) {
        int vpW = GetScreenWidth() - UI_PANEL_WIDTH;
        int vpH = GetScreenHeight();
        if (vpW != lastVpW || vpH != lastVpH) {
            camera.offset = (Vector2){ vpW * 0.5f, vpH * 0.5f };
            lastVpW = vpW; lastVpH = vpH;
        }

        /* ── Input ────────────────────────────────────────────── */
        if (!UIWantsKeyboard(&ui)) {   /* typing in a text field must not trigger shortcuts */
            if (IsKeyPressed(KEY_SPACE)) settings.paused = !settings.paused;
            if (IsKeyPressed(KEY_T))     settings.turbo = !settings.turbo;
            if (IsKeyPressed(KEY_R))     settings.renderWorld = !settings.renderWorld;
            if (IsKeyPressed(KEY_C))     settings.showCurrents = !settings.showCurrents;
            if (IsKeyPressed(KEY_I))     settings.tool = TOOL_INSPECT;
            if (IsKeyPressed(KEY_S))     settings.tool = TOOL_SEED;
            if (IsKeyPressed(KEY_ESCAPE)) ui.inspector.open = false;
            for (int k = 0; k < VIEW_COUNT; k++)
                if (IsKeyPressed(KEY_ONE + k)) settings.viewMode = k;
        }

        Vector2 mouse = GetMousePosition();
        if (mouse.x < vpW && !UIMouseCaptured(&ui, mouse)) {
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                UIWorldClick(&ui, sim, &settings, GetScreenToWorld2D(mouse, camera), camera.zoom);
            float wheel = GetMouseWheelMove();
            if (wheel != 0.0f) {
                Vector2 mw = GetScreenToWorld2D(mouse, camera);
                camera.offset = mouse;
                camera.target = mw;
                camera.zoom  *= 1.0f + wheel * CAMERA_ZOOM_STEP;
                if (camera.zoom < CAMERA_ZOOM_MIN) camera.zoom = CAMERA_ZOOM_MIN;
                if (camera.zoom > CAMERA_ZOOM_MAX) camera.zoom = CAMERA_ZOOM_MAX;
            }
            if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) {
                Vector2 d = GetMouseDelta();
                camera.target.x -= d.x / camera.zoom;
                camera.target.y -= d.y / camera.zoom;
            }
        }
        /* Keep the camera within one wrap of the world horizontally */
        if (camera.target.x < 0)          camera.target.x += WORLD_PX_W;
        if (camera.target.x > WORLD_PX_W) camera.target.x -= WORLD_PX_W;

        /* ── Update: fixed dt, decoupled from frame time ─────── */
        if (!settings.paused) {
            double t0 = TimerNow();
            int maxSteps = settings.turbo ? 1000000 : settings.stepsPerFrame;
            for (int k = 0; k < maxSteps; k++) {
                SimStep(sim);
                perfTicks++;
                if (settings.turbo && TimerNow() - t0 > TURBO_BUDGET / TARGET_FPS) break;
            }
        }

        InspectorFollow(&ui.inspector, sim);

        /* ── Perf stats ───────────────────────────────────────── */
        double now = TimerNow();
        if (now - perfStart >= PERF_WINDOW_SEC) {
            double simSec = 0.0;
            long long t = sim->phaseTicks > 0 ? sim->phaseTicks : 1;
            for (int p = 0; p < PHASE_COUNT; p++) {
                simSec += sim->phaseSec[p];
                perf.phaseMs[p] = (float)(sim->phaseSec[p] * 1000.0 / (double)t);
            }
            perf.msPerTick   = (float)(simSec * 1000.0 / (double)t);
            perf.ticksPerSec = (float)((double)perfTicks / (now - perfStart));
            perf.renderMs    = renderFrames > 0 ? (float)(renderAccum * 1000.0 / renderFrames) : 0.0f;
            SimResetProfile(sim);
            perfStart = now; perfTicks = 0; renderAccum = 0.0; renderFrames = 0;
        }

        /* ── Draw ─────────────────────────────────────────────── */
        BeginDrawing();
            ClearBackground(BLACK);
            BeginScissorMode(0, 0, vpW, vpH);
                if (settings.renderWorld) {
                    double r0 = TimerNow();
                    BeginMode2D(camera);
                        RenderWorld(&renderer, sim, &settings, camera, vpW, vpH);
                        InspectorDrawWorld(&ui.inspector, camera);
                    EndMode2D();
                    renderAccum += TimerNow() - r0;
                    renderFrames++;
                } else {
                    DrawText("Rendering off  [R]", vpW / 2 - 90, vpH / 2 - 10, 20, GRAY);
                }
                DrawText(TextFormat("1-7 view  C currents  T turbo  R render  wheel zoom  right-drag pan  "
                                    "left click: %s [I/S]  zoom %.1fx",
                                    settings.tool == TOOL_SEED ? "SEED" : "inspect", camera.zoom),
                         8, vpH - 18, 10, (Color){ 150, 160, 170, 200 });
            EndScissorMode();

            UIDraw(sim, &settings, &ui, &perf);

            if (settings.paused)
                DrawText("PAUSED  [SPACE]", vpW / 2 - 70, 12, 20, (Color){ 255, 220, 80, 200 });
        EndDrawing();
    }

    RendererFree(&renderer);
    CloseWindow();
    SimDestroy(sim);
    return 0;
}
