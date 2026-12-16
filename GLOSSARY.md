# Glossary

Terms that came up while developing this project, with explanations in the context of this codebase.

---

### Advection
Transport of a substance by a moving fluid (being carried by a current), as opposed to diffusion (spreading out by random motion). A drop of ink in a river is advected downstream while it diffuses into a wider cloud.

### Amdahl's law
The speedup from parallelizing is limited by the part that stays serial. If a tick takes 25.7 ms and 22.2 ms of it is parallelized perfectly, the remaining 3.5 ms still runs on one core, so the tick can never drop below 3.5 ms (max ~7× speedup) no matter how many cores you add. In our 50k benchmark, sensing dropped from 22.2 to 1.7 ms on 20 threads, and the serial phases (grid, physics, eat ≈ 3.4 ms) now dominate.

### AoS — Array of Structures
A way to store many objects by putting each object's fields together in one struct and keeping an array of those structs:

```c
typedef struct { float x, y, energy; Genome genome; /* ...~900 bytes... */ } Creature;
Creature creatures[3000];     // AoS
```

Easy to read and write. The downside: when a loop needs only one or two fields (say `x` and `y`), the CPU still pulls the whole struct into cache. The CPU loads memory in 64-byte **cache lines**. With a 900-byte creature, reading `x` wastes nearly the whole line, and memory bandwidth (not computation) becomes the bottleneck. The old version of this project used AoS.

### Autotroph
An organism that makes its own energy-rich building blocks from an external energy source (light, chemical energy), e.g. plants and cyanobacteria. The opposite is a heterotroph, which has to eat what others made. In this sim a vesicle with a pigment chain is a primitive autotroph: it makes its own M from N and light instead of relying on M leaking in.

### Brownian motion
The random jiggling of small particles in water, caused by collisions with water molecules. In the sim it's a small random displacement per tick, which makes particles spread out like diffusion.

### Cache associativity conflict
A CPU cache is split into "sets", and a memory address can only live in the one set picked by some of its address bits; each set holds only 8–12 lines. Addresses that are an exact power-of-two distance apart map to the same set. Our parallel sort first read `hist[thread][tile]` for 20 threads per tile: 20 histograms exactly 512 KB apart, so all 20 reads fought over one set and kept evicting each other. Reordering the loop to stream one histogram at a time cut that step from 2.9 ms to 0.26 ms, with the same amount of work.

### Cache line
The unit in which the CPU moves data between RAM and its caches: 64 bytes on x86. Reading one byte loads the whole line. Reading RAM costs ~100 ns, while an L1 cache hit costs ~1 ns, so code that uses every byte of each loaded line (see SoA) runs much faster.

### Chemiosmosis
Making energy from a difference in proton (H⁺) concentration across a membrane: protons flow back through a turbine-like enzyme (ATP synthase) that makes ATP. All life uses it; it may have started at alkaline hydrothermal vents, where a natural proton gradient exists between vent fluid and seawater. Relevant for step 4 (energy capture).

### CMake generator
CMake doesn't compile anything itself; it writes build files for another tool, the *generator*. Examples: "Visual Studio 18 2026" (a .sln, multi-config: pick Debug/Release at build time with `--config`), "Ninja" and "MinGW Makefiles" (single-config: the build type is fixed at configure time with `-DCMAKE_BUILD_TYPE`). A build folder is tied to the generator that first configured it, so switching generators means deleting the folder. `build.ps1` does that automatically.

### Compartment / protocell
A membrane bubble (vesicle) that holds molecules inside. A protocell is a vesicle containing replicating molecules: a candidate step between chemistry and life. Compartments keep a molecule's "helpers" and products close together, so a helpful molecule benefits its own copies and not strangers (see Parasite).

### Compositional genome
Heredity without genes: information carried by *what a structure is made of*. A vesicle's membrane has a certain lipid mix; when it divides, each daughter literally gets half of that membrane, so it inherits the mix and its properties (like permeability). In this sim each vesicle's pN/pM/pL are such a compositional genome, copied to daughters with small drift.

### Concentration field
Storing a chemical as "amount per grid tile" instead of as individual particles. Diffusion becomes a cheap blur over the grid. That's the standard shortcut when millions of small molecules would be too many to track individually.

