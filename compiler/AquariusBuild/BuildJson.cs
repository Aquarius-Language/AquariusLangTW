using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace AquariusLang.Build;

/// <summary>The entry an executable's overlay names (<see cref="ExecutableBundle"/>).</summary>
public sealed record ExecutableMetadata(string EntryPoint);

/// <summary>An exported web site's aquarius.json, read by web-glue/page/app.mjs: the program, its entry script and where
/// each asset is.</summary>
public sealed record WebSiteManifest(
    [property: JsonPropertyName("program")] string Program,
    [property: JsonPropertyName("entry")] string Entry,
    [property: JsonPropertyName("assets")] SortedDictionary<string, string> Assets);

/// <summary>The JSON the build writes and reads, serialized by generated code so the compiler needs no reflection (it is
/// published with Native AOT).</summary>
[JsonSerializable(typeof(ExecutableMetadata))]
[JsonSerializable(typeof(WebSiteManifest))]
internal sealed partial class BuildJson : JsonSerializerContext
{
    /// <summary>Indented, with non-ASCII paths written as they are (the web page reads the file, no HTML embeds it).</summary>
    public static BuildJson Site { get; } = new(new JsonSerializerOptions { WriteIndented = true, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
}
