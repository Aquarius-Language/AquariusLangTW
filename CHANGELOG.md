# 變更紀錄 / Changelog

One version covers the language, the compiler, the CLI, the language server and the VS Code extension; see
[versioning](docs/versioning.md).

## Unreleased

- The native runtime uses our own build of Wasmtime ([docs/wasmtime.md](docs/wasmtime.md)): 52.0.1 instead of the official
  48.0.2, with faster code for calls with many arguments, chained conditions and rarely taken paths. Measured back to back
  on Windows and corrected for the drift of the other languages, the classic benchmarks take about 7% less time and the app
  benchmarks about 2% less. The untyped sieve, which takes 1 to 3 ms and varies a lot, got slower: 14-19% in
  three of its four measurements and 87% in the fourth.
  The engine keeps a smaller compiled copy of each program, small programs start sooner, and the Windows runtime is 36 MB
  instead of 66 MB. On Linux and Android, large heaps ask for huge memory pages.
- Graphics: `WGPU.Texture.Write(image[, x, y])` writes an image over part of a 2D `rgba8unorm` texture without going
  through an array of numbers, for pictures that change every frame (a video, a web page).

## 0.1.9

The release of 0.1.9, after its alpha (0.1.9a, below): everything listed here is new since 0.1.9-alpha.

Performance round (see the plan in reports/drastic-perf-2026-11.md):

Build:

- `aqua build --optimize` works from the released package: the toolchain installer finds the CMake toolchain files in
  the package's `sdk/` (it looked for the repository's `runtime/sdk/`), and on Windows it unpacks archives with the
  system's `tar.exe` (a GNU `tar` earlier on `PATH`, such as Git Bash's, read `C:` as a remote host). The
  ahead-of-time library is built before the executable, so a failed build no longer leaves an executable that cannot
  start.
- On macOS a fresh toolchain install (`scripts/install-toolchain.sh`, which `aqua build --optimize` runs on first use)
  no longer nests every archive one folder deeper (macOS `wc` pads its count with spaces), which left CMake missing.
- `scripts/publish-cli.ps1` takes the runtime packs from `AQUARIUS_NATIVE_BUILD` when it is set, where
  `build-runtime.ps1` installs them.
- On macOS `aqua well` finds `aqua_wellplay.app` beside `aqua` (the package holds the signed bundle; with the
  aqua_wellplay commit that builds it, `scripts/publish-cli.ps1` no longer fails on a Mac).
- On macOS the Java binding of a native library output (and every script) finds the pinned JDK: its archive keeps it
  in `Contents/Home` (`toolchain.json` `jdk.macos-arm64.home`), not at the top of its folder.
- `scripts/test-exports.ps1` runs on a Mac: the `[library]` test library `shapes` lists macOS and iOS, and the executable
  of an exported project is built as an `.app`. Every check passes on macOS and the iOS simulator (steps 1 to 3 of the
  Apple checklist in docs/native-libraries.md; a device run and CI remain).
- `install-toolchain.ps1 -Tools rust` unpacks the Rust archives on macOS (its bsdtar takes `--include`, not GNU tar's
  `--wildcards`).
- `scripts/publish-cli.ps1 -NativeAot` (and `build-release.ps1 -NativeAot`) publishes the compiler with .NET Native AOT:
  one native `aqua` executable that starts without loading .NET, so every command starts about 40 ms sooner and
  `aqua build` of a small program finishes about 4 times sooner. On Windows it needs Visual Studio's C++ build tools,
  whose linker .NET uses (CLAUDE.md rule 7 now allows that linker for this alone). The compiler no longer uses reflection:
  Bottle records, executable metadata and web manifests are written by generated JSON code (same files as before).

Tests:

- On the web and Android, a runtime error's location and call stack (standard error) no longer mix into the output the
  library tests compare: the web page keeps standard error apart (`window.aquarius.state.errors`) and `web-run.mjs` and
  `android-run.ps1` print it on standard error, like the desktop launcher.
- `graphics/wgpu_compute` samples a value that is a whole number on every GPU (it read 127 or 128).
- WGPU storage buffers work on the iOS simulator: they ask for the indirect usage only where the device runs indirect
  commands (a probe buffer at device creation decides; the simulator's Metal has none, and every `CreateBuffer` failed
  validation there since `DrawIndirect` came). `DrawIndirect` and `DispatchIndirect` say so on such a device.
- iOS simulator runs (`scripts/ios-run.ps1`) keep standard error apart from the output, like the desktop launcher, the
  web and Android: a runtime error's location and call stack no longer mix into the output the library tests compare.

Performance (generic code, every target):

- `%` of values whose types are known only when the program runs (struct fields, array elements) computes integer
  remainders inline. Builtin names (`雜湊` / `Hash`, `數學` / `Math`, ...) and module members (`Hash.Get`) are resolved
  once instead of on every access. Typed functions that read structs from `陣列` arrays (`變數 p: P = 項目[i]`) or compare
  structs with `空值` / `null` now run in the native tier. On the app-shaped probes of the benchmark project
  (`--suite app`): string-key counting 1.5x, integer-key hashes 1.4x and struct updates 1.3x faster than 0.1.9a.
- A function that creates closures keeps the locals no nested function names in frame slots; only its captured locals
  and parameters stay in its heap scope, so loops beside a closure run about 1.2x faster.
- Typed functions no longer leave the native tier for hashes, untyped arrays, values of any type or calls of `雜湊` /
  `Hash`, `字串` / `String` and `陣列` / `Array` members: those operations run the generic code's own helper from native
  code (same results and error messages). A typed loop over structs in an untyped array runs about 6x faster. The
  members of those modules are listed once, in `runtime/guest/modules.def`, which the runtime and the compiler read.