### Counting sort (spatial grid build)
How `GridBuild` sorts items by grid tile in O(n): (1) count the items in each tile, (2) a prefix sum turns the counts into start offsets, (3) copy each item into its slot. Afterwards all items of a tile sit next to each other in memory, so a neighbour query reads them sequentially. The old code used linked lists, which jump around memory.

### Culling
Skipping work for things that can't matter. In rendering: don't draw creatures outside the camera view. In the grid query: skip a tile whose box is farther than the best hit so far, or entirely outside the vision cone.

### Dissipative structure
An ordered pattern that exists only because energy keeps flowing through it and is "spent" (turned into heat). Examples: a candle flame, a hurricane, a living cell. Cut the energy flow and the order decays. In our soup, the light and the vents are the energy inflow, and all structures (chains, vesicles) slowly decay back into raw nutrient.

### Divergence-free flow / stream function
A flow is divergence-free when water never piles up or empties anywhere: what flows into a tile flows out. We guarantee it by building the currents from a **stream function** ψ (a height map): the flow runs along its contour lines, and the flow through each tile face is the difference of ψ at the face's two corners. Those differences cancel exactly around every tile, so the flow is divergence-free by construction. Setting ψ = 0 on the surface and floor means no water crosses the walls.

### Endosymbiosis
One cell living permanently inside another, both benefiting. Mitochondria (from an oxygen-using bacterium inside an archaeal host, ~2 billion years ago) and chloroplasts (from a cyanobacterium, ~1.5 billion years ago) arose this way; it created eukaryotes. A possible late step here: a vesicle inside a vesicle.

### Error threshold (Eigen)
A replicator copying with per-letter error rate *p* can't reliably keep information longer than about *1/p* letters: longer sequences accumulate errors faster than selection removes them, and the information melts away. Early life therefore needed short sequences or accurate copying, and more accurate copying needs longer, more complex replicases. This chicken-and-egg problem is known as "Eigen's paradox".

### Fast-math (`/fp:fast`, `-ffast-math`)
Lets the compiler treat float math as ordinary algebra: reorder `(a+b)+c` as `a+(b+c)`, use faster approximate instructions, and assume no NaN/Inf. Results can differ in the last bits, but the code gets faster and easier to vectorize. That's fine for a simulation that doesn't depend on exact IEEE rounding.

### Fixed timestep
Every simulation tick advances time by the same `FIXED_DT` (1/60 s), whatever the frame rate. That makes results reproducible and keeps physics stable. Fast-forward means running more ticks per frame, not bigger ones.

### Fixed-point numbers
Storing fractional amounts as integers of a small unit (e.g. 1 unit = 1/1024 of a monomer). Integer adds and subtracts are exact, so the total matter in the world can be conserved to the last unit, whereas float rounding slowly creates or destroys matter over millions of ticks.

### Genetic linkage
Genes that sit on the same molecule are inherited together: copying the molecule copies all of them at once. Here a protocell genome (e.g. replicase + synthase + stabilizer + pigment in one 24-letter chain) is linked by construction. The danger is fragments: if a broken piece is copied faster than the whole, the cell fills with pieces and loses genes. `linkLen` removes that edge inside vesicles: any template shorter than `linkLen` letters is copied at the same speed as a full genome. In real cells, copying a chromosome is limited by how often a polymerase starts, not by its length, with a similar effect.

### Hydrolysis
Water breaking a chemical bond. RNA chains in water slowly fall apart this way: each bond has a small chance per second to break, so long chains break sooner. In the sim this is the chain "Break" rate, plus extra breakage from UV light near the surface.

### Hydrothermal vent
A crack in the sea floor releasing hot, mineral-rich water. Alkaline vents are a leading candidate for the origin of life: they supply continuous chemical energy, produce simple organic molecules (including fatty acids, which can form membranes), and have tiny mineral pores that act as natural compartments.

### Ligase (ribozyme)
An RNA (or protein) that joins two RNA pieces end to end. Ligase ribozymes were among the first evolved in the lab (Bartel & Szostak, 1993). In this sim a chain with the `CBADAC` motif seals breaks of chains in its tile or vesicle: the genome is repaired instead of falling apart.

