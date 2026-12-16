# Progress

## Milestone 1 — Window + World + Food ✅
- Dark green world with grid background
- Food pool (MAX_FOOD=600): 200 pre-seeded, 3 spawn/sec
- Sidebar: tick, food count
- SPACE to pause

## Milestone 2 — Creatures + Movement + Energy ✅
- 20 creatures spawn at random positions
- Seek nearest food within vision radius (100px), wander when none found
- Energy drain: metabolism (3/s) + movement cost; die at 0
- Body color: orange-red (starving) → cyan-blue (healthy), distinct from green food
- Sidebar: population count, total deaths

## Milestone 3 — Death + Reproduction ✅
- Asexual reproduction: energy > 80 triggers spawn of one offspring near parent
- Offspring inherit parent traits ±10% random variation (proto-mutation, no genome yet)
- Parent pays 50% energy cost; 8s cooldown before reproducing again
- Dead slots recycled so population can recover and grow
- Triangle FOV cone drawn per creature (faint cyan, 70° total, vision radius length)
- Sidebar: Born + Dead counters
## Milestone 4 — Genome + Neural Network ✅
- GENOME_SIZE=81 floats: 42 input→hidden weights, 6 hidden biases, 6 activation fn indices, 18 hidden→output weights, 3 output biases, 6 physical trait genes
- 8 activation functions per hidden node: linear, ReLU, sigmoid, tanh, sin, cos, abs, step
- NN inputs: food dist/angle (sin/cos), nearest creature dist/angle (sin), energy_norm, bias
- NN outputs: thrust (-1..1), turn (-1..1), reproduce trigger (0..1 sigmoid)
- All hardcoded steering removed — behavior emerges purely from genome
- Physical traits (size, speed, vision, metabolism, lifespan, mutation rate) genome-derived
- Asexual reproduction: self-crossover + mutation using genome's own mutation rate gene
- Death by energy starvation or old age (genome-driven lifespan 60–600s)
- **Redesigned to dynamic topology (simplified NEAT-style):** genome now stores traits as direct
  float fields and a connection list (NNConn conns[NN_CONN_MAX]) instead of a flat gene array.
  Creatures start with hiddenCount=0 (direct input→output connections, 40% sparsity) and gain
  hidden nodes via MutateAddHiddenNode (node-splitting). Up to NN_HIDDEN_MAX=8 hidden slots and
  NN_CONN_MAX=64 connections. Structural mutations (add connection, add node, change activation)
  fire at 25% of the weight mutation rate. nn_view.c updated for dynamic 2- or 3-column layout.

## Milestone 5 — Sexual Reproduction ⏭ (bonus, deferred)
## Milestone 6 — Carnivores + Predation 🔲
## Milestone 7 — Charts + UI Controls ✅
- UI_PANEL_WIDTH expanded to 300px; VIEWPORT_WIDTH adjusted automatically
- `SimSettings` struct (`include/settings.h` / `src/settings.c`): paused, speedMult(1..8), foodTarget(100..3000), mutRateMult(0.1..5.0)
- `History` ring buffer (`include/history.h` / `src/history.c`): 300 samples, recorded every 10 ticks
- `World.foodTarget` field — runtime food cap applied each update
- `SimulationUpdate` now takes `const SimSettings *settings` — applies foodTarget, mutRateMult, records history
- raygui PAUSE/RESUME button, Speed/Food/Mut sliders drawn in panel via `GuiButton`/`GuiSliderBar`
- Three 60px line charts (Population, Avg Speed, Avg Metabolism) stacked at bottom of panel
- Multi-step loop in `main.c`: runs `speedMult` sim steps per frame with proportional dt
- Known limit: chart Y-axis ranges are hardcoded (pop 0–500, speed 0–400, metabolism 0–10)

## Recent updates (post-milestone)
- **Genetic traits expanded:** `size` now scales `maxEnergy` and energy drain by `(size/6)²`; `visionAngle` added as FOV half-angle gene [0.1,π rad]; vision cost = `vision² × visionAngle × 0.000012` energy/s
- **FOV detection:** food/creature sensors now restricted to the creature's own FOV cone
- **Vision rendering:** full circular sector (`DrawCircleSector`) replaces flat triangle, subtle fill (α8) + outline (α30)
- **Population floor slider:** `minPopulation` (0–500, default 50) added to `SimSettings`; replaces hard-coded `MIN_POPULATION` constant; shown as **MinPop** slider in UI
- **Limits raised:** `MAX_CREATURES`=3000, `MAX_FOOD`=8000, `HISTORY_LEN`=2000, food slider 100–8000
- **Food graph:** fourth chart added (Food over time)
- **Stack overflow fix:** `Simulation` declared `static` in `main` to move ~3 MB struct off the stack
- **Resizable window:** `FLAG_WINDOW_RESIZABLE` enabled; viewport, scissor, camera pivot all use runtime `GetScreenWidth()`/`GetScreenHeight()`; default size raised to 1600×900
- **Larger world:** `WORLD_WIDTH`×`WORLD_HEIGHT` raised from 4000×3000 → **12000×9000**; vision range uncapped (naturally selected, min 10px)

