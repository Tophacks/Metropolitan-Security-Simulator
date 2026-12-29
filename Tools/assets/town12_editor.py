# SPDX-License-Identifier: Apache-2.0
"""Town12 editor-side dependency inventory and bounded GLB export trial.

Run inside the matching CARLA Unreal Editor with Python and glTF Exporter
enabled. No source packages are saved or changed. Output must be outside the
CARLA Content tree; this is deliberately not an alpha release pack.
"""
from __future__ import annotations

from collections import defaultdict, deque
import json
import math
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from model_pack import inspect_glb

REVISION = "31dec7ae14dbe9bf3477670694aac349fa87e542"
MAP = "/Game/Carla/Maps/Town12/Town12"


def write_json(path, data):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    tmp.replace(path)


def tile_id(bounds, metres):
    # UE streaming bounds are in centimetres; group only by center. Large
    # actors span tile boundaries and must retain their real world transforms.
    center = [(bounds[0][i] + bounds[1][i]) * .005 for i in (0, 1)]
    return tuple(math.floor(v / metres) for v in center)


def package_on_disk(content, package):
    if not package.startswith("/Game/"):
        return None
    relative = Path(package.removeprefix("/Game/"))
    if relative.is_absolute() or ".." in relative.parts:
        raise ValueError("invalid package path")
    for ext in (".uasset", ".umap"):
        path = content / (str(relative) + ext)
        if path.is_file():
            return str(path.relative_to(content))
    return None


def inspect_registry(unreal, content, actors):
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], force_rescan=True)
    registry.wait_for_completion()
    options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True, include_hard_package_references=True,
        include_game_package_references=True, include_editor_only_package_references=True)
    roots = sorted({MAP, *(actor["package"] for actor in actors)})
    queue, seen = deque(roots), set()
    missing, external, inventory, no_registry = [], [], [], []
    while queue:
        package = queue.popleft()
        if package in seen:
            continue
        seen.add(package)
        if not package.startswith("/Game/"):
            external.append(package)
            continue
        disk = package_on_disk(content, package)
        if not disk:
            missing.append(package)
            continue
        deps = registry.get_dependencies(package, options)
        if deps is None:
            # A package on disk without registry data isn't a proven closure.
            no_registry.append(package)
            deps = []
        dependencies = sorted({str(d) for d in deps})
        inventory.append({"package": package, "file": disk, "dependencies": dependencies})
        queue.extend(d for d in dependencies if d not in seen)
    return {"roots": roots, "packages": inventory, "missing_game_packages": sorted(missing),
            "external_mounts": sorted(external), "no_registry_data": sorted(no_registry),
            "game_registry_closure": not (missing or no_registry),
            "external_mount_and_licence_review_required": True}


def describe(desc):
    b = desc.bounds
    bounds = [[float(v.x), float(v.y), float(v.z)] for v in (b.min, b.max)]
    return {"path": str(desc.actor_path), "package": str(desc.actor_package),
            "class": str(desc.native_class), "label": str(desc.label),
            "editor_only": bool(desc.actor_is_editor_only), "bounds_cm": bounds}


