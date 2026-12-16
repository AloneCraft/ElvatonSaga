from pathlib import Path
import unittest
from ground_chapter import chapter,clearances,read


class TestChapterGround(unittest.TestCase):
    def test_forest_edit(self):
        """同じ幹から再現でき、道と川底を塗った部分だけが消える。"""
        from forest_floor import clusters
        n=25
        geo=dict(origin=(-12,-12),spacing=1,size=(n,n))
        layers={k:bytearray(n*n) for k in ('Trail','Riverbed','ForestFloor','BankGrowth','Meadow')}
        layers['ForestFloor'][:]=bytes([255])*n*n
        trees=[(-6,0),(6,0)]
        original=set(clusters(geo,layers,trees))
        self.assertEqual(original,set(clusters(geo,layers,reversed(trees))))
        for mask in ('Trail','Riverbed'):
            edited={k:bytearray(v) for k,v in layers.items()}
            for j in range(n):edited[mask][j*n:j*n+12]=bytes([255])*12
            result=set(clusters(geo,edited,trees))
            self.assertTrue(result and original-result)
            self.assertEqual(result,{p for p in original if round(p[1]+12)>=12})

    def test_ridge_normals(self):
        """平地、東上がり、北上がりで地形法線の向きと軸を確認する。"""
        from ridge_normals import STEP,encode
        for dx,dy,expected in [(0,0,(255,128,128)),(0,1,(218,37,128)),(1,0,(218,128,37))]:
            tex=encode([(dx*i+dy*j)*STEP for j in range(5) for i in range(5)],5)
            self.assertEqual(tuple(tex[54:57]),expected)

    def test_river_edge_erase(self):
        """林床と礫の部分消去後も周囲の配置を変えない。"""
        from river_edge import groups
        from paint_masks import PaintState
        saved=read(Path(__file__).resolve().parent/'Registration/W1PaintState.json')
        state=PaintState.restore(saved['data'])
        geo=state.geometry
        frame=dict(position_m=(-921,-2997.633),yaw_deg=-41.34)
        before=set(groups(geo,state.applied,frame))
        after={k:bytearray(v) for k,v in state.applied.items()}
        width=geo['size'][0]
        def col(x):return round((x-geo['origin'][0])/geo['spacing'])
        for v in after.values():
            for j in range(geo['size'][1]):
                v[j*width+col(-925):j*width+col(-915)]=bytes(col(-915)-col(-925))
        result=set(groups(geo,after,frame))
        self.assertTrue(before and result)
        self.assertFalse(any(col(-925)<=col(x)<col(-915) for _,x,*_ in result))
        stable=lambda rows:{r for r in rows if abs(r[1]+920)>10}
        self.assertEqual(stable(before),stable(result))
        self.assertTrue(all(any(('Plants/' in r[0])==plant for r in before-result) for plant in (True,False)))

    def test_sand_contact(self):
        """回転した砂州の三角面と消去・道の除外を確認する。"""
        from river_relief import PaintedBar
        frame=dict(position_m=(-21,14),yaw_deg=16)
        geo=dict(size=[41,41],origin=[-41,-6],spacing=1)
        full=bytes([255])*1681
        empty=bytes(1681)
        def bar(bed,trail):
            return PaintedBar(frame,geo,dict(Riverbed=bed,Trail=trail),40,40)
        sand=bar(full,empty)
        self.assertGreater(sand.height(*sand.xy(0,0)),0)
        self.assertEqual(sand.height(*sand.xy(1.6,0)),0)
        self.assertLess(max(bar(empty,empty).values),0)
        self.assertLess(max(bar(full,full).values),0)
        for i,j in [(17,21),(21,19),(23,23)]:
            k=j*41+i
            for a,b,indices in [(1/3,1/3,(k,k+1,k+41)),(2/3,2/3,(k+1,k+41,k+42))]:
                x,y=sand.xy((i+a-20)*.08,(j+b-20)*.08)
                self.assertAlmostEqual(sand.height(x,y),max(0,sum(sand.values[t] for t in indices)/3))

    def test_slide(self):
        from ground_slide import Fan,debris
        from math import hypot
        reg=Path(__file__).resolve().parent/'Registration'
        frames=read(reg/'W1.json')['frames']
        wheel=frames['Wheel']['position_m']
        fan=Fan(frames['Slide'],read(reg/'modules.json')['Slide']['layout']['radius_m'])
        self.assertEqual(len(fan.values),(fan.n+1)*(fan.m+1))
        self.assertLess(max(fan.values[:161]+fan.values[-161:]+fan.values[::161]+fan.values[160::161]),0)
        _,points=clearances(reg)
        local=[p for p in points if hypot(p[0]-fan.x,p[1]-fan.y)<fan.radius+p[2]]
        self.assertTrue(local)
        items=list(debris(fan,wheel,1643,local))
        self.assertGreater(len(set(k for k,*_ in items)),4)
        self.assertTrue(items==list(debris(fan,wheel,1643,local)))
        for k,x,y,r,yaw in items:
            for px,py,limit in local:
                self.assertGreaterEqual(hypot(x-px,y-py)-1.8*r,limit)
            self.assertLess(hypot(x-fan.x,y-fan.y)+1.8*r,fan.radius-.8)
            self.assertGreaterEqual(hypot(x-wheel[0],y-wheel[1])-1.8*r,4)

    def test_crag_regions(self):
        """平地、低地、川の中心は岩壁の追加対象から外す。"""
        from ground_crags import faces
        def sites(height):
            return list(faces(height,(0,0),(1,0)))
        self.assertEqual(sites(lambda x,y:85),[])
        self.assertEqual(sites(lambda x,y:min(32,24+2*x)),[])
        wall=sites(lambda x,y:95+1.4*x)
        self.assertGreater(len(wall),0)
        self.assertEqual(wall,sites(lambda x,y:95+1.4*x))
        for x,y,z,radius,yaw,pitch,roll,h in wall:
            self.assertGreaterEqual(z,35)
            self.assertGreaterEqual(abs(y)-radius,9-1e-7)

    def test_gravel_paint(self):
        """両方の砂州で舟・桟橋の空間と、部分消去・街道の塗り直しを保護する。"""
        from ground_colony import grouped
        from paint_masks import PaintState
        import math
        registry=Path(__file__).resolve().parent/'Registration'
        saved=read(registry/'W1PaintState.json')['data']
        geo=saved['geometry']
        layers=PaintState.restore(saved).applied
        frames=read(registry/'W1.json')['frames']
        modules=read(registry/'modules.json')
        def stones(data):
            return [r for r in grouped(geo,data,registry,True,True,True,True) if 'Plants/' not in r[0]]
        def index(r):
            x,y=r[1:3]
            a,b=geo['origin']
            return round((x-a)/geo['spacing'])+geo['size'][0]*round((y-b)/geo['spacing'])
        original=stones(layers)
        for name in ('Boat','Dock'):
            frame=frames[name]
            x,y=frame['position_m'][:2]
            axis=complex(math.cos(math.radians(frame['yaw_deg'])),math.sin(math.radians(frame['yaw_deg'])))
            (a,b),(c,d)=modules[name]['layout']['exclude_plants_xy_m']
            local=[complex(r[1]-x,r[2]-y)/axis for r in original]
            self.assertTrue(any(abs(p)<8 for p in local))
            self.assertFalse(any(a<=p.real<=c and b<=p.imag<=d for p in local))
        erase=index((None,-920,-2999))
        trail=index(next(r for r in original if abs(r[1]+989)<8))
        selected={index(r) for r in original}
        self.assertTrue({erase,trail}<=selected)
        ink={k:bytearray(v) for k,v in layers.items()}
        ink['Riverbed'][erase]=0
        ink['Trail'][trail]=255
        self.assertTrue(stones(ink)==[r for r in original if index(r) not in (erase,trail)])

    def test_local_erase(self):
        """市場の草をひと区画消しても、範囲外の配置、材質、縮尺、向きは変わらない。"""
        from ground_colony import grouped
        tools=Path(__file__).resolve().parent
        registry=tools/'Registration'
        geo,_,layers,_=chapter(tools.parents[1],registry,[])
        before=list(grouped(geo,layers,registry))
        def index(row):
            x,y=row[1:3]
            a,b=geo['origin']
            return round((x-a)/geo['spacing'])+geo['size'][0]*round((y-b)/geo['spacing'])
        cell=index(next(r for r in before if 'Plants/' in r[0]))
        ink=bytearray(layers['Meadow'])
        ink[cell]=0
        after=list(grouped(geo,{**layers,'Meadow':ink},registry))
        self.assertTrue(any('Ground/' in r[0] for r in before))
        expected=[r for r in before if index(r)!=cell or 'Plants/' not in r[0]]
        self.assertLess(len(expected),len(before))
        self.assertTrue(after==expected,'消去範囲外の配置も変化しました')

    def test_footprints_and_borders(self):
        tools=Path(__file__).resolve().parent
        registry=tools/'Registration'
        _,points=clearances(registry)
        self.assertTrue(any((b.get('radius_m') or 0)>10 for b in read(registry/'bindings.json')))
        self.assertLessEqual(max(r for x,y,r in points),2.)
        geo,_,layers,excluded=chapter(tools.parents[1],registry,[])
        w,h=geo['size']
        for buf in layers.values():
            self.assertFalse(any(buf[:w]+buf[-w:]+buf[::w]+buf[w-1::w]))
        self.assertGreater(sum(excluded),0)
        self.assertGreater(sum(layers['Riverbed']),0)
        self.assertGreater(sum(layers['Meadow']),0)

    def test_shingle_corners(self):
        """舟・桟橋を覆う格子点全てで砂利だけが除外され、川筋の別地点は残る。"""
        from ground_chapter import shingle_boxes,absolute
        from math import floor
        registry=Path(__file__).resolve().parent/'Registration'
        frames=read(registry/'W1.json')['frames']
        modules=read(registry/'modules.json')
        def covered(x,y):
            for (cx,cy),(c,s),(w,h) in shingle_boxes(registry,2):
                if abs((x-cx)*c+(y-cy)*s)<=w and abs((y-cy)*c-(x-cx)*s)<=h:
                    return True
            return False
        for key in ('Boat','Dock'):
            (x1,y1),(x2,y2)=modules[key]['layout']['footprint_xy_m']
            for x in (x1,0,x2):
                for y in (y1,0,y2):
                    px,py=absolute(frames[key],(x,y))
                    for i in (0,1):
                        for j in (0,1):
                            self.assertTrue(covered(2*(floor(px/2)+i),2*(floor(py/2)+j)))
        self.assertFalse(covered(-921,-2998))
