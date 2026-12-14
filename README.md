# Primordial Soup

A 2D simulation of how life could arise by accident from chemistry: a side view of a water column with light from the surface and hydrothermal vents on the floor. Matter is conserved exactly and energy enters only from light and vents. The plan, in steps: random chains (RNA-like) → replicators → membranes → protocells → cell mechanics → multicellularity. See [DESIGN.md](DESIGN.md) for the full model and [PROGRESS.md](PROGRESS.md) for status.

Throughput (how much we can simulate) is the top design priority. See [CLAUDE.md](CLAUDE.md). Terms are explained in [GLOSSARY.md](GLOSSARY.md).

## Prerequisites
- CMake 3.20+
- A C11 compiler (MSVC 2022, GCC/MinGW, or Clang)
- Git (CMake fetches Raylib 5.5 and raygui 4.0 automatically)

## Build
```sh
cmake -B build
cmake --build build --config Release
```
Options: `-DEVO_OPENMP=OFF` (single-threaded), `-DEVO_NATIVE=ON` (`-march=native` on GCC/Clang).

## Run
```sh
./build/Release/evo_sim.exe              # window
./build/Release/evo_sim.exe --seed 7     # different vent/light layout
./build/Release/evo_sim.exe --help
```

## Benchmark (headless)
```sh
./build/Release/evo_sim.exe --bench                       # 600 warmup + 1000 measured ticks
./build/Release/evo_sim.exe --bench --threads 1
./build/Release/evo_sim.exe --bench --warmup 30000        # measure at equilibrium
```
Prints ms/tick per phase, the matter totals, the energy flow, and the matter-conservation check (exit code 3 if violated).

## Controls
| Input | Action |
|---|---|
| SPACE | Pause / resume |
| 1–5 | View: mix, nutrient, monomer, lipid, environment (light / vents / current speed) |
| C | Current arrows |
| T | Turbo (as many ticks as fit in a frame) |
| R | Toggle world rendering |
| Mouse wheel / right-drag | Zoom / pan |

The panel shows field totals, matter-conservation status, energy in/out, perf, and live sliders for all environment parameters.

## Architecture
| Module | Responsibility |
|---|---|
| `env.c` | Fields (N, M, L), light/vent/current maps, transport (diffusion + currents), reactions, stats |
| `sim.c` | Tick pipeline, per-phase profiling, history |
| `render.c` | Field view as a texture (one pixel per cell), current arrows |
| `ui.c` | Panel: stats, sliders, charts |
| `bench.c` | Headless benchmark |
| `rng.h`, `timer.c` | Explicit-state RNG + counter-based hash, high-resolution timer |