### LOD — Level of Detail
Draw cheaper versions of objects when they're small on screen. Zoomed out, a creature is a 2-pixel square (one quad); zoomed in, it's a full circle with an outline and heading line, and the vision cone appears only when zoomed in further.

### LTO — Link-Time Optimization
Normally each `.c` file is compiled and optimized **separately**. The compiler optimizing `simulation.c` can't see inside `grid.c`, so it can't, for example, **inline** `GridNearestInCone` (paste its body at the call site to avoid call overhead and enable further optimizations).

With LTO, the compiler stores an intermediate representation in the object files, and the **linker** runs a final optimization pass over the whole program at once. That allows cross-file inlining, removal of unused code, and better register use. In CMake it's enabled by `CMAKE_INTERPROCEDURAL_OPTIMIZATION` (MSVC calls it `/GL` + `/LTCG`; GCC/Clang call it `-flto`). Cost: slower Release builds.

### LUCA — Last Universal Common Ancestor
The last population from which all living things descend (bacteria, archaea, eukaryotes), ~4 billion years ago. Already had DNA, proteins, ribosomes and chemiosmosis, but possibly not a finished membrane. Our protocells are its distant predecessors.

### MinGW-w64 (GCC on Windows)
A Windows port of the GNU toolchain: the `gcc` compiler, `ld` linker and Windows headers/libraries, producing normal native .exe files with no Visual Studio needed. We use the WinLibs build (installed with `winget install BrechtSanders.WinLibs.POSIX.UCRT`), which also ships `ninja` and `mingw32-make`. "UCRT" means it uses Windows' built-in C runtime.