## Performance optimization ✅
- **Spatial hash grid for food** (`World.foodGridHead/Next/Cell[GRID_CELL_COUNT]`): food sensing reduced from O(3000×8000)=24M ops → O(3000×~7)=21K ops per frame (~1000× faster)
- **Spatial hash grid for creatures** (static `s_crGridHead/Next` rebuilt each frame): neighbor sensing reduced from O(n²)=9M ops → O(n×density)=~3K ops per frame
- **Eating loop** also uses the food grid (3×3 cell query, eatRadius ~17px << 200px cell size)
- **Toroidal eating bug fixed**: eating now uses `TORUS_DELTA` for correct wrap-around distance
- **Cached `aliveCount`** on `Simulation` (incremented on birth, decremented on death detection); `SimulationAliveCount()` is now O(1) instead of O(n) — called ~5×/frame previously
- **Cached `foodCount`** on `World`; `WorldFoodCount()` is now O(1) instead of O(8000)
- **Squared-distance comparisons** in sensing loops: `sqrtf` called only once per creature (for the winner), not for every candidate
- **Death detection moved before eating/reproduction**: `aliveCount` is accurate during reproduction check
- **Speed slider raised to 20×** (was 8×)

## Recent tuning & polish
- **Vision cost raised to 0.00005/s** (was 0.000001 — 50× increase): large/wide FOV cones now impose meaningful evolutionary pressure; creatures are expected to converge on narrower or shorter vision under resource scarcity
- **CMake cache repaired**: stale `wvo2` paths in all `CMakeCache.txt` files patched; binary now outputs to `EvogameAI/build/Release/evo_sim.exe`
- **NN inspector layout redesigned** (`nn_view.c`): replaced hardcoded pixel offsets with a two-phase cursor-based layout — geometry computed first (`sepY`, `colLabelY`, `nodeAreaTop` derived from row count), then drawn once; panel height auto-sizes; adding/removing a row is now a single line
- **Energy cost row added to NN inspector**: shows `base`, `vis`, `move+`, and `max` drain/s computed from live genome values
- **INPUTS/OUTPUTS label overlap fixed**: column labels now anchored below the separator via `colLabelY`, not at a magic offset from `NODES_TOP`

