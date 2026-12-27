# Performance: `master` vs `reflection`

Run time, instruction counts and compile time of Cista before and after the
work on the `reflection` branch. Measured on 2026-12-27.

| Build | Source | Compiler flags |
|---|---|---|
| master C++17 | `master` (`4d94489`) | `-std=c++17` |
| reflection C++17 | `reflection`, see below | `-std=c++17` |
| reflection C++26 | the same | `-std=c++26 -freflection` |

The `reflection` builds are `49ef3ca` with the later changes to loading and to
`rtree`.

The compiler is GCC 16, except where a build is marked "Clang".

## 1. Summary

- **C++26 with reflection:** at `-O2`, saving is 2.5× and loading
  7.3× as fast as on `master` (geometric means).
- **C++17 users gain too, without changing anything:** saving is
  1.7× and loading 3.8× as fast at `-O2`. With Clang it is 1.4× and 2.2×.
- **Saving an `rtree` to a file is 15× as fast** in every build. This is not
  part of the averages, because all other workloads save to memory.
- **Loading a vector of plain structs takes constant time with reflection:** it
  is one bounds check instead of a loop over the elements.
- **With GCC, one workload got slightly slower** than on `master`: saving the
  large `rtree` to memory takes 5% to 7% longer, see section 2. With Clang, one
  got clearly slower: saving the small `msg-static-version` message at `-O2`
  takes 46 ns instead of 36 ns. Three other saves (`forest`,
  `forest-deep-check` and, at `-O3`, `raw-pointers`) execute 2% to 5% more
  instructions with Clang, in about the same time.
- **Loading in C++17 became slightly slower on this branch** since the
  measurements of 2026-12-24, but is still far ahead of `master`: see
  section 3.
- **The output did not change:** every build writes byte-identical buffers for
  all 19 workloads.
- **Compiling wide structs** is 8.2× as fast with reflection and
  6.8× as fast in C++17 (`-O2`).
- **Type hashes are constants** with GCC 12 or newer, in C++17 too. A file that
  uses them compiles 7.7× as fast in C++17 and 4.0× as fast with reflection.

One cost remains: including the header takes about twice as long in C++26 as in
C++17. It does on `master`, too.

Geometric mean of the speedup in wall time over `master` C++17:

| Build | Save, `-O2` | Load, `-O2` | Save, `-O3` | Load, `-O3` |
|---|---:|---:|---:|---:|
| master C++26 | 1.03× | 1.03× | 0.97× | 1.04× |
| reflection C++17 | 1.70× | 3.76× | 1.62× | 2.73× |
| reflection C++26, packs | 1.70× | 3.89× | 1.62× | 2.83× |
| reflection C++26, engine | 2.48× | 7.27× | 2.33× | 6.11× |
| reflection C++17, Clang | 1.39× | 2.22× | 1.44× | 2.26× |

"Packs" is the C++26 build without `-freflection`. The Clang row compares with
`master` C++17 compiled by Clang. The load columns leave out
`pods` and `indexed-pods`, whose constant-time load with reflection would
dominate the mean. The save columns leave out `rtree-file`, the only workload
that saves to a file.

## 2. Wall time at `-O2`

Time for one operation on the whole data set; "gain" is `master` C++17 divided
by the build. Section 6 describes the workloads.

