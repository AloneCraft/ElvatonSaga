from pathlib import Path
from random import Random
from unittest import TestCase

from brush_preview import Session
from paint_details import Occupied,build,painted
from paint_masks import PaintState


def brush(values,geometry,cx,cy,radius,layer,amount):
    w,h=geometry['size']
    out=bytearray(values[layer])
    for k in range(w*h):
        j,i=divmod(k,w)
        if (i-cx)**2+(j-cy)**2<=radius**2:out[k]=amount
    return dict(values,**{layer:bytes(out)})


class TestBrush(TestCase):
    def setUp(self):
        self.geo=dict(size=[33,29],origin=[-967,-3030],spacing=2)
        self.weights={k:bytes(33*29) for k in ('ForestFloor','Meadow','Trail','BankGrowth','Riverbed','RiverMoisture')}
        self.base=PaintState.start(self.geo,self.weights)
        self.excluded=bytes(33*29)
        self.session=Session(self.base,self.excluded,Occupied())
        self.applied=[]

    def run_stroke(self,current):
        def apply(points,patch):
            self.applied.append(patch)
            self.assertEqual(points,build(painted(self.base.refresh(self.geo,current,self.weights)[0],self.base),self.excluded))
        self.assertIsNone(self.session.sample(current,apply))
        self.session.sample(current,apply)
        self.assertEqual(self.session.state.applied,current)

    def test_cross_tile_and_undo(self):
        forest=brush(self.weights,self.geo,8,8,5,'ForestFloor',255)
        self.run_stroke(forest)
        prior=self.session.points
        self.assertEqual(set(prior),{(0,0),(1,0),(0,1),(1,1)})
        bed=brush(forest,self.geo,25,21,4,'Riverbed',255)
        self.run_stroke(bed)
        for block,points in prior.items():
            self.assertIs(self.session.points[block],points)
        self.assertTrue(all(p[0]=='HovsBeachRock' for pts in self.applied[-1].following.values() for p in pts))
        self.run_stroke(forest)
        self.assertEqual(prior,self.session.points)
        self.run_stroke(self.weights)
        self.assertEqual(self.session.points,{})

    def test_occupancy_and_road(self):
        river=brush(self.weights,self.geo,16,16,6,'Riverbed',255)
        self.run_stroke(river)
        locations=[(x,y) for pts in self.session.points.values() for _,x,y,*_ in pts]
        self.assertGreater(len(locations),20)
        self.assertFalse(build(self.session.state,self.excluded,Occupied(locations)))
        self.assertFalse(build(self.session.state,bytes([1])*len(self.excluded)))
        self.run_stroke(brush(river,self.geo,16,16,6,'Trail',255))
        self.assertFalse(self.session.points)

    def test_interrupted_paint_and_failure(self):
        river=brush(self.weights,self.geo,4,4,3,'Riverbed',255)
        def fail(*args):raise RuntimeError('地形の取得に失敗')
        for frame in [river,self.weights,river]:self.assertIsNone(self.session.sample(frame,fail))
        with self.assertRaises(RuntimeError):self.session.sample(river,fail)
        self.assertEqual(self.session.state,self.base)
        self.assertFalse(self.session.points)

    def test_partial_matches_complete(self):
        current=self.weights
        random=Random(771)
        for _ in range(40):
            current=brush(current,self.geo,random.randrange(33),random.randrange(29),random.randint(1,5),
                          random.choice(('Trail','Riverbed','RiverMoisture','ForestFloor')),random.choice((0,125,255)))
            self.run_stroke(current)
            self.assertEqual(self.session.points,build(self.session.state,self.excluded))
        self.assertGreater(len(self.applied),5)

    def test_paint_only_moisture(self):
        start=brush(self.weights,self.geo,8,8,6,'Riverbed',255)
        state=PaintState.start(self.geo,start)
        session=Session(state,self.excluded,Occupied())
        observed=brush(start,self.geo,8,8,5,'RiverMoisture',255)
        for _ in range(2):session.sample(observed,lambda *args:self.fail('湿りだけで石が増えた'))
        self.assertFalse(session.points)

    def test_save_and_rebuild(self):
        from tempfile import TemporaryDirectory
        import json
        from paint_masks import pack,unpack
        from ground_checkpoint import checkpoint
        current=brush(self.weights,self.geo,12,14,5,'ForestFloor',255)
        self.run_stroke(current)
        class Reader:
            def region(_,key,rect):return current[key]
        with TemporaryDirectory(dir=Path(__file__).resolve().parents[2]/'Work/Scratch') as folder:
            out=Path(folder)/'record.json'
            checkpoint(Reader(),[0,0,33,29],self.base,out,None,pack(self.excluded),pack(self.base.manual))
            data=json.loads(out.read_text(encoding='utf8'))
            state=PaintState.restore(data['data'])
            detail=painted(state,enabled=unpack(data['brush_cells']))
            self.assertTrue(self.session.points)
            self.assertEqual(build(detail,unpack(data['brush_exclude'])),self.session.points)