### OpenMP
A compiler extension for easy multithreading. `#pragma omp parallel for` above a loop splits its iterations across CPU cores. Here the loops run over **rows of tiles**: each row only writes its own tiles (and the chains and vesicles that belong to them), so rows never collide. Every `parallel for` is a *parallel region*: all threads wake up, split the work and wait for the slowest at the end, so fewer, bigger regions are cheaper (that's why transport handles N, M and L in one pass). `schedule(static)` gives each thread an equal block of rows; `schedule(dynamic, n)` hands out chunks of n rows on demand, so fast cores take more. Enabled with `/openmp` (MSVC) or `-fopenmp` (GCC); CMake handles this via `find_package(OpenMP)`.

### Parasite (molecular)
A molecule that gets copied by others' replication machinery but contributes nothing itself. Short parasites copy fastest, so in an open soup they out-compete the useful replicators and the system collapses. Compartments are the classic solution: a vesicle overrun by parasites stops growing, while vesicles with working replicators divide.

### Prefix sum (scan)
Turning counts into running totals: counts `[3,0,2,5]` become starts `[0,3,3,5]`. In a counting sort it tells each bucket (field tile) where its items begin in the output array. Running it in parallel means each thread sums its own block, a short serial pass adds up the block totals, and then each thread finishes its block.

### Promoter / template recognition
Real polymerases don't copy just any strand: they bind to a specific start sequence (a promoter). In our model, a replicase copies a template at full rate only if the template's first `tagLen` letters equal its own first letters; other templates copy at `tagMiss`× the rate. Random junk rarely matches (1 in 64 for 3 letters), so replicases mostly copy their own kind. Parasites can still evolve: a mutant that keeps the tag but loses the motif gets copied without copying anything itself.

### Prokaryote / eukaryote
Prokaryotes (bacteria, archaea): small cells without a nucleus, one circular chromosome. Eukaryotes (animals, plants, fungi, protists): large cells with a nucleus, internal membranes and mitochondria; they arose ~2 billion years ago by endosymbiosis.

### RNA world
The hypothesis that early life used RNA both as information (like DNA) and as machinery (like proteins), because some RNA molecules can catalyze reactions, including copying other RNA. Genotype and phenotype are the same molecule.

### SIMD
"Single Instruction, Multiple Data": CPU instructions (SSE/AVX) that process 4–8 floats at once. Compilers can auto-vectorize simple loops over contiguous arrays, which is another reason to prefer SoA.

### SoA — Structure of Arrays
The opposite layout: one array per field, all indexed by the same creature index `i`:

```c
float *px, *py, *energy;  // px[i], py[i], energy[i] belong to creature i
```

A loop that touches only positions reads `px`/`py` back-to-back with no wasted bytes. One 64-byte cache line holds 16 floats, so that's 16 creatures' `x` in one memory load. It also lets the compiler use **SIMD** (one instruction processing 4–8 floats at once). The new `Simulation` struct uses SoA for "hot" per-tick data. "Cold" data such as the genome, used only at birth or in the inspector, sits in a separate pool so it doesn't pollute the cache.

### Soft-body collision (position relaxation)
Instead of simulating forces and bounces, each tick every overlapping pair of vesicles is pushed apart by a fraction of its overlap (`vesPush` × dt, here 1/3). Overlaps shrink over a few ticks, which is stable and cheap. All pushes are computed from the old positions first ("gather") and applied afterwards, so the result is the same with 1 or 20 threads (a "Jacobi" update; applying them one by one would make the order matter).

### Spiegelman's monster
In a 1960s experiment, Sol Spiegelman gave an RNA-copying enzyme a viral RNA and kept transferring it into fresh test tubes. Within a few dozen transfers the RNA shrank from about 4,500 letters to around 220: shorter copies finish faster, so the shortest sequence the enzyme still recognized took over. Our soup shows the same: the 3-letter chain made of just the recognition tag (e.g. `ACD`) gets copied fastest and fills replicator patches.

### Stable sort
A sort that keeps items with equal keys in their original order. Our chain sort is stable, so the output is the same no matter how many threads split the work. That keeps the whole simulation bit-for-bit deterministic: 1 thread and 20 threads give identical results.

### Static linking
Copying a library's code into the exe at link time, instead of loading a separate .dll at startup (dynamic linking). We link MinGW builds with `-static`, so `evo_sim.exe` doesn't need `libgomp-1.dll` (the OpenMP runtime) and still starts outside a terminal where that DLL isn't on PATH. Check with `objdump -p evo_sim.exe | findstr "DLL Name"`: only Windows system DLLs should be listed.

### Stochastic corrector model
Origin-of-life theory (Szathmáry & Demeter, 1987): genes live in many small compartments that divide with a random split of contents. Chance makes some compartments better (fewer parasites, all needed genes) and some worse; the good ones grow and divide faster, the bad ones die. Selection between compartments thus "corrects" the decay inside each one. It only works if a compartment's growth depends on its contents; in this sim that means vesicle division must depend on the synthase inside.

### Stochastic rounding
Rounding a fractional amount up or down at random, with the probability of rounding up equal to the fraction (2.3 → 3 with 30% chance, else 2). On average it's exact, and it keeps tiny rates from being rounded to 0 forever, which matters when amounts are integers.

### Template replication
Copying a chain by pairing complementary units onto it, one by one (A↔U, G↔C in RNA). Copy errors are mutations. In real chemistry this needs a catalyst; in our model, a "replicase" chain.

### Thermophoresis (thermal trap)
Molecules drift along a temperature gradient, long ones (RNA, DNA) toward the cold side. In narrow rock pores next to a hot spot, convection plus thermophoresis piles nucleic acids up thousands of times and cycles them between hot and cold (Braun & Libchaber 2002; Mast & Braun 2010). Tried in this sim (step 3g: free chains drifting down the local temperature gradient) and removed: the open-water soup has no narrow pores, so it didn't concentrate chains.

### Tile
One square of the world grid (512 × 256 tiles). Each tile holds the N/M/L amounts, light, vent strength and current, and chains interact only with the chains in their own tile. We say *tile* instead of *grid cell* because **cell** is reserved for biological cells (vesicles/protocells, from step 3 on). In code: `FIELD_TILES`, `TILE_PX`, `tileStart`, `TileIndex()`.

### Upwind scheme
A way to move a substance with a current on a grid: what crosses a tile face is taken from the tile the flow comes **from** (upstream). It's simple, stable, and never produces negative amounts. The downside is some extra artificial smearing (numerical diffusion), which is harmless in a soup that diffuses anyway.

### Vesicle
A tiny bubble of lipid (fatty) molecules in water. Fatty acids form vesicles on their own when concentrated enough, and the membrane lets small molecules through but holds large ones such as RNA in. In our model, vesicles form where lipid is high (at the vents), enclose chains, grow by taking up lipid (faster with a synthase inside), and divide when big enough. That turns a pile of molecules into a unit that selection can act on: a protocell.
