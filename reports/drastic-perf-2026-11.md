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

## Findings that change the plan

- **The 2.6 s first launch of a built executable is not compilation.** A freshly written 65 MB executable takes 5 to
  6 s to start once, with or without its code precompiled; later starts take 20 to 60 ms. Shipping Wasmtime's compiled
  code beside the executable was built and measured: it saves about 35 ms on the first start only, so it was removed.
  The remaining lever is a smaller launcher (it links every default library).
- **Native AOT for the compiler is not available on Windows under the repository's rules**: .NET's Native AOT links
  with Microsoft's `link.exe` (rule 7 forbids MSVC). `aqua run hello.aqua` takes about 167 ms on a quiet machine
  (42 ms .NET start, about 75 ms compiling, 21 ms in the runtime), not the 330 ms measured during a benchmark run.
- **Integer-key hashes are memory-bound**: `hash_find` is 73% of the probe, spent in cache misses on the index and the
  pairs, not in hashing.
- **Typed struct code** still leaves the native tier when a loop's untyped array was guessed to hold another type (the
  probe's `Array.Make(1000, 0)` filled with structs); that needs the per-operation fallback of round B.
- **Closures and string building** are dominated by the call path (`call_closure`, `frame`, `run_callee`, `rt_call`:
  about half of the closure probe) and by captured scopes (quadratic `+` on a captured string), as the plan said; they
  need round A's structural changes.

## What remains

Round A (frames on the Wasm stack or a frame arena; per-variable capture), round B (per-operation fallback in the native
tier), round C (allocator nursery, hash layout) and round D (shared-memory parallel loops, SIMD) are unchanged from the
plan; each is several weeks of work with the full target matrix. The probes and the profiling recipe above are the
starting point for each.
