using AquariusLang.Wasm;
using AquariusTests.Wasm;

namespace AquariusTests.Compiler;

/// <summary>Fast paths found by profiling app-shaped code (reports/drastic-perf-2026-11.md): integer `%` on values whose
/// type is known only at run time, cached resolution of builtin names (Hash, Math, ...) and module members, and typed
/// code that reads structs from untyped arrays or compares them with null. Each must give the unoptimized compiler's
/// results, errors included.</summary>
public class GenericFastPathTest
{
    private static readonly string[] Remainders = [
        "struct B { v; w } var f = function() { var b = B(-7, 3); var c = B(7.5d, 2); return [b.v % b.w, b.w % b.v, c.v % c.w, b.v % 2.5d]; }; f();",
        "var f = function() { var a = [10, 4, -9, -2147483648, -1]; var t = 0; for (var i = 0; i < 3; i++) { t = t + a[i] % a[(i + 1) % 3]; } return [t, a[3] % a[4]]; }; f();",
        "struct B { v; w } var f = function() { var z = B(5, 0); return z.v % z.w; }; f();",
        "struct B { v; w } var f = function() { var z = B(5, \"x\"); return z.v % z.w; }; f();",
        "var f = function() { var a = [7, 2.5, 3]; var t = 0; for (var i = 0; i < 3; i++) { t = t + a[i] % 2; } return [t, typeOf(t)]; }; f();",
    ];

    private static readonly string[] Names = [
        // A builtin module named in a loop, then shadowed by a declaration: later calls see the new binding.
        "var count = function() { var s = 0; for (var i = 0; i < 5; i++) { s += Hash.Len({\"a\": i, \"b\": 2}); } return s; }; var a = count(); var Hash = 7; var b = Hash; [a, b];",
        "struct M { Abs } var use = function() { return Math.Abs(-3); }; var first = use(); var Math = M(function(x) { return 9; }); [first, use()];",
        // Assigning a builtin's name without declaring it stays an error after the name was read.
        "var f = function() { var n = Hash.Len({}); Hash = 3; return n; }; f();",
        // Members of one module object and of another with the same member names.
        "var f = function() { var s = 0; for (var i = 0; i < 4; i++) { s += Array.Len([i, i]) + Hash.Len({\"k\": i}); } return s; }; f();",
        "var f = function() { var h = {}; var keys = [\"a\", \"b\", \"c\"]; for (var i = 0; i < 30; i++) { var k = keys[i % 3]; h[k] = Hash.Get(h, k, 0) + 1; } return [h[\"a\"], h[\"b\"], len(h)]; }; f();",
        // One member call site that sees a portable module, then a struct, then another portable module (its cache misses).
        "struct M { Get } var call = function(m) { var t = 0; for (var i = 0; i < 3; i++) { t = t * 10 + m.Get({\"a\": 1}, \"a\", 0); } return t; }; " +
        "[call(Hash), call(M(function(h, k, d) { return 9; })), call(Hash)];",
        "var call = function(m, x) { return m.Len(x); }; [call(Array, [1, 2, 3]), call(String, \"abcd\"), call(Hash, {\"k\": 1})];",
    ];

    private static readonly string[] Captures = [
        // A function scope with closures: uncaptured locals in slots, captured ones (and parameters) in its heap scope.
        "var run = function(n) { var data = Array.Make(n, 1); var hits = 0; var bump = function(k) { hits = hits + k; }; var sum = 0; " +
        "for (var i = 0; i < n; i++) { sum = sum + data[i] * 2; if (i % 10 == 0) { bump(1); } } return [sum, hits]; }; run(100);",
        "var outer = \"outer\"; var f = function() { var g = function() { return 1; }; var a = outer; var outer = \"inner\"; return [a, outer, g()]; }; f();",
        "var f = function() { var g = function() { return 1; }; return early; var early = 2; }; f();",
        "var f = function() { var x = 1; var read = function() { return x; }; var y = 10; y = y + 1; x = y; return [read(), y]; }; f();",
        "var f = function(p, q) { var get = function() { return p; }; var q = q + 1; p = 7; return [get(), q]; }; f(1, 2);",
        "var f = function() { var a = 1; var b = 2; var g = function() { var h = function() { return a; }; return h(); }; b = b + a; return [g(), b]; }; f();",
        "var f = function() { var list = []; for (var i = 0; i < 3; i++) { var k = i * 10; Array.Append(list, function() { return k; }); } var t = 0; for (var j = 0; j < 3; j++) { t += list[j](); } return t; }; f();",
        "var f = function() { var s = \"\"; var size = function() { return len(s); }; for (var i = 0; i < 50; i++) { s = s + \"ab\"; } var local = s + \"!\"; return [size(), len(local)]; }; f();",
    ];