def trial_export(unreal, world, descriptors, rows, output, selected_tiles, metres, batch_size):
    partition = unreal.WorldPartitionBlueprintLibrary
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    groups = defaultdict(list)
    omitted = []
    for desc, row in zip(descriptors, rows):
        if row["editor_only"]:
            omitted.append({"path": row["path"], "reason": "editor-only descriptor"})
            continue
        bbox = row["bounds_cm"]
        if not all(math.isfinite(v) for a in bbox for v in a) or any(a > b for a, b in zip(*bbox)):
            omitted.append({"path": row["path"], "reason": "invalid bounds; inspect manually"})
            continue
        key = tile_id(bbox, metres)
        groups[key].append((desc, row))
    options = unreal.GLTFExportOptions()
    options.set_editor_property("export_uniform_scale", .01)
    options.set_editor_property("export_vertex_colors", True)
    exports, unresolved = [], []
    for key in sorted(selected_tiles):
        entries = groups.get(key, [])
        if not entries:
            unresolved.append({"tile": key, "reason": "no source actors in selected tile"})
        for start in range(0, len(entries), batch_size):
            batch = entries[start:start + batch_size]
            # Don't unload originally loaded actors. Do not change saved state.
            before = {a.get_path_name() for a in actor_subsystem.get_all_level_actors()}
            to_load = [d.guid for d, r in batch if r["path"] not in before]
            selected = []
            try:
                if to_load:
                    partition.load_actors(to_load)
                loaded = {a.get_path_name(): a for a in actor_subsystem.get_all_level_actors()}
                for _, row in batch:
                    actor = loaded.get(row["path"])
                    if actor is None:
                        unresolved.append({"path": row["path"], "reason": "actor not resolved by descriptor path"})
                        continue
                    static = actor.get_components_by_class(unreal.StaticMeshComponent)
                    skinned = actor.get_components_by_class(unreal.SkeletalMeshComponent)
                    # Do not silently substitute complex procedural geometry,
                    # HLODs, landscape or instanced foliage with approximate boxes.
                    component_classes = [str(c.get_class().get_name()) for c in
                                         actor.get_components_by_class(unreal.PrimitiveComponent)]
                    complex_geometry = any(any(t in name for t in ("Landscape", "Instanced", "Spline", "Procedural",
                                                                     "GeometryCollection", "Water", "DynamicMesh"))
                                           for name in component_classes)
                    if complex_geometry or "HLOD" in row["class"] or "LevelInstance" in row["class"]:
                        unresolved.append({"path": row["path"], "reason": "requires specialized export/review",
                                           "components": component_classes})
                    elif static or skinned:
                        selected.append(actor)
                    else:
                        unresolved.append({"path": row["path"], "reason": "no mesh component; classify semantic/nonvisual",
                                           "components": component_classes})
                if selected:
                    filename = f"tile_{key[0]}_{key[1]}_{start // batch_size}.glb"
                    path = output / filename
                    if path.exists():
                        raise FileExistsError(path)
                    messages = unreal.GLTFExporter.export_to_gltf(world, str(path), options, set(selected))
                    if messages is None:
                        raise RuntimeError("GLTF exporter reported failure")
                    metadata = inspect_glb(path)
                    # No actor coverage assertion: check the export visually and
                    # against source transforms before accepting each actor.
                    exports.append({"file": filename, "tile": key,
                                    "selected_actors": sorted(a.get_path_name() for a in selected),
                                    "metrics": metadata, "messages": str(messages),
                                    "actor_coverage_verified": False})
            except Exception as e:
                unresolved.append({"tile": key, "batch": start, "reason": str(e)})
            finally:
                if to_load:
                    partition.unload_actors(to_load)
    return {"tile_metres": metres, "available_tiles": [list(k) for k in sorted(groups)],
            "requested_tiles": [list(k) for k in sorted(selected_tiles)],
            "candidate_exports": exports, "unresolved": unresolved, "omitted": omitted,
            "coordinate_alignment_verified": False, "runtime_integrated": False, "release_ready": False}


def main():
    import unreal

    output_env = os.environ.get("METRO_TOWN12_OUTPUT")
    if not output_env:
        raise RuntimeError("Set METRO_TOWN12_OUTPUT to a fresh absolute output directory")
    output = Path(output_env).resolve()
    content = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())).resolve()
    if output.is_relative_to(content):
        raise RuntimeError("Output must be outside CARLA Content")
    output.mkdir(parents=True, exist_ok=True)
    level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world is None or world.get_path_name().split(".")[0] != MAP:
        if not level.load_level(MAP):
            raise RuntimeError("Town12 failed to load in this editor")
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world is None or world.get_path_name().split(".")[0] != MAP:
        raise RuntimeError("wrong level loaded")
    descriptors = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    if not descriptors:
        raise RuntimeError("No World Partition actor descriptors; refusing partial export")
    rows = [describe(d) for d in descriptors]
    if len({a["path"] for a in rows}) != len(rows):
        raise RuntimeError("Actor paths not unique; level instance support needed")
    write_json(output / "town12-actors.json", {"source_revision_expected": REVISION, "map": MAP,
                                              "source_editor": unreal.SystemLibrary.get_engine_version(),
                                              "actors": rows, "source_revision_verified": False})
    registry = inspect_registry(unreal, content, rows)
    write_json(output / "town12-registry.json", registry)
    # Inventory alone is the default. Explicit tile trial, after source closure
    # and manual external-dependency and license review, is the next step.
    requested = os.environ.get("METRO_TOWN12_TRIAL_TILES")
    if requested:
        if not registry["game_registry_closure"]:
            raise RuntimeError("Missing package dependencies; see town12-registry.json")
        if os.environ.get("METRO_TOWN12_REVIEWED") != "1":
            raise RuntimeError("Review external mounts and rights before exporting")
        keys = {tuple(map(int, token.split(","))) for token in requested.split(";")}
        if any(len(k) != 2 for k in keys):
            raise ValueError("Use x,y;x,y tile coordinates")
        result = trial_export(unreal, world, descriptors, rows, output, keys, 250, 128)
        write_json(output / "town12-trial.json", result)
    unreal.log(f"Town12 inventory written: {len(rows)} actor descriptors. Not a runtime pack.")


if __name__ == "__main__":
    main()
