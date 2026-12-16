# Mechanics — what exists in the simulation right now

This is a reference for the **current** state: what kinds of things exist, and the rules they follow. It's updated whenever a mechanic changes. The plan for future steps is in [DESIGN.md](DESIGN.md) and the term definitions are in [GLOSSARY.md](GLOSSARY.md). Parameter names in `code` work with `--set name=value`, presets and the UI sliders.

---

## 1. The world
- **Terminology:** a square of the grid is a **tile**. The word **cell** is reserved for biological cells (vesicles and protocells, from step 3 on).
- It's a **side view of a water column**, 512 × 256 grid tiles (131,072 tiles). Row 0 is the surface and the bottom row is the floor.
- The left and right edges **wrap around**: leaving on the right brings you back on the left. The surface and floor are walls.
- **Light** comes from the surface and fades with depth (e-folding depth = 20 % of the height). Its strength also varies along the surface, so there are brighter and darker patches. (`light`)
- Four **hydrothermal vents** sit on the floor as hot spots. (`vents`)
- **Currents:** warm water rises above each vent as a plume, and there is a slow background circulation. The flow is built so that no water is created or lost and nothing passes through the walls. (`current`)
- Time advances in fixed steps of 1/60 s, called ticks.

## 2. Matter: three fields
Each tile holds whole-number amounts of three substances. There are 256 units of matter per tile at the start, all of it as N.

| Field | Meaning | Spreads by diffusion (`diffN/M/L`) |
|---|---|---|
| **N** (nutrient) | Inert raw material | 0.3 |
| **M** (monomer) | Activated building block that carries energy; chains are made from it | 0.3 |
| **L** (lipid) | Membrane material (used from step 3 on) | 0.05 (lipid clumps move slowly) |

- All three fields are **carried by currents and spread by diffusion**. The transport uses whole numbers and conserves them exactly.
- **Total matter is conserved exactly**: N + M + L, plus the letters stored in chains, plus vesicle membranes and internal M, never changes. The UI shows "Matter conserved: OK", and the benchmark stops with exit code 3 if it is ever broken.

## 3. Energy: light and vents in, heat out
Energy is never stored as its own number. It is **the activated matter (M and L)**. These reactions run in every tile:

| Reaction | Where | Base rate /s | Energy |
|---|---|---|---|
| N → M | in light (× local light) | `rxLight` 0.05 | enters |
| N → M | at vents (× vent strength) | `rxVentM` 0.5 | enters |
| N → L | at vents | `rxVentL` 0.1 | enters |
| M → N | everywhere (decay) | `rxDecayM` 0.02 | lost as heat |
| L → N | everywhere (decay) | `rxDecayL` 0.005 | lost as heat |

Pigment chains (step 4) add a fifth, biological source: N → M by captured light, inside their own vesicle.

So energy flows from light and vents into activated matter and then out as decay. The system settles where inflow equals outflow, which in the default run is roughly N 79 % / M 19 % / L 1 %. Chains also return matter to N when they break up or fray.

### Environmental cycles
Four global rhythms; each is a factor = max(0, 1 + amp · sin(2π t / period)), so it averages about 1 (period 0 or amp 0 = off). Shown in the panel header (DAY/NIGHT), in the WORLD tab (Cycles section with sliders and a chart), and the field views darken at night (strength: TOOLS › Display › Night, default 0.75; strongest near the lit surface, slight blue cast) and dim with weak vents.

| Cycle | Acts on | Default period / amp |
|---|---|---|
| **Day/night** (`day`) | light N → M and UV breakage of chains (at amp 1: dark at night, double at noon) | `dayPeriod` 120 s / `dayAmp` 1 |
| **Vent pulses** (`vent`) | vent N → M and N → L | `ventPeriod` 900 s / `ventAmp` 0.5 |
| **Temperature** (`heat`) | multiplies the local temperature of every tile (below) | `heatPeriod` 600 s / `heatAmp` 0.3 |
| **Wet/dry** (`dry`) | dry phase concentrates molecules: spontaneous polymerization, elongation and vesicle formation × dry | `wetPeriod` 300 s / `wetAmp` 0.5 |

### Local temperature
Every tile has its own temperature factor:

**heat = cycle heat × (`coolBase` + `ventHeat` × plume × vent cycle + `sunHeat` × light × day)**

- **plume:** warm water rising above each vent (wider than the vent, fading upward over about a third of the depth). Static map built at startup.
- Defaults: open water `coolBase` 0.8, a vent core up to 0.8 + `ventHeat` 1.5 = 2.3, sunlit surface + `sunHeat` 0.3 by day.
- **Where it acts:** chain breakage, M/L decay, membrane and internal decay (all × heat); copying × (2 − heat), so no copying above heat 2.
- **Why:** currents carry chains through hot plumes, where chains break faster, and back into cool water, where copying works. Each molecule gets its own hot–cool cycles, like thermal convection in real vent pores (Braun et al.).
- View 8 (HEAT) shows it: blue = cool, red/yellow = hot. The inspector shows the tile's heat.

## 4. Entities