## Performance rewrite (2026-12-14) ✅
User manual test: the game works (zoom, selection/inspector, T/R/V toggles).
Goal: maximize entity count (new #1 priority in CLAUDE.md).

**Architecture**
- Creatures stored as SoA hot arrays, compacted by swap-remove; genomes in a separate slot pool (`gslot`, `slotId`, `slotToIndex`)
- Capacities set at runtime (`--cap`, default 100k; `--food`, default 50k), heap-allocated once; no per-tick allocation
- Spatial grid rebuilt each tick by counting sort (contiguous per cell); 100 px cells
- Nearest-in-cone query: outward ring search with early exit, cell-box pruning, cone-edge half-plane cell culling, and no trig (dot/cross products)
- NN compiled at birth into a flat `Brain` (topological order, contiguous incoming connections) and evaluated in one pass
- Sense+think phase parallelized with OpenMP (`--threads N`); deterministic regardless of thread count
- Explicit-state RNG (`rng.h`) replaces global `GetRandomValue` in the sim
- Fixed timestep (`FIXED_DT`); speed = steps per frame (1–100) or Turbo (fills the frame budget)
- Rendering moved to `render.c`: view culling, LOD (dots / 8-segment circles / full detail), cones only at zoom ≥ 0.5 or for the selected creature; world rendering can be toggled off
- `--bench N` headless benchmark with per-phase timing; live perf numbers in the UI
- Release: `/O2 /fp:fast` (`-O3 -ffast-math`), LTO

**Bugs fixed**
- Sim dt was frame time (non-deterministic, unstable at high speed)
- Vision grid range missed one column/row across the left/top wrap (int truncation of negative values)
- NN split mutation could create a connection evaluated in the wrong order (signal silently 0). Hidden nodes now have topological ranks
- Inspector selection followed the array slot and jumped to newborns. Now tracked by slot + id
- Offspring were clamped at world edges instead of wrapped; child energy wasn't capped to its own max
- ESC both deselected and closed the window
- Removed stale root `config.h`, the unused `GenomeEncode/Decode` declarations, and the `creature.c/h` module

**Measurements (dev machine, Release, 20 HW threads, 8000 food)**
| Version | Creatures | Threads | ms/tick |
|---|---|---|---|
| old (AoS) | ~2660 (cap 3000) | 1 | 1.76 |
| new | 3000 | 1 | 1.28 |
| new | 3000 | 20 | 0.44 |
| new, 50k food | 50000 | 1 | 23.2 |

**User benchmark run (2026-12-14), `--bench 50000 --food 50000`, 1000 ticks**
| Threads | total | grid | sense | physics | eat | life |
|---|---|---|---|---|---|---|
| 1  | 25.74 ms | 0.54 | 22.23 | 1.18 | 1.70 | 0.09 |
| 20 | 5.21 ms  | 0.55 | 1.73  | 1.17 | 1.67 | 0.09 |

Sensing scales 12.8× on 20 threads. The phases that still run on one thread (grid, physics, eat) are now 65% of the tick, so they are the next bottleneck (Amdahl's law).

Grid cell-size experiment at 50k creatures (single thread): sensing takes 19.8 ms with 100 px cells vs 33.5 ms with 200 px.

Grid query verified against brute force: 200k random queries (wrap edges, cones up to 360°, radius up to 1000, self-exclusion), 0 mismatches.

**Known limitations**
- Vision is now capped at 1000 px (was uncapped) to bound query cost
- Single-threaded sensing (~400 ns/creature at 50k) is the dominant cost; next candidates are profiling cache misses in `Brain`, fast tanh/sigmoid approximations, and per-cell SoA locality
- Render cost not yet measured at high counts (needs a user run)
- Debug build not exercised this step

---

# Primordial Soup rewrite (2026-12-14)
Creature/NN simulation replaced (last version: commit `b2dbd8f`). Design: [DESIGN.md](DESIGN.md), decisions D1–D6.

## Step 1 — Environment ✅
User manual test (2026-12-14): window runs, views and currents work.
- Side-view water column, 512×256 field grid (131k tiles): wraps horizontally, walls at surface and floor
- Integer fields N (nutrient), M (monomer), L (lipid); 256 units of N per tile at start (33.5M total)
- Static maps: light (exponential with depth × horizontal variation), 4 floor vents (Gaussian), currents from a stream function (rising vent plumes + background circulation, divergence-free by construction, no flow through walls)
- Transport: diffusion + upwind currents, two passes per field, integer amounts with stochastic rounding; **conserves matter exactly**
- Reaction registry (`EnvReaction` table): light N→M, vent N→M, vent N→L, decay M→N, L→N; energy in/out tracked
- Counter-based hash RNG (`Hash32(tile, tick, salt)`): parallel and deterministic
- Render: field texture (5 view modes), vent markers, current arrows, wrap shown left/right
- UI: totals, conservation status, energy flow, perf, sliders for every parameter, charts
- `--bench`: per-phase timing + conservation check

**Verification (dev machine, 20 threads, Release)**
- 0.70 ms/tick (transport 0.54, react 0.15) → ~1,400 ticks/s for 131k tiles
- Matter conservation: worst error 0 over 32,000 ticks
- Equilibrium: after ~530 s of sim time, energy in 133.7k/s ≈ out 132.2k/s; N 79%, M 19%, L 1.2%

**Known limitations**
- Currents and maps are static; changing the light depth or vent layout needs a restart (`--seed`)
- Transport is ~78% of the tick. Possible optimizations later: transport only every 2nd tick for slow fields, or fusing fields into one pass

## Step 2 — Chains ⏳ awaiting user test
- `chain.c`: SoA chains (position, 64-bit sequence of up to 32 letters A–D, length, cached ability bits), capacity `--chains N` (default 2M)
- Motif registry: Replicase `ACDBBAC` (7), Synthase `DCCABD` (6), Stabilizer `BDADB` (5); exact match = full strength, one mismatch = half (D5); scanned once per sequence change with bit ops
- Per tick: move (current + jiggle + sink) → counting sort by tile → per-tile react (parallel by rows, no races) → commit in tile order (deterministic)
- React: spontaneous dimers (∝ M²), elongation (∝ M), breakage (∝ bonds, more in light, less with stabilizer), synthase M→L, replicase copies a random chain in its tile (prob ∝ 1/length; self-copy ×0.1 (D3)), per-letter mutation
- Births are limited by a per-row budget so capacity is never exceeded; blocked births keep matter in the field
- Matter check now covers fields + chain letters
- UI: WORLD / CHAINS tabs, chain stats per ability, log-scale sliders, charts (chains, replicase count, copies of replicases vs others); view 6 = chain density colored by ability

**Verification (Release, 20 threads)**
| Run | Sim time | Chains | Avg len | Replicase exact / ~1 | ms/tick |
|---|---|---|---|---|---|
| break 0.005, copy 2 | 5 min | 105k | 3.5 | 1 / 12 | 1.34 |
| break 0.005, copy 2 | 30 min | 1.52M | 3.0 | 1 / 52 | ~7.8 |
| break 0.002, copy 5 (new defaults) | 30 min | 2.0M (cap) | 3.7 | 18 / 402 | ~12 |
Matter conservation OK in all runs (worst error 0).

**Findings / known limitations**
- With the first rates, replicases break about as fast as they copy, so no takeoff. The new defaults (slower breakage, faster copying) let replicase chains grow 1 → 18 exact / 402 partial, but no explosive replicator lineage within 30 min yet
- **Junk accumulation:** short chains (2–4 letters) live long and pile up to the 2M cap, locking ~22% of matter. Formation vs breakdown needs tuning (lower formation rate, faster decay of short chains)
- `ch.sort` is serial: dominant chain cost at millions of chains (~5 ms at 2M). Parallel counting sort is the next optimization
- ~~Bench can't set chain parameters~~ → fixed in 2a

### Step 2a — tuning + perf follow-up ⏳ awaiting user test
- **Parallel chain sort** (per-thread histograms, parallel prefix, parallel scatter; stable → bit-identical results for 1 vs 20 threads). At 934k chains, 20 threads: ch.sort **3.04 → 0.87 ms**, tick 4.56 → 2.52 ms. First version was no faster: the prefix step thrashed one cache set (histograms exactly 512 KB apart); streaming each histogram sequentially fixed it (prefix 2.9 → 0.26 ms)
- `--set name=value` (bench and window) via a named-parameter table in `sim.c`; `--report N` prints a progress line (copies/s averaged over the interval); Makefile `bench` takes `ARGS=`
- **Template recognition (tag)**: replicase copies at full rate only templates whose first 3 letters equal its own, others ×0.05
- **Size-dependent jiggle**: Brownian step ∝ √(2/len)
- `grow` default 3e-4 → 1.5e-4

**Experiments (20 sim-min each, 6 threads, peak / final exact replicases)**
| Run | Peak rep | Final rep (exact/~1) | Copies/s rep vs other at end | Chains at 20 min |
|---|---|---|---|---|
| A: tag on, grow 3e-4 | 619 | 100 / 1026 | — | 2M (cap at ~1100 s) |
| B: tag off, grow 3e-4 | 30 | 22 / 386 | — | 2M |
| C: tag on, form ¼ | 672 | 241 / 1322 | — | 2M |
| **D: tag on, grow 1.5e-4 (new default)** | 218 | 218 / 1419 | 24 vs 457 | 1.08M |
| E: tag on, grow 1e-4 | 11 | 9 / 719 | 9 vs 267 | 394k |
| F: E + tagMiss 0.02 | 7 | 1 / 231 | 1 vs 92 | 374k |
Matter conservation OK in all runs.

**Findings**
- Tag recognition is what makes replicators ignite (B vs A: ~30× more). Ignition is followed by a **parasite bust** (copies of non-replicase templates dominate 20:1), the classic open-soup result that compartments (step 3) should fix
- D sustains 100–220 exact replicases with continuous copying instead of a boom-and-crash
- ~~Open: chain count grows without equilibrium~~ → fixed by end fraying (2a.2)

### Step 2a.2 — End fraying ⏳ awaiting user test
- Each chain end loses a letter at `fray`/s back to N (stabilizer protects); constant loss vs growth ∝ M, so chains persist only in monomer-rich zones
| fray | Background junk | 20 min chains | 40 min chains | Exact replicases (40 min) |
|---|---|---|---|---|
| 0.002 | grows | 491k | — | 185 |
| 0.004 | ~90k plateau, then growth by copying | 272k | 418k (still rising) | 231–488 |
| **0.008 (default)** | ~34k plateau | 99k | **~165k, flat since 1400 s** | cycling 200–730 |
- With 0.008 the system reaches a **steady state**: replicators repeatedly boom and get crashed by parasites, copying never stops (~45 rep / ~700 other copies/s). Matter conservation OK
## Step 2b — GUI (extend raygui, pure C) ⏳ awaiting user test
- **Parameter registry** (`params.c`): one table (name, label, group, range, log/int) drives the UI sliders, `--set`, and presets. New parameter = struct field + one row
- **Panel**: fixed header (stats, perf, controls), scrollable tab content (mouse wheel, scrollbar), collapsible sections; tabs WORLD / CHAINS / TOOLS
- **Charts**: chains, average length, motif counts per ability, exact replicases, copies rep vs other (plus the world charts)
- **Zoom-in glyphs** (zoom ≥ 5×): each chain drawn as a hexagon, size = length, colour = ability (dim = one mismatch), white ring = exact motif; field darkened, tile grid at ≥ 8×; only visible tiles, max 80k glyphs/frame
- **Inspector** (left click, tool INSPECT / key I): floating draggable window with the tile's N/M/L, light, vent, current, scrollable chain list with motif letters coloured; click a glyph or a row to select a chain; it is followed while the sim runs (by identical sequence nearby) and marked in the world; "LOST" when it breaks, frays, grows or mutates. ESC closes
- **Seed tool** (TOOLS tab / key S): type a sequence (default `ACDBBACBDADB` = replicase + stabilizer), set copies, click in the world; letters are paid from the tile's M then N, so matter stays conserved
- **Presets**: save/load `presets/<name>.txt` (name=value lines), list of saved presets, Defaults button; `--preset FILE` on the command line
- Text fields block keyboard shortcuts while editing

**Verification:** builds without warnings in project sources; `--preset` round trip and error path checked; window starts. Interaction to be tested by the user.

## Step 3 — Vesicles ⏳ mechanics done, tuning open, awaiting user test
- `vesicle.c/.h`: SoA vesicles (x, y, r, lipid, internal M, id, generation, contents count); parallel move, tile-sorted, row-ordered commit; ids stable across divisions
- Chains get a `ves` index; enclosed chains sort under key FIELD_TILES + vesicle, so each vesicle's chains are contiguous and processed by the row that owns the vesicle's tile (race-free, deterministic)
- Rules: formation from tile L, capture, M permeability, osmotic lipid uptake, synthase → membrane, decay, division (random split of chains), burst, short-chain leak
- Seed tool can wrap seeded chains in a new vesicle; `--vesicles N`, `--protocells N`, `--protoseq S` in bench
- UI: VESICLES tab (stats, sliders, charts), view 7, vesicle circles at zoom ≥ 1.5, inspector lists vesicles and their chains
- Determinism: 1 vs 20 threads bit-identical; matter conservation OK in every run

**Perf** (Release, 6 threads, ~250k chains + ~6k vesicles): 4.7 ms/tick, of which ves.move 0.26, ves.commit 0.09 ms.

**Tuning experiments** (100 protocells of `ACDBBACDCCABDBDADB`, 20 min sim):

| Run | Change | Result |
|---|---|---|
| A | spontaneous only | ~14k almost empty vesicles, 26 div/s from environmental lipid |
| B | protocells, no osmotic | 2,595 with replicase at 100 s → extinct by 600 s |
| C | osmotic K=5 | 2,101 → extinct ~800 s; empty vesicles settle ~5.8k, ~1 div/s |
| D–H | + less synth / divide 3 / lower uptake / lower mutation | all extinct by 600–800 s; "other" copies 10–30× replicase copies inside |
| I | + leak ≤4 letters 0.5/s (default) | extinct ~1100 s |
| J | leak ≤6 letters 2/s | **~700–900 vesicles keep replicases at 1100 s**, but synthase genes are lost; released replicases push free chains to ~1M |
| K | leak ≤8 letters 1/s, uptake 0.005 | extinct ~1100 s |

### Step 3b — heritable permeability + protective interior
- Each vesicle has its own permeabilities pN, pM, pL (internal N pool added): random at formation (`vesPermSpread`), copied with drift to daughters (`vesPermDrift`); leaky membranes decay faster (`vesPermCost`) and leak longer chains. Ring colour, inspector, VESICLES chart, bench line
- `vesShield`: breakage inside vesicles × 0.1 (protective interior, Adamala & Szostak 2013)
- Perf (6 threads, 30k chains, 4.5k vesicles): 2.53 → 2.45 ms/tick (no measurable cost). Determinism 1 vs 20 threads bit-identical; conservation OK

| Run | Change | Result at 1200 s |
|---|---|---|
| L / M / N | heritable perm; + low uptake; + cost 2 & leak 6 | extinct (permeability drifts to ~0.83 with cost 2) |
| P / R | break ÷4 everywhere | ~1.5k vesicles with replicase + synthase, but 1.5M free chains, 9–12 ms/tick |
| Q | copy ×4 | extinct (parasites gain too) |
| S | shield 0.25 | 2,020 with replicase, 1,238 with synthase (declining) |
| **T** | **shield 0.1 (default)** | **81k vesicles, 6.5k with exact replicase, 6.2k with exact synthase, 313 div/s; 0.93M free chains** |
| U | shield 0.25 + cost 2 | 2,667 / 1,670 |

**Diagnosis:** the limiting factor was genome breakage (18 letters break ~0.05/s, faster than they were copied), not membranes. With a protective interior protocells persist.
**Known limitations:** synthase-carrying vesicles still decline slowly over 20 min (23k → 6k); free soup grows to ~1M chains from released replicases (perf: ~8 ms/tick at that size). Membrane permeability shows only weak selection so far.

### Step 3c — Ligase (repair ability)
- Fourth ability `CBADAC`: a break in a group (tile or vesicle) is sealed with chance sL/(sL+1), L = ligases in the group; counted lazily at the group's first break

| Run | Genome | Shield | At 1200 s: vesicles with exact rep / syn / lig |
|---|---|---|---|
| V | rep+syn+stab+lig (24) | 1 (none) | 95 / 6 / 0 (extinct trend) |
| W | rep+syn+stab+lig (24) | 0.3 | 3,591 / 3,950 / 563 |
| X | rep+syn+stab (18) | 0.3 | 2,782 / 1,265 / – |

Ligase helps (synthase protocells 3× the control) but is itself lost: its benefit goes to the whole group (a public good), so mutants without it free-ride.

### Step 3d — Environmental cycles ✅ user-tested (night contrast raised, flicker fixed)
- Global factors once per tick: day/night (light, UV), vent pulses, temperature (breakage/decay × heat, copying × (2 − heat)), wet/dry (polymerization, growth, vesicle formation); each 1 + amp·sin, mean ≈ 1
- Panel header DAY/NIGHT line, WORLD › Cycles section (sliders, chart), field views darken at night
- Determinism 1 vs 20 threads bit-identical; conservation OK
- Spontaneous soup, 20 min (no seeding): cycles **on** → 318 vesicles with exact replicase emerged by themselves at 1200 s (18k enclosed chains); cycles **off** → none (single seed, to be confirmed)
- 100 protocells, 20 min: cycles on vs off are similar (at 1000 s vesicles with exact replicase 7.3k vs 6.1k, synthase 8.0k vs 9.7k; free chains at 1200 s 0.73M vs 0.89M). Cycles do not harm protocells

### Step 3e — Complementary copying + duplexes
- Copies are complementary strands (A↔B, C↔D, not reversed); tag recognition accepts own tag or its complement; copy and template stay paired (inactive, not copyable) until heat/vents separate them: `melt` 0.05 × heat^6 × (1 + 4·vent). `complement` 0 restores direct copies
- 1 byte per chain (`dup`); glyphs dark with a bar, `=` in inspector, "minus strand of" line; CHAINS tab paired % + chart; bench `paired`/`melt/s`
- Determinism 1 vs 20 threads bit-identical; conservation OK

| 20 min | complement on | complement off |
|---|---|---|
| 100 protocells: vesicles with exact replicase at 1000 / 1200 s | 2,061 / 333 (oscillates with the heat cycle) | 7,255 / ~6k |
| 100 protocells: copies/s replicase vs other at 1000 s | 85 vs 195 | 578 vs 2,467 |
| 100 protocells: free chains at 1200 s, ms/tick | 72k, 4.1 ms | 734k, 8.8 ms |
| no seeding: replicators emerge by 1200 s | no | yes (318 vesicles with replicase) |

Complementary copying makes replication two-step and slower, strongly couples it to the temperature cycle, cuts the parasite share and the free-chain explosion (2× faster sim), but spontaneous emergence did not happen within 20 min.

### Step 3f — Local temperature
- Static plume map (warm water rising above vents) → heat(tile) = cycle × (coolBase 0.8 + ventHeat 1.5 × plume + sunHeat 0.3 × light × day); drives melting (heat^6 via a per-tick LUT, no powf per tile), copying × (2 − heat), breakage and decay. Replaces `meltVent`. View 8 HEAT, heat in inspector
- Perf: 2.55 ms/tick spontaneous (6 threads), unchanged. Determinism 1 vs 20 bit-identical; conservation OK

| 20 min, no seeding | complement on | complement off |
|---|---|---|
| seed 1: exact replicases at 1200 s | 0 | 351 (copies/s rep 36) |
| seed 2 | 0 | 65 (ignited ~1000 s) |

100 protocells, complement on: similar to 3e (oscillating with the global heat cycle; 206 vesicles with exact replicase at 1200 s).
**Finding:** local heat alone does not let complementary replicators ignite: open water is cool (heat 0.8 → duplexes last ~1–3 min) and a lone replicase needs two copy rounds while it breaks within ~1 min.

## Build without Visual Studio (2026-12-14) ✅
- `build.ps1`: GCC/MinGW-w64 build (Ninja if present, else MinGW Makefiles); `-Debug`, `-Clean`, `-Run`, `-Bench`, `-CMakeArgs`.
- CMake: single-config generators default to Release; exe always in `build/<Config>/`; MinGW links `-static` (no libgomp DLL needed).
- Makefile: MinGW generator on Windows, Debug in `build-debug/`.
- Verified: GCC 16.2 (WinLibs, via winget) + Ninja, Release build OK, no warnings in project sources, exe imports only system DLLs, `--bench --warmup 50`: 2.97 ms/tick, 16 threads, matter conservation OK.
- User test: `build.ps1 -Run` with latest code (incl. local temperature) works; short bench 2.56 ms/tick, conservation OK.
- Equilibrium bench (GCC, 16 threads, `--warmup 30000`, sim 517 s, 35k chains, 3.1k vesicles): 3.33 ms/tick; transport 1.56 (47%), ch.sort 0.36, react 0.35, ch.react 0.35. Not comparable to earlier MSVC numbers (other machine, 6 threads).

**2-hour run** (complement on, no seeding, 432k ticks): no exact replicase ever appeared (partials 0–5). With complement off replicators ignite by ~1000 s. Decision (user): `complement` **off by default**; the mechanism stays available (`--set complement=1`). Next: thermophoresis (thermal traps).

### Step 3g — Thermophoresis
- Free chains drift down the local temperature gradient: `thermo` × length × ∇heat (static plume/light gradients precomputed; per tick only global factors). Cost: ch.move 0.062 → 0.089 ms (6 threads)
- Complement on, no seeding, 20 min: thermo 0.3 / 1 / 3 → no exact replicase in any; densest tiles 9–11 chains near the surface (chains live in the lit band, avg length 3; open water has no pores to trap them)
- Diagnosis: the first complementary replicase cannot arise (near-miss replicases only make inert minus strands). Candidate: non-enzymatic template copying

### Step 3h — Complementary copying removed ✅
- User decision: too many mechanics for no gain (never ignited on its own, thermophoresis didn't help). Removed: `complement`/`melt`/`meltExp`, per-chain `dup` byte, duplex stats/chart/glyphs, inspector minus-strand line
- Kept: local temperature (breakage/decay × heat, copying × (2 − heat), HEAT view)
- Thermophoresis (3g) removed too: added only for complementary copying, no effect
- 1 vs 20 threads bit-identical, conservation OK

## Perf: fused transport (user suggestion) ✅
- All three fields in one pass (2 parallel regions/tick instead of 6), current weights computed once per tile, split of T via one reciprocal instead of 4 × 64-bit divisions (exact fix-up keeps the sum = T), outflows stored interleaved (16 B per tile per field), `schedule(dynamic, 4)`
- GCC 15, spontaneous run, `--warmup 30000 --ticks 2000`:

| threads | transport before → after | total before → after |
|---|---|---|
| 6 | 1.206 → 0.78 ms | 2.28 → 1.85 ms (−19%) |
| 16 | 0.758 → 0.40 ms | 1.67 → 1.27 ms (−24%) |

- `dynamic, 4` vs `static`: equal at 6 threads, ~5% better at 16 (kept for hybrid CPUs)
- Conservation OK, fields never negative, 1 vs 20 threads bit-identical. Runs are not bit-identical to before (leftover units fall differently); physics unchanged

## Perf: sort threshold scales with threads (user finding) ✅
- Fixed `PARALLEL_SORT_MIN 65536` made 16–20-thread machines use the parallel counting sort at ~76k chains; its fixed cost is threads × keys of histogram traffic (~0.75 ms at 20 threads, 134k keys) regardless of chain count
- New rule: parallel only if chains × 12 > keys × threads (≈224k at 20 threads, 179k at 16, 67k at 6)
- GCC 15, 20 threads, ch.sort serial / parallel: 45k 0.24/0.74, 86k 0.46/0.85, 156k 0.95/1.18, 275k 1.22/0.78, 1.4M 5.85/2.14 ms
- Using fewer sort threads (2–12) didn't help: sort barely faster and other phases slowed (idle OpenMP threads go to sleep and must be woken)
- 86k chains: total 2.72 → 2.28 ms/tick (−16%); 1 vs 20 threads bit-identical

## Planned mechanisms (order agreed)
1. ✅ **Environmental cycles**: day/night, temperature, wet/dry phases modulating rates
2. ❌ **Complementary copying**: tried (3e–3g), removed in 3h
3. **Recombination**: template switching during copying (hybrid copies, gene linking)
4. **Vesicle fusion + lipid competition**: merging contents (horizontal transfer), better membranes steal lipid
5. **Mineral surfaces**: clay catalysis map (polymerization, vesicle formation)
6. **Lineage tracking**: parent ids, family tree, gene origin times
7. (long term) **Peptides / translation**

## Step 4 — Energy capture 🚧
### Step 4a — Pigment ability + 16-bit ability field
- Ability cache widened uint8 → uint16 (`AbilBits`): room for 8 abilities (2 bits each). No measurable cost (86k chains, 20 threads: total 2.12 ms/tick)
- 5th ability **Pigment** `BDCADC`: N → M in its group (tile or vesicle interior), chance `pigment` 2/s × light × day. Violet in views, charts, inspector; bench `pig` and `pigment/s`
- 1 vs 20 threads bit-identical, conservation OK
- 100 protocells, 600 s (vesicles / with exact pigment):

| genome | vesicles 100 s | 200 s | 600 s | pig vesicles 600 s |
|---|---|---|---|---|
| rep+syn+stab+pig | 30.5k | 66.7k | 127k | 3.3k |
| same, `pigment=0` | 24.5k | 52.0k | 119k | 2.4k |
| rep+syn+stab (shorter) | 35.6k | 66.7k | 142k | – |

- **Finding:** pigment helps (+25% early, +7% at 600 s vs the same genome without it) but the gene is still slowly lost: M is not scarce (vents + light make plenty) and captured M leaks out through the membrane (pM stays ~1). The 6 extra letters cost more (slower copying) than the energy gains

- **Scarce M** (`rxLight=0.01`, `rxVentM=0.1`, 5× less abiotic N→M), 100 protocells, 600 s:

| run | vesicles | divisions/s | vesicles with exact pigment |
|---|---|---|---|
| no pigment (rep+syn+stab) | 16.5k | 54 | – |
| pigment gene, `pigment=0` | 11.8k | 34 | 112 |
| pigment gene, `pigment` 2 | 16.1k | 51 | 1118 → 327 |
| same + tight M membrane (`vesPerm` 0.05) | 6.6k | 7.5 | 469 → 71 (no pigment: 5.8k vesicles) |
| pigment gene, `pigment` 10 | **90.6k** | 291 | 11.3k → 5.5k |

- Decision (user): `pigment` default 2 → **10**; scarce world as preset `presets/scarce.txt` (world defaults unchanged)
- Finding: leaking is not the main problem (tight membranes starve everyone, M import stays the main source). At 2/s a pigment makes ~0.5 M/s averaged over the day vs 24 M per genome copy: too weak. At 10/s pigment protocells grow 5.5× larger than non-pigment ones in scarce water, and the gene is kept much better (the replicase gene is now the one being lost fastest)

### Visual: enclosed chains distinct ✅ (confirmed by user; build.ps1 now skips old 32-bit MinGW.org GCC 6)
- Vesicle fill drawn under glyphs, ring over; enclosed chains round with dark outline, free chains faded hexagons (membranes on)
- Enclosed chains no longer jiggle (fixed offset in their vesicle; chemistry is per vesicle so nothing changes physically): ch.move 0.095 → 0.080 ms (86k chains, 62k enclosed, 20 threads). 1 vs 20 threads bit-identical
- Fix 🧪: enclosed glyphs stuck out of small vesicles (24-letter glyph r 0.58 tiles ≈ fresh vesicle r 0.59). Render now caps the glyph at half the inner radius and pulls its offset in so it stays inside the ring (display only, sim unchanged)
### 4b. Gene linkage (`linkLen`) 🧪
- Inside vesicles copy chance = `copy` ÷ max(template length, `linkLen`) (default 24 = seeded genome); free chains unchanged. Fragments of a genome no longer copy faster than the genome. `linkLen` 0 = old rule
- Experiment: 100 protocells `ACDBBACDCCABDBDADBBDCADC`, 600 s, 20 threads, values at t = 600 s

| world | linkLen | vesicles | with rep (exact) | with syn | with pig | mean chain len |
|---|---|---|---|---|---|---|
| normal | 0 | 199.8k (cap) | 13.4k | 33.4k | 9.4k | 5.44 |
| normal | 24 | 199.8k (cap) | 12.2k | 38.9k | 11.0k | 5.80 |
| scarce | 0 | 90.6k | 3.9k | 14.7k | 5.5k | 5.74 |
| scarce | 24 | 103.5k | 4.2k | 16.8k | 6.7k | 7.22 |

- Modest gain (scarce +14 % vesicles, more syn/pig, longer chains); replicase still rare (~4 % of vesicles). Copies by replicases ~60–90/s vs ~300 divisions/s: genomes are diluted by division faster than they are copied, which linkage does not address
- 1 vs 20 threads bit-identical, conservation OK; ch.react 0.129 ms (50 protocells, 3000 warmup), no measurable cost (one fmaxf)

### Vesicle collision 🧪
- Soft collision between vesicles (`vesPush` 20/s: 1/3 of each overlap removed per tick, shared by area). New phase `ves.collide` after `VesSort`: gather pass reads old positions, apply pass writes a and b, so 1 vs 20 threads stay bit-identical. Enclosed chains follow through dx/dy. No chain collision (molecules; jiggle already models it)
- Found while measuring: when the vesicle capacity is full, divisions are dropped and vesicles grew without limit (r up to 7.6 tiles); the biggest radius sets everyone's search range (candidates/vesicle 34 → 750, collide 19.6 ms). Fix: no growth past division size while division is blocked, excess lipid back to tile L (conserved)
- Each tile row is scanned as one contiguous range of the sorted array instead of tile by tile: collide 2.24 → 1.62 ms
- Benchmark: 100 protocells `ACDBBACDCCABDBDADBBDCADC`, 300 s warmup + 10 s, 20 threads:

| | vesicles | chains | enclosed | exact rep / syn / pig vesicles | total ms/tick | ves.collide |
|---|---|---|---|---|---|---|
| `vesPush` 0 (no collision) | 155k | 238k | 117k | 2.1k / 10.9k / 4.7k | 5.21 | – |
| `vesPush` 20 | 200k (cap) | 535k | 370k | 5.1k / 25.3k / 11.8k | 10.22 | 1.62 |

- Finding: collision ~2.4× the protocells with each gene. Vesicles can no longer stack in one tile, so they spread out and each gets its own tile's L and M. The world fills up: 200k vesicles × π·0.6² ≈ 220k tiles of area > 131k tiles, ~11 overlaps per vesicle (jammed); space is now a limited resource. The rest of the tick costs more because there is more life (chains 2.2×)
- 1 vs 20 threads bit-identical, conservation OK

### Membrane exchange scales with size (user idea) 🧪
- size = membrane ÷ `vesLipid`; multiplies L uptake and M/N exchange. Before, intake was the same at any size while upkeep (decay) grew with the membrane, so big vesicles were at a disadvantage
- 100 protocells, same genome, 20 threads (one run each):

| world, time | size scaling | vesicles | exact rep / syn / pig vesicles |
|---|---|---|---|
| normal, 310 s | off | 200k (cap) | 5.1k / 25.3k / 11.8k |
| normal, 310 s | on | 200k (cap) | 5.4k / 25.4k / 12.4k |
| scarce, 300 s | off | 200k (cap) | 3.4k / 19.8k / 6.5k |
| scarce, 300 s | on | 191k | 3.7k / 24.7k / 7.0k |

- Small effect: more gene-rich vesicles (synthase +25 % in scarce water), slightly fewer vesicles. Vesicles only range from 12 to 48 lipid (size 0.5–2), so there is little room for size to matter
- No measurable cost (total 4.67 vs 4.68 ms/tick). 1 vs 20 threads bit-identical, conservation OK

## Step 5 — Multicellularity 🔲
