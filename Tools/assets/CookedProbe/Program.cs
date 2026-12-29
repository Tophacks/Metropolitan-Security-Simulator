// SPDX-License-Identifier: Apache-2.0
// Temporary CARLA-only geometry proof. No decryption, key submission, raw
// package publication, generated replacement geometry or world-placement claims.
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using CUE4Parse.FileProvider;
using CUE4Parse.MappingsProvider.Usmap;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Versions;

if (args.Length is < 3 or > 4) throw new ArgumentException("container directory, report JSON, temporary GLB directory, optional same-build .usmap");
Directory.CreateDirectory(args[2]);
var report = new Dictionary<string, object?> {
    ["engine"] = "UE5.8", ["archive"] = "official CARLA 1.0 Linux",
    ["world_integrated"] = false, ["materials_exported"] = false,
    ["placement_complete"] = false, ["geometry_exported"] = false
};
var meshResults = new List<object>();
var mapResults = new List<object>();
report["meshes"] = meshResults;
report["maps"] = mapResults;
int successes = 0;
try
{
    using var provider = new DefaultFileProvider(args[0], SearchOption.TopDirectoryOnly,
        new VersionContainer(EGame.GAME_UE5_8), StringComparer.OrdinalIgnoreCase);
    if (args.Length == 4)
    {
        var mapping = new FileUsmapTypeMappingsProvider(args[3]);
        var types = mapping.MappingsForGame?.Types ?? throw new InvalidDataException("mapping has no types");
        var required = new[] { "Object", "StaticMesh", "World", "Level", "SceneComponent", "StaticMeshComponent" };
        var missing = required.Where(name => !types.ContainsKey(name)).ToArray();
        report["mapping"] = new { sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[3]))).ToLowerInvariant(),
            types = types.Count, enums = mapping.MappingsForGame!.Enums.Count, missing_required = missing };
        if (missing.Length > 0) throw new InvalidDataException("mapping lacks required native schemas");
        provider.MappingsContainer = mapping;
    }
    provider.Initialize();
    var readers = provider.UnloadedVfs.ToArray();
    report["containers"] = readers.Select(r => new { name = r.Name, encrypted = r.IsEncrypted,
        compression = r.CompressionMethods.Select(x => x.ToString()).ToArray() }).ToArray();
    // Explicitly forbid supplying keys or touching encrypted containers.
    if (readers.Any(r => r.IsEncrypted)) throw new InvalidOperationException("encrypted CARLA container; stop");
    var mounts = provider.Mount();
    report["mounted"] = mounts;
    report["files_indexed"] = provider.Files.Count;
    var paths = provider.Files.Keys.Where(s => s.Contains("Town12", StringComparison.OrdinalIgnoreCase))
        .Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(s=>s,StringComparer.OrdinalIgnoreCase).ToArray();
    report["town12_indexed"] = paths.Length;
    report["town12_paths_by_extension"] = paths.GroupBy(Path.GetExtension)
        .ToDictionary(g=>g.Key,g=>g.Count());
    report["town12_path_sample"] = paths.Take(50).ToArray();
    var roads = paths.Where(s=>s.EndsWith("/Town12.xodr",StringComparison.OrdinalIgnoreCase)).ToArray();
    var roadResults = new List<object>();
    report["road_files"] = roadResults;
    foreach(var p in roads.Take(4))
    {
        try {
            byte[] b=provider.SaveAsset(p);
            var sha=Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
            roadResults.Add(new {path=p,bytes=b.Length,sha256=sha,
                matches_source=sha=="f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e"});
        } catch(Exception e) {roadResults.Add(new {path=p,error=e.GetType().Name,message=e.Message});}
    }
    // Explicit selection of Town12 CARLA road meshes, not unrelated packages.
    var candidates = paths.Where(p=>p.EndsWith(".uasset",StringComparison.OrdinalIgnoreCase)
        && p.Contains("/Carla/Static/Road/Town12/",StringComparison.OrdinalIgnoreCase))
        .OrderByDescending(p=>p.EndsWith("Town12_Tile_3_1_Roads_Road_6Node.uasset",StringComparison.OrdinalIgnoreCase))
        .ThenBy(p=>p,StringComparer.OrdinalIgnoreCase).ToArray();
    report["town12_road_mesh_candidates"] = candidates.Length;
    foreach(var path in candidates.Take(16))
    {
        try {
            var meshes = provider.LoadPackage(path).GetExports().OfType<UStaticMesh>().ToArray();
            if(meshes.Length==0) throw new InvalidDataException("no UStaticMesh export");
            foreach(var m in meshes.Take(1)) {
                var lod=m.RenderData?.LODs?.FirstOrDefault(x=>x.PositionVertexBuffer?.Verts?.Length>2 && x.IndexBuffer?.Buffer?.Length>=3);
                if(lod is null) {
                    meshResults.Add(new {path,name=m.Name,cooked=m.bCooked,render_lods=m.RenderData?.LODs?.Length??0,
                        nanite=m.RenderData?.NaniteResources!=null,exported=false,error="no populated conventional mesh LOD"});
                    continue;
                }
                var verts=lod.PositionVertexBuffer!.Verts;
                var ix=lod.IndexBuffer!.Buffer!;
                if(!m.bCooked || ix.Length%3!=0 || ix.Any(i=>i>=verts.Length)) throw new InvalidDataException("invalid cooked mesh indices");
                var glb=Path.Combine(args[2],$"sample-{successes:D2}.glb");
                WriteGlb(glb,verts,ix);
                var sha=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(glb))).ToLowerInvariant();
                meshResults.Add(new {path,name=m.Name,cooked=m.bCooked,render_lods=m.RenderData?.LODs?.Length??0,
                    vertices=verts.Length,triangles=ix.Length/3,material_slots=m.Materials.Length,
                    exported=true,glb=Path.GetFileName(glb),sha256=sha,bytes=new FileInfo(glb).Length});
                successes++;
            }
        } catch(Exception e) {meshResults.Add(new {path,exported=false,error=e.GetType().Name,message=e.Message});}
        if(successes>=3)break;
    }
    // A component relative transform is a diagnostic only, not a world transform.
    var maps=paths.Where(p=>p.EndsWith(".umap",StringComparison.OrdinalIgnoreCase))
        .OrderByDescending(p=>p.EndsWith("/Town12.umap",StringComparison.OrdinalIgnoreCase))
        .ThenBy(p=>p,StringComparer.OrdinalIgnoreCase).ToArray();
    report["town12_map_packages"] = maps.Length;
    foreach(var p in maps.Take(8)){
        try {
            var exports=provider.LoadPackage(p).GetExports().ToList();
            var components=exports.Where(o=>o.ExportType.Contains("StaticMeshComponent",StringComparison.OrdinalIgnoreCase)).ToArray();
            var positions=components.Select(o=>{
                bool has=o.TryGetValue<FVector>(out var v,"RelativeLocation");
                return new {name=o.Name,has_relative_location=has,relative_cm=has?new float[]{v.X,v.Y,v.Z}:null};
            }).ToArray();
            mapResults.Add(new {path=p,parsed=true,exports=exports.Count,mesh_components=components.Length,
                components_with_explicit_location=positions.Count(x=>x.has_relative_location),sample=positions.Take(10).ToArray()});
        }catch(Exception e){mapResults.Add(new {path=p,parsed=false,error=e.GetType().Name,message=e.Message});}
    }
    report["geometry_exported"]=successes>0;
}
catch(Exception e){report["error"]=e.GetType().Name;report["message"]=e.Message;}
finally{
    report["exported_meshes"]=successes;
    string s=JsonSerializer.Serialize(report,new JsonSerializerOptions{WriteIndented=true});
    File.WriteAllText(args[1],s);
    Console.WriteLine(s);
}
return successes>0?0:2;

