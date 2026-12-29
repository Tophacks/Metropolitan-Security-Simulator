# SPDX-License-Identifier: Apache-2.0
"""Unit tests for client-side guards; these mocks are NOT a CARLA runtime test."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace as NS
import unittest

SPEC = importlib.util.spec_from_file_location('native_preview', Path(__file__).resolve().parents[2] / 'Tools/town12/play.py')
preview = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(preview)


class World:
    def __init__(self, name='/Game/Carla/Maps/Town12/Town12'):
        self.name = name
        self.settings = NS(synchronous_mode=False, no_rendering_mode=False, fixed_delta_seconds=None)
    def get_map(self):
        return NS(name=self.name)
    def get_settings(self):
        return NS(**vars(self.settings))
    def apply_settings(self, value):
        self.settings = value
    def get_blueprint_library(self):
        return [NS(id=x) for x in preview.OFFICERS.values()]


class TestPreview(unittest.TestCase):
    def test_existing_map_and_exact_blueprints(self):
        world = World()
        self.assertIs(preview.town12(NS(get_world=lambda: world), False), world)
        self.assertEqual(preview.blueprint_ids(world), set(preview.OFFICERS.values()))
        world.get_blueprint_library = lambda: [NS(id='walker.pedestrian.0031')]
        with self.assertRaisesRegex(RuntimeError, '0020'):
            preview.blueprint_ids(world)

    def test_do_not_reload_existing_server_without_permission(self):
        world = World('Town01')
        with self.assertRaisesRegex(RuntimeError, 'not running Town12'):
            preview.town12(NS(get_world=lambda: world), False)
        with self.assertRaisesRegex(RuntimeError, 'exactly one'):
            preview.town12(NS(get_world=lambda: world, get_available_maps=lambda: ['Town01']), True)
        replacement = World()
        self.assertIs(preview.town12(NS(get_world=lambda: world, get_available_maps=lambda: ['Town12'],
                                      load_world=lambda name: replacement), True), replacement)

    def test_restore_settings_cleanup_on_error(self):
        world = World()
        destroyed = []
        with self.assertRaises(ValueError):
            with preview.session(world, True) as actors:
                actors.append(NS(destroy=lambda: destroyed.append('actor')))
                self.assertTrue(world.settings.synchronous_mode)
                self.assertTrue(world.settings.no_rendering_mode)
                raise ValueError('sample failure')
        self.assertEqual(destroyed, ['actor'])
        self.assertFalse(world.settings.synchronous_mode)
        self.assertFalse(world.settings.no_rendering_mode)
        self.assertIsNone(world.settings.fixed_delta_seconds)
        world.settings.synchronous_mode = True
        with self.assertRaisesRegex(RuntimeError, 'asynchronous'):
            with preview.session(world, True):
                pass

    def test_direction_normalizes_diagonal(self):
        carla = NS(Vector3D=lambda x,y,z: (x,y,z))
        self.assertEqual(preview.direction(carla, 0, 0, 0), (0, 0, 0))
        x,y,z = preview.direction(carla, 47, 1, 1)
        self.assertAlmostEqual(x*x+y*y+z*z, 1)


if __name__ == '__main__':
    unittest.main()
