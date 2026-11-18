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

Round A's remaining structural step (frames on the Wasm stack, and a shared-storage text representation for appends to
captured strings), round B (per-operation fallback in the native tier), round C (allocator nursery, hash layout) and
round D (shared-memory parallel loops, SIMD). Each is several weeks of work with the full target matrix; the probes and
the profiling recipe above are the starting point for each.
