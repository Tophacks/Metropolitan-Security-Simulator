# SPDX-License-Identifier: Apache-2.0
"""Keeps the Unreal plugin in step with the core and the asset library without needing the engine."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).parents[2]
PLUGIN = ROOT / "Game/Plugins/MetroSim/Source/MetroSim"


def test_amalgamation_lists_every_core_source():
    listed = re.findall(r'^#include "(.+\.cpp)"', (PLUGIN / "Private/MetroSimCore.cpp").read_text(), re.M)
    assert listed == sorted(p.relative_to(ROOT).as_posix() for d in ("Simulation", "Intelligence", "Physics") for p in (ROOT / d).rglob("*.cpp"))


def test_bridge_uses_existing_assets_and_agrees_with_the_bindings():
    source = (PLUGIN / "Private/MetroCity.cpp").read_text()
    tables = {name: re.findall(r'"(\w+)"', body) for name, body in re.findall(r"constexpr const char\* (k\w+)\[\] = \{(.*?)\};", source, re.S)}
    known = {a["id"] for a in json.loads((ROOT / "CityAssets/registry.json").read_text())}
    bindings = json.loads((ROOT / "CityAssets/Specifications/bindings.json").read_text())
    assert tables["kVehicleAssets"] == list(bindings["vehicle"].values())
    assert tables["kUniformAssets"] == list(bindings["uniform"].values())
    assert tables["kMaterialAssets"] == list(bindings["material"].values())
    assert all(a in known for t in tables.values() for a in t)


def test_unreal_headers_stay_out_of_the_engine_free_files():
    for name in ("MetroCity.h", "MetroCity.cpp", "MetroSimCore.cpp"):
        assert "CoreMinimal" not in (PLUGIN / "Private" / name).read_text()


def test_project_files_are_valid_json():
    project = json.loads((ROOT / "Game/MetropolitanSecurity.uproject").read_text())
    assert project["EngineAssociation"] == "5.8"
    json.loads((ROOT / "Game/Plugins/MetroSim/MetroSim.uplugin").read_text())
