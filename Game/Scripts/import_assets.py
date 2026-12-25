# SPDX-License-Identifier: Apache-2.0
"""Import the generated city assets into the project. Run inside the Unreal editor:

    Tools > Execute Python Script... > Game/Scripts/import_assets.py

First build the files with `python -m CityAssets build`. Re-running replaces earlier imports. LOD 0 becomes /Game/City/<category>/<id>;
Nanite is enabled for buildings, so the coarser files are only needed by other engines and by the browser observer.
"""
import json
from pathlib import Path

import unreal

REPOSITORY = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).parent
EXPORTS = REPOSITORY / "CityAssets" / "Exports"
TARGET = "/Game/City"
INCOMING = "/Game/City/_Incoming"


def main():
    registry = json.loads((REPOSITORY / "CityAssets" / "registry.json").read_text(encoding="utf-8"))
    library = unreal.EditorAssetLibrary
    missing = []
    with unreal.ScopedSlowTask(len(registry), "Importing city assets") as progress:
        progress.make_dialog(True)
        for entry in registry:
            if progress.should_cancel():
                break
            progress.enter_progress_frame(1, entry["id"])
            source = EXPORTS / entry["category"] / f"{entry['id']}_LOD0.glb"
            if not source.exists():
                missing.append(str(source))
                continue
            folder = f"{INCOMING}/{entry['id']}"
            task = unreal.AssetImportTask()
            task.set_editor_property("filename", str(source))
            task.set_editor_property("destination_path", folder)
            task.set_editor_property("automated", True)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("save", False)
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            place(library, entry, folder)
    library.save_directory(TARGET)
    for path in missing:
        unreal.log_warning(f"Not built yet: {path}")
    unreal.log(f"Imported {len(registry) - len(missing)} of {len(registry)} assets")


def place(library, entry, folder):
    """Moves the mesh and its animation clips to the names that MetroCityActor looks up."""
    base = f"{TARGET}/{entry['category']}/{entry['id']}"
    skeletal = entry["bones"] > 0
    mesh_class = unreal.SkeletalMesh if skeletal else unreal.StaticMesh
    meshes = []
    for path in library.list_assets(folder, recursive=True):
        asset = library.load_asset(path)
        if isinstance(asset, mesh_class):
            meshes.append(asset)
        elif skeletal and isinstance(asset, unreal.AnimSequence):
            move(library, asset, f"{base}_{asset.get_name().rsplit('_', 1)[-1].lower()}")
    if len(meshes) != 1:
        unreal.log_warning(f"{entry['id']}: expected one mesh, found {len(meshes)}. Turn on 'Combine Static Meshes' in the Interchange glTF pipeline.")
    if meshes:
        if entry["category"] == "building":
            settings = meshes[0].get_editor_property("nanite_settings")
            settings.set_editor_property("enabled", True)
            meshes[0].set_editor_property("nanite_settings", settings)
        move(library, meshes[0], base)


def move(library, asset, path):
    if library.does_asset_exist(path):
        library.delete_asset(path)
    library.rename_loaded_asset(asset, path)


main()
