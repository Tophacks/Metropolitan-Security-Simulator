// SPDX-License-Identifier: Apache-2.0
// Reads the cooked Town12 packages of an official CARLA 1.0 release and writes what the converter in Tools/town12 needs.
// scan <paks> <usmap> <out.json> [substring]: every mesh placement of the map with its transform and material overrides.
// meshes <paks> <usmap> <out folder> <names.txt>: geometry of every level of detail, as meshes.bin and its index meshes.json.
// vehicle <paks> <usmap> <out folder> <blueprint>: the parts of a vehicle blueprint, and its skeletal body with one bone for each vertex.
// materials <paks> <usmap> <out folder> <names.txt> [max pixels]: parameters of every material, and its textures as PNG.
using System.Collections.Concurrent;
using System.Text.Json;
using CUE4Parse.FileProvider;
using CUE4Parse.MappingsProvider.Usmap;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Exports.Component.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Assets.Exports.SkeletalMesh;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Versions;
using CUE4Parse_Conversion.Dto;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;


using var provider = new DefaultFileProvider(args[1], SearchOption.TopDirectoryOnly, new VersionContainer(EGame.GAME_UE5_8), StringComparer.OrdinalIgnoreCase);
provider.MappingsContainer = new FileUsmapTypeMappingsProvider(args[2]);
provider.Initialize();
if (provider.UnloadedVfs.Any(r => r.IsEncrypted)) throw new InvalidOperationException("encrypted containers");
provider.Mount();
var json = new JsonSerializerOptions { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };
return args[0] switch
{
    "list" => List(),
    "scan" => Scan(),
    "meshes" => Meshes(),
    "vehicle" => Vehicle(),
    "materials" => Materials(),
    _ => throw new ArgumentException("unknown mode " + args[0]),
};

int List()
{
    File.WriteAllLines(args[3], provider.Files.OrderBy(f => f.Key).Select(f => f.Value.Size + " " + f.Key));
    return 0;
}

int Scan()
{
    var filter = args.Length > 4 ? args[4] : "/Maps/Town12/";
    var paths = provider.Files.Keys.Where(p => p.Contains(filter, StringComparison.OrdinalIgnoreCase) && p.EndsWith(".umap", StringComparison.OrdinalIgnoreCase)).Order().ToArray();
    var cells = new ConcurrentBag<object>();
    var types = new ConcurrentDictionary<string, int>();
    var omitted = new ConcurrentDictionary<string, int>();
    Parallel.ForEach(paths, new ParallelOptions { MaxDegreeOfParallelism = 3 }, path =>
    {
        try
        {
            var placed = new List<object>();
            var package = provider.LoadPackage(path);
            foreach (var export in package.GetExports())
            {
                if (export is not USceneComponent c) { types.AddOrUpdate("(" + export.ExportType + ")", 1, (_, n) => n + 1); continue; }
                types.AddOrUpdate(c.ExportType, 1, (_, n) => n + 1);
                if (c is not UStaticMeshComponent s) continue;
                try
                {
                    var mesh = MeshReference(s)?.ResolvedObject?.GetPathName();
                    if (mesh is null) { omitted.AddOrUpdate("no mesh", 1, (_, n) => n + 1); continue; }
                    if (!Inherited(s, "bVisible", true) || Inherited(s, "bHiddenInGame", false)) { omitted.AddOrUpdate("hidden", 1, (_, n) => n + 1); continue; }
                    var overrides = Inherited(s, "OverrideMaterials", Array.Empty<FPackageIndex?>()).Select(m => m is { IsNull: false } ? m.ResolvedObject?.GetPathName() : null).ToArray();
                    var world = World(s);
                    var rows = new List<double[]>();
                    if (s is UInstancedStaticMeshComponent inst) rows.AddRange(inst.GetInstances().Select(i => Row(i.TransformData * world)));
                    else rows.Add(Row(world));
                    object? spline = null;
                    if (s.ExportType.Contains("Spline", StringComparison.OrdinalIgnoreCase) && s.TryGetValue(out FStructFallback p, "SplineParams"))
                        spline = p.Properties.ToDictionary(x => x.Name.Text + (x.ArrayIndex > 0 ? x.ArrayIndex.ToString() : ""), x => x.Tag?.ToString());
                    placed.Add(new { mesh, type = s.ExportType, name = s.GetPathName(), actor = s.Outer?.ExportTypeOf(), overrides = overrides.Any(o => o != null) ? overrides : null, at = rows, spline,
                        forward = s.ExportType.Contains("Spline") ? s.GetOrDefault<int>("ForwardAxis") : 0 });
                }
                catch (Exception e) { omitted.AddOrUpdate(e.GetType().Name + ": " + e.Message[..Math.Min(80, e.Message.Length)], 1, (_, n) => n + 1); }
            }
            cells.Add(new { path, placed });
        }
        catch (Exception e) { omitted.AddOrUpdate("package " + e.GetType().Name, 1, (_, n) => n + 1); }
    });
    using var file = File.Create(args[3]);
    JsonSerializer.Serialize(file, new { packages = paths.Length, cells, types, omitted }, json);
    Console.WriteLine($"{paths.Length} packages; {cells.Count} read");
    foreach (var (k, n) in types.OrderByDescending(x => x.Value).Take(60)) Console.WriteLine($"{n,8} {k}");
    foreach (var (k, n) in omitted) Console.WriteLine($"omitted {n,8} {k}");
    return 0;
}

