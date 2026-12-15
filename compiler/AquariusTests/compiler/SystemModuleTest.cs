using AquariusTests.Wasm;

namespace AquariusTests.Compiler;

/// <summary>The System / 系統 module of the core library (runtime/host/system.c, docs/system.md): System.Exit ends the
/// program with its code on the native runtime, runs nothing after the call, stops other tasks and timers, and is never
/// reported as an error.</summary>
public class SystemModuleTest
{
    private static void Quiet(RunResult result)
    {
        Assert.DoesNotContain("ERROR", result.Output, StringComparison.Ordinal);
        Assert.DoesNotContain("ERROR", result.Error, StringComparison.Ordinal);
        Assert.DoesNotContain("rejection", result.Output, StringComparison.Ordinal);
    }

    [RuntimeFact]
    public void ExitEndsTheProgramWithItsCode()
    {
        var result = WasmTestHost.Run("""
            print("before", typeOf(System));
            System.Exit(3);
            print("after");
            """);
        Assert.Equal(3, result.ExitCode);
        Assert.Equal("before module\n", result.Output);
        Quiet(result);
    }

    [RuntimeFact]
    public void TheCodeDefaultsToZeroInBothLanguagesAndAliases()
    {
        var chinese = WasmTestHost.Run("印出(\"前\"); 系統.結束(); 印出(\"後\");");
        Assert.Equal(0, chinese.ExitCode);
        Assert.Equal("前\n", chinese.Output);
        Quiet(chinese);
        var lower = WasmTestHost.Run("print(1); System.exit(null); print(2);");
        Assert.Equal(0, lower.ExitCode);
        Assert.Equal("1\n", lower.Output);
        var imported = WasmTestHost.Run("var s = import(\"System\"); s.Exit(7);");
        Assert.Equal(7, imported.ExitCode);
    }

    [RuntimeFact]
    public void ExitStopsOtherTasksAndTimersAtOnce()
    {
        // The ticker would print every few milliseconds; the exiting task never resumes after its call.
        var result = WasmTestHost.Run("""
            var ticker = async function() { for (var i = 0; i < 1000; i++) { print("tick"); await Promise.Delay(5); } };
            var stopper = async function() {
                await Promise.Delay(1);
                print("stopping");
                System.Exit(4);
                print("not reached");
            };
            ticker();
            await stopper();
            print("main not reached");
            """);
        Assert.Equal(4, result.ExitCode);
        Assert.Equal("stopping", result.Lines[^1]);
        Assert.True(result.Lines.Count(line => line == "tick") <= 2, result.Output);
        Quiet(result);
    }

    [RuntimeFact]
    public void ExitInsideAnImportedModuleEndsQuietly()
    {
        var result = WasmTestHost.RunModules(new Dictionary<string, string> {
            ["main.aqua"] = "print(\"main\"); var m = import(currWorkingDir + \"/lib/quit.aqua\"); print(\"after import\");",
            ["lib/quit.aqua"] = "print(\"module\"); System.Exit(5); print(\"module after\");",
        }, "main.aqua");
        Assert.Equal(5, result.ExitCode);
        Assert.Equal("main\nmodule\n", result.Output);
        Quiet(result);
    }

    [RuntimeFact]
    public void TheFirstCodeStandsAndBadCodesAreArgumentErrors()
    {
        var unhandled = WasmTestHost.Run("""
            var lost = Promise.Reject("lost");
            System.Exit(6);
            System.Exit(8);
            """);
        Assert.Equal(6, unhandled.ExitCode);
        Quiet(unhandled);
        var wrong = WasmTestHost.Run("System.Exit(\"x\");");
        Assert.Equal(1, wrong.ExitCode);
        Assert.Contains("System.Exit: argument 1 must be an integer", wrong.Output, StringComparison.Ordinal);
    }
}
