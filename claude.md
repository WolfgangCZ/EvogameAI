# Agent Rules for Evolution Simulation Project

## Purpose
This file sets project-specific agent behavior rules and workflow expectations while developing the Raylib C evolution/genetics simulation.

## #1 PRIORITY — Performance / entity count
The number of entities the simulation can run at interactive speed is the most important property of this project. Every change is judged first by its effect on simulation throughput. When a rule below conflicts with this section, this section wins (except correctness and memory safety).

1. **Measure, don't guess.** Every performance change must report before/after numbers from the benchmark mode (ms per sim tick at a fixed entity count, Release build, rendering off). No optimization claim without numbers.
2. **Simulation is independent of rendering.** The sim must run headless with a fixed timestep (`FIXED_DT`); rendering is optional, throttled, and never drives sim `dt`. Sim modules must not call Raylib drawing functions.
3. **Data-oriented layout.** Hot per-tick data (position, velocity, facing, energy, …) lives in tightly packed arrays (SoA or hot/cold split). Cold data (genome, NN topology, stats, visualization state) is kept separately and touched only when needed. Alive entities are kept compact (swap-remove / free lists), never scanned via `alive` flags.
4. **No O(n²) and no linear scans in per-tick paths.** Use spatial grids (cell-sorted, contiguous), free lists, and incremental counters. Any per-entity loop over all entities or all slots is a bug.
5. **Hot loops are branch- and transcendental-light.** No `atan2f`/`sinf`/`cosf`/`sqrtf`/`expf` per candidate in neighbor queries; use squared distances, dot products, precomputed direction vectors and lookup tables.
6. **Allocate up front.** No `malloc`/`free` per tick. Capacities are sized at startup (runtime-configurable, not hard compile-time caps of a few thousand).
7. **Parallel-ready.** Sense/think phases read shared state and write only per-entity outputs, so they can be split across threads. No hidden global state in these phases (including RNG — use explicit per-thread RNG state).
8. **Rendering scales too.** Cull to the camera view, use level-of-detail (dots when zoomed out, details like FOV cones only when zoomed in or selected), and batch draw calls.
9. **Release build is optimized.** Keep `-O3`/`/O2`, fast-math-safe code, and LTO enabled for Release; profile in Release only.
10. Prefer simple, measurable wins first; do not add complexity (threads, SIMD) until the profile shows the target is the bottleneck.

## Generic C-language rules
1. Prefer standard C code (C11 or later) and avoid non-portable compiler extensions.
2. Keep code modular with clear header/source separation (`*.h` / `*.c`).
3. Use `typedef struct` for data types and avoid global mutable state except where explicitly controlled.
4. Handle memory allocation carefully; avoid leaks and use defensively safe patterns with clear ownership.
5. Provide clear comment documentation for each public function and data struct.
6. Favor readability (consistent naming, indentation, minimal nesting) — but never at the cost of hot-path performance; document non-obvious optimizations with a short comment.
7. Use asserts and error-handling for invariants (e.g., bounds, null checks). Asserts in hot loops must compile out in Release (`NDEBUG`).
8. With Raylib, use `Vector2` idiomatically. Keep all drawing code in render/UI modules (`render.c`, `ui.c`, `nn_view.c`), never in simulation modules.
9. Keep clean folder structure

## Development workflow expectations
1. Work in incremental steps; deliver one key feature or module per iteration.
2. Indicate explicitly when you want me to run and test the game in my environment.
3. Include implementation notes and any known limitations for the current step.
4. For any failing build or run step, provide a concise bug summary and immediate fix plan.
5. Track progress in `PROGRESS.md` after each step

## Testing and verification
1. Keep `README` or plan updated with run instructions and expected behavior.
2. Log any manual test results after each step.

## Learning project
This is also a learning project for the user.
1. When you run commands or make non-trivial changes, explain what you did and why, in more detail than a plain status update: what the command does, what its flags mean, and what the output tells us.
2. Explain the reasoning behind design and optimization decisions (e.g. why SoA beats AoS here, why a counting-sort grid, what LTO does), briefly but concretely.
3. Maintain `GLOSSARY.md`: whenever the user asks what a term means (or you introduce a term they likely don't know), add an entry with a plain-language explanation tied to this codebase. Keep entries alphabetical.
4. Prefer letting the user run non-trivial commands (benchmarks, profiling, experiments) themselves: give the exact command, explain it, and say what output to expect. Run trivial or read-only commands, and builds needed to verify your own code, yourself.
5. Maintain `MECHANICS.md`: a reference of what currently exists (entities, fields, rules, abilities, tools, default parameters). Update it in the same commit whenever a mechanic, entity, ability, or default changes.
6. Git: the user is familiar with it. Run git commands (commit, branch, etc.) yourself as needed; no need to explain them.

## Communication
- You (assistant) must produce short, precise progress updates in markdown.
- Do not proceed to the next major feature until confirmation that the current step works.
- Keep answers short and technical
- Always suggest the next most valuable step.