- Calls of portable module members in untyped code (`雜湊.取得(...)`) read the member through a cache at the call site,
  and allocation right after a collection carves the free run without leaving the inline path (string-key counting
  about 10% and binary trees about 5 to 10% faster).

Core library:

- New `System` / `系統` module, available everywhere without an import: `System.Exit(code?)` / `系統.結束(代碼?)`
  (also `System.exit`) ends the program with the exit code (0 when left out) on desktop (Windows, Linux, macOS) and
  mobile (Android, iOS). Nothing after the call runs; the runtime stops its loop and ends as a finished program does
  (libraries released, windows closed, output flushed), with no error reported. On the web and inside native library
  outputs it does not fail: it writes "System.Exit / 系統.結束 is not supported ..." to standard error and the program
  continues. See [the System module](docs/system.md).

## 0.1.9-alpha

The first alpha of 0.1.9 (written "0.1.9a" in prose; `0.1.9-alpha` wherever a semantic version is read). A project's
`aquarius = ">= 0.1.4, < 0.2"` accepts it: the compiler's own version is compared by precedence, so its prerelease
tag never makes a manifest fail.

Language:

- `匯出` / `export` (a contextual keyword) marks top-level `var`, `const` and `struct` declarations of the entry module
  as the exports of a native library, optionally with a public name: `export("distance") var distance = ...`.
  Exported functions are function literals (not async) whose parameters and result are annotated with exportable
  types (`int`, `long`, `float`, `double`, `bool`, `string`, typed number and Boolean arrays, exported structs with
  ASCII scalar or string fields). Elsewhere `export` is an ordinary name, and programs without it compile to the same
  bytes. Structs may declare a second name, like variables (`struct 點, Point { ... }`).

Runtime errors:

- A runtime error now shows where it happened: `file:line:column`, the source line with the failing part underlined
  (`~~~`, aligned for tabs and Chinese characters, multi-line expressions marked) and the call stack with function names,
  for every kind of error the runtime raises (in imported modules and native-tier functions too). The first line stays
  `ERROR: <message>` on standard output; the rest goes to standard error, coloured on terminals (not with `NO_COLOR` or
  redirected output). Compile errors show the source line too. Nothing is recorded while a program runs normally: the
  compiler writes an `aquarius.debug` section (sources and line tables) and compiled code stores the failing instruction
  only on the error path. `aqua build --no-debug-info` leaves the section out. See [runtime errors](docs/runtime-errors.md).

Native library outputs:

- Any project or `[library]` can also be built into a native library for other languages: `aqua build . --target
  <platform> --kind shared,static,object` (or an `[export]` table in `aqua.toml`), and `aqua export header` writes the
  C header alone. Windows and Linux build `.dll`/`.so`, static libraries and (Linux) objects with C, C++ and Rust
  bindings; Android an `.aar` per ABI with a Java binding (usable from Kotlin); the web a `.wasm` loaded by the glue's
  `loadLibrary()` with a `.d.ts`; macOS dylibs or frameworks and iOS xcframeworks with a Swift binding (built, but not
  verified on a Mac yet). Default libraries without windows link in; projects that import window libraries cannot be
  exported yet. See [native library outputs](docs/native-libraries.md).

Libraries:

- `graphics` (WGPU): compute shaders (`CreateCompute`, `Dispatch`, `DispatchIndirect`), read-write storage buffers
  (also in fragment shaders), storage textures and 3D volumes (`CreateVolume`), `DrawInstanced` and `DrawIndirect`,
  `buffer.RequestRead` / `TakeRead` (read back without waiting), render targets that share another target's depth
  (`ShareDepth`, `ClearDepth`), profiling (`WGPU.Stats`, `WGPU.NativeMs`, `device.Profile` / `ProfileScope` /
  `ProfileFrame` with GPU timestamps), the adapter's storage limits, monitors (`WGPU.Monitors`, `window.Monitor`),
  `window.Position`, `window.SetDisplayMode` / `DisplayMode` (windowed, borderless, exclusive full screen),
  `window.Maximized`, `window.ContentScale`, `CreateWindow` options `fullscreen` and `scaleToMonitor`, and
  `device.SetVSync`. All targets and dispatches record into one command encoder, user uniforms live in one ring
  buffer and bind groups are cached, so frames submit far less work.
- `saturn`: surfaces take a scale (UI zoom and device-pixel hosts), `TreeView` (a virtualized hierarchy with
  selection and drag and drop), `DockSpace` (tab groups that split, join and float, layouts kept as plain data,
  `DockRemove` / `DockInsert`), SplitView's `anchor: "second"`, and editor icons. Moving onto an `Immediate` widget
  ends the hover of what the pointer left.

Targets:

- Windows: the runtime is per-monitor DPI aware, and a maximized window stays inside its monitor's work area.
- Android: `aqua build --target android --orientation landscape|portrait|any` (default `any`).
- Web: graphics builds again (the device clock reads WASI's monotonic clock).

## 0.1.8

Targets:

- Targets come from one table, `targets.list` in `scripts/toolchain.json`. The scripts and CMake toolchain files read it
  (CMake gets `AQUA_OS` and `AQUA_KIND`), and the compiler's copy `RuntimeTarget` is checked equal to it by the
  architecture tests. Each `runtime/platform/<os>/platform.cmake` builds that OS's runtime. `macos-arm64` and
  `ios-arm64` are reserved: tools report them as planned instead of unknown. Builds of the existing targets are
  unchanged. See [adding a target](docs/adding-a-target.md).

Tools:

- `aqua_wellplay`: live windows. Every window a cell opens (`p.run`, SaturnUI, ImGui, Clay, WGPU, OpenGL,
  `Display.Sketch`) shows live in the cell's output instead of on the server's screen and takes the mouse, wheel,
  touch, keyboard, input method and clipboard there, through remote windows: the server relays each program's stream to
  the frontends over `/windows` without decoding frames, and the frontend paints it with a `RemoteWindow.Viewer` in a
  SaturnUI `Immediate` widget. Replayed cells' windows close at once, so replays never wait for them.
  `Display.Sketch(..., frames: 0)` and `Display.UI(..., frames: 0)` run until the window is closed.
- `aqua_wellplay`: Run all starts the kernel over (no replay of earlier cells), so execution counts restart at [1] on
  every Run all, as after Jupyter's restart and run all (`kernel/execute` takes `fresh`).
- `aqua_wellplay`: the page's memory no longer depends on how many notebooks are open or how large one output is:
  only the notebook on screen keeps decoded images, and a rich output over 32 MB of JSON is replaced by one line in
  the cell. With ten image-heavy notebooks open and run four times each, the page stays near 600 MB.

Runtime:

- Native objects never fill the runtime's resource table. They are freed by a garbage collection, which used to start
  for memory alone and to free them only between run slices, so programs that make many small native objects (a UI
  that paints with `Saturn.Painter` each frame: WellPlay at 250 % scale, after a few seconds) failed with "Native
  resource table capacity exceeded" and then "Not a function: native value". The host now asks for a collection after
  16,384 new native objects and reuses the freed slots at once; a full table reports its own error for methods too.
- Remote windows (SDK API 4, `aqua/remote_window.h`): with `AQUARIUS_REMOTE_WINDOW=host:port` (and
  `AQUARIUS_REMOTE_WINDOW_TOKEN`) the desktop runtime shows every window it opens on a viewer elsewhere instead of the
  screen, without a display: Processing, WGPU, OpenGL, ImGui, Clay and SaturnUI programs run unchanged. Frames go out
  as the 64-pixel tiles that changed, losslessly compressed (QOI), with at most two frames waiting for the viewer;
  input, the viewer's size and pixel density, the cursor, text input and the clipboard travel with them. The header is
  the single definition of the wire format, with the encoders and decoders both ends use. Renderers see the surface
  kind `AQUA_SURFACE_FRAMES` and present with `aqua_window_present`; OpenGL windows are read back on swap. Standard
  output printed before a window opens is written before the window is announced, so a reader of both sees them in
  order.
- Safe areas on every target (SDK API 5, `aqua_window_safe_area` in `aqua/window.h`): the edges system bars, notches
  and the home indicator cover, in logical units, and whether the soft keyboard shows. iOS reports the view's safe area
  (it reported zeros, so full-screen apps drew under the status bar), Android its window insets, the web the page's
  `env(safe-area-inset-*)` (the page now uses `viewport-fit=cover`), desktop windows zeros; mobile windows send a
  resize when it changes. It replaces Android's `aqua_android_insets`. Interaction's `SafeArea()` and the Input
  library use it, and Processing adds `safeArea()`.
- On the web, a deferred library call made inside a callback that runs synchronously (a Clay children function, an
  Interaction handler) fails with "cannot wait for an asynchronous operation on the web" as before, but the library's
  result arriving later is now dropped instead of resuming the finished callback: it used to trap with "function
  signature mismatch" (seen as `aqua_resolve <- network.wasm socket_task_run` when WellPlay sent window input from
  painting callbacks). A native function called that way that settles at once now returns its result.
