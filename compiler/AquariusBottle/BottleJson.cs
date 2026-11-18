using System.Text.Json.Serialization;

namespace AquariusLang.Bottle;

/// <summary>The JSON records Bottle keeps (each cached package's package.json, a project's lock file), serialized by
/// generated code so the compiler needs no reflection (it is published with Native AOT).</summary>
[JsonSourceGenerationOptions(WriteIndented = true)]
[JsonSerializable(typeof(CachedBottle))]
[JsonSerializable(typeof(BottleLock))]
internal sealed partial class BottleJson : JsonSerializerContext;
