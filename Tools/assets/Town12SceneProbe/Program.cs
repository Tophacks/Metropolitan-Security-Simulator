// SPDX-License-Identifier: Apache-2.0
// Bounded, read-only diagnostic. Does not publish CARLA assets or claim full map coverage.
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using CUE4Parse.FileProvider;
using CUE4Parse.MappingsProvider.Usmap;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Exports.Component.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Versions;
using CUE4Parse_Conversion;
using CUE4Parse_Conversion.Options;

if (args.Length != 4) throw new ArgumentException("paks, same-build usmap, temporary export directory, report JSON");
var root = Path.GetFullPath(args[2]);
Directory.CreateDirectory(root);
var cells = new List<object>();
var meshes = new List<object>();
var placed = new List<Placement>();
var omitted = new Dictionary<string,int>();
var assets = new Dictionary<string,UStaticMesh>(StringComparer.OrdinalIgnoreCase);
var exported = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
var report = new Dictionary<string,object>{
    ["engine"]="UE5.8", ["archive"]="official CARLA 1.0 Linux",
    ["probe_only"]=true, ["world_integrated"]=false, ["full_scene"]=false,
    ["redistribution_approved"]=false, ["coordinate_frame"]="cooked level component hierarchy; world-partition offset not independently verified",
    ["cells"]=cells, ["meshes"]=meshes, ["omitted"]=omitted
};
void Skip(string reason) => omitted[reason]=omitted.GetValueOrDefault(reason)+1;
static string Id(string path) => Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(path))).ToLowerInvariant()[..24];
const int MaxCells=48, MaxAssets=16, MaxPlacements=4096;
try{
    using var provider=new DefaultFileProvider(args[0], SearchOption.TopDirectoryOnly,
        new VersionContainer(EGame.GAME_UE5_8), StringComparer.OrdinalIgnoreCase);
    provider.MappingsContainer=new FileUsmapTypeMappingsProvider(args[1]);
    provider.Initialize();
    if(provider.UnloadedVfs.Any(r=>r.IsEncrypted)) throw new InvalidOperationException("encrypted containers; stop");
    provider.Mount();
    var paths=provider.Files.Keys.Where(p=>p.Contains("/Town12/",StringComparison.OrdinalIgnoreCase)
        && p.Contains("/_Generated_/",StringComparison.OrdinalIgnoreCase) && p.EndsWith(".umap",StringComparison.OrdinalIgnoreCase))
        .Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(p=>p,StringComparer.OrdinalIgnoreCase).ToArray();
    report["generated_cell_candidates"]=paths.Length;
    foreach(var path in paths.Take(MaxCells)){
        int before=placed.Count, seen=0;
        try{
            foreach(var c in provider.LoadPackage(path).GetExports().OfType<UStaticMeshComponent>()){
                seen++;
                if(placed.Count>=MaxPlacements){Skip("placement budget");break;}
                try{
                    // Spline deformation is not an ordinary placement. Never replace it with a rigid base mesh.
                    if(c.ExportType.Contains("Spline",StringComparison.OrdinalIgnoreCase)){Skip("spline deformation");continue;}
                    var mesh=c.GetLoadedStaticMesh();
                    if(mesh is null){Skip("missing direct mesh reference");continue;}
                    string key=mesh.GetPathName();
                    if(!key.StartsWith("/Game/Carla/", StringComparison.OrdinalIgnoreCase) &&
                       !key.Contains("/Content/Carla/",StringComparison.OrdinalIgnoreCase)){Skip("outside CARLA source mount");continue;}
                    if(!assets.ContainsKey(key)&&assets.Count>=MaxAssets){Skip("unique mesh budget");continue;}
                    var world=ExactTransform(c);
                    if(c is UInstancedStaticMeshComponent inst){
                        var instances=inst.GetInstances();
                        if(instances.Length==0){Skip("unavailable instance transforms");continue;}
                        for(int i=0;i<instances.Length && placed.Count<MaxPlacements;i++)
                            placed.Add(ToPlacement(Id(key),path,c.GetPathName()+":"+i,instances[i].TransformData*world));
                    }else placed.Add(ToPlacement(Id(key),path,c.GetPathName(),world));
                    assets.TryAdd(key,mesh);
                }catch(Exception e){Skip("component: "+e.GetType().Name);}
            }
            cells.Add(new {path,parsed=true,components=seen,placements=placed.Count-before});
        }catch(Exception e){cells.Add(new {path,parsed=false,error=e.GetType().Name,message=e.Message});}
        if(assets.Count>=MaxAssets && placed.Count>=128)break;
    }
    report["candidate_meshes"]=assets.Count;
    // Export each mesh in its own directory; keep dependency failures visible and prevent name collisions.
    foreach(var (key,mesh) in assets){
        string id=Id(key), dest=Path.Combine(root,id);
        Directory.CreateDirectory(dest);
        try{
            var session=new ExportSession{MaxDegreeOfParallelism=2};
            session.Add(mesh);
            var options=new ExportOptions(meshFormat:EMeshFormat.Gltf2,meshQuality:EMeshQuality.Highest,
                exportMaterials:true,exportMorphTargets:false);
            using var cts=new CancellationTokenSource(TimeSpan.FromSeconds(60));
            var results=await session.RunAsync(dest,options,ct:cts.Token);
            var files=Directory.GetFiles(dest,"*.glb",SearchOption.AllDirectories);
            if(files.Length!=1)throw new InvalidDataException("expected exactly one highest LOD GLB; got "+files.Length);
            var glb=files[0];
            var size=new FileInfo(glb).Length;
            if(size<=28||size>128L*1024*1024)throw new InvalidDataException("invalid or oversized mesh output");
            meshes.Add(new{id,source=key,exported=true,glb=Path.GetRelativePath(root,glb).Replace('\\','/'),bytes=size,export_results=results.Count});
            exported.Add(id);
        }catch(Exception e){meshes.Add(new{id,source=key,exported=false,error=e.GetType().Name,message=e.Message});}
    }
}catch(Exception e){report["error"]=e.GetType().Name;report["message"]=e.Message;}
finally{
    report["placements"]=placed.Where(p=>exported.Contains(p.mesh)).ToArray();
    report["placement_candidates"]=placed.Count;
    report["exported_meshes"]=exported.Count;
    report["placement_count"]=placed.Count(p=>exported.Contains(p.mesh));
    File.WriteAllText(args[3],JsonSerializer.Serialize(report,new JsonSerializerOptions{WriteIndented=true}));
    Console.WriteLine($"Cells inspected: {cells.Count}; placement candidates: {placed.Count}; exported meshes: {exported.Count}; linked placements: {report["placement_count"]}");
}
return exported.Count>0 && placed.Any(p=>exported.Contains(p.mesh)) ? 0:2;