- Memory no longer creeps up when multi-megabyte texts pass through native code again and again (WellPlay's frontend
  receiving Base64 images: about 150 MB more per run of a notebook with large images, until "RuntimeError:
  unreachable" at the 2 GiB ceiling). The heap carves small allocations from the smallest free run that fits instead
  of the largest, so survivors no longer split the runs large texts need; texts reach native code as one UTF-8 copy of
  their exact size (they were copied three times, once at three bytes per character) and come back decoded straight
  into the new text; and libc's pages on the web no longer count as live data when the collector sets its threshold. A
  web test that parses a 5.7 MB JSON text 400 times stays at 259 MB (it trapped at 2 GiB before).
- A program that does run out of memory ends with "Out of memory: the program's WebAssembly memory cannot grow any
  further (it holds at most 2 GiB)." instead of a bare WebAssembly trap; on the web the page shows it on standard error.
- Web pages show standard error and a stopped application in a panel at the bottom of the page instead of text over
  the application's canvas.

Libraries:

- Graphics: 32-bit float textures (`r32float`, `rgba32float`) are unfilterable on every target, as on iOS, many
  Android phones and some browsers: a shader that reads one only with `textureLoad` works everywhere (on the iOS
  simulator it failed validation), while sampling, `GenerateMipmaps` or presenting one fails with an error pointing to
  `rgba16float`. The device no longer turns on `float32-filterable` where the GPU offers it, so programs behave the
  same on every GPU.
- Graphics: `drawUI` draws text at the size it is rasterized at the screen's pixel density, and `uiTextMetrics`
  measures its box there too. Text painted in pieces placed by the advance of what precedes them (WellPlay's
  highlighted code cells) no longer overlaps or leaves gaps at 125% or 250% scaling in fonts with whole-pixel advances
  (細明體, Chrome's monospace for Traditional Chinese), where each piece was stretched to its box measured at 100%.
- Terminal: when a program has exited but a process it left running keeps its output open (a background child, or
  `WerFault.exe` after a crash), `Run`, `Wait` and `WaitAsync` return the exit code and the output so far after
  `max(1000, TimeoutMs)` ms instead of failing with `Child output streams did not close.`; WellPlay's kernel also shows
  any failed wait as an error in the cell instead of ending the server.
- Graphics: a Processing sketch whose window has no pixels yet when `size()` finishes (a web page still laying out its
  canvas) draws into a 1x1 target until the window has a size, instead of an invalid zero-size texture that made the
  first passes fail with "Invalid TextureView ... BeginRenderPass".
- `remotewindow` (new): `RemoteWindow` / `遠端視窗`, the remote window protocol on every target. `Viewer` decodes an
  application's windows into images or UI draw lists that update only the regions that changed (for SaturnUI's
  `Immediate`, `drawUI` and any renderer of the draw list) and sends input back, raw or as Interaction's events;
  `Relay` forwards whole messages between an application and viewers that come and go (a notebook server) and can
  close a window nobody should see; `Sender` lets any program show images on a viewer.
- `terminal`: the `Environment` option sets (or, with `null`, leaves out) environment variables for the child.
- `graphics`: windows whose surface is `AQUA_SURFACE_FRAMES` render offscreen and present each frame through the
  runtime, so they can be shown remotely.
- `graphics`: text keeps ink drawn outside its font's box. Each line is rasterized with a margin around its box, so an
  underscore below the descent (細明體/MingLiU, Chrome's monospace for Traditional Chinese, at some sizes and scales)
  shows instead of being cut off; boxes, layout and `textWidth` are unchanged.
- SaturnUI text fields: carets, selections and clicks use the measurer's new advance (`uiTextMetrics` returns
  `[width, ascent, descent, advance]`: the advance as `drawUI` really draws the text, at the screen's pixel density and
  without the box's 2-pixel overhang), so the caret sits between the drawn characters at any display scaling and in any
  font. Every platform's text layer reports the advance itself (`gfx_platform_text_advance`: Canvas, GDI, Pango and
  Android's `Paint`, replacing the per-platform padding), and Linux text now starts at the pen's origin like the others
  (Pango's ink to the left of it moved the drawn text right of its measured position). A click on a menu item counts
  even if a rebuild between its press and release moved the hit test. Immediate widgets get every Interaction field
  (`event.Fields()`, no copied list of fields), and the focused one now also gets input-method composition and commands
  (copy, paste, undo, ...).
- `interaction`: `event.Fields()` and `Interaction.Event(fields)` (events passed on as hashes become event objects
  again, so no UI code lists the fields: WellPlay's code cells failed with "Unknown field of EditorEvent: edit" on every
  arrow key because it did). The editing table adds word parts (Alt+Left/Right, Ctrl+Option on Apple targets;
  Ctrl+Alt+Backspace/Delete), the Windows Alt+Backspace undo, Apple's Ctrl+T, Ctrl+O and Ctrl+Y (with a kill buffer),
  and a code-editor layer carried as `codeEdit` (VS Code's defaults: move, copy and delete lines, open lines, comments,
  indent and outdent, select line, bracket jumps, scroll by a line). On the web the browser no longer acts on editing
  combinations while text is edited (Alt+Left used to go back). Pasting no longer arrives twice on the web (the
  browser's own insertion into the hidden text input is cancelled; the paste command reads the clipboard), and
  Windows' CR LF line ends become LF when pasted.
- `saturn`: failures stay contained. A painter, an `Immediate` widget or a builder that throws loses only its own part
  (recorded once in `surface.Errors()`; guarded by the new synchronous `Saturn.Contain`, never by an asynchronous try,
  which left pending tasks behind on every paint), so one failing widget never blanks the window (WellPlay's code
  cells turned the window white after Ctrl+A, Ctrl+C, Ctrl+V, Ctrl+Z, when the editor drew language-server markers on
  lines the undo had removed); layer stacks do the same per layer. WellPlay's outputs and frame use it too (they used
  `Network.Try`, which filled the native resource table after a cell ran).

## 0.1.7

Language:

- Declarative syntax for widget trees and components: trailing commas in arrays, calls, parameter lists and struct
  fields; struct field defaults (`struct Style { size: double = 14.0d; tags = [] }`, array and hash defaults copied
  per struct); positional arguments before named ones (`Text("Hi", weight: 700)`); parameter defaults and named
  arguments for functions (`var badge = function(label, tone = "accent") { ... }; badge("New", tone: "warn")`);
  `if`, `elif`/`else`, `for` and `...spread` elements in array literals (`[header, if (signedIn) profile else login,
  for (var i = 0; i < n; i++) row(i), ...footer]`); short functions `x => x * 2`, `(a, b = 1) => a + b` and
  `() => { ... }`. Callbacks from libraries may leave out parameters that have defaults.

- Constants: `常數 名稱 = 值;` / `const name = value;` declare a binding assigned once; assigning it again (`=`, `+=`,
  `++`) or declaring the name again in the same scope is a compile error. `常數` and `const` are keywords only where a
  declaration starts, so programs using them as names keep working. Typed functions and loops written after a constant
  initialized with a number or Boolean literal use the value directly. The language server hovers, completes and
  lists constants, and the VS Code grammar highlights them.
- The portable `數學` / `Math` module: `Abs`, `Sign`, `Min`, `Max`, `Clamp` (keeping the number type), `Floor`,
  `Ceil`, `Round` (halves away from zero), `Trunc` and their `*Int` variants, `Sqrt`, `Cbrt`, `Hypot`, `Pow`, `Exp`,
  `Log`, `Log2`, `Log10`, trigonometric and hyperbolic functions, `IsNaN`, `IsFinite`, `Fmod`, a seeded PCG32 generator
  (`Random`, `RandomInt`, `Seed`) and the constants `PI`, `E`, `TAU`, `Infinity`, `NaN`, with Chinese names
  (`平方根`, `正弦`, `次方`, `四捨五入`, `圓周率`, ...). Results follow IEEE 754 (no domain errors) and are bit-identical
  on every target: the transcendental functions are musl 1.2.5's libm, compiled into the guest runtime. Typed
  functions compile Math calls natively. Every application is about 39 KB larger. See [numbers](docs/math.md).
- Number literals: `1.5` and `1e-9` are doubles (unsuffixed decimals used to be a lexical error), `2.5e3f` and `2f`
  floats, `2d` a double, `0xFF` / `0b1010` integers (32-bit patterns), and `_` separates digits (`1_000_000`).
  `字串.解析數字` / `String.ParseNumber` reads number text exactly (an integer within 32 bits, else a double, or null).
- `%` on floats and doubles is the exact IEEE remainder (C `fmod`) in every tier: `1e17 % 3` is 1 (was 0), `-0.0 % 3`
  is -0 and `5 % Infinity` is 5 (was NaN).
- `字串.轉文字` / `String.From` prints numbers exactly like `印出` (`1E+17`, `1E-05`, `-0`, `1E+09` for floats) instead
  of JavaScript's style (`1e+21`, `1e-7`, `0`); both use one exact shortest-digit algorithm, and 印出's own output is
  unchanged.
- Integer bitwise operators `&`, `|`, `^`, `~`, `<<`, `>>`, `>>>` and `&= |= ^= <<= >>= >>>=`, with C#/JavaScript
  precedence and shift counts masked to 5 bits; non-integer operands are errors.
- 64-bit integers: `長整數` / `long` with `L` literals (`5000000000L`, `0xFFL`), `長整數(x)` / `long(x)`, `長整數[]`,
  `字串.解析長整數` / `String.ParseLong`. An int with a long gives a long, a long with a float or double a double; `+ - *`
  wrap like i64, comparisons are exact, bitwise operators mask shift counts to 6 bits, conversions saturate, longs print
  as plain decimals and `型別` gives `long`. `整數` / `int` stays 32-bit; an out-of-range int literal now suggests its
  `L` form. Generic compiled code computes proven longs inline as i64; the native tier does not take longs yet. The
  library SDK moves to API 3 (`AQUA_LONG`, `aqua_long`, `aqua_arg_long`, `aqua_return_long`); API 2 libraries still
  load.
- `arityOf` / `參數個數` gives the parameter count of a script or async function (-1 for native ones).
- Async functions and promises: `async function` / `非同步 函式` returns a promise and runs as its own task, `await` /
  `等待` waits for one (inside async functions and at a script's top level), and the `Promise` / `承諾` module adds `New`,
  `Resolve`, `Reject`, `All`, `AllSettled`, `Race`, `Any`, `Delay`, `Timeout`, `Then`, `Catch` and `Finally`. The words
  stay names wherever they start no async function or await, so existing programs keep working. Unhandled
  rejections are reported when the program ends. See [async functions and promises](docs/async.md).
- `&&` and `||` short-circuit: the right operand is skipped when the left one decides the result (`f != null &&
  f(x)`, `false && g()` no longer calls `g`). Programs whose right operands had no effects keep their output.

Tools:
- `aqua_wellplay` (new, `tools/aqua_wellplay`, its own repository as a submodule): AquariusLang notebooks in the spirit
  of JupyterLab. `aqua_wellplay [folder]` serves a folder over HTTP; the browser frontend (a SaturnUI app built for the
  web) edits `.ipynb` notebooks with Aqua_Embedded_LSP_Editor cells, and cells run on the desktop through the kernel,
  which streams text, errors and rich outputs (`Display`: Markdown, tables, charts, images, JSON, progress, updatable
  outputs) and shows a cell's last value as `Out[n]`. Light and dark themes, a file browser, Jupyter's shortcuts,
  autosave, interrupt and restart. The release builds `aqua_wellplay(.exe)` beside `aqua` (`scripts/publish-cli`
  builds every tool under `tools/`, and the release runs each tool's own tests). A menu bar (File, Edit, View, Run,
  Kernel, Help) and File › Examples: a gallery of 26 ready-to-run notebooks (language, numbers, async and network,
  Processing graphics, SaturnUI, ImGui and Clay). `aqua well ...` runs it. See
  [tools/aqua_wellplay](tools/aqua_wellplay/README.md).

Compiler and CLI:
- `aqua build --optimize` needs no OpenSSL: WABT's prebuilt `wasm2c` needed `libcrypto-3-x64.dll` on Windows (which
  its release does not ship; it only ran when Git's `mingw64/bin` was on `PATH`) and `libcrypto.so.3` on Linux. The
  installers now build `wasm2c` from WABT's pinned source with the pinned Clang (`scripts/build-wabt.cmake`, WABT's
  own PicoSHA2, the C++ runtime static) on every host, so it needs only the operating system.
- Compile errors carry their line and column: `main.aqua:2:14: message` (`CompilationException.Diagnostics`).
- `aqua run` takes a script inside a project folder that the project does not declare, running it with the project's
  libraries (it used to fail with `Source is not declared in project.sources.`; builds still require it).

Libraries:
- `terminal`: `Terminal.Start(executable, arguments, options)` returns a `Terminal.Process` whose output reaches
  `OnOutput` / `OnError` callbacks as it arrives (in order; a callback may be async and wait), with `Wait`,
  `WaitAsync`, `Kill` (the whole tree), `Running` and `Result`.
- `application`: `Application.Arguments()` / `啟動引數` returns the launch arguments as strings (command-line options).
- `graphics`: `loadImage(bytes)` decodes an encoded image held in memory.
- `saturn`: `Immediate` widgets take `ime()` (the input method follows their caret) and `focus(focused)`, get every
  Interaction field (modifiers, input-method phases) and let unused wheel turns scroll the view around them; new icons
  `play`, `fastForward`, `stop`, `refresh`, `save`, `trash`, `file`, `folder`, `notebook`, `sun`, `moon`, `code`,
  `text`, `copy`, `more`, `edit`.
- `saturn` (new): Saturn / 土星 lays out interfaces with Meta's Yoga (pinned upstream, compiled in) under Yoga's own
  API (`Saturn.Node`, `Saturn.Config`, every style property, measure/baseline/dirtied callbacks), CSS-named styles
  (`SetStyle`, `ReplaceStyle`) with CSS text inheritance and transitions, text with word and CJK line breaking, images,
  painting into the render-agnostic UI draw list, hit testing, `Saturn.Painter` and `Saturn.Combine`. Its `SaturnUI` /
  `土星介面` module adds Flutter-style widgets (layout, text, images, icons, buttons, checkboxes, switches, radios,
  sliders, text fields, dropdowns, tabs, dialogs, tooltips, scrolling and virtualized lists), themes and style sheets
  with state and breakpoint selectors, events through Interaction, surfaces that draw anywhere, `UI.Layers` that mix
  SaturnUI, ImGui and Clay with one input router, and `UI.RunApp`. See [saturn](libraries/saturn/README.md).
  `UI.MenuBar` (`Menu`, `MenuItem` with shortcut text, checks and disabled items, `MenuSeparator`) behaves like native
  menus: open on press, switch by hovering another title, a press outside closes it and goes no further, arrow keys,
  Enter and Escape; dropdowns follow the same modal rule (`surface.HasPopup()`). Scrolling follows the platform: the
  wheel goes to the innermost view that can still move and then to the one around it, horizontal views take the
  sideways wheel, a mouse's left drag never scrolls on a desktop while touch and pen pan, scrollbar thumbs drag and
  tracks page, the middle button autoscrolls on Windows, Linux and desktop browsers (pans on Apple platforms), and a
  release lost outside the window no longer leaves a view stuck to the pointer. Key releases no longer reach widgets
  as a second press, and `UI.RunApp` follows the window's size every frame.
  `TextField` is rebuilt on Interaction's `TextEditing`: the caret and selection come from the field's own text layout
  (`node.TextCaret` / `TextIndexAt`, so a custom font no longer puts the caret off the characters), the platform's
  editing keys (Ctrl or Option word moves, Shift selection, Home/End or Command+arrows, word deletes, undo grouping,
  the system clipboard, overwrite), double and triple presses, drag selection, a context menu, sideways scrolling,
  input-method composition and the caret at the platform's blink rate; new `multiline`, `maxLength`, `readOnly` and
  `autofocus`. Fast typing no longer loses characters (an older `value` never undoes an edit the application has not
  rebuilt with), and keys no longer rebuild the whole tree per event.
- `interaction`: `src/editing.def` says once what each key means in editable text on each platform; key events carry it
  as `edit` and `Interaction.EditAction(key, modifiers)` gives it for any key. The new `TextEditing` module implements a
  native text field's editing for any UI library (cluster-safe positions, words, lines, undo, clipboard, composition,
  pointer selection). Also `ClipboardText()` / `SetClipboardText(text)`, and every event's `conventions`.
- `imgui`: key releases from Interaction (`action: "release"`) were taken as presses, so keys stayed held; copy and
  paste use the system clipboard unless `SetClipboardHandlers` is given; `UseConventions` (applied by itself from the
  first Interaction event) sets double-click time, drag threshold, caret blinking and Mac-style editing.
- `imgui` (new): Dear ImGui 1.93.0 (docking branch) for any renderer: contexts fed by Interaction events, fonts with
  system CJK fonts merged, the widget API under Dear ImGui's names (editors return the new value), draw lists, docking,
  drag and drop, styles, and `Embed` items other UI libraries draw into. See [imgui](libraries/imgui/README.md).
- `clay` (new): Clay 0.14 layouts declared each frame (`Clay.Element`, `Clay.Text`, sizing, floating, scrolling,
  borders, images, embedded draw lists). See [clay](libraries/clay/README.md).
- `graphics`: `drawUI(list)` draws UI draw lists natively on sketches and canvases (rounded rectangles, borders,
  shadows, gradients, text, images, textured meshes and their textures, clips, transforms, opacity);
  `uiTextMetrics()` measures text as `drawUI` draws it; font names take `:<weight>` and `:italic` on every platform.
- Fix: `module.Struct(b: 1, a: 2)` filled the struct's fields in the order written; named arguments through a module
  member now match fields by name.

- Breaking: a library's `[[assets]]` `target` is now relative to its own `/bottles/NAME/` folder, like an asset with no
  `target`, so a library can no longer place files at the application root and two libraries (or a library and the
  application) declaring the same target no longer clash. A library that used a root-level target, such as
  `target = "native/plugin.dll"`, now finds it at `/bottles/NAME/native/plugin.dll`. The application's own targets are
  unchanged. A conflicting path error now names both declarations.
- Graphics: Processing's `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `exp`, `log`, `pow` and GLM's `Sin`,
  `Cos` run a vendored copy of musl's libm, so they equal `Math` bit for bit on every target (before, each target's C
  library computed them). Processing keeps its own conventions (`round` halves up, domain errors). `Models` uses
  `Math.Sqrt` instead of a Newton loop.
- Network: a Go-style server layer (`net/http`): `Handle("GET /items/{id}", handler)` patterns with optional methods,
  `{name...}` wildcards, the most specific route winning (literal over parameter over wildcard), `Group(prefix)` routers
  with their own middleware, wrapping middleware `function(request, writer, next)`, `ListenAndServe(":8080", routes)`,
  graceful `Shutdown(timeout)`, `StatusText`, `readTimeout` / `idleTimeout` options, writer `Error`, `NotFound`,
  `Write`, `AddHeader` and `File` (ETag, Last-Modified, byte ranges), request `Host`, `Proto`, `FormValue`, `Files`
  (multipart uploads) and `BasicAuth`. Listen accepts `host:port` and `:port`. Handlers and middleware may be async.
- Network: WebSocket subprotocols (`protocols` option, `UpgradeWebSocket([protocols])`, `Protocol` field) on native
  clients, servers and the browser; `RandomBytes(n)` (secure randomness) and `PageOrigin()` (the web page's origin).
- Network: a WebSocket Receive waits as long as the next message takes (the timeout option limits connecting and
  sending); server WebSockets no longer end when the upgrade request deadline passes.
- Network: every waiting function has a promise variant, `...Async` / `非同步...` (`GetAsync`, `ServeAsync`,
  `AcceptAsync`, `ReceiveAsync`, ...), on every target that has the function.
- New default library `interaction`: `Interaction` / `互動` turns window events into each platform's clicks (with
  click counts), drags with release velocity, long presses, pinches, context menu requests, back and forward,
  scrolling, zooming and keyboard commands, reports the platform's conventions (double-click time, touch slop,
  scrollbar style, dark mode, reduced motion, ...) and works with any graphics library (`Attach` a shared window or
  `Feed` raw events). `ScrollView`, `Navigation`, `ContextMenu` and `Focus` are written in AquariusLang on top of it.
