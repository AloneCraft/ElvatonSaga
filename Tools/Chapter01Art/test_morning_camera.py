from pathlib import Path
import unittest
from morning_camera import evaluate
from ground_chapter import read


class TestSequencePlan(unittest.TestCase):
    def test_story_timing(self):
        tools=Path(__file__).parent
        config=read(tools/'morning_shots.json')
        frames=read(tools/'Registration/W1.json')['frames']
        market,reveal=config['sequences']
        self.assertEqual(market['trigger'],'ch01.start')
        self.assertEqual(reveal['trigger'],'ch01.2')
        self.assertTrue(market['shots'][0]['dew'])
        self.assertEqual(market['shots'][0]['keys'][-1][0],48)
        self.assertEqual([s['anchor'] for s in market['shots']],
                         ['Market','Market','Market','Boat','Market'])
        self.assertEqual(market['shots'][3]['keys'][-1][0],60)
        self.assertTrue(all(s['anchor']=='Boat' for s in reveal['shots']))
        for scene in (market,reveal):
            samples=[]
            for shot in scene['shots']:
                keys=list(evaluate(shot,frames[shot['anchor']],lambda x,y:20))
                samples.append(keys)
                self.assertEqual(keys[0][0],0)
                for first,last in zip(keys,keys[1:]):
                    self.assertGreater(last[0],first[0])
                    self.assertLess(abs(first[1][5]-last[1][5]),90)
                for _,values,focus in keys:
                    self.assertGreaterEqual(values[2],2010)
                    self.assertGreater(focus,0)
            ground_cut=samples[1] if scene is market else samples[0]
            self.assertLessEqual(ground_cut[0][1][2],2020)
            seconds=sum(keys[-1][0] for keys in samples)/config['fps']
            self.assertEqual(seconds,13.5 if scene is market else 6)

    def test_relative_motion(self):
        shot={'keys':[[0,[0,0,.15],[1,0,.25],1]]}
        frame={'position_m':[3,4,0],'yaw_deg':90}
        _,values,focus=next(evaluate(shot,frame,lambda x,y:10))
        self.assertEqual(values[:3],(300,400,1015))
        self.assertAlmostEqual(values[5],90)
        self.assertEqual(focus,100)

    def test_look_from_ground_toward_an_object_at_water_height(self):
        shot={'keys':[[0,[0,0,1],[0,0,0],9]]}
        slope={'position_m':[0,0,0],'yaw_deg':0}
        wheel={'position_m':[10,0,18],'yaw_deg':0,'fixed_height':True}
        _,values,focus=next(evaluate(shot,slope,lambda x,y:27,target_frame=wheel))
        self.assertEqual(values[:3],(0,0,2800))
        self.assertAlmostEqual(values[4],-45)
        self.assertEqual(focus,900)
