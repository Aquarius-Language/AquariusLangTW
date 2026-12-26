# Wasmtime

The native runtime runs applications on our build of Wasmtime: a released version with a few additions that make the
code of AquariusLang programs faster. Its source is the `AquariusWasmtime` repository, whose `aquarius/README.md`
lists each change, how it was measured and how to add a platform. The C API is Wasmtime's own, so
`runtime/host/engine_wasmtime.c` would also build against an official release without
`wasmtime_config_memory_huge_pages_set`.

`scripts/toolchain.json` (`sdks.wasmtime`) pins the version and one SHA-256-checked SDK archive for each target. The
version is `<Wasmtime release>-aquarius.<build>`.

## Updating it

1. In `AquariusWasmtime`, make the change, raise `aquarius/version.txt` and run `aquarius/build-sdk.sh` for each target
   that `sdks.wasmtime` lists. It prints the lines to paste into `scripts/toolchain.json`.
2. Publish the archives under the `base` address of the pin. To try them first, put them into
   `.native-build/toolchains/`: `install-toolchain` checks and unpacks an archive that is already there instead of
   downloading it.
3. Run `scripts/build-runtime.ps1` and the tests, then the benchmarks.

## Settings

`shared_engine()` in `engine_wasmtime.c` is the only place that configures the engine:

- **No copy-on-write memory image.** A process instantiates its application once, so mapping an image costs more than
  copying the data, and the cached code of a small program shrinks from 3.8 MB to 0.7 MB.
- **Huge memory pages** on Linux and Android, for programs with large heaps. Other systems ignore the setting.