### Save

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 81.7 ms | 59.8 ms | 50.3 ms | 1.4× | 1.6× |
| pods-big-endian | 81.2 ms | 59.8 ms | 57.9 ms | 1.4× | 1.4× |
| recs | 38.2 ms | 33.0 ms | 32.4 ms | 1.2× | 1.2× |
| forest | 27.5 ms | 22.8 ms | 3.77 ms | 1.2× | 7.3× |
| forest-deep-check | 25.8 ms | 22.4 ms | 3.60 ms | 1.1× | 7.2× |
| msg | 39 ns | 24 ns | 22 ns | 1.6× | 1.8× |
| msg-version | 475 ns | 26 ns | 24 ns | 18.1× | 19.5× |
| msg-version-integrity | 531 ns | 87 ns | 88 ns | 6.1× | 6.0× |
| msg-static-version | 41 ns | 26 ns | 24 ns | 1.6× | 1.7× |
| strings | 2.92 ms | 1.92 ms | 1.83 ms | 1.5× | 1.6× |
| deep-nesting | 1.86 ms | 1.16 ms | 1.12 ms | 1.6× | 1.7× |
| raw-pointers | 6.45 ms | 5.80 ms | 5.46 ms | 1.1× | 1.2× |
| hash-map | 1.65 ms | 1.25 ms | 0.44 ms | 1.3× | 3.7× |
| hash-map-strings | 1.66 ms | 1.27 ms | 1.20 ms | 1.3× | 1.4× |
| indexed-pods | 31.6 ms | 23.8 ms | 5.65 ms | 1.3× | 5.6× |
| ints-big-endian | 8.44 ms | 7.22 ms | 7.12 ms | 1.2× | 1.2× |
| wide-strings | 3.12 ms | 1.26 ms | 1.24 ms | 2.5× | 2.5× |
| rtree | 7.93 ms | 8.38 ms | 8.36 ms | 0.9× | 0.9× |
| rtree-file | 181 ms | 11.7 ms | 11.7 ms | 15.5× | 15.5× |

### Load

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 81.8 ms | 9.76 ms | 230 ns | 8.4× | constant time |
| pods-big-endian | 73.8 ms | 8.88 ms | 2.93 ms | 8.3× | 25.2× |
| recs | 29.9 ms | 5.14 ms | 2.36 ms | 5.8× | 12.7× |
| forest | 15.3 ms | 2.38 ms | 0.80 ms | 6.4× | 19.1× |
| forest-deep-check | 27.4 ms | 4.39 ms | 0.80 ms | 6.3× | 34.5× |
| msg | 61 ns | 25 ns | 25 ns | 2.4× | 2.4× |
| msg-version | 534 ns | 27 ns | 24 ns | 19.8× | 22.6× |
| msg-version-integrity | 531 ns | 87 ns | 83 ns | 6.1× | 6.4× |
| msg-static-version | 70 ns | 27 ns | 24 ns | 2.6× | 2.9× |
| strings | 4.49 ms | 1.41 ms | 1.48 ms | 3.2× | 3.0× |
| deep-nesting | 4.31 ms | 0.86 ms | 0.56 ms | 5.0× | 7.7× |
| raw-pointers | 6.50 ms | 1.31 ms | 1.00 ms | 5.0× | 6.5× |
| hash-map | 4.01 ms | 1.24 ms | 0.48 ms | 3.2× | 8.4× |
| hash-map-strings | 2.19 ms | 0.99 ms | 0.96 ms | 2.2× | 2.3× |
| indexed-pods | 20.2 ms | 2.67 ms | 250 ns | 7.6× | constant time |
| ints-big-endian | 3.48 ms | 3.48 ms | 1.30 ms | 1.0× | 2.7× |
| wide-strings | 3.78 ms | 3.27 ms | 0.44 ms | 1.2× | 8.7× |
| rtree | 0.54 ms | 0.32 ms | 0.13 ms | 1.7× | 4.1× |

- The `msg` rows measure one small message. Each load is timed on its own, so
  about 20 ns of the time is the clock, and the real gain is larger than shown.
- Versioned messages gain most because the type hash is no longer computed for
  every message.
- Each save also copies the finished buffer once, in every build. This hides
  part of the gain, mostly for large vectors such as `pods` and `recs`.
- Saving `rtree` to memory depends on the size of the tree. This one, with
  18 MB, is just larger than the 16 MB cache of the CPU, and copying it takes
  most of the time. Measured without the copy of the finished buffer, saving in
  C++17 is 1.9× as fast as on `master` with 2 MB, 1.2× with 11 MB, about equal
  with 18 MB and 1.1× with 54 MB.
