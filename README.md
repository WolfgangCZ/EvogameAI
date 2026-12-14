# Evolution Simulation

A 2D evolution/genetics simulation built with Raylib in C. Creatures carry a genome (physical traits and an evolving neural network), sense food and each other inside a vision cone, eat, reproduce with mutation, and die. Throughput (how many creatures can be simulated) is the top design priority. See [CLAUDE.md](CLAUDE.md).

## Prerequisites
- CMake 3.20+
- A C11 compiler (MSVC 2022, GCC/MinGW, or Clang)
- Git (CMake fetches Raylib 5.5 and raygui 4.0 automatically)

## Build
```sh
cmake -B build                       # configure (first time only)
cmake --build build --config Release # build
```
Or `make` (a thin wrapper around the same commands).

CMake options: `-DEVO_OPENMP=OFF` builds single-threaded; `-DEVO_NATIVE=ON` adds `-march=native` on GCC/Clang.

## Run
```sh
./build/Release/evo_sim.exe                  # window, default capacity 100k creatures
./build/Release/evo_sim.exe --cap 200000 --food 100000
./build/Release/evo_sim.exe --help
```

## Benchmark (headless)
```sh
./build/Release/evo_sim.exe --bench 50000             # hold 50k creatures, 1000 ticks
./build/Release/evo_sim.exe --bench 50000 --threads 1 # single-threaded
make bench N=50000
```
Prints average ms per tick, ticks/s and ns per creature, with a breakdown per phase (food, grid, sense, physics, eat, life). Always benchmark Release builds.

## Controls
| Input | Action |
|---|---|
| SPACE | Pause / resume |
| T | Turbo: simulate as many ticks as fit in each frame |
| R | Toggle world rendering (off = max sim speed) |
| V | Toggle vision cones (drawn only at zoom ≥ 0.5) |
| Mouse wheel | Zoom at cursor |
| Right drag | Pan |
| Left click | Select creature (NN inspector) |
| ESC | Deselect (close the window to quit) |

The UI panel shows live sim cost (ms/tick, ticks/s, per phase) and render cost.

## Architecture
| Module | Responsibility |
|---|---|
| `simulation.c` | Creature storage as SoA, tick phases, births and deaths (swap-remove) |
| `grid.c` | Counting-sort spatial grid with a nearest-in-cone ring search |
| `world.c` | Food storage, spawning, compaction |
| `genome.c` / `brain.c` | Mutation; network compiled into a flat evaluation form |
| `render.c` / `ui.c` / `nn_view.c` | All drawing (culling, LOD) |
| `bench.c` | Headless benchmark |
| `rng.h`, `timer.c` | Explicit-state RNG, high-resolution timer |

The simulation always advances by a fixed `FIXED_DT` (1/60 s). Speed is set as steps per frame or with turbo, never by frame time.
