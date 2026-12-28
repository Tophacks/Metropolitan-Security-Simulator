// SPDX-License-Identifier: Apache-2.0
// Diagnostic only: test the real uncooked source, never report a conversion
// unless actual mesh render data exists. No protected game data is fetched.
using System.Text.Json;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Versions;

if (args.Length < 3)
    throw new ArgumentException("project directory, report path, package paths");
var provider = new DefaultFileProvider(args[0], SearchOption.AllDirectories,
    new VersionContainer(EGame.GAME_UE5_8), StringComparer.OrdinalIgnoreCase);
provider.Initialize();
var results = new List<object>();
foreach (var package in args.Skip(2))
{
    try
    {
        var exports = provider.LoadPackage(package).GetExports().ToList();
        var meshes = exports.OfType<UStaticMesh>().Select(m => new {
            cooked = m.bCooked, hasRenderData = m.RenderData != null,
            renderLods = m.RenderData?.LODs?.Length ?? 0
        }).ToArray();
        results.Add(new { package, parsed = true, exports = exports.Select(o => o.GetType().Name).ToArray(), meshes });
    }
    catch (Exception e)
    {
        results.Add(new { package, parsed = false, error = e.GetType().Name, message = e.Message });
    }
}
var report = JsonSerializer.Serialize(new { parser = "CUE4Parse", engine = "UE5.8", conversion = false, results },
    new JsonSerializerOptions { WriteIndented = true });
File.WriteAllText(args[1], report);
Console.WriteLine(report);