int Meshes()
{
    Directory.CreateDirectory(args[3]);
    var options = new ExportOptions();
    var index = new SortedDictionary<string, object>(StringComparer.Ordinal);
    var failed = new SortedDictionary<string, string>(StringComparer.Ordinal);
    using var bin = new BufferedStream(File.Create(Path.Combine(args[3], "meshes.bin")), 1 << 20);
    long at = 0;
    long Put<T>(T[] data) where T : struct
    {
        var start = at;
        var bytes = System.Runtime.InteropServices.MemoryMarshal.AsBytes<T>(data);
        bin.Write(bytes);
        at += bytes.Length;
        return start;
    }
    foreach (var name in File.ReadAllLines(args[4]))
    {
        try
        {
            var mesh = provider.LoadPackageObject<UStaticMesh>(name);
            using var dto = new StaticMeshDto(mesh, options);
            var lods = new List<object>();
            foreach (var lod in dto.LODs)
            {
                var v = lod.Vertices;
                lods.Add(new
                {
                    vertices = v.Length, screen = lod.ScreenSize, nanite = lod.IsNanite,
                    // centimetres to metres; Unreal's own axes are kept
                    position = Put(v.SelectMany(x => new[] { x.Position.X / 100f, x.Position.Y / 100f, x.Position.Z / 100f }).ToArray()),
                    normal = Put(v.SelectMany(x => new[] { x.Normal.X, x.Normal.Y, x.Normal.Z }).ToArray()),
                    uv = Put(v.SelectMany(x => new[] { x.Uv.U, x.Uv.V }).ToArray()),
                    uvs = lod.ExtraUvs.Select(set => Put(set.SelectMany(x => new[] { x.U, x.V }).ToArray())).ToArray(),
                    index = Put(lod.Indices), indices = lod.Indices.Length,
                    sections = lod.Sections.Select(s => new[] { s.MaterialIndex, s.FirstIndex, s.NumFaces }).ToArray(),
                });
            }
            index[name] = new { lods, materials = dto.Materials.Select(m => m.Material is { IsNull: false } x ? x.ResolvedObject?.GetPathName() : null).ToArray() };
        }
        catch (Exception e) { failed[name] = e.GetType().Name + ": " + e.Message; }
    }
    File.WriteAllText(Path.Combine(args[3], "meshes.json"), JsonSerializer.Serialize(new { meshes = index, failed }, json));
    Console.WriteLine($"{index.Count} meshes, {failed.Count} failed, {at / 1048576} MiB");
    foreach (var (k, e) in failed.Take(20)) Console.WriteLine($"failed {k}: {e}");
    return failed.Count == 0 ? 0 : 1;
}

