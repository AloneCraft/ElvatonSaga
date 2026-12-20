"""第1章の保存済み塗装上で細砂利の比較版を検査する。"""
from unittest import TestCase
from pathlib import Path
from math import cos,sin,radians
from ground_chapter import read
from paint_masks import PaintState
from river_edge import groups,exposure

frame=dict(position_m=(-921,-2997.633),yaw_deg=-41.34)

def measure():
    s=PaintState.restore(read(Path(__file__).parent/'Registration/W1PaintState.json')['data'])
    def rows(layers,graded):
        return list(groups(s.geometry,layers,frame,graded))
    old=rows(s.applied,False)
    new=rows(s.applied,True)
    more=new[len(old):]
    if not more or new[:len(old)]!=old or new!=rows(s.applied,True):
        raise AssertionError('元の配置か再現性が変化')
    for layer,value in [('Trail',255),('Riverbed',0)]:
        masked={**s.applied,layer:bytes([value])*len(s.manual)}
        if any('Sediment/' in p[0] for p in rows(masked,True)):
            raise AssertionError(layer)
    separate=list(groups(s.geometry,s.applied,frame,True,identify=True))
    if separate[:len(old)]!=old or separate[len(old):]!=[('Near/'+k,*row) for k,*row in more]:
        raise AssertionError('近距離用の区分が違います')
    sizes=[]
    angle=radians(frame['yaw_deg'])
    for key,x,y,size,yaw,flat in more:
        if not key.endswith('SM_EvsGrit_0') or not .22<exposure(x,y)<.8:raise AssertionError(key)
        a=cos(angle)*(x+921)+sin(angle)*(y+2997.633)
        b=-sin(angle)*(x+921)+cos(angle)*(y+2997.633)
        if abs(b+.8*sin(.41*a))<.47999:raise AssertionError('砂の筋')
        sizes.append(size*1000)
    sizes.sort()
    return {'従来の岸の全配置':len(old),'追加砂利':len(more),'追加三角形数_LOD0換算':32*len(more),
            '原寸幅1m換算の粒径mm_10_50_90百分位':[round(sizes[len(sizes)*i//10],2) for i in (1,5,9)]}

class TestGradedEdge(TestCase):
    def test_chapter(self):
        self.assertGreater(measure()['追加砂利'],0)

    def test_paint_changes_gravel_and_preserves_generated_plants(self):
        state = PaintState.restore(read(Path(__file__).parent/'Registration/W1PaintState.json')['data'])
        original = list(groups(state.geometry, state.applied, frame, True))
        painted = {**state.applied, 'Riverbed': bytes(len(state.manual))}
        restored = list(groups(state.geometry, painted, frame, True, plants=state.applied))
        self.assertTrue(restored)
        self.assertTrue(any('Sediment/' in row[0] for row in original))
        self.assertEqual(restored, [row for row in original if 'Plants/' in row[0]])

    def test_river_margin_respects_paint_and_reserved_cells(self):
        from river_margin import debris, driftwood, points
        state = PaintState.restore(read(Path(__file__).parent/'Registration/W1PaintState.json')['data'])
        geometry, layers, reserved = state.geometry, state.applied, state.manual
        baseline = list(points(geometry, layers, reserved))
        self.assertTrue(baseline)
        self.assertEqual(baseline, list(points(geometry, layers, reserved)))
        wood = list(driftwood(geometry, layers, reserved))
        self.assertTrue(wood)
        deposits = list(debris(geometry, layers, reserved))
        self.assertEqual(baseline + deposits, list(points(geometry, layers, reserved, with_driftwood=True)))
        self.assertTrue(any(row[0] == 'HovsBeachRock' for row in deposits))
        self.assertTrue(any(row[0] == 'MossyLog' and row[3] < .5 for row in deposits))
        self.assertFalse(list(debris(geometry,layers,reserved,profile={'skipChance':1.})))
        self.assertNotEqual(deposits,list(debris(geometry,layers,reserved,profile={'spacingM':7})))
        self.assertTrue(all(key == 'MossyLog' and .55 <= length <= 1.65 for key, _, _, length, _ in wood))
        dry = dict(layers, Riverbed=bytes(len(reserved)))
        flooded = dict(layers, Riverbed=bytes([255])*len(reserved))
        road = dict(layers, Trail=bytes([255])*len(reserved))
        for changed in (dry, flooded, road):
            self.assertFalse(list(points(geometry, changed, reserved, with_driftwood=True)))
        self.assertFalse(list(points(geometry, layers, bytes([1])*len(reserved), with_driftwood=True)))

if __name__=='__main__':
    import json
    print(json.dumps(measure(),ensure_ascii=False,indent=2))