- In `rtree-file`, every small write on `master` is a seek, too. A node now
  needs at most four writes instead of about 65.

## 3. Instructions at `-O2`

Instructions executed in user space. They hardly vary between runs, so they
show small differences better than wall time does.

### Save

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 460.5 M | 184.5 M | 14.5 M | 2.5× | 31.8× |
| pods-big-endian | 478.5 M | 198.5 M | 162.5 M | 2.4× | 2.9× |
| recs | 164.4 M | 97.4 M | 67.1 M | 1.7× | 2.5× |
| forest | 257.3 M | 219.0 M | 65.6 M | 1.2× | 3.9× |
| forest-deep-check | 257.4 M | 218.4 M | 61.6 M | 1.2× | 4.2× |
| msg | 670 | 507 | 461 | 1.3× | 1.5× |
| msg-version | 7,979 | 593 | 544 | 13.5× | 14.7× |
| msg-version-integrity | 8,554 | 1,149 | 1,100 | 7.4× | 7.8× |
| msg-static-version | 775 | 593 | 544 | 1.3× | 1.4× |
| strings | 37.1 M | 24.4 M | 24.4 M | 1.5× | 1.5× |
| deep-nesting | 31.2 M | 20.7 M | 18.8 M | 1.5× | 1.7× |
| raw-pointers | 83.1 M | 76.2 M | 69.8 M | 1.1× | 1.2× |
| hash-map | 16.7 M | 12.3 M | 0.6 M | 1.4× | 27.2× |
| hash-map-strings | 18.9 M | 14.1 M | 12.9 M | 1.3× | 1.5× |
| indexed-pods | 212.5 M | 128.5 M | 3.6 M | 1.7× | 58.8× |
| ints-big-endian | 98.6 M | 47.4 M | 47.3 M | 2.1× | 2.1× |
| wide-strings | 67.9 M | 12.5 M | 12.6 M | 5.4× | 5.4× |
| rtree | 14.2 M | 5.8 M | 5.8 M | 2.5× | 2.5× |
| rtree-file | 55.0 M | 3.5 M | 3.5 M | 15.6× | 15.7× |

### Load

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 1138.0 M | 264.0 M | 379 | 4.3× | constant time |
| pods-big-endian | 948.0 M | 256.0 M | 48.0 M | 3.7× | 19.7× |
| recs | 408.0 M | 146.4 M | 55.1 M | 2.8× | 7.4× |
| forest | 219.5 M | 62.5 M | 20.0 M | 3.5× | 11.0× |
| forest-deep-check | 353.5 M | 118.5 M | 20.0 M | 3.0× | 17.7× |
| msg | 998 | 509 | 403 | 2.0× | 2.5× |
| msg-version | 8,209 | 523 | 404 | 15.7× | 20.3× |
| msg-version-integrity | 8,668 | 1,000 | 881 | 8.7× | 9.8× |
| msg-static-version | 999 | 523 | 404 | 1.9× | 2.5× |
| strings | 68.8 M | 37.4 M | 32.4 M | 1.8× | 2.1× |
| deep-nesting | 59.6 M | 24.0 M | 15.0 M | 2.5× | 4.0× |
| raw-pointers | 90.6 M | 37.8 M | 24.9 M | 2.4× | 3.6× |
| hash-map | 56.9 M | 20.7 M | 5.1 M | 2.7× | 11.1× |
| hash-map-strings | 34.5 M | 20.9 M | 18.5 M | 1.7× | 1.9× |
| indexed-pods | 284.5 M | 72.0 M | 379 | 4.0× | constant time |
| ints-big-endian | 105.0 M | 95.0 M | 30.0 M | 1.1× | 3.5× |
| wide-strings | 92.0 M | 79.4 M | 11.5 M | 1.2× | 8.0× |
| rtree | 14.1 M | 5.2 M | 0.7 M | 2.7× | 19.2× |