int Vehicle()
{
    Directory.CreateDirectory(args[3]);
    var parts = new List<object>();
    USkeletalMesh? body = null;
    foreach (var export in provider.LoadPackage(args[4]).GetExports())
    {
        if (export.ExportType == "SCS_Node")
        {
            export.TryGetValue(out FPackageIndex template, "ComponentTemplate");
            parts.Add(new { node = export.Name, template = template?.ResolvedObject?.Name.Text, bone = export.GetOrDefault<FName>("AttachToName").Text,
                parent = export.GetOrDefault<FName>("ParentComponentOrVariableName").Text,
                children = export.GetOrDefault("ChildNodes", Array.Empty<FPackageIndex>()).Select(c => c.ResolvedObject?.Name.Text).ToArray() });
            continue;
        }
        if (export is not USceneComponent c) continue;
        var skeletal = c.GetOrDefault<FPackageIndex?>("SkeletalMeshAsset") ?? c.GetOrDefault<FPackageIndex?>("SkeletalMesh");
        if (skeletal is { IsNull: false }) body ??= skeletal.Load<USkeletalMesh>();
        var mesh = c is UStaticMeshComponent m ? MeshReference(m)?.ResolvedObject?.GetPathName() : skeletal?.ResolvedObject?.GetPathName();
        parts.Add(new { component = c.Name, type = c.ExportType, mesh, visible = Inherited(c, "bVisible", true) && !Inherited(c, "bHiddenInGame", false),
            overrides = Inherited(c, "OverrideMaterials", Array.Empty<FPackageIndex?>()).Select(x => x is { IsNull: false } ? x.ResolvedObject?.GetPathName() : null).ToArray(),
            at = Row(new FTransform(Inherited(c, "RelativeRotation", FRotator.ZeroRotator), Inherited(c, "RelativeLocation", FVector.ZeroVector), Inherited(c, "RelativeScale3D", FVector.OneVector))) });
    }
    if (body is null && args.Length > 5) body = provider.LoadPackageObject<USkeletalMesh>(args[5]);
    if (body is null) throw new InvalidDataException("no skeletal mesh");
    using var dto = new SkeletalMeshDto(body, new ExportOptions());
    using var bin = new BinaryWriter(File.Create(Path.Combine(args[3], "body.bin")));
    var lods = new List<object>();
    foreach (var lod in dto.LODs)
    {
        lods.Add(new { at = bin.BaseStream.Position, vertices = lod.Vertices.Length, indices = lod.Indices.Length,
            sections = lod.Sections.Select(s => new[] { s.MaterialIndex, s.FirstIndex, s.NumFaces }).ToArray() });
        // eight floats and the bone with the most weight, then the triangles
        foreach (var v in lod.Vertices)
        {
            foreach (var x in new[] { v.Position.X / 100f, v.Position.Y / 100f, v.Position.Z / 100f, v.Normal.X, v.Normal.Y, v.Normal.Z, v.Uv.U, v.Uv.V }) bin.Write((float)x);
            bin.Write(v.Influences.Length == 0 ? 0 : (int)v.Influences.MaxBy(i => i.Weight).Bone);
        }
        foreach (var i in lod.Indices) bin.Write(i);
    }
    File.WriteAllText(Path.Combine(args[3], "vehicle.json"), JsonSerializer.Serialize(new { body = body.GetPathName(), parts, lods,
        bones = dto.Bones.Select(b => new { b.Name, parent = b.ParentIndex, at = Row(b.Transform) }),
        materials = dto.Materials.Select(m => m.Material is { IsNull: false } x ? x.ResolvedObject?.GetPathName() : null) }, json));
    Console.WriteLine($"{parts.Count} parts, {lods.Count} levels of detail");
    return 0;
}