static T Inherited<T>(USceneComponent c,string property,T fallback){
    var seen=new HashSet<USceneComponent>();
    for(USceneComponent? p=c;p!=null;p=p.Template?.Load<USceneComponent>()){
        if(!seen.Add(p)||seen.Count>64)throw new InvalidDataException("template cycle");
        if(p.TryGetValue<T>(out var value,property))return value;
    }
    return fallback;
}
static FTransform ExactTransform(USceneComponent c){
    var result=FTransform.Identity;
    var seen=new HashSet<USceneComponent>();
    for(USceneComponent? p=c;p!=null;p=p.GetAttachParent()){
        if(!seen.Add(p)||seen.Count>64)throw new InvalidDataException("parent cycle");
        if(Inherited(p,"bAbsoluteLocation",false)||Inherited(p,"bAbsoluteRotation",false)||Inherited(p,"bAbsoluteScale",false))
            throw new NotSupportedException("absolute attachment channel");
        if(p.TryGetValue<FName>(out var socket,"AttachSocketName")&&!socket.ToString().Equals("None",StringComparison.OrdinalIgnoreCase))
            throw new NotSupportedException("socket attachment");
        if(p.AttachParent is {IsNull:false}&&p.GetAttachParent() is null)
            throw new InvalidDataException("unresolved attachment");
        var local=new FTransform(Inherited(p,"RelativeRotation",FRotator.ZeroRotator),
            Inherited(p,"RelativeLocation",FVector.ZeroVector),Inherited(p,"RelativeScale3D",FVector.OneVector));
        result=result*local;
    }
    return result;
}
static Placement ToPlacement(string mesh,string cell,string component,FTransform t){
    float[] p=[t.Translation.X*.01f,t.Translation.Z*.01f,t.Translation.Y*.01f];
    // Same reflected basis as CUE's glTF writer; q and -q are equivalent.
    float[] q=[-t.Rotation.X,-t.Rotation.Z,-t.Rotation.Y,t.Rotation.W];
    float[] s=[t.Scale3D.X,t.Scale3D.Z,t.Scale3D.Y];
    if(!p.Concat(q).Concat(s).All(float.IsFinite)||s.Any(x=>Math.Abs(x)<1e-6f))
        throw new InvalidDataException("invalid transform");
    float mag=MathF.Sqrt(q.Sum(x=>x*x));
    if(Math.Abs(mag-1)>.01f)throw new InvalidDataException("non-unit quaternion");
    return new Placement(mesh,cell,component,p,q,s);
}
record Placement(string mesh,string cell,string component,float[] position,float[] rotation,float[] scale);