The following compares older measurements, of 2026-12-24 and of `5883141`:
the C++17 build executes 2% to 20% more instructions
in 10 of the 17 loads: `pods-big-endian` 214.0 M → 256.0 M, `raw-pointers`
32.9 M → 37.8 M, `recs` 124.5 M → 140.4 M, the others below 8%. The commit
"Check loaded containers and detect overloads reliably" (`25d9f8e`) causes all
of it: the commit before still has the old numbers. Saving in C++17 and the
C++26 engine did not change (every row is within 0.5% of the old one).

## 4. Wall time at `-O3`

`master` gains more from `-O3` than `reflection` does, so the differences are
smaller.

### Save

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 79.8 ms | 59.8 ms | 50.4 ms | 1.3× | 1.6× |
| pods-big-endian | 78.1 ms | 59.7 ms | 58.0 ms | 1.3× | 1.3× |
| recs | 35.6 ms | 32.8 ms | 32.2 ms | 1.1× | 1.1× |
| forest | 26.0 ms | 22.9 ms | 3.56 ms | 1.1× | 7.3× |
| forest-deep-check | 25.5 ms | 22.6 ms | 3.56 ms | 1.1× | 7.2× |
| msg | 35 ns | 24 ns | 22 ns | 1.5× | 1.6× |
| msg-version | 430 ns | 26 ns | 26 ns | 16.9× | 16.6× |
| msg-version-integrity | 486 ns | 87 ns | 87 ns | 5.6× | 5.6× |
| msg-static-version | 37 ns | 25 ns | 26 ns | 1.5× | 1.4× |
| strings | 2.54 ms | 1.83 ms | 1.90 ms | 1.4× | 1.3× |
| deep-nesting | 1.69 ms | 1.19 ms | 1.08 ms | 1.4× | 1.6× |
| raw-pointers | 6.31 ms | 5.67 ms | 5.25 ms | 1.1× | 1.2× |
| hash-map | 1.56 ms | 1.25 ms | 0.49 ms | 1.2× | 3.2× |
| hash-map-strings | 1.53 ms | 1.22 ms | 1.21 ms | 1.3× | 1.3× |
| indexed-pods | 30.3 ms | 24.7 ms | 5.66 ms | 1.2× | 5.4× |
| ints-big-endian | 8.66 ms | 7.22 ms | 7.15 ms | 1.2× | 1.2× |
| wide-strings | 3.04 ms | 1.23 ms | 1.23 ms | 2.5× | 2.5× |
| rtree | 7.87 ms | 8.42 ms | 8.37 ms | 0.9× | 0.9× |
| rtree-file | 180 ms | 11.7 ms | 11.7 ms | 15.4× | 15.4× |

### Load

| Workload | master C++17 | reflection C++17 | reflection C++26 | C++17 gain | C++26 gain |
|---|---:|---:|---:|---:|---:|
| pods | 50.6 ms | 17.1 ms | 301 ns | 3.0× | constant time |
| pods-big-endian | 79.9 ms | 8.27 ms | 2.93 ms | 9.7× | 27.3× |
| recs | 16.1 ms | 6.24 ms | 1.43 ms | 2.6× | 11.2× |
| forest | 8.16 ms | 3.38 ms | 0.90 ms | 2.4× | 9.1× |
| forest-deep-check | 22.1 ms | 3.78 ms | 0.55 ms | 5.9× | 40.5× |
| msg | 42 ns | 27 ns | 24 ns | 1.6× | 1.8× |
| msg-version | 480 ns | 27 ns | 24 ns | 17.8× | 20.2× |
| msg-version-integrity | 512 ns | 86 ns | 84 ns | 5.9× | 6.1× |
| msg-static-version | 49 ns | 26 ns | 24 ns | 1.9× | 2.1× |
| strings | 2.26 ms | 1.15 ms | 0.86 ms | 2.0× | 2.6× |
| deep-nesting | 2.97 ms | 1.06 ms | 0.42 ms | 2.8× | 7.1× |
| raw-pointers | 3.96 ms | 1.37 ms | 0.99 ms | 2.9× | 4.0× |
| hash-map | 2.83 ms | 1.48 ms | 0.46 ms | 1.9× | 6.1× |
| hash-map-strings | 2.03 ms | 1.03 ms | 0.86 ms | 2.0× | 2.4× |
| indexed-pods | 13.6 ms | 4.43 ms | 130 ns | 3.1× | constant time |
| ints-big-endian | 3.48 ms | 3.47 ms | 1.30 ms | 1.0× | 2.7× |
| wide-strings | 3.79 ms | 3.35 ms | 0.45 ms | 1.1× | 8.3× |
| rtree | 0.39 ms | 0.30 ms | 0.13 ms | 1.3× | 3.0× |