int Materials()
{
    var folder = Path.Combine(args[3], "textures");
    Directory.CreateDirectory(folder);
    var limit = args.Length > 5 ? int.Parse(args[5]) : 512;
    var index = new ConcurrentDictionary<string, object>();
    var failed = new ConcurrentDictionary<string, string>();
    var wanted = new ConcurrentDictionary<string, UTexture>();
    // Materials that a level makes for itself have no package of their own; their meshes keep the default material.
    Parallel.ForEach(File.ReadAllLines(args[4]).Where(n => !n.Contains(":PersistentLevel.")), new ParallelOptions { MaxDegreeOfParallelism = 3 }, name =>
    {
        try
        {
            var material = provider.LoadPackageObject<UMaterialInterface>(name);
            var p = new CMaterialParams2();
            material.GetParams(p, EMaterialDepth.AllLayers);
            var chain = new List<string>();
            for (UUnrealMaterial? m = material; m != null && chain.Count < 32; m = (m as UMaterialInstance)?.Parent?.Load<UUnrealMaterial>()) chain.Add(m.GetPathName());
            var textures = new SortedDictionary<string, string>(StringComparer.Ordinal);
            foreach (var (k, o) in p.Textures.Where(x => x.Value is not FSoftObjectPath s || s.AssetPathName.Text.Trim('/').Length > 0))
                if (o.Load() is UTexture2D x) { textures[k] = x.GetPathName(); wanted[x.GetPathName()] = x; }
            index[name] = new { chain, blend = p.BlendMode.ToString(), shading = p.ShadingModel.ToString(), textures, p.Scalars, p.Switches,
                colours = p.Colors.ToDictionary(c => c.Key, c => new[] { c.Value.R, c.Value.G, c.Value.B, c.Value.A }) };
        }
        catch (Exception e) { failed[name] = e.GetType().Name + ": " + e.Message; }
    });
    var images = new ConcurrentDictionary<string, object>();
    var number = 0;
    Parallel.ForEach(wanted.OrderBy(x => x.Key, StringComparer.Ordinal), new ParallelOptions { MaxDegreeOfParallelism = 3 }, x =>
    {
        try
        {
            var decoded = x.Value.Decode(limit, new ExportOptions()) ?? throw new InvalidDataException("no pixels");
            using var image = decoded.ToSkBitmap();
            var file = Interlocked.Increment(ref number).ToString("D4") + ".png";
            using var data = image.Encode(SkiaSharp.SKEncodedImageFormat.Png, 90);
            File.WriteAllBytes(Path.Combine(folder, file), data.ToArray());
            images[x.Key] = new { file, width = decoded.Width, height = decoded.Height, srgb = x.Value.SRGB, format = x.Value.Format.ToString() };
        }
        catch (Exception e) { failed[x.Key] = e.GetType().Name + ": " + e.Message; }
    });
    File.WriteAllText(Path.Combine(args[3], "materials.json"), JsonSerializer.Serialize(new { materials = index, images, failed }, json));
    Console.WriteLine($"{index.Count} materials, {images.Count} textures, {failed.Count} failed");
    foreach (var (k, e) in failed.Take(20)) Console.WriteLine($"failed {k}: {e}");
    return failed.IsEmpty ? 0 : 1;
}

static FPackageIndex? MeshReference(UStaticMeshComponent c)
{
    UStaticMeshComponent? p = c;
    for (int depth = 0; p != null && depth < 64; ++depth, p = p.Template?.Load<UStaticMeshComponent>())
    {
        if (p.TryGetValue<FPackageIndex>(out var own, "StaticMesh")) return own.IsNull ? null : own;
        var found = p.GetStaticMesh();
        if (!found.IsNull) return found;
    }
    return null;
}
static T Inherited<T>(USceneComponent c, string property, T fallback)
{
    USceneComponent? p = c;
    for (int depth = 0; p != null && depth < 64; ++depth, p = p.Template?.Load<USceneComponent>())
        if (p.TryGetValue<T>(out var value, property)) return value;
    return fallback;
}
static FTransform World(USceneComponent c)
{
    var result = FTransform.Identity;
    USceneComponent? p = c;
    for (int depth = 0; p != null; ++depth, p = p.GetAttachParent())
    {
        if (depth > 64) throw new InvalidDataException("parent cycle");
        if (p.AttachParent is { IsNull: false } && p.GetAttachParent() is null) throw new InvalidDataException("unresolved attachment");
        result *= new FTransform(Inherited(p, "RelativeRotation", FRotator.ZeroRotator), Inherited(p, "RelativeLocation", FVector.ZeroVector), Inherited(p, "RelativeScale3D", FVector.OneVector));
        if (Inherited(p, "bAbsoluteLocation", false)) throw new NotSupportedException("absolute location");
    }
    return result;
}
// Metres and unit quaternion in Unreal's own frame: x forward, y right, z up.
static double[] Row(FTransform t) => [.. new[] { t.Translation.X / 100, t.Translation.Y / 100, t.Translation.Z / 100, t.Rotation.X, t.Rotation.Y, t.Rotation.Z, t.Rotation.W, t.Scale3D.X, t.Scale3D.Y, t.Scale3D.Z }.Select(v => Math.Round((double)v, 5))];

internal static class Names { public static string? ExportTypeOf(this object? o) => (o as UObject)?.ExportType ?? o?.ToString(); }
