# Primordial Soup — Design

## Goal
Simulate, in a simplified but recognizable way, how life could arise **by accident** from chemistry: information-carrying chains, membranes, and self-replication with mutation come together without being designed to. Later, protocells should be able to evolve into **multicellular** structures.

**Core principle:** nothing is programmed to be "alive". There is no fitness function and no organism type. There are only local physical/chemical rules; any lineage that persists does so because its contents happen to make it persist.

**Performance is priority #1** (see CLAUDE.md). Every mechanic is chosen so it scales to millions of molecules.

---

## Decisions (2026-12-14)
| # | Decision |
|---|---|
| D1 | **Side view** of a water column: light from the surface fading with depth, vents on the floor, sinking. Wraps left/right; surface and floor are walls |
| D2 | **Direct copy** (no complementary strand) |
| D3 | A replicase mostly copies others, and can **copy itself at a reduced rate** (bootstrap) |
| D4 | **4-letter** alphabet; rarity tuned by motif length |
| D5 | Motif matching allows **one mismatch with weaker effect** (gives evolution a gradient) |
| D6 | **Adhesive** motif exists from the start, just rare |

## World
- 2D **side view** of a water column, divided into a **field grid** (`FIELD_W × FIELD_H` cells). Wraps horizontally; top (surface) and bottom (floor) are walls.
- **Water:** fields diffuse and are carried by a static, divergence-free current field: warm plumes rise above vents and return elsewhere, plus slow background circulation. Particles (later) drift with the current, jiggle randomly and slowly sink.
- **Light:** enters at the surface and fades exponentially with depth, with horizontal variation (brighter and darker stretches). Light drives monomer activation, and (later) slightly increases chain breakage.
- **Hydrothermal vents:** a few sources on the floor. Vents activate nutrient into monomer **and** produce lipid (fatty acids). This is where membranes come from.

## Matter and energy
**Matter is conserved exactly** (integer fixed-point amounts). It only changes form:
```
inert nutrient N ──(light / vent energy)──► activated monomer M ──► chain letters
        ▲                    │                                         │
        │                    └──(vent energy)──► lipid L ──► vesicle membrane
        └────────────── decay / breakage / death ◄─────────────────────┘
```
**Energy only enters from the environment** (light, vents). It isn't tracked as a separate quantity: it's stored in the *activated* state of building blocks (M, L, chain bonds). Decay returns building blocks to inert N (energy lost as heat). Death and breakage release matter as N on the spot, enriching local nutrients.

The result is a [dissipative system](GLOSSARY.md): inflow (light, vents) balances outflow (decay). All structure exists only while energy flows through it, and light intensity sets the world's carrying capacity.

A debug invariant checks every tick that `ΣN + ΣM + ΣL + Σ(chain letters) + Σ(membranes) = constant`.

## Representations (performance shortcuts)
| Thing | Representation |
|---|---|
| N, M, L | Integer concentration fields on the grid; transport and reactions are parallel per-cell passes, so cost is independent of molecule count |
| Light, vents, current | Static maps, precomputed once |
| Chain (RNA-like) | Particle: position + up to 32 letters (2 bits each) in a `uint64` + length |
| Vesicle | Circle entity: lipid amount + small list of contained chains |
| Randomness in field passes | Counter-based hash of (cell, tick, salt): parallel-safe and deterministic |

## Chains and function (step 2)
- Activated monomer spontaneously polymerizes into short random chains (rate ∝ local M²).
- **The sequence is its function** (RNA world). Short motifs give abilities:
  - *replicase*: copies a nearby chain letter by letter from local M; each letter has a chance of a copy error (mutation)
  - *lipid synthase*: converts nearby M into L (helps its vesicle grow)
  - *stabilizer*: lower breakage rate
  - more later (light harvesting, adhesion, ...)
- Motif length sets how rare each ability is by chance (a k-letter motif ≈ 4⁻ᵏ per position). This is the main knob for how "lucky" the soup has to be.
- Expected dynamics: replicators appear, then **parasites** (short chains copied but useless) flood the open soup and crash it.
- **Template recognition (tag):** a replicase copies at full rate only templates whose first `tagLen` letters equal its own (like a polymerase binding a promoter); others at `tagMiss`×. Without it, a replicase spends almost all its copying on the 2–3-letter junk around it (short templates copy fastest) and never copies its own kind. Parasites remain possible: tag kept, motif lost.
- **End fraying:** each chain end loses a letter at `fray`/s back to N. Loss per chain is constant while growth ∝ local M, so chains only persist in monomer-rich zones and the chain population reaches a steady state.
- **Size-dependent movement:** Brownian step ∝ √(2/len), so long chains stay near their copies long enough to copy each other. Diffusion does slow with molecule size; the strength is exaggerated.

## Vesicles (step 3)
- Form spontaneously where L exceeds a threshold (like fatty acids self-assembling into bubbles), trapping chains present at that spot.
- Grow by absorbing local L (faster if a lipid-synthase chain is inside), and divide when too large, splitting contents randomly.
- Membrane is semi-permeable: M diffuses in, chains don't leave.
- Compartments solve the parasite problem: vesicles with working replicase + synthase divide faster, while parasite-filled ones stall. **The first protocell lineages appear.**