## 5. Compile time and code size

One file with 30 generated structs with 50 to 80 members each
(`tools/bench/wide_structs.py`). "G" is 10⁹ instructions.

### Saving and loading, `-O2`

| Build | CPU time | Peak memory | Compiler instructions | Code size |
|---|---:|---:|---:|---:|
| master C++17 | 30.9 s | 3,347 MB | 212.7 G | 184 kB |
| master C++26 | 33.8 s | 4,010 MB | 230.2 G | 199 kB |
| reflection C++17 | 4.5 s | 396 MB | 35.5 G | 180 kB |
| reflection C++26, packs | 4.5 s | 480 MB | 33.8 G | 155 kB |
| reflection C++26, engine | 3.8 s | 388 MB | 25.7 G | 58 kB |
| master C++17, Clang | 47.8 s | 4,602 MB | 294.5 G | 433 kB |
| reflection C++17, Clang | 4.1 s | 218 MB | 29.3 G | 376 kB |

### Saving and loading, `-O0`

| Build | CPU time | Peak memory | Compiler instructions | Code size |
|---|---:|---:|---:|---:|
| master C++17 | 38.0 s | 4,012 MB | 270.7 G | 6,947 kB |
| master C++26 | 43.2 s | 4,534 MB | 297.0 G | 6,957 kB |
| reflection C++17 | 2.6 s | 334 MB | 18.6 G | 408 kB |
| reflection C++26, packs | 2.8 s | 383 MB | 17.7 G | 302 kB |
| reflection C++26, engine | 2.8 s | 348 MB | 18.4 G | 109 kB |
| master C++17, Clang | 42.9 s | 4,577 MB | 244.4 G | 9,284 kB |
| reflection C++17, Clang | 1.6 s | 215 MB | 10.0 G | 545 kB |

### Type hashes only, `-O2`

| Build | CPU time | Peak memory | Compiler instructions | Code size |
|---|---:|---:|---:|---:|
| master C++17 | 8.8 s | 963 MB | 64.3 G | 76 kB |
| master C++26 | 10.3 s | 1,144 MB | 71.5 G | 75 kB |
| reflection C++17 | 1.1 s | 246 MB | 8.5 G | 11 kB |
| reflection C++26, packs | 1.5 s | 326 MB | 9.8 G | 11 kB |
| reflection C++26, engine | 2.2 s | 355 MB | 14.6 G | 11 kB |
| master C++17, Clang | 10.3 s | 1,286 MB | 74.5 G | 174 kB |
| reflection C++17, Clang | 1.2 s | 181 MB | 8.0 G | 42 kB |

GCC computes the hashes while it compiles, so the code only returns constants.
Clang computes each hash once at run time, from 19 kB of tables that the code
size does not include.

`WITH_VERSION` makes saving these structs 1.3 G more expensive to compile in
C++17, and 1.0 G with reflection. On `master` it is 18.9 G (GCC, `-O2`).