- New default library `webframe`: `WebFrame` / `網頁框架` embeds other pages (iframes) in a web application's page,
  placed in the application's coordinates (web glue domain `frame`); other targets report it unsupported.
- Interaction: `text` and `composition` events (typed text and input-method composition) with session
  `TextInput(enabled)` and `TextRect(x, y, width, height)`, for text editors drawn by any graphics library.
  On the web a click keeps typing in the text input, and a window inside a frame no longer takes focus from the page
  around it when it opens. A full-screen canvas on a high-density display starts at the viewport's size instead of
  the screen's device pixels times the density again (which exceeded the GPU's texture limit).
- Interaction: `CursorArea(name, x, y, width, height, cursor)` / `RemoveCursorArea(name)` show a cursor shape (the
  text cursor over editable text) while the pointer hovers a rectangle and the arrow elsewhere; `composition` events
  carry the caret in the composed text (`cursor`), and `Feed` takes a composition's `phase`.
- SDK: `aqua_window_text_input_enabled(window)`. Processing's Escape no longer closes a sketch while another library
  (an editor) has text input on, nor on the web, where a page has no window to close; `run` ends without a value,
  so a script ending with it no longer prints `null`.
- Keypad keys with Num Lock off arrive as the navigation keys printed under them (Home, End, Page Up/Down, arrows, Insert,
  Delete) on Windows, Linux, Android and the web, for every library; the scancode stays the physical key. Android maps
  Home, End, Page Up/Down, Insert, the keypad, brackets, lock keys and Meta, and reports Meta, Caps Lock and Num Lock
  in `mods`. Processing adds `INSERT`, `HOME`, `END`, `PAGE_UP` and `PAGE_DOWN`. See [the input roadmap](docs/input-roadmap.md).
