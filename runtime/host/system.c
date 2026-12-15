/* The System / 系統 module of the core library: the running program itself.

   System.Exit(code?) / 系統.結束(代碼?) ends the program with `code` (0 when left out) on targets whose program owns its
   process: desktop and mobile. The calling execution waits in the call forever, so nothing after it runs; the loop stops
   at once, without running other tasks or timers, and the platform layer closes windows, flushes output and ends with
   the code, exactly as when a program ends by itself. Nothing it interrupted is reported as an error.

   On the web a page cannot close itself, and a native library output (AQUA_EMBED) runs inside its host's process, which
   is not the program's to end: there Exit only writes a line saying it is not supported and returns, and the program
   goes on. */
#include "host.h"
#include <stdio.h>
#include <string.h>

static void system_exit(aqua_call *call) {
    int32_t code = aqua_has_arg(call, 0) ? aqua_arg_int(call, 0) : 0;
#if defined(AQUA_OS_WEB) || defined(AQUA_EMBED)
#if defined(AQUA_EMBED)
    const char *where = "inside a native library";
#else
    const char *where = "on the web";
#endif
    char text[256];
    int n = snprintf(text, sizeof text, "System.Exit / 系統.結束 is not supported %s (exit code %d ignored); the program continues.\n", where, (int)code);
    platform_write(2, text, n > 0 && (size_t)n < sizeof text ? (size_t)n : strlen(text));
#else
    aqua_runtime *rt = aqua_call_runtime(call);
    if (!rt->exit_requested) { rt->exit_requested = true; rt->exit_code = code; }
    rt->exiting = true;
    /* Never settled: the execution stops in this call. runtime_destroy frees it. */
    aqua_pending *pending = aqua_defer(call);
    if (!rt->exit_pending) rt->exit_pending = pending;
#endif
}

static aqua_class *system_module;

/* `System` / `系統` by name, like `Promise`: the module without an import. */
static void system_global(aqua_call *call) {
    aqua_value module = {AQUA_NATIVE, module_handle(aqua_call_runtime(call), system_module), 0};
    aqua_return(call, module);
}

void system_library(aqua_library *library, aqua_class *globals) {
    system_module = aqua_define_module(library, "System|系統");
    aqua_define_function(system_module, "Exit|exit|結束", system_exit, "|i");
    aqua_define_property(globals, "System|系統", system_global);
}
