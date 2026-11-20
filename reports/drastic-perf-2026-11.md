# Drastic performance round, November 2026

The plan ("Making AquariusLang drastically faster", 2026-11-18) found that typed numeric code is already close to Node
and C#, while app-shaped code (hashes, strings, closures, structs, calls) runs 2 to 150 times slower than Node. This
report records what the first round changed, what was measured, and what the plan's later rounds still have to do.

## How it was measured

- **App-shaped probes.** The benchmark project (`AquariusLang_PerformanceBenchmark`, branch `app-probes`) has a second
  suite, `run_benchmarks.py --suite app`: string building on a variable a closure can see, string-key and integer-key
  hashes, closures, struct updates and calls, in all five languages, with their own manifest, results and README, so the
  classic composite score keeps its history. On 0.1.9a (`--profile large`, warmed) AquariusLang scores about 10 on these
  against Node 100 and C# 54 (`results/app-baseline-0.1.9a`).
- **Profiles.** Generic code was profiled on Windows by building the program with `aqua build --optimize` and
  `CFLAGS=-g` (wasm2c names compiled functions `w2c_app_f<N>`, where N is the guest runtime's function index), sampling
  the running thread every millisecond with `StackWalk64`, and symbolizing with the pinned `llvm-symbolizer`. A copy of
  the guest runtime linked with `--strip-debug` instead of `--strip-all` keeps the names of the runtime's own functions
  at the same indices. The tools are development scratch, not part of the repository.

## What changed

| Change | Where | Effect (0.1.9a → now, best of 5, desktop) |
| --- | --- | --- |
| `aqua build --optimize` works from the released package: the toolchain installer finds `sdk/` toolchain files, uses the system `tar.exe` on Windows, and the AOT library is built before the executable | `scripts/toolchain.ps1`, `install-toolchain.*`, `ExecutableTarget.cs` | bug fix |
| Integer `%` of operands whose types are known only at run time computes inline | `WasmBodyEmitter.DynamicIntRemainder` | `rt_modulo` was 39% of the struct probe |
| Builtin names (`Hash`, `Math`, host modules) are resolved once per scope epoch; module members through a small cache | `runtime.c` `rt_load`, `module_member` | string-key hash 44.8 → 29.4 ms (1.5x) |
| Typed code reads structs from `陣列` arrays (checked in place, generic at the annotation otherwise) and compares structs with null | `WasmNativeFunction` CheckStruct, Equal | such functions now run natively |
| Closure calls with the exact argument count keep no variable-length array; `rt_call` tests closures first | `runtime.c` `call_closure` | no measurable change |

Probe results (ms, lower is faster):

| Probe | untyped 0.1.9a | untyped now | typed 0.1.9a | typed now |
| --- | ---: | ---: | ---: | ---: |
| hash_str | 44.8 | 29.4 | 43.7 | 31.6 |
| hash_int | 84.8 | 60.5 | 86.6 | 62.7 |
| struct_update | 73.2 | 56.8 | 87.2 | 79.2 |
| closure | 81.3 | 80.6 | 87.3 | 92.3 |
| string_build | 50.1 | 50.4 | 51.4 | 50.3 |
| calls | 6.0 | 6.0 | 6.0 | 6.0 |

## Native AOT compiler

`scripts/publish-cli.ps1 -NativeAot` (and `build-release.ps1 -NativeAot`) publishes `aqua` as one native executable
(about 11 MB) instead of the ReadyToRun .NET files. On Windows .NET links it with Visual Studio's `link.exe`, which
CLAUDE.md rule 7 now allows for this publish alone; every C/C++ binary is still built with the pinned Clang. To make it
safe, the compiler stopped using reflection: Bottle records, executable metadata and web manifests use generated JSON
code (the files are unchanged), and source ranges read tokens through an `ITokenNode` interface. Tomlyn is used only
through its untyped `TomlTable` model. The published package built and ran programs, executables, websites, projects
and Bottle restores, and its bundled `aqua_wellplay` tool built itself with it.

The benchmark project has Native AOT candidates (`--aquarius-aot`): the same programs built and run by that `aqua`, and
a README table of build and whole-process times. Workload times are unchanged, as expected (the compiler is not in the
timed part); the compiler's own times are not:

| Classic suite, `--profile large`, 5 repetitions | ReadyToRun `aqua` | Native AOT `aqua` |
| --- | ---: | ---: |
| Median `aqua build` of a benchmark | 254 ms | 48.5 ms |
| Median whole process, standard mode (`aqua run app.wasm`) | 193 ms | 91 ms |
| Median whole process, warmed mode | 296 ms | 207 ms |

## Library test failures fixed

- Web (25 cases) and Android (17): since the runtime-error locations change, the `-->` location and call stack (standard
  error) were merged into the output the tests compare. The web page now keeps standard error apart
  (`window.aquarius.state.errors`), and `web-run.mjs` and `android-run.ps1` print it on standard error, as the desktop
  launcher does.
- `graphics/wgpu_compute`: two colors were exactly 0.5 (127 or 128 depending on the GPU); the shader now produces whole
  numbers.
- Windows clipboard and webcam cases failed only inside the agent's sandboxed shell (`OpenClipboard` access denied);
  run from a normal terminal they pass.

Final gate: 1077 compiler tests pass; library tests pass on Windows and web (173 cases with devices) and Android (77).

## Round A

- **Capture variables, not scopes.** A function whose scope creates closures used to keep its whole scope dynamic. Now
  only the locals some nested function names (and the parameters) stay in the heap scope; every other local gets a frame
  slot (`WasmScopePlan.CapturedNames`). Loop scopes with closures stay dynamic (each iteration starts a fresh heap scope)
  and so does a module's top level (importers and hosts read it by name). A loop next to a closure in a function runs
  about 1.2x faster (40.8 to 33.3 ms in the test program).
- **Frame arena: measured and not kept.** A per-size LIFO pool of released frames (handed back to the heap before each
  collection) gave up to 8% on the struct probe, nothing measurable on closures, Fibonacci and Ackermann, and slowed
  binary trees (pooled blocks were withheld from the arrays allocated next). Under rule 9 it was removed. The call path
  that remains (`call_closure`, `frame`, `run_callee`, `rt_call`: about half of the closure probe) needs frames on the
  Wasm stack, materialized only when a call suspends: that is the structural part of the plan's item 2, not done here.
- **String building on a captured variable** is still quadratic: the variable is captured, so it stays a heap binding,
  and an in-place append is only safe where every load of the variable is known (promoted slots). Fixing it needs a text
  representation with shared storage (a rope or builder), not a scope change.

## Results

Ratios against Node.js from the same interleaved run (the machine was slower overall during the final run, every
language included, so ratios are the comparable figure). App suite, warmed, AquariusLang untyped ÷ Node:

| Probe | 0.1.9a | now | change |
| --- | ---: | ---: | ---: |
| hash_str | 6.9x | 4.2x | 1.65x faster |
| hash_int | 4.2x | 2.9x | 1.44x faster |
| struct_update | 24.9x | 18.8x | 1.32x faster |
| closure | 5.9x | 6.3x | unchanged (noise) |
| string_build | 340x | 378x | unchanged (noise) |
| calls | 0.8x | 1.0x | unchanged (noise) |

App-suite scores (Node = 100): untyped 11.0 → 14.2 standard, 9.8 → 11.1 warmed. Classic suite (C# = 100): untyped 49.2,
typed 66.5 standard; 43.9 and 57.5 warmed. Results: `AquariusLang_PerformanceBenchmark/results/20261118-140201-290329`
and `results/app/20261118-140948-930889`.

## Round B: per-operation fallback in the native tier

The native tier used to reject a whole typed function (or loop region) at the first operation it had no code for. Now
an operation on values native code holds runs the helper the generic body would call (`rt_index`, `rt_writeIndex`,
`rt_hash`, `rt_checkType`, `rt_member`, `rt_add`, ..., and `rt_call` of a portable module member) on the runtime's
scratch frame (`rt_nativeScratch`): the operands are written there as generic values, the helper's error (with its own
message) leaves through the native error handler, and the result is a value of any type, which may now live in slots
too. Integer arithmetic and comparisons, numeric comparisons, an annotation check the value already passes and a hash
read (`rt_nativeHashFind`) skip the helper. Only helpers that never call Aquarius code, suspend or collect run this way,
so semantics and errors stay those of the generic code (`NativeFallbackTest` compares both tiers, also under any fuel
quantum).

To call `雜湊` / `Hash`, `字串` / `String` and `陣列` / `Array` members by builtin id, their names and arities moved into
one table, `runtime/guest/modules.def` (X-macros, like `layout.def`): the guest runtime builds its tables from it (the
rebuilt `runtime.wasm` was byte-identical) and the compiler reads it (`PortableModules`).

Typed struct updates (`struct_update`, typed) went from 80 to 13.5 ms, now native end to end. Typed integer-key hashes
also run natively: without the inline paths they were slower than the generic code (102 against 69 ms); with them they
are about 10% faster. Typed
functions still leave the native tier for: returning a value of any type, `null` in an array literal, typed string arrays
(`字串[]`), and closures.

## Round C: allocation and hashes

Profiles: binary trees spends 42% of its time in `aqua_collect` (each collection marks the whole live tree), and
integer-key hash reads are memory-bound (two cache misses per lookup: the index slot, then the pair, whose layout hosts
read directly). What changed:

- A member function of a portable module (`雜湊.取得(...)`) in generic code is cached at its site like a struct field
  (the module and the binding index, valid because portable modules never change): string-key counting about 10% faster.
- After a collection, the free run being carved serves requests on the inline allocation path (a bump nursery without
  the out-of-line call): binary trees about 5 to 10% faster.
- Measured and not kept: letting garbage grow to twice the live size before a collection (no gain at the benchmark
  sizes, where the 8 MB floor decides).

Not done: a generational collector. Minor collections need a write barrier on every store of a reference into an older
object, in the generic emitter, the native tier, the JIT stencils, the AOT path and every host write (arrays and hashes
hosts mirror), which is a project of its own with the full target matrix.

A regression found by the benchmark run and fixed before the merge: allowing the fallback (and values of any type in
slots) in speculative clones of untyped functions let a clone displace their loop regions and JIT variants, which made
untyped sieve twice as slow. The fallback is now for fully typed functions only; every untyped benchmark compiles to the
same tiers as 0.1.9a (checked with `AQUARIUS_WASM_TIER_DIAGNOSTICS`).

## Results after rounds B and C

`--profile large`, 5 repetitions (`results/20261120-174343-993405`, `results/app/20261120-175000-370526`):

| Suite, score | 0.1.9a | after round A | after rounds B and C |
| --- | ---: | ---: | ---: |
| App (Node = 100), typed, standard / warmed | 10.6 / 9.8 | 12.8 / 9.6 | 18.8 / 13.9 |
| App (Node = 100), untyped, standard / warmed | 11.0 / 9.8 | 14.2 / 11.1 | 14.3 / 11.1 |
| Classic (C# = 100), typed, standard / warmed | 63.5 / 54.7 | 66.5 / 57.5 | 66.3 / 56.8 |
| Classic (C# = 100), untyped, standard / warmed | 45.2 / 41.0 | 49.2 / 43.9 | 50.6 / 45.2 |

Typed struct updates (warmed): 96 → 15 ms, now 5x slower than Node instead of 30x. The Native AOT compiler builds a
benchmark in 36 ms against 158 ms. Closures and string building are still unchanged (see What remains).

## Round D: parallel loops and SIMD (assessed, not built)

- **SIMD.** Element-wise loops over typed arrays (`c[i] = a[i] * k + b[i]` on `整數[]`, `浮點數[]`, `雙精度[]`) can be
  vectorized with results identical to the scalar code (the same IEEE operation per lane, no reordering; reductions such
  as sums cannot, since SIMD changes their order). The versioned loops' fast copy (`WasmLoopVersioning`) already proves
  the bounds and keeps fuel exact, so a vector prelude fits inside it. The blocker: `aqua build --optimize` and iOS
  translate the `.wasm` with wasm2c, whose SIMD output needs the SIMDe headers, which the pinned toolchain does not
  include. Since every target must run the same artifact (rule 11), SIMD first needs SIMDe pinned in
  `scripts/toolchain.json` and passed to the AOT CMake projects, verified on Windows, Linux, macOS and iOS.
- **Shared-memory parallel loops.** Threads today are isolated instances that copy their inputs. `Parallel.For` over typed
  arrays needs Wasm threads: a shared memory in every engine (Wasmtime's threads support, cross-origin isolation for
  `SharedArrayBuffer` on the web, with a single-thread fallback), per-thread runtime globals, and a guest runtime whose
  allocator and collector tolerate other threads (or loop bodies proven to allocate nothing, which the native tier can
  check). That is the multi-week project the plan described.

## Findings that change the plan

- **The 2.6 s first launch of a built executable is not compilation.** A freshly written 65 MB executable takes 5 to
  6 s to start once, with or without its code precompiled; later starts take 20 to 60 ms. Shipping Wasmtime's compiled
  code beside the executable was built and measured: it saves about 35 ms on the first start only, so it was removed.
  The remaining lever is a smaller launcher (it links every default library).
- **Integer-key hashes are memory-bound**: `hash_find` is 73% of the probe, spent in cache misses on the index and the
  pairs, not in hashing.
- **Typed struct code** still leaves the native tier when a loop's untyped array was guessed to hold another type (the
  probe's `Array.Make(1000, 0)` filled with structs); that needs the per-operation fallback of round B.

## What remains

- Frames on the Wasm stack, materialized only when a call suspends (closures and calls: about half of the closure probe).
- A text representation with shared storage, so appends to a captured string stop being quadratic.
- A generational collector (binary trees), and a hash index layout with fewer cache misses (needs a host ABI change).
- SIMD after SIMDe is pinned for wasm2c builds; shared-memory `Parallel.For` with Wasm threads.

The probes, the profiler recipe and the differential tests are the starting point for each.