## Cell mechanics architecture (extensibility)
Cells (vesicles) will gain capabilities by chance: flagella, light sensing, photosynthesis, sugar metabolism, adhesion, and so on. All capabilities use **one data-driven pattern**, so a new one is table entries plus one system function:

| Registry | Entry | Example |
|---|---|---|
| **Fields** | name, diffusion, render color | N, M, L; later **S (sugar)** |
| **Env reactions** | from-field → to-field, rate, rate source (const / light / vent), energy sign | N→M by light, M→N decay |
| **Motifs** | letter pattern, ability id | `ABCDDA` → FLAGELLUM |
| **Abilities** | name, upkeep cost (M per tick per strength unit) | FLAGELLUM, PHOTORECEPTOR, HARVESTER, FERMENTER, ADHESIVE |
| **Systems** | per-tick function over cells with the ability > 0, profiled as its own phase | `SysMotility`, `SysPhotosynthesis` |

**Genotype → phenotype:** a cell's genome is the chains inside it. Each chain's abilities are computed once when it's created (immutable sequence). A cell's **ability strength** = Σ over its chains of motif quality (1.0 exact, 0.5 one mismatch), so more copies give a stronger effect (gene dosage). The cell's phenotype array is recomputed **only when its contents change** (capture, copy, division), never per tick.

**Storage:** cells are SoA. Each ability strength is its own array `abilityStrength[ABILITY][cell]`, so a system touches only the columns it needs.

**Costs make trade-offs:** every ability has an upkeep cost paid from the cell's internal M each tick, and actions (swimming) cost extra. A cell can't usefully have everything.

**Behavior without neural nets:** a cell's behavior is cheap **run-and-tumble**, which is how real bacteria navigate. A flagellated cell swims straight and randomly re-orients ("tumbles"); sensors change the tumble rate. The sensor→motor coupling's sign and gain come from sequence bits next to the sensor motif, so attraction to or avoidance of light is itself evolved, not coded. That's a handful of flops per cell. (A small NN could return later for multicellular organisms if needed.)

**Planned abilities (not implemented yet):**
| Ability | Effect | Reads / writes |
|---|---|---|
| REPLICASE | copies chains | M |
| SYNTHASE | M → L (membrane growth) | M, L |
| STABILIZER | less breakage | — |
| HARVESTER | N → M in light (autotroph) | N, M, light map |
| FERMENTER | S → M (eat sugar) | S, M |
| SUGAR_MAKER | stores energy as S (made by autotrophs, leaks out when they die) | M, S |
| FLAGELLUM | thrust | internal M (cost) |
| PHOTORECEPTOR / CHEMORECEPTOR | modulates tumbling | light map / fields |
| ADHESIVE | daughters stay bonded | — |

Sugar gives a food chain for free: autotrophs make S, dead autotrophs release S, fermenters live on it, and fermenters may evolve flagella plus chemoreceptors to find it.

## Multicellularity (step 5+)
Arising spontaneously at our scale is unlikely without help. The plan is to make it **reachable through one or two plausible mutations**, not to script it:
- **Adhesion motif:** if both daughters carry an "adhesive" motif after division, they stay bonded. This is how real multicellularity often starts: cells fail to separate (snowflake yeast evolved clusters in ~60 days in the lab under selection for size).
- **Pressures that favor clusters:** currents wash small vesicles away from rich vents/light while large clusters hold position; later, predation by larger protocells; shared membrane and contents within a cluster.
- **Division of labor (later):** motif expression depends on position in the cluster (edge cells see light, inner cells don't), so cells with the same sequence can specialize.
- **Experiment knobs (explicit "help"):** motif length/probability, mutation rate, time acceleration, environmental pressure, and a *seed tool* to inject a known replicator or protocell for experiments.

## Step plan
1. **Environment:** N/M/L fields, light patches, vents, diffusion + currents, activation/decay, conservation invariant, field visualization, benchmark.
2. **Chains:** polymerization, breakage, motif functions, replicase copying with mutation. Replicators vs parasites.
2b. **GUI:** extend raygui (pure C): tabs, scrollable/collapsible parameter groups, inspector for a selected chain/vesicle, ability/population charts, parameter presets, seed tool.
    - **Zoom-in detail (LOD):** above a zoom threshold, draw individual chains in the visible cells as glyphs (dot sized by length, coloured by strongest ability, ring for exact motif), later vesicles as circles with their contents. Only visible cells are drawn, so cost scales with the view, not the world.
    - **Click inspector:** clicking a field cell opens a floating window with that cell's N/M/L, light, vent, current, and its chains listed (sequence letters with motifs highlighted, length, abilities). Clicking a chain glyph selects it; the selection is followed (by sequence match in its cell) and can be pinned.
3. **Vesicles:** spontaneous formation, growth, division, containment. First protocells.
4. **Energy capture:** light-harvesting motif (proto-photosynthesis), so protocells can use light directly.
5. **Multicellularity:** adhesion, clusters, specialization.
