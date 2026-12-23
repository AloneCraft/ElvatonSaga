"""地表に沿わせる倒木。寸法はcm。"""
from itertools import product
from math import radians, tan
from unittest import TestCase

from river_log_seat import fit


class TestRiverLogSeat(TestCase):
    def place(self, height, width=74):
        low = [(x,0,0) for x in range(-240,241,32)]
        bounds = list(product((-240,240),(-width,width),(0,80)))
        return fit(low,bounds,(120,0),0,(1,1,1),height,[(-160,0),(400,0)],'trunk')

    def test_both_supports_follow_the_slope_in_either_direction(self):
        for gradient in (-.35,0,.25):
            with self.subTest(gradient=gradient):
                plan = self.place(lambda x,y:900+gradient*x)
                grade = tan(radians(plan['pitch']))
                self.assertAlmostEqual(grade,gradient,places=3)
                for x in (-240,240):
                    height = plan['z']+grade*x
                    self.assertLessEqual(height,900+gradient*(x+120))
                    self.assertGreater(height,880+gradient*(x+120))

    def test_dip_does_not_leave_a_large_opening(self):
        plan = self.place(lambda x,y: 740 if 60<x<180 else 850)
        self.assertLessEqual(plan['z']-740,62)
        self.assertEqual(plan,self.place(lambda x,y: 740 if 60<x<180 else 850))

    def test_too_wide_for_the_registered_obstacle(self):
        with self.assertRaises(RuntimeError):
            self.place(lambda x,y:0,width=81)
