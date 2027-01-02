# SPDX-License-Identifier: Apache-2.0
"""Coordinate checks on a constructed mathematical triangle, not Town12 evidence."""
from pathlib import Path
import struct
import tempfile
import unittest
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"Tools/assets"))
from town12_alignment import align, SOURCE_HASH, transform, height_at
from test_town12_model_pack import triangle

class AlignmentTests(unittest.TestCase):
    def test_surface_and_coordinate_guard(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t); glb=root/"road.glb"; triangle(glb)
            # Rotate fixture coordinates from XY to XZ. Then shift into
            # a non-origin world position, 3 m above zero.
            b=glb.read_bytes()
            glb.write_bytes(b[:-36]+struct.pack("<9f",0,0,0,1,0,0,0,0,1))
            mesh={"id":"road","source":"CarlaUnreal/Content/Carla/Static/Road/Town12/road","glb":"road.glb","exported":True}
            place={"mesh":"road","position":[10,3,20],"rotation":[0,0,0,1],"scale":[100,1,100]}
            scene={"meshes":[mesh],"placements":[place]}
            graph={"source_sha256":SOURCE_HASH,"summary":{"passed":True},"frame":{"axes":"CARLA x-forward, y-right, z-up, yaw degrees"},
                   "lanes":[{"id":[1,0,-1],"geometry":[[i,20+i,30,3,0,0,3] for i in range(15)]},
                            {"id":[2,0,-1],"geometry":[[i,30+i,40,3,0,0,3] for i in range(15)]}]}
            r=align(scene,root,graph)
            self.assertTrue(r["passed"]); self.assertEqual(r["surface_hits"],30)
            place["position"][1]=8
            self.assertFalse(align(scene,root,graph)["passed"])
            place["position"][0]=10000
            self.assertFalse(align(scene,root,graph)["passed"])
            graph["source_sha256"]="unknown"
            with self.assertRaises(ValueError):align(scene,root,graph)
    def test_rotation_and_matrix(self):
        import math
        point=transform((1,0,0),{"rotation":[0,math.sqrt(.5),0,math.sqrt(.5)]})
        self.assertAlmostEqual(point[0],0);self.assertAlmostEqual(point[2],-1)
        self.assertEqual(transform((1,2,3),{"matrix":[1,0,0,0,0,1,0,0,0,0,1,0,8,9,10,1]}),(9,11,13))