### Chains
A chain is an RNA-like molecule: a sequence of **2 to 32 letters** from {A, B, C, D}.
- **Storage:** position (x, y), sequence (2 bits per letter packed into one 64-bit number), length, its abilities (2 bits each in a 16-bit field, room for 8; cached and recomputed only when the sequence changes), and enclosing vesicle.
- **Capacity:** 2M chains by default (`--chains N`). Births that would go over the limit are blocked, and the matter stays in the field.
- **Interaction range:** a chain only interacts with its own grid tile (its local monomer and the other chains in that tile).

#### Abilities come from motifs
An ability exists when a short letter pattern (a **motif**) appears anywhere in the sequence:

| Ability | Motif | Effect | Exact match | One wrong letter |
|---|---|---|---|---|
| **Replicase** | `ACDBBAC` (7 letters) | Copies chains in its tile | full rate | half rate |
| **Synthase** | `DCCABD` (6 letters) | Turns local M into L | 1 per second (`synth`) | half |
| **Stabilizer** | `BDADB` (5 letters) | Protects the chain from breaking and fraying | × `stabilizer` 0.5 | × 0.75 |
| **Ligase** | `CBADAC` (6 letters) | Repairs others: when any chain in its group (same tile if free, same vesicle if enclosed) breaks, the break is sealed with chance sL/(sL+1), L = number of ligases in the group | `ligase` s = 1 (one exact ligase seals 50%) | counts as 0.5 ligase |
| **Pigment** | `BDCADC` (6 letters) | Captures light: turns one N of its group (tile if free, vesicle interior if enclosed) into M. Rate × local light × day cycle, so it only works in the lit band | `pigment` 10 per second at light 1 | half |

Longer motifs are rarer by chance (about 4⁻ᵏ per position), so stabilizers appear most often and replicases least often.

#### What happens to a chain each tick
At most one of the "change" events (break or fray) happens to a chain per tick.

| Event | Rule | Parameter (default) |
|---|---|---|
| **Formation** | Two M in a tile join into a new random 2-letter chain. Rate ∝ M², so it happens only where monomer is dense | `form` 4e-7 |
| **Growth** | The chain adds one random letter, taken from the tile's M. Rate ∝ local M | `grow` 1.5e-4 |
| **Breakage** | A random bond breaks, giving two chains. Chance ∝ number of bonds; stronger in light (UV damage). Pieces shorter than 2 letters dissolve into N | `break` 0.002, `uvBreak` 1.0 |
| **Fraying** | One end letter falls off and becomes N. This is a constant loss, while growth depends on M, so chains survive only in monomer-rich zones | `fray` 0.008 |
| **Copying** (replicase only) | See below | `copy` 5, `linkLen` 24 |
| **Synthesis** (synthase only) | One M becomes L | `synth` 1 |
| **Light capture** (pigment only) | One N becomes M, chance `pigment` × light × day per second | `pigment` 10 |
| **Movement** | Free chains: carried by the current, plus a random Brownian jiggle. Longer chains jiggle less (step ∝ √(2/length)). Optional sinking. Enclosed chains ride with their vesicle at a fixed offset (no jiggle: position inside does not affect chemistry) | `jiggle` 0.5, `sink` 0 |

#### Copying in detail (how replication and evolution happen)
1. A replicase picks a **random chain in its own tile** as the template. It may pick itself.
2. Copy chance per second = `copy` ÷ template length.
   - Short templates copy faster.
   - **Inside a vesicle** a template counts as at least `linkLen` (24) letters long: copy chance = `copy` ÷ max(length, `linkLen`). Fragments of a genome are then copied no faster than the whole genome, so a broken genome loses its head start (see *Genetic linkage* in the glossary). `linkLen` 0 = off.
   - A one-mismatch replicase copies at half rate.
   - Copying itself is reduced × `selfCopy` (0.1).
3. **Template recognition:** the template must start with the same first `tagLen` (3) letters as the replicase. If not, the rate is × `tagMiss` (0.05). This way a replicase mostly copies its own kind, the way real polymerases bind a start sequence.
4. The copy needs as many M in the tile as it has letters. The new chain appears right next to the parent.
5. **Mutation:** each copied letter has a `mutation` (1 %) chance to become a random letter. Mutations can create new motifs, break existing ones, or produce **parasites**: chains that keep the tag but lost the replicase motif, so they get copied without copying anything themselves.