// GLB proof intentionally contains positions and indices only. The actual
// Unreal local axes (cm, left handed) become X,Z,Y metres, flipping winding.
static void WriteGlb(string file,FVector[] vertices,uint[] indices)
{
    if(vertices.Length>10_000_000 || indices.Length>60_000_000)throw new InvalidDataException("sample exceeds diagnostic bound");
    float[] min=[float.PositiveInfinity,float.PositiveInfinity,float.PositiveInfinity];
    float[] max=[float.NegativeInfinity,float.NegativeInfinity,float.NegativeInfinity];
    using var bin=new MemoryStream();using(var bw=new BinaryWriter(bin,Encoding.UTF8,true)){
        foreach(var v in vertices){float[] xyz=[v.X*.01f,v.Z*.01f,v.Y*.01f];for(int i=0;i<3;i++){
            if(!float.IsFinite(xyz[i]))throw new InvalidDataException("nonfinite vertex");
            min[i]=Math.Min(min[i],xyz[i]);max[i]=Math.Max(max[i],xyz[i]);bw.Write(xyz[i]);}}
        if(max.Zip(min,(a,b)=>a-b).Count(x=>x>0)<2)throw new InvalidDataException("degenerate mesh bounds");
        for(int i=0;i<indices.Length;i+=3){bw.Write(indices[i]);bw.Write(indices[i+2]);bw.Write(indices[i+1]);}
    }
    int vertexBytes=vertices.Length*12, indexBytes=indices.Length*4;
    var model=new{
        asset=new{version="2.0",generator="MetroSim CARLA cooked geometry proof"},
        scene=0,scenes=new[]{new{nodes=new[]{0}}},nodes=new[]{new{mesh=0}},
        meshes=new[]{new{primitives=new[]{new{attributes=new{POSITION=0},indices=1,mode=4}}}},
        buffers=new[]{new{byteLength=vertexBytes+indexBytes}},
        bufferViews=new[]{new{buffer=0,byteOffset=0,byteLength=vertexBytes,target=34962},new{buffer=0,byteOffset=vertexBytes,byteLength=indexBytes,target=34963}},
        accessors=new object[]{new{bufferView=0,componentType=5126,count=vertices.Length,type="VEC3",min,max},new{bufferView=1,componentType=5125,count=indices.Length,type="SCALAR"}}
    };
    byte[] json=JsonSerializer.SerializeToUtf8Bytes(model);int padded=(json.Length+3)&~3;
    using var stream=File.Create(file);using var output=new BinaryWriter(stream);
    output.Write(0x46546C67u);output.Write(2u);output.Write(12+8+padded+8+vertexBytes+indexBytes);
    output.Write(padded);output.Write(0x4E4F534Au);output.Write(json);for(int i=json.Length;i<padded;i++)output.Write((byte)32);
    output.Write(vertexBytes+indexBytes);output.Write(0x004E4942u);output.Write(bin.ToArray());
}
