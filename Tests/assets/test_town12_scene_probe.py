# SPDX-License-Identifier: Apache-2.0
"""Diagnostic validation fixture; these are not evidence of CARLA geometry."""
import copy
from pathlib import Path
import tempfile
import unittest
from Tools.assets.Town12SceneProbe.validate_scene import validate
from test_town12_model_pack import triangle

class SceneProbeValidation(unittest.TestCase):
    def test_links_and_guards(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder)
            triangle(root/"mesh.glb")
            source={"cells":[{"path":"cell","parsed":True}],
                    "meshes":[{"id":"asset","exported":True,"glb":"mesh.glb"}],
                    "placements":[{"mesh":"asset","cell":"cell","component":"object",
                                   "position":[123,0,15],"rotation":[0,0,0,1],"scale":[1,1,1]}]}
            result=validate(source,root)
            self.assertTrue(result["passed"])
            self.assertEqual(result["textured_meshes"],0)
            self.assertFalse(result["world_integrated"])
            for key,value in [("mesh","missing"),("rotation",[0,0,0,0]),
                              ("position",[float("nan"),0,0]),("scale",[1,0,1]),("cell","missing")]:
                invalid=copy.deepcopy(source)
                invalid["placements"][0][key]=value
                self.assertFalse(validate(invalid,root)["passed"])
            duplicate=copy.deepcopy(source)
            duplicate["placements"]*=2
            self.assertFalse(validate(duplicate,root)["passed"])
            escaped=copy.deepcopy(source)
            escaped["meshes"][0]["glb"]="../mesh.glb"
            self.assertFalse(validate(escaped,root)["passed"])
