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
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Assets.Exports.Texture;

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
const int MaxCells=256, MaxPlacements=16000;
var groups=new Dictionary<string,int>(StringComparer.OrdinalIgnoreCase);
var limits=new Dictionary<string,int>{{"roads",12},{"buildings",12},{"terrain",4},{"other",12}};
var inheritedResolved=0;
var missingExamples=new List<object>();
report["missing_examples"]=missingExamples;
report["category_counts"]=groups;
var depth=Enum.GetValues<EMaterialDepth>().Last();
report["material_depth"]=depth.ToString();
try{
    // A missing Linux libSkiaSharp previously could turn texture exports into silent neutral materials.
    using(var bitmap=new SkiaSharp.SKBitmap(1,1)){
        using var image=SkiaSharp.SKImage.FromBitmap(bitmap);
        using var data=image.Encode(SkiaSharp.SKEncodedImageFormat.Png,100);
        if(data is null || data.Size<8)throw new InvalidOperationException("native PNG encoder unavailable");
        report["native_png_encoder"]=true;
    }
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
    // Spread the bounded audit across all generated cell names rather than
    // exhausting the asset budget on the first set of guardrails and banners.
    var sampled=Enumerable.Range(0,Math.Min(MaxCells,paths.Length))
        .Select(i=>paths[(int)((long)i*paths.Length/Math.Min(MaxCells,paths.Length))]).ToArray();
    foreach(var path in sampled){
        int before=placed.Count, seen=0;
        try{
            foreach(var c in provider.LoadPackage(path).GetExports().OfType<UStaticMeshComponent>()){
                seen++;
                if(placed.Count>=MaxPlacements){Skip("placement budget");break;}
                try{
                    if(c.ExportType.Contains("Spline",StringComparison.OrdinalIgnoreCase)){Skip("spline deformation");continue;}
                    var ptr=MeshReference(c,out bool inherited);
                    if(ptr is null || ptr.IsNull){
                        Skip("missing effective mesh reference");
                        if(missingExamples.Count<24)missingExamples.Add(new{component=c.GetPathName(),type=c.ExportType,template=c.Template?.GetPathName()});
                        continue;
                    }
                    if(inherited)inheritedResolved++;
                    string? candidate=ptr.ResolvedObject?.GetPathName();
                    if(candidate is null){Skip("unresolved mesh pointer");continue;}
                    var kind=Category(candidate);
                    if(!assets.ContainsKey(candidate)&&groups.GetValueOrDefault(kind)>=limits[kind]){Skip("category budget: "+kind);continue;}
                    // An override needs its own effective material variant; a base
                    // mesh material is not represented as the original appearance.
                    if(Inherited(c,"OverrideMaterials",Array.Empty<FPackageIndex?>()).Any(x=>x is {IsNull:false})){
                        Skip("component material override requires variant");continue;
                    }
                    if(!ptr.TryLoad<UStaticMesh>(out var mesh)||mesh is null){Skip("unresolved mesh object");continue;}
                    string key=mesh.GetPathName();
                    if(!key.StartsWith("/Game/Carla/", StringComparison.OrdinalIgnoreCase) &&
                       !key.Contains("/Content/Carla/",StringComparison.OrdinalIgnoreCase)){Skip("outside CARLA source mount");continue;}
                    kind=Category(key);
                    if(!assets.ContainsKey(key)&&groups.GetValueOrDefault(kind)>=limits[kind]){Skip("category budget: "+kind);continue;}
                    var world=ExactTransform(c);
                    if(c is UInstancedStaticMeshComponent inst){
                        var instances=inst.GetInstances();
                        if(instances.Length==0){Skip("unavailable instance transforms");continue;}
                        for(int i=0;i<instances.Length && placed.Count<MaxPlacements;i++)
                            placed.Add(ToPlacement(Id(key),path,c.GetPathName()+":"+i,instances[i].TransformData*world));
                    }else placed.Add(ToPlacement(Id(key),path,c.GetPathName(),world));
                    if(assets.TryAdd(key,mesh))groups[kind]=groups.GetValueOrDefault(kind)+1;
                }catch(Exception e){Skip("component: "+e.GetType().Name);}
            }
            cells.Add(new {path,parsed=true,components=seen,placements=placed.Count-before});
        }catch(Exception e){cells.Add(new {path,parsed=false,error=e.GetType().Name,message=e.Message});}
    }
    report["inherited_mesh_references_resolved"]=inheritedResolved;
    report["candidate_meshes"]=assets.Count;
    // Export each mesh in its own directory; keep dependency failures visible and prevent name collisions.
    foreach(var (key,mesh) in assets){
        string id=Id(key), dest=Path.Combine(root,id);
        Directory.CreateDirectory(dest);
        try{
            var session=new ExportSession{MaxDegreeOfParallelism=2};
            session.Add(mesh);
            var options=new ExportOptions(meshFormat:EMeshFormat.Gltf2,meshQuality:EMeshQuality.Highest,
                exportMaterials:true,exportMorphTargets:false,materialDepth:depth);
            var materials=new List<object>();
            var materialCache=new ExportSessionCache();
            foreach(var slot in mesh.Materials){
                try{
                    if(slot?.TryLoad<UMaterialInterface>(out var material)!=true||material is null){materials.Add(new{resolved=false});continue;}
                    var m=materialCache.ReadParameters(material,depth);
                    var pbr=materialCache.ResolveMaterial(material,depth);
                    materials.Add(new{resolved=true,source=material.GetPathName(),
                        texture_parameters=m.Textures.Select(x=>new{parameter=x.Key,source=(x.Value as FPackageIndex)?.ResolvedObject?.GetPathName()}).ToArray(),
                        base_color=pbr.BaseColorTexture?.GetPathName(),normal=pbr.NormalTexture?.GetPathName(),orm=pbr.OrmTexture?.GetPathName(),
                        emissive=pbr.EmissiveTexture?.GetPathName()});
                }catch(Exception me){materials.Add(new{resolved=false,error=me.GetType().Name,message=me.Message});}
            }
            using var cts=new CancellationTokenSource(TimeSpan.FromSeconds(90));
            var results=await session.RunAsync(dest,options,ct:cts.Token);
            var files=Directory.GetFiles(dest,"*.glb",SearchOption.AllDirectories);
            if(files.Length!=1)throw new InvalidDataException("expected exactly one highest LOD GLB; got "+files.Length);
            var glb=files[0];
            var size=new FileInfo(glb).Length;
            if(size<=28||size>128L*1024*1024)throw new InvalidDataException("invalid or oversized mesh output");
            meshes.Add(new{id,source=key,exported=true,glb=Path.GetRelativePath(root,glb).Replace('\\','/'),bytes=size,export_results=results.Count,
                dependency_failures=results.Where(r=>!r.Success).Select(r=>new{source=r.ObjectPath,error=r.Error?.GetType().Name,message=r.Error?.Message}).ToArray(),
                material_slots=materials,category=Category(key)});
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

static string Category(string path){
    if(path.Contains("/Static/Road/Town12/",StringComparison.OrdinalIgnoreCase))return "roads";
    if(path.Contains("/Building",StringComparison.OrdinalIgnoreCase)||path.Contains("/Buildings",StringComparison.OrdinalIgnoreCase))return "buildings";
    if(path.Contains("/Terrain/",StringComparison.OrdinalIgnoreCase)||path.Contains("/Landscape/",StringComparison.OrdinalIgnoreCase))return "terrain";
    return "other";
}
static FPackageIndex? MeshReference(UStaticMeshComponent c,out bool inherited){
    var seen=new HashSet<UStaticMeshComponent>();
    inherited=false;
    for(UStaticMeshComponent? p=c;p!=null;p=p.Template?.Load<UStaticMeshComponent>()){
        if(!seen.Add(p)||seen.Count>64)throw new InvalidDataException("mesh template cycle");
        // Respect an explicit null property rather than reviving a removed mesh.
        if(p.TryGetValue<FPackageIndex>(out var explicitRef,"StaticMesh"))return explicitRef;
        var ptr=p.GetStaticMesh();
        if(!ptr.IsNull)return ptr;
        inherited=true;
    }
    return null;
}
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
