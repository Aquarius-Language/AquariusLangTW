# The System module / 系統模組

`System` / `系統` is a module of the core library: every program can use it on every target, without `import` and
without declaring a library, like `Promise` / `承諾`. It is about the running program itself.

| Function | 函式 | What it does |
| --- | --- | --- |
| `System.Exit(code?)` | `系統.結束(代碼?)` | Ends the program with the exit code `code` (an integer, 0 when left out). `System.exit(code?)` is the same function. |

```aquarius
print("working");
System.Exit(3);           # the program ends here with exit code 3
print("never printed");
```

```aquarius
如果 (完成) { 系統.結束(); }
```

## What ending the program does / 結束程式時

- **Nothing after the call runs.** The execution that called it stops inside the call, whether it is the entry script, an
  async function, an imported module, or a callback (a frame or event handler, a timer).
- **The program stops at once.** Other waiting tasks, timers and callbacks do not run again; promises still pending stay
  unsettled.
- **It ends cleanly.** The platform layer finishes exactly as when the program ends by itself: libraries release their
  state, windows close, buffered output is written, and the process (desktop) or the activity (Android) or app (iOS)
  ends with the code.
- **It is not an error.** Nothing is reported for what the call interrupted (a callback, an import, an unhandled
  rejection elsewhere), and the exit code is the one given, not 1. If it is called again while the program is ending,
  the first code stands.
- **Exit codes:** on Linux, macOS and Android only the low 8 bits reach the parent process (0 to 255); Windows keeps
  the whole 32-bit value. Android logs `AQUARIUS_ANDROID_OK` for 0 and `AQUARIUS_ANDROID_ERROR` otherwise.

## Where it is not supported / 不支援的平台

A web page cannot close itself, and a [native library output](native-libraries.md) runs inside another program's
process, which is not the Aquarius program's to end. There `System.Exit` does not fail and does not stop anything: it
writes one line to standard error (the browser console on the web) and returns, and the program goes on:

```text
System.Exit / 系統.結束 is not supported on the web (exit code 3 ignored); the program continues.
```

Programs that should behave differently on the web can check `isWeb()` / `是網頁()` first.

## How it works / 原理

`runtime/host/system.c` registers the module in the core library. On desktop and mobile, `Exit` records the code
(`exit_code`, `exit_requested`) and sets the runtime's `exiting` flag, then defers its own result (`aqua_defer`) and
never settles it, so the guest suspends the calling execution in the call. The runtime's loop (`runtime_turn`) sees
`exiting` and returns -1 at once, which every platform layer already treats as the end of the program. An execution
that was waiting synchronously (an import, `aqua_invoke`) stops waiting and ends quietly; with `exit_requested` set the
host prints no error and keeps the requested code. On the web and in native library outputs (`AQUA_OS_WEB`,
`AQUA_EMBED`) the function only writes its message.