- Processing: text whose font renders wider at the screen's scale than at its measured size (細明體, which a `zh-Hant`
  page uses for `monospace`, rounds advances to whole pixels) is fitted to the box `textWidth()` reports, so full-width
  and Chinese text no longer runs into what follows it on high-density displays and editor carets stay on the text.
- Resizing and resolution changes: windows send `resize` when only their density changes too (web every poll, desktop
  on content-scale changes); Processing's `clip`, boxed `text` and filled shapes take empty and negative sizes (an empty
  fill draws nothing instead of failing with "Polygon has zero area."); `ScrollView.Place` clamps negative sizes.
- Exported web pages hide the empty output and error boxes, which covered the top of full-window canvases and took
  the pointer there.
- Processing's `platformWindow` and WGPU windows' `PlatformWindow` give other libraries the shared window object.
- Web glue domains `history` (the browser's back button) and `mediaquery` (`matchMedia`).
- ONNX: models up to 2 GiB (protobuf's limit) instead of 256 MiB, so YOLOX-X (396 MB) and other large models load.
- ONNX: models saved with external data (a small `.onnx` plus separate weight files, how models over 2 GiB are stored)
  open from files (weights read from the model's folder) and from the package (packaged weight files handed to ONNX
  Runtime from memory, on every target including the web).

Performance (typed code, desktop, large benchmark inputs; see `reports/csharp-parity-2026-11.md`):

- Self tail calls in typed functions are loops (Ackermann −25%); entry checkpoints use two branches instead of
  combined flags (Fibonacci −7%, N-Queens −9%); inlined leaves run no entry checkpoint of their own (spectral norm
  −16%); only loops that allocate poll for collections (matrix −26%, sieve −25%).
- Versioned loops: an innermost counted loop runs a copy without its per-iteration fuel check when the budget covers
  it, and without bounds checks on indices proven in range before the loop (matrix −28% together, spectral norm −11%,
  N-Queens −9%). Results, errors, budgets and yield points are unchanged.
- Arrays of up to four elements are one heap block (binary trees −11% to −17%).
- A long typed recursion (functions without loops) yields to other tasks every run slice again: it never yielded once
  its native budget went below zero, which could freeze the UI on web and Android. Costs Ackermann about 10% and typed
  binary trees 20–40% on desktop (collections now run during the recursion).
- `aqua build --target windows|linux --optimize true` compiles the application ahead of time: the pinned wasm2c
  translates the same `.wasm` to C and the pinned Clang compiles it into `app.aot.dll` / `app.aot.so` beside the
  executable, which the runtime pack's new `aquarius-aot` launcher runs (20–30% less time than Wasmtime across the
  benchmarks). The toolchain installs on first use (`scripts/toolchain.json` pins WABT). Chosen over WAMR by a
  bake-off; see the report.

SDK (API version 2): `aqua_define_async` registers a promise variant of a function; `aqua_object_member` gives a
method of a native object as a function value; `aqua_invoke_async` waits for a promise a callback returns. A deferred
call that settled before its function returned no longer leaves its caller waiting. The bulk array transfers
(`aqua_array_read_*`, `aqua_array_write_*`, `aqua_array_from_*`) ask the engine for guest memory once per call instead
of once per element: 2–3 times faster on million-element arrays (an image's bytes, a model's input tensor).

Docs: [native-like applications](docs/native-like-apps.md), the rules and checklist for drawn interfaces on every
platform.

## 0.1.6

Programs keep their meaning and output.

Runtime:

- Guest member reads on library classes (`p.frameCount`, `p.mouseX`) look the name up in a hash built once per class,
  instead of converting it and scanning every alias (about 7 times faster).

Processing library:

- Faster drawing: consecutive draws with the same state merge into one GPU draw, transforms run on the CPU, ellipses
  and arcs pick their segment count from their on-screen size, and `set()`, `loadPixels()`, `updatePixels()` and
  `BLUR` avoid needless readbacks and copies.
- More of Processing's API: the remaining blend modes, `blend()` / `blendColor()`, `DILATE` / `ERODE`, `copy()`,
  `background(image)`, `textureWrap()`, `frustum()`, `beginCamera()` / `endCamera()`, `hint()`, `applyMatrix()`,
  `rotate(angle, axis)`, primitive and group `PShape`s, `shapeMode()`, OBJ models in `loadShape()`, more `PVector`
  methods, date and time, the `nf*` / `hex` / `binary` / `str` / `trim` / `split` / `join` helpers, cursors,
  `windowTitle()`, `pixelDensity()`, `focused` and the key constants.
- `curvePoint()` / `curveTangent()` follow `curveTightness()`; `bezierDetail()` and `curveDetail()` no longer change
  ellipses.

## 0.1.5

Programs keep their meaning and output; they run faster.

Performance:

- Typed number and Boolean arrays are packed: an `整數[]` / `int[]` stores 4 bytes per element, `浮點數[]` / `float[]` 4,
  `雙精度[]` / `double[]` 8 and `布林[]` / `bool[]` 1, instead of a 16-byte value each.
- Fully typed functions and native loops run `陣列.追加` / `Array.Append` natively, and `陣列.建立` / `Array.Make` written
  straight into a typed array annotation builds the packed array directly.
- Fix: a pending garbage collection that stopped being due could keep every native loop on the slow path.

Runtime and libraries:

- Applications declare value ABI 3 (packed arrays). The runtime still runs applications built by 0.1.4; a 0.1.4 runtime
  refuses 0.1.5 applications with a clear message instead of misreading their arrays.
- The SDK's `aqua_array_set`, `aqua_array_push` and `aqua_array_write_*` return false for a value a typed array cannot
  hold (an integer still widens into a float or double array), instead of breaking the array's type.

## 0.1.4

Language:

- `空值` / `null` literal; struct-typed variables, parameters, results and fields accept it.
- `繼續` / `continue`.
- `字串[]` / `string[]` typed arrays; integers written to `浮點數[]` / `雙精度[]` elements widen like typed variables.
- Compound assignment and `++` on array elements, hash entries and struct fields (`表[i] += 1`, `計數[鍵]++`, `點.x++`),
  and writes through members (`物件.清單[0] = 值`).
- Loops may leave out any of their three parts (`迴圈 (;;)`); closures made in a loop keep their own iteration's value.
- `\"` and `\\` in strings; `-2147483648` literal.
- Fixes: a statement starting with `(`, `[`, `-` or `++` after an `如果` / `迴圈` block is its own statement; deep
  nesting is one parser error instead of a crash; duplicate parameters and invalid assignment targets are compile errors.
- `null`, `空值`, `continue` and `繼續` are now reserved words.

Tools:

- One version for everything: `aqua --version`, the language server's `serverInfo`, the VS Code extension (which warns
  about a server of another release) and `aquarius = ">= 0.1.4"` in `aqua.toml` projects and libraries.
- The language server and the editor grammar know the new keywords and write forms.

## 0.1.3

Typed annotations, number types, structs and `陣列` / `array`; the native tier and the desktop runtime JIT; bilingual
signature help in the language server.