    private static readonly string[] Structs = [
        // Typed code reading structs from an untyped array, comparing them with null, past the end (null) and a wrong type.
        "struct P { x: int; v: int } var sum = function(items: array, count: int): int { var t: int = 0; for (var i: int = 0; i < count; i++) { var p: P = items[i]; if (p != null) { t = t + p.x * p.v; } } return t; }; " +
        "var good = [P(x: 1, v: 2), P(x: 3, v: 4), null, P(x: 5, v: 6)]; [sum(good, 4), sum(good, 6)];",
        "struct P { x: int } struct Q { x: int } var first = function(items: array): int { var p: P = items[0]; return p.x; }; first([Q(x: 3)]);",
        "struct P { x: int } var first = function(items: array): int { var p: P = items[0]; return p.x; }; first([5]);",
        "struct P { x: int } var isNull = function(items: array): bool { var p: P = items[0]; return null == p; }; [isNull([null]), isNull([P(x: 1)])];",
    ];

    [RuntimeFact]
    public void IntegerRemaindersOfUntypedValuesMatchTheGenericEmitter()
    {
        var results = EmitterTiers.AssertSame(Remainders);
        Assert.Equal("[-1, 3, 1.5, -2]", results[0].Text);
        Assert.Contains("remainder by zero", results[2].Message);
    }

    [RuntimeFact]
    public void CachedBuiltinNamesAndModuleMembersFollowDeclarations()
    {
        var results = EmitterTiers.AssertSame(Names);
        Assert.Equal("[10, 7]", results[0].Text);
        Assert.Equal("[3, 9]", results[1].Text);
        Assert.Contains("Identifier not found", results[2].Message);
        Assert.Equal("[10, 10, 3]", results[4].Text);
        Assert.Equal("[111, 999, 111]", results[5].Text);
    }

    [RuntimeFact]
    public void FunctionsWithClosuresKeepUncapturedLocalsInSlots()
    {
        var results = EmitterTiers.AssertSame(Captures);
        Assert.Equal("[200, 10]", results[0].Text);
        Assert.Equal("[outer, inner, 1]", results[1].Text);
        Assert.Contains("Identifier not found: early", results[2].Message);
        Assert.Equal("[11, 11]", results[3].Text);
        Assert.Equal("[7, 3]", results[4].Text);
        Assert.Equal("[1, 3]", results[5].Text);
        Assert.Equal("30", results[6].Text);
        Assert.Equal("[100, 101]", results[7].Text);
    }

    [RuntimeFact]
    public void TypedCodeReadsStructsFromUntypedArraysNatively()
    {
        var results = EmitterTiers.AssertSame(Structs);
        Assert.Equal("[44, 44]", results[0].Text);
        Assert.Contains("expects P", results[1].Message);
        Assert.Contains("expects P", results[2].Message);
        Assert.Equal("[真, 假]", results[3].Text);
        var reasons = new List<string>();
        var previous = WasmCompiler.TierDiagnostics;
        WasmCompiler.TierDiagnostics = reasons.Add;
        try { new WasmCompiler().Compile(Structs[0]); }
        finally { WasmCompiler.TierDiagnostics = previous; }
        Assert.DoesNotContain(reasons, r => r.Contains("native: rejected"));
    }
}
