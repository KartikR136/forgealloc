# ForgeAlloc — Multithreaded C++20 Memory Allocator

A `malloc`/`free` allocator for Linux built on thread-local caches, size-class free lists and
`mmap`/`munmap`, with leak / double-free detection and an STL allocator adapter.

## Design
```
 ff_malloc / ff_free
        |
 [ thread cache ]  per-thread free list per size class, no locks on the fast path
        |  refill 32 blocks / flush 64 blocks when a list exceeds 128
 [ central pool ]  one mutex + free list per size class
        |  empty? carve a new 64 KB span
 [ mmap ]          spans (small blocks)  |  direct mmap/munmap (> 2 KB)
```
* 24 size classes from 16 B to 2 KB; every block has a 16-byte header, so pointers are 16-byte aligned.
* The header stores the size class, so a block freed by a different thread simply joins the
  freeing thread's cache.
* When a thread exits, its cache is flushed back to the central pool.
* Spans are kept for reuse and never returned to the OS (no coalescing); large blocks are unmapped on free.

## Debug build (`forgealloc_debug`)
* Tracks every live allocation in an mmap-backed hash table (never recurses into the allocator).
* Double free and invalid free are reported (default: print + abort; override with `ff_set_error_handler`).
* Freed small blocks are poisoned with `0xDD`.
* Leaks are reported at exit (`ff_debug_report_leaks()` to call it manually) with size and the
  allocation's return address (`addr2line -e <binary> <addr>`, mind PIE offsets).
* Known limits: a double free of a *large* block is reported as "invalid free" (its mapping is gone);
  containers that outlive `main` (statics) will show up as leaks.

## Build (Linux / WSL2)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/ff_bench > results.csv          # options: --ops N --reps R --max-threads T
./scripts/run_all.sh                    # plain + ASan/UBSan + TSan test runs, then the benchmark
```
Sanitizers manually: `-DSANITIZER=address,undefined` or `-DSANITIZER=thread` (they cannot be combined).

## Use
```cpp
#include <forgealloc/allocator.hpp>
#include <forgealloc/stl_allocator.hpp>

void* p = forgealloc::ff_malloc(100);
forgealloc::ff_free(p);

std::vector<int, forgealloc::ForgeAllocator<int>> v;
```
Link against `forgealloc` (fast) or `forgealloc_debug` (checks enabled).

## Results
## Results

Machine: <your CPU model, core count, RAM>, WSL2 Ubuntu, g++ <version>, `-O2` Release.
Median of 5 runs, 1,000,000 ops per thread (ops/sec is total across threads).

![benchmark](benchmark.png)

| Workload | Threads | glibc (Mops/s) | ForgeAlloc (Mops/s) | Speedup |
|---|---|---|---|---|
| cross_thread | 1 | 52.66 | 52.69 | 1.00x |
| cross_thread | 2 | 5.95 | 17.25 | 2.90x |
| cross_thread | 4 | 12.18 | 25.07 | 2.06x |
| cross_thread | 8 | 16.36 | 39.38 | 2.41x |
| mixed | 1 | 54.51 | 93.35 | 1.71x |
| mixed | 2 | 112.01 | 177.81 | 1.59x |
| mixed | 4 | 207.63 | 324.04 | 1.56x |
| mixed | 8 | 276.14 | 430.71 | 1.56x |
| small | 1 | 159.65 | 168.49 | 1.06x |
| small | 2 | 319.58 | 369.91 | 1.16x |
| small | 4 | 532.27 | 676.25 | 1.27x |
| small | 8 | 739.71 | 785.94 | 1.06x |
| stl_containers | 1 | 1.29 | 3.21 | 2.48x |
| stl_containers | 2 | 2.36 | 5.44 | 2.31x |
| stl_containers | 4 | 3.89 | 9.65 | 2.48x |
| stl_containers | 8 | 5.58 | 13.36 | 2.39x |

### Notes
- <one line per workload on what you observed and why>
