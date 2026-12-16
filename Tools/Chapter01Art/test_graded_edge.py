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

if __name__=='__main__':
    import json
    print(json.dumps(measure(),ensure_ascii=False,indent=2))
