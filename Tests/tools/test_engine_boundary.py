# SPDX-License-Identifier: Apache-2.0
"""What another game could use (Documentation/ENGINE.md) must not learn anything about this one."""
import re
from pathlib import Path

ROOT = Path(__file__).parents[2]
ENGINE = ("Simulation/Core", "Simulation/Combat", "Simulation/Navigation", "Physics")
SHARED = {"Simulation/World/Basics.h"}  # numbers of things, clamp, lerp


def engine_files():
    return [p for d in ENGINE for p in sorted((ROOT / d).rglob("*")) if p.suffix in (".h", ".cpp")]


def test_engine_includes_nothing_of_the_game():
    files = engine_files()
    assert len(files) > 15
    for p in files:
        for name in re.findall(r'^\s*#\s*include "([^"]+)"', p.read_text("utf-8"), re.M):
            found = next((q for q in (p.parent / name, ROOT / "Simulation" / name, ROOT / name) if q.is_file()), None)
            assert found, (p, name)
            where = found.resolve().relative_to(ROOT).as_posix()
            assert where in SHARED or where.startswith(tuple(d + "/" for d in ENGINE)), f"{p.relative_to(ROOT)} includes {where}"
    for name in SHARED:
        assert not re.findall(r'^\s*#\s*include "', (ROOT / name).read_text("utf-8"), re.M)


def test_engine_has_a_library_and_tests_of_its_own():
    cmake = (ROOT / "CMakeLists.txt").read_text("utf-8")
    sources = re.search(r"METRO_ENGINE_SOURCES CONFIGURE_DEPENDS(.*?)\)", cmake, re.S)[1]
    assert set(re.findall(r"\$\{CMAKE_SOURCE_DIR\}/(\S+)/\*\.cpp", sources)) == set(ENGINE)
    for target in ("metrosim_combat_tests", "metrosim_navigation_tests"):
        assert f"target_link_libraries({target} PRIVATE metrosim_engine)" in cmake
