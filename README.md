# Primordial Soup

A 2D simulation of how life could arise by accident from chemistry: a side view of a water column with light from the surface and hydrothermal vents on the floor. Matter is conserved exactly and energy enters only from light and vents. The plan, in steps: random chains (RNA-like) → replicators → membranes → protocells → cell mechanics → multicellularity. See [MECHANICS.md](MECHANICS.md) for what exists right now, [DESIGN.md](DESIGN.md) for the full model and [PROGRESS.md](PROGRESS.md) for status.

Throughput (how much we can simulate) is the top design priority. See [CLAUDE.md](CLAUDE.md). Terms are explained in [GLOSSARY.md](GLOSSARY.md).

## Prerequisites
- CMake 3.20+
- A C11 compiler: GCC (MinGW-w64), MSVC, or Clang
- Git (CMake fetches Raylib 5.5 and raygui 4.0 automatically)

No Visual Studio? Install GCC once, then open a **new** terminal so PATH updates:
```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT   # gcc + mingw32-make (MinGW-w64)
```

## Build
**Windows + GCC (recommended):**
```powershell
.\build.ps1            # Release -> build\Release\evo_sim.exe
.\build.ps1 -Debug     # Debug   -> build-debug\Debug\evo_sim.exe
.\build.ps1 -Clean     # wipe build folder, rebuild from scratch
.\build.ps1 -Run       # build + start;  -Bench: build + headless benchmark
```
The script picks the first 64-bit GCC ≥ 8 it finds (PATH, then MSYS2 `C:\msys64\{ucrt64,mingw64}`, WinLibs, `C:\mingw64`) and skips the old 32-bit MinGW.org (`C:\MinGW`, GCC 6), which can't build raylib. Force one with `.\build.ps1 -Gcc C:\path\to\gcc.exe`.

If PowerShell refuses to run scripts: `powershell -ExecutionPolicy Bypass -File build.ps1`.

**Manual / other platforms:**
```sh
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release   # Windows+GCC; on Linux/macOS omit -G
cmake --build build --parallel
```
With Visual Studio installed instead: `cmake -B build` then `cmake --build build --config Release`.
The exe always lands in `build/<Config>/`. `mingw32-make` / `make` (`run`, `bench`, `DEBUG=1`) wraps the same steps.

Options (first configure only; use `-Clean` to change): `-DEVO_OPENMP=OFF` (single-threaded), `-DEVO_NATIVE=ON` (`-march=native` on GCC/Clang). With the script: `.\build.ps1 -Clean -CMakeArgs '-DEVO_NATIVE=ON'`.

## Run
```sh
./build/Release/evo_sim.exe              # window
./build/Release/evo_sim.exe --seed 7     # different vent/light layout
./build/Release/evo_sim.exe --chains 4000000          # chain capacity (default 2M)
./build/Release/evo_sim.exe --set copy=8 --set tagLen=0   # override parameters
./build/Release/evo_sim.exe --preset presets/my-preset.txt # load a preset saved from the TOOLS tab
./build/Release/evo_sim.exe --help
```

## Benchmark (headless)
```sh
./build/Release/evo_sim.exe --bench                       # 600 warmup + 1000 measured ticks
./build/Release/evo_sim.exe --bench --threads 1
./build/Release/evo_sim.exe --bench --warmup 30000        # measure at equilibrium
./build/Release/evo_sim.exe --bench --warmup 72000 --report 6000 --set copy=8   # experiment
./build/Release/evo_sim.exe --bench --warmup 72000 --report 12000 --protocells 100   # protocell experiment
```
`--protocells N` seeds N vesicles, each with 10 copies of `--protoseq S` (default `ACDBBACDCCABDBDADB` = replicase + synthase + stabilizer); `--vesicles N` sets the vesicle capacity.
Prints the parameters, ms/tick per phase, the matter totals, chain statistics, the energy flow, and the matter-conservation check (exit code 3 if violated). `--report N` prints a progress line every N ticks (sim time, chains, avg length, exact/partial counts per ability, copies/s of replicases vs others), which is how tuning experiments are read. A second line shows vesicles: count, enclosed chains, vesicles with exact/partial replicase and synthase, divisions/s, and mean membrane permeability N/M/L (all, and of vesicles with a synthase).

`--set name=value` and `--preset FILE` work in both modes. Names: `light vents current rxLight rxVentM rxVentL rxDecayM rxDecayL diffN diffM diffL` (environment) `form grow break uvBreak fray stabilizer copy selfCopy mutation tagLen tagMiss synth jiggle sink` (chains) and `vesFormL vesForm vesLipid vesCapture vesUptake vesOsmotic vesLeakLen vesLeak vesPerm vesPermN vesPermSpread vesPermDrift vesPermCost vesDecay vesDivide vesBurst vesShield vesJiggle` (vesicles). The table is in `src/params.c`; `--bench` prints all current values on its first line.

## Controls
| Input | Action |
|---|---|
| SPACE | Pause / resume |
| 1–8 | View: mix, nutrient, monomer, lipid, environment (light / vents / current speed), chains (white = plain, red = replicase, yellow = synthase, blue = stabilizer, green = ligase), vesicles, heat (local temperature: blue cool → red hot) |
| C | Current arrows |
| Left click | Tool INSPECT (I): open the inspector for a tile; zoomed in ≥ 5×: select a chain. Tool SEED (S): inject the seed sequence (optionally wrapped in a new vesicle = protocell) |
| ESC | Close the inspector |
| T | Turbo (as many ticks as fit in a frame) |
| R | Toggle world rendering |
| Mouse wheel / right-drag | Zoom / pan |

The panel shows field totals, matter-conservation status, energy in/out and perf. Below, scrollable tabs with collapsible sections: **WORLD** (environment sliders, charts), **CHAINS** (chain stats per ability, sliders, charts), **VESICLES** (counts, contents, mean permeability, sliders, charts), **TOOLS** (click tool, seed sequence, presets, display options).

Zoom in to 1.5× or more to see vesicles as circles: fill = contents (red replicase, yellow synthase, violet pigment, green ligase, blue stabilizer, faint = empty), ring = membrane type (cyan tight, amber default, red leaky). Zoom in to 5× or more to see individual chains: size = length, red replicase, yellow synthase, violet pigment, green ligase, blue stabilizer, grey none, dim = one mismatch, white ring = exact motif. With membranes shown, chains inside a vesicle are round with a dark outline (they sit still inside their vesicle); free chains are faded hexagons.

## Architecture
| Module | Responsibility |
|---|---|
| `env.c` | Fields (N, M, L), light/vent/current maps, transport (diffusion + currents), reactions, stats |
| `chain.c` | Chains: motif registry, movement, parallel counting sort by tile, chemistry (formation, growth, breakage, copying, synthesis), commit |
| `vesicle.c` | Vesicles: heritable membrane permeability, movement, sort by tile, commit (division, formation), protocell seeding |
| `sim.c` | Tick pipeline, per-phase profiling, history |
| `params.c` | Parameter registry: UI sliders, `--set`, presets |
| `inspector.c` | Click inspector window, chain selection and following |
| `render.c` | Field view as a texture (one pixel per tile), chain glyphs when zoomed in, current arrows |
| `ui.c` | Panel: header, scrollable tabs, collapsible sections, sliders from the registry, charts, tools, presets |
| `bench.c` | Headless benchmark |
| `rng.h`, `timer.c` | Explicit-state RNG + counter-based hash, high-resolution timer |
