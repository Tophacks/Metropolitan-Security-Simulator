from pathlib import Path
from types import SimpleNamespace as S
import tempfile
import unittest
from Tools.assets.town12_lanes import export_graph


class LaneGraphTests(unittest.TestCase):
    def test_direction_and_transition(self):
        with tempfile.TemporaryDirectory() as t:
            p = Path(t)/'test.xodr'
            p.write_text("""<OpenDRIVE>
            <road id="1" length="10" junction="-1"><lanes><laneSection s="0"><right>
            <lane id="-1" type="driving"/></right></laneSection></lanes></road>
            <road id="2" length="10" junction="0"><lanes><laneSection s="0"><left>
            <lane id="1" type="driving"/></left></laneSection></lanes></road>
            </OpenDRIVE>""")
            def wp(road, lane, s):
                return S(road_id=road, section_id=0, lane_id=lane, s=s, lane_width=3.5,
                         transform=S(location=S(x=s, y=road, z=0), rotation=S(yaw=0 if lane<0 else 180, pitch=0)))
            m = S(get_topology=lambda: [(wp(1,-1,0),wp(2,1,10)),(wp(2,1,10),wp(2,1,0))],
                  get_waypoint_xodr=wp)
            r = export_graph(p,m)
            self.assertTrue(r['summary']['passed'])
            self.assertEqual(r['lanes'][0]['successors'], [[2,0,1]])
            self.assertGreater(r['lanes'][1]['geometry'][0][0],r['lanes'][1]['geometry'][-1][0])
            self.assertEqual(r['summary']['terminal_sections'],1)
            self.assertFalse(r['runtime_integrated'])

    def test_non_driving_transition_is_a_recorded_boundary(self):
        with tempfile.TemporaryDirectory() as t:
            p = Path(t)/"test.xodr"
            p.write_text("""<OpenDRIVE>
            <road id="1" length="10"><lanes><laneSection s="0"><right>
            <lane id="-1" type="driving"/></right></laneSection></lanes></road>
            <road id="2" length="10"><lanes><laneSection s="0"><right>
            <lane id="-1" type="shoulder"/></right></laneSection></lanes></road>
            <road id="3" length="10"><lanes><laneSection s="0"><right>
            <lane id="-1" type="driving"/></right></laneSection></lanes></road>
            </OpenDRIVE>""")
            def wp(road, lane, s):
                return S(road_id=road, section_id=0, lane_id=lane, s=s, lane_width=3.5,
                         transform=S(location=S(x=s, y=road, z=0), rotation=S(yaw=0, pitch=0)))
            m = S(get_topology=lambda: [(wp(1,-1,0),wp(2,-1,0)),(wp(3,-1,0),wp(1,-1,0))],
                  get_waypoint_xodr=wp)
            r = export_graph(p,m)
            self.assertTrue(r["summary"]["passed"])
            self.assertEqual(r["lanes"][0]["successors"], [])
            self.assertEqual(r["summary"]["non_driving_boundaries"][0]["target_type"], "shoulder")
            # Unlike a known shoulder, an unknown target must fail the audit.
            m.get_topology = lambda: [(wp(1,-1,0),wp(999,-1,0)),(wp(3,-1,0),wp(1,-1,0))]
            self.assertFalse(export_graph(p,m)["summary"]["passed"])


if __name__ == '__main__':
    unittest.main()
