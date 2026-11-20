using AquariusLang.Wasm;
using AquariusTests.Wasm;

namespace AquariusTests.Compiler;

/// <summary>Per-operation fallback of the native tier (WasmNativeFunction.fallbacks): a fully typed function that uses
/// hashes, untyped arrays, values of any type or portable module members runs those operations through the generic
/// helper on the runtime's scratch frame (rt_nativeScratch), or through the helper's inline path, instead of leaving the
/// native tier. Results and errors must equal the unoptimized compiler's, and the functions must stay native.</summary>
public class NativeFallbackTest
{
    private static readonly string[] Programs = [
        // Hashes: literal, reads (present and absent), writes, Hash.Get/Has/Len, integer and string keys.
        "var count = function(n: int): int { var h = {}; for (var i: int = 0; i < n; i++) { h[i % 7] = Hash.Get(h, i % 7, 0) + 1; } " +
        "var t: int = 0; for (var k: int = 0; k < 9; k++) { if (Hash.Has(h, k)) { t = t + h[k] * (k + 1); } } return t + len(h); }; count(100);",
        "var words = function(n: int): int { var h = {\"a\": 1, \"b\": 2}; var keys = [\"a\", \"b\", \"c\"]; for (var i: int = 0; i < n; i++) { " +
        "var k: string = keys[i % 3]; h[k] = Hash.Get(h, k, 0) + i; } var c: int = h[\"c\"]; return c + Hash.Len(h); }; words(10);",
        // Values of any type: arithmetic with integers and doubles, comparisons, the truth of Booleans.
        "var mixed = function(n: int): double { var a = [1, 2.5d, 3, false, true]; var t: double = 0; for (var i: int = 0; i < n; i++) { " +
        "var v = a[i % 5]; if (v) { if (v != true) { var x: double = v * 2 + 1; t = t + x; } } } return t; }; mixed(23);",
        "var compare = function(): int { var a = [5, 2.5d, 7]; var c: int = 0; if (a[0] > a[1]) { c = c + 1; } if (a[1] <= a[2]) { c = c + 10; } " +
        "if (a[0] == 5) { c = c + 100; } if (a[2] % 4 == 3) { c = c + 1000; } return c; }; compare();",
        // Untyped arrays made by Array.Make, written with structs and read back through a struct annotation.
        "struct P { x: int; v: int } var run = function(n: int): int { var ps = Array.Make(10, 0); for (var j: int = 0; j < 10; j++) { ps[j] = P(x: j, v: 2); } " +
        "var t: int = 0; for (var i: int = 0; i < n; i++) { var p: P = ps[i % 10]; p.x = p.x + p.v; t = t + p.x; } return t; }; run(50);",
        // Members of a value of any type, and String module calls.
        "struct Q { name; size } var describe = function(): string { var items = [Q(name: \"x\", size: 3), Q(name: \"yy\", size: 4)]; var s: string = \"\"; " +
        "for (var i: int = 0; i < 2; i++) { var q = items[i]; s = s + q.name + String.From(q.size); } return s; }; describe();",
        // Errors raised by a fallback's helper, with the generic messages.
        "var bad = function(): int { var h = {}; var k = [1, [2]]; h[k[1]] = 3; return 0; }; bad();",
        "var mismatch = function(): int { var a = [\"text\"]; var n: int = a[0]; return n; }; mismatch();",
        "var divide = function(): int { var a = [7, 0]; var r: int = a[0] % a[1]; return r; }; divide();",
        "var arity = function(): int { return Hash.Get({}, 1); }; arity();",
    ];

    [RuntimeFact]
    public void TypedFunctionsRunHashesAndValuesOfAnyTypeNativelyWithGenericResults()
    {
        var results = EmitterTiers.AssertSame(Programs);
        Assert.Equal(402, results[0].Integer);
        Assert.Equal(18, results[1].Integer);
        Assert.Equal(80, results[2].Number);
        Assert.Equal(1111, results[3].Integer);
        Assert.Equal(525, results[4].Integer);
        Assert.Equal("x3yy4", results[5].Text);
        Assert.Contains("Unusable as hash key", results[6].Message);
        Assert.Contains("expects", results[7].Message);
        Assert.Contains("remainder by zero", results[8].Message);
        Assert.Contains("argument count", results[9].Message);
        var reasons = new List<string>();
        var previous = WasmCompiler.TierDiagnostics;
        WasmCompiler.TierDiagnostics = reasons.Add;
        // These stay native (the others leave it for operations outside the fallback, such as returning a value of any type).
        try { foreach (int i in new[] { 2, 3, 4 }) new WasmCompiler().Compile(Programs[i]); }
        finally { WasmCompiler.TierDiagnostics = previous; }
        Assert.DoesNotContain(reasons, r => r.Contains("native: rejected"));
    }

    [RuntimeFact]
    public void FallbacksGiveTheSameResultsUnderAnyQuantum()
    {
        foreach (string source in Programs.Take(6)) {
            int split = source.LastIndexOf(';', source.Length - 2);
            string printed = source[..(split + 1)] + " print(" + source[(split + 1)..].Trim().TrimEnd(';') + ");";
            string expected = WasmTestHost.Run(printed).Succeeded().Output;
            foreach (string quantum in new[] { "1", "7", "65536" })
                Assert.Equal(expected, WasmTestHost.Run(printed, new Dictionary<string, string> { ["AQUARIUS_FUEL_QUANTUM"] = quantum }).Succeeded().Output);
        }
    }
}