#### What this produces (default parameters)
- **0–5 min:** random short chains form in the monomer-rich zones: the lit band under the surface and the vent plumes.
- **About 3–10 min:** chance creates the first replicases, and they ignite into hundreds of copies.
- **After that:** parasites take over and the replicase population crashes. New replicators ignite again. This boom-and-bust cycle repeats in a steady state of about 165k chains.
- Parasites win in open water, as they did in real early chemistry (the shortest copyable chain, the 3-letter tag itself, spreads fastest; see *Spiegelman's monster* in the glossary). **Vesicles** (below) are the counter-mechanism.

### Vesicles (lipid bubbles, step 3)
A vesicle is a **membrane** (lipid units), **internal pools of M and N**, the **chains enclosed** in it, and its own **membrane permeabilities** pN, pM, pL. It belongs to the tile of its center, and all its exchange with the water goes through that tile.

| Rule | Detail | Parameter (default) |
|---|---|---|
| **Formation** | Where tile L ≥ `vesFormL`, a bubble forms at random, taking `vesLipid` lipid from the tile. Each free chain in that tile is enclosed with chance `vesCapture`. This happens mostly at vents, where lipid is made | `vesFormL` 40, `vesForm` 0.02/s, `vesLipid` 24, `vesCapture` 0.5 |
| **Size** | Radius ∝ √membrane (radius = 0.12·√lipid tiles); bigger vesicles jiggle less. Everything that crosses the membrane (L uptake, M and N exchange) scales with **size** = membrane ÷ `vesLipid` (1 for a fresh bubble): more surface, more flow. Upkeep (decay) also grows with the membrane, so intake and upkeep stay in balance at every size | `vesJiggle` 0.15 |
| **Collision** | Vesicles don't overlap: each overlapping pair is pushed apart by `vesPush` × dt × overlap per tick (max 1/2 per tick), shared by area so the bigger one moves less. Enclosed chains move along. Free chains have no collision (molecules: their jiggle already stands for molecular collisions) | `vesPush` 20 |
| **Membrane type (heritable)** | Each vesicle has permeability multipliers pN, pM, pL (1 = default). A new bubble gets random values (log-uniform in [1/spread, spread]); a daughter copies its parent's values × e^u, u random in ±drift. Shown as the ring colour (cyan = tight, amber = default, red = leaky) and in the inspector | `vesPermSpread` 3, `vesPermDrift` 0.1 |
| **Stability trade-off** | Membrane decay × (1 − cost + cost × mean(pN, pM, pL)): leaky membranes fall apart faster | `vesPermCost` 1 |
| **Membrane growth** | Takes up free lipid from its tile (× pL × size), scaled by contents n/(n + K) (osmotic pressure of the enclosed chains drives growth, so empty bubbles barely grow), and gets **one lipid per synthase action inside** (the synthase turns internal M into membrane) | `vesUptake` 0.02/s, `vesOsmotic` K = 5 |
| **Permeability** | M and N flow in or out toward equal amounts inside and outside (× pM, × pN, × size). Long chains can't cross. Chain breakdown and internal M decay inside go to the internal N | `vesPerm` 0.5/s, `vesPermN` 0.5/s |
| **Leak** | Chains of at most `vesLeakLen` × pM letters (and short new copies) escape to the tile with chance `vesLeak` × pM per second. This purges tag parasites from protocells (real fatty-acid membranes let short oligomers through) | `vesLeakLen` 4, `vesLeak` 0.5/s |
| **Decay** | The membrane slowly decays to tile N (∝ membrane, so big vesicles need more lipid to maintain themselves), the internal M to internal N (energy leaves as heat) | `vesDecay` 0.005/s |
| **Division** | When membrane ≥ `vesDivide` × `vesLipid`, the vesicle splits: half the membrane, M and N go to a daughter (with drifted permeabilities) next to it, and each chain goes to one side at random. The parent keeps its id; both count one more generation. If division is blocked (vesicle capacity full), the membrane can't grow past division size: the excess lipid goes back to the tile's L | `vesDivide` 2.0 |
| **Burst** | When membrane < `vesBurst` × `vesLipid`, it bursts: the membrane becomes free lipid, M and N return to the tile, and the chains are released | `vesBurst` 0.5 |

**Inside a vesicle**, chains follow the same rules as free chains (breakage, fraying, growth, copying, mutation), but they only meet the chains of their own vesicle and use its internal M. Breakage inside is multiplied by `vesShield` (default 0.1): the interior protects chains, as citrate-chelated Mg²⁺ did in real protocell experiments (Adamala & Szostak 2013). No new dimers form inside.

**Why this matters:** a replicase inside a vesicle copies only its own vesicle-mates, so its lineage stays together. A vesicle whose contents include a synthase grows its own membrane, divides faster, and passes the genes to both daughters. Parasites can still arise inside, but they only harm their own vesicle. Selection now acts on **whole vesicles**: the first protocells.

## 5. Tools (what you can do to the world)
| Tool | What it does |
|---|---|
| **Inspect** (key I, left click) | Shows a tile's fields, light, vent and current, and its chains with motif letters coloured. When zoomed in, selects one chain and follows it until it changes |
| **Seed** (key S, left click) | Injects copies of a typed sequence, optionally wrapped in a new vesicle (a protocell). Their letters and the membrane are taken from that tile's fields, so matter stays conserved |
| **Presets** | Save and load all parameters (`presets/<name>.txt`, `--preset FILE`). A preset may list only some values; the rest stay as they are. Included: `scarce` (5× less abiotic N → M: `rxLight` 0.01, `rxVentM` 0.1), where pigment protocells win |
| **Sliders** | Every parameter above can be changed live |

## 6. Not yet in the simulation
- Movement abilities, sensing, metabolism (planned abilities)
- Multicellularity (step 5)
