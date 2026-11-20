using System;
using System.Collections.Generic;
using System.IO;
using System.Text.RegularExpressions;

namespace AquariusLang.Wasm;

/// <summary>The members of the portable modules 陣列 / Array, 雜湊 / Hash and 字串 / String and their builtin ids, from
/// runtime/guest/modules.def (the table the guest runtime builds its own from), so native code can call a member through
/// the generic call helper by id.</summary>
internal static class PortableModules
{
    // Kernels first: Load fills it while initializing Ids.
    private static readonly HashSet<int> Kernels = new();
    private static readonly Dictionary<(string Module, string Member), int> Ids = Load();

    private static Dictionary<(string, string), int> Load()
    {
        using var stream = typeof(PortableModules).Assembly.GetManifestResourceStream("AquariusLang.Wasm.modules.def")
            ?? throw new InvalidOperationException("The portable module table (runtime/guest/modules.def) is not embedded.");
        string text = new StreamReader(stream).ReadToEnd();
        var first = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (Match m in Regex.Matches(text, @"^AQUA_FAMILY\((\w+), (\d+)\)", RegexOptions.Multiline)) first[m.Groups[1].Value] = int.Parse(m.Groups[2].Value);
        var ids = new Dictionary<(string, string), int>();
        var rows = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (Match m in Regex.Matches(text, @"^AQUA_(ARRAY|KERNEL|HASH|TEXT_MORE|TEXT)\(""([^""]+)"", ""([^""]+)"", \d+, \d+\)", RegexOptions.Multiline)) {
            string family = m.Groups[1].Value;
            int id = first[family] + (rows[family] = rows.GetValueOrDefault(family, -1) + 1);
            string module = family switch { "ARRAY" or "KERNEL" => "Array", "HASH" => "Hash", _ => "String" };
            ids[(module, m.Groups[2].Value)] = id; ids[(module, m.Groups[3].Value)] = id;
            if (family == "KERNEL") Kernels.Add(id);
        }
        return ids;
    }

    /// <summary>The builtin id of a member of a portable module ("Array", "Hash" or "String"), or -1.</summary>
    internal static int Id(string module, string member) => Ids.TryGetValue((module, member), out int id) ? id : -1;
    /// <summary>Whether an id is an array kernel (Sort, Map, ...), which may call back into Aquarius code.</summary>
    internal static bool IsKernel(int id) => Kernels.Contains(id);
}
