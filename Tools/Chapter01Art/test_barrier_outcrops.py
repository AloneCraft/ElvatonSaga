import unittest
from math import cos, radians, sin
from pathlib import Path

from barrier_outcrops import LIMIT, in_core, reach, rocks
from ground_chapter import read


class BarrierOutcropTests(unittest.TestCase):
    def test_remaining_registered_barrier_and_its_endpoints(self):
        registry = Path(__file__).parent/'Registration'
        layout = read(registry/'modules.json')['BAR-001644']
        x0, y0, _ = read(registry/'W1.json')['frames']['BAR-001644']['position_m']
        line = [(x+x0, y+y0) for x, y in layout['layout']['line_m']]
        anchors = [(row['label'], row['position_m'][0]+x0, row['position_m'][1]+y0)
                   for row in layout['members']]
        exterior = [row for row in anchors if not in_core(*row[1:])]
        design = list(rocks(line, exterior))
        self.assertEqual(len(exterior), 323)
        self.assertGreater(len(design), len(exterior))
        self.assertGreater(len({rock.mesh for rock in design}), 1)
        self.assertEqual(list(rocks(line, reversed(exterior))), design)
        for rock in design:
            tilt = radians(rock.roll)
            span = abs(cos(tilt))*rock.length + abs(sin(tilt))*rock.height
            upper_bound = reach(rock.x, rock.y, rock.axis, span, line) + rock.width/2
            self.assertLessEqual(upper_bound, LIMIT)