### Only including the header, `-O2`

| Build | CPU time | Peak memory |
|---|---:|---:|
| master C++17 | 0.55 s | 166 MB |
| master C++26 | 1.08 s | 280 MB |
| reflection C++17 | 0.59 s | 173 MB |
| reflection C++26, packs | 1.05 s | 283 MB |
| reflection C++26, engine | 1.20 s | 306 MB |

Most of the extra time in C++26 comes from the larger standard headers:
`master` has it as well.

## 6. Method

| | |
|---|---|
| CPU | AMD Ryzen 7 7840HS, 16 threads, `performance` governor |
| System | Linux 7.0 |
| Compiler | GCC 16.2.0, `-DNDEBUG`; Clang 23.1.2 where noted |
| Run time | `tools/bench/runtime.cc`, the same file for all builds, pinned to one core |
| Repetitions | builds interleaved; 4 rounds of 2 runs at `-O2` and at `-O3`; best time counts; the Clang builds are part of the same rounds |
| Variation | the slowest round was 3% above the best in the median row, and at most 17% in 95% of the rows |

Limits:

- One machine. Clang was measured only in C++17, MSVC not at all.
- The machine was not completely idle. Read differences in wall time below
  about 10% as equal, and use the instruction counts there.
- Compile times are single runs, with five compilers running in parallel. Only
  including the header was measured five times, one at a time (median). The
  instruction counts of the compiler do not depend on that.
- The constant-time loads have no meaningful factor: it grows with the size of
  the data.
- Older versions save what deleted `rtree` entries have left behind. The
  workloads clear it before saving, so that all builds write the same bytes.

Workloads:

| Workload | Data |
|---|---|
| pods | vector of 2,000,000 plain structs of 40 bytes |
| pods-big-endian | the same, saved as big endian |
| recs | 300,000 structs with a string, a vector and nested structs |
| forest | 500,000 `unique_ptr`s to small structs |
| forest-deep-check | the same with `DEEP_CHECK` |
| msg | one small message with a string |
| msg-version, -integrity, -static-version | the same with a type hash, a checksum or a static type hash |
| strings | 300,000 strings, a third of them short |
| deep-nesting | 20,000 structs with vectors in three levels |
| raw-pointers | graph of 100,000 nodes with two edges each |
| hash-map | 200,000 entries, integer to plain struct |
| hash-map-strings | 100,000 entries, string to integer |
| indexed-pods | vector of 500,000 `cista::indexed` structs |
| ints-big-endian | vector of 5,000,000 integers, saved as big endian |
| wide-strings | 100,000 UTF-16 strings |
| rtree | 500,000 integers with coordinates, a third of them deleted again |
| rtree-file | the same with 50,000, saved to a file |

## 7. How to reproduce

Run from a checkout of `reflection`. `master` has no
benchmark, so its headers are compiled with the benchmark of this branch.

```sh
tmp=$(mktemp -d)
git archive 4d94489 include | tar x -C "$tmp"
b=tools/bench/runtime.cc

g++-16 -std=c++17 -O2 -DNDEBUG -I"$tmp/include" $b -o "$tmp/master17"
g++-16 -std=c++17 -O2 -DNDEBUG -Iinclude $b -o "$tmp/reflection17"
g++-16 -std=c++26 -freflection -O2 -DNDEBUG -Iinclude $b -o "$tmp/reflection26"

for x in master17 reflection17 reflection26; do
  taskset -c 6 "$tmp/$x" --runs 3 > "$tmp/$x.txt"
done
python3 tools/bench/compare.py --baseline "$tmp/master17.txt" \
  "$tmp/reflection17.txt" "$tmp/reflection26.txt"

python3 tools/bench/wide_structs.py --cxx g++-16 --std c++17 --opt=-O2 \
  --op serialize+deserialize --perf --include "$tmp/include"
```
