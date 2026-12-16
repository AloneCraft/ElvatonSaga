"""手塗りされた林地と川底の補助配置。座標と長さはm。"""
from collections import defaultdict
from dataclasses import dataclass
from math import floor,hypot
from random import Random
from paint_masks import PaintState,validate

SIDE=8
KEYS=('ForestFloor','Riverbed','Trail','RiverMoisture')

def changed_indices(old,new,width,height):
    """同じ行はバイト列でまとめて比較し、変更した行だけ画素を調べる。"""
    if len(old)!=width*height or len(new)!=width*height:raise ValueError('塗装範囲の不一致')
    if old==new:return
    for start in range(0,len(old),width):
        a,b=old[start:start+width],new[start:start+width]
        if a!=b:
            for i,(x,y) in enumerate(zip(a,b)):
                if x!=y:yield start+i

def observed_details(base,last,observed):
    """プレビューは最初の地図との差を使う。取り消した地点は元の所有状態に戻す。"""
    geo=base.geometry
    if last.geometry!=geo or base.applied.keys()!=observed.keys():raise ValueError('対象地形または層の変更')
    validate(geo,observed)
    active=bytearray(last.manual)
    for layer in ('ForestFloor','Riverbed'):
        for i in changed_indices(last.applied[layer],observed[layer],*geo['size']):
            active[i]=int(base.manual[i] or observed['ForestFloor'][i]!=base.applied['ForestFloor'][i]
                          or observed['Riverbed'][i]!=base.applied['Riverbed'][i])
    return PaintState(geo,observed.copy(),bytes(active))

def painted(state,previous=None,enabled=None):
    """地表の手修正と、森林・川底を意図的に塗った点を区別する。"""
    if previous is not None and previous.geometry!=state.geometry:raise ValueError('地形の変更')
    if enabled is None:enabled=bytes(len(state.manual))
    validate(state.geometry,{'enabled':enabled})
    if any(v>1 for v in enabled):raise ValueError('補助配置の範囲が不正です')
    active=bytearray(enabled)
    for k in range(len(active)):
        if not state.manual[k]:
            active[k]=0
        elif previous is not None and any(previous.applied[layer][k]!=state.applied[layer][k] for layer in ('ForestFloor','Riverbed')):
            active[k]=1
    return PaintState(state.geometry,state.applied,bytes(active))

@dataclass(frozen=True)
class Patch:
    changed: frozenset
    previous: dict
    following: dict

def tile(index,width):
    j,i=divmod(index,width)
    return i//SIDE,j//SIDE

def cells(geo,block):
    w,h=geo['size']
    bx,by=block
    for j in range(by*SIDE,min(h,(by+1)*SIDE)):
        for i in range(bx*SIDE,min(w,(bx+1)*SIDE)):
            yield j*w+i

class Occupied:
    """すでに生成される林床・川辺の近くには大きな追加物を重ねない。"""
    def __init__(self,positions=()):
        self.grid=defaultdict(list)
        for x,y in positions:self.grid[floor(x),floor(y)].append((x,y))

    def near(self,x,y,radius):
        return any(hypot(x-a,y-b)<radius for i in range(floor(x-radius),floor(x+radius)+1)
                   for j in range(floor(y-radius),floor(y+radius)+1)
                   for a,b in self.grid.get((i,j),()))

def proposals(state,index,excluded,occupied):
    geo,layers=state.geometry,state.applied
    if not state.manual[index] or excluded[index] or layers['Trail'][index]>4:return
    step=geo['spacing']
    j,i=divmod(index,geo['size'][0])
    x=geo['origin'][0]+i*step
    y=geo['origin'][1]+j*step
    bed=layers['Riverbed'][index]/255
    forest=layers['ForestFloor'][index]/255
    wet=layers['RiverMoisture'][index]/255
    # 座標で乱数を独立させる。別区画の消去や処理順では変えない。
    rng=Random(f'ground:{round(x*1000)}:{round(y*1000)}')
    if bed>=.32:
        for n in range(4):
            dx,dy=rng.uniform(-.34,.34)*step,rng.uniform(-.34,.34)*step
            yaw,gate=rng.uniform(0,360),rng.random()
            size=rng.uniform(.16,.38) if n else rng.uniform(.36,.58)
            if gate>bed*(.61+.39*wet):continue
            if occupied.near(x+dx,y+dy,size*.65):continue
            yield 'HovsBeachRock',x+dx,y+dy,size,yaw
    elif bed<.07 and forest>.22:
        key=rng.choice(('Elderberry_02','Elderberry_05','MossyLog','HovsBeachRock'))
        yaw=rng.uniform(0,360)
        dx,dy=rng.uniform(-.17,.17)*step,rng.uniform(-.17,.17)*step
        size=min(step*.57,rng.uniform(.58,1.1) if key=='MossyLog' else rng.uniform(.34,.69))
        if rng.random()<=forest*.62 and not occupied.near(x+dx,y+dy,size*.9):
            yield key,x+dx,y+dy,size,yaw

def build(state,excluded,occupied=None,blocks=None):
    geo=state.geometry
    validate(geo,state.applied)
    validate(geo,{'manual':state.manual,'exclude':excluded})
    if not set(KEYS)<=state.applied.keys() or geo['spacing']<=0:raise ValueError('塗装の構成が違います')
    w,h=geo['size']
    if occupied is None:occupied=Occupied()
    if blocks is None:blocks={tile(i,w) for i,v in enumerate(state.manual) if v}
    result={}
    for block in sorted(blocks):
        points=tuple(point for index in cells(geo,block) for point in proposals(state,index,excluded,occupied))
        if points:result[block]=points
    return result

def difference(before,after,excluded,occupied=None):
    if before.geometry!=after.geometry:raise ValueError('地形変更時は全体を再計算してください')
    w,h=before.geometry['size']
    changes=set()
    for old,new in [(before.manual,after.manual)]+[(before.applied[k],after.applied[k]) for k in KEYS]:

        changes.update(changed_indices(old,new,w,h))
    blocks={tile(i,w) for i in changes}
    a=build(before,excluded,occupied,blocks)
    b=build(after,excluded,occupied,blocks)
    touched=frozenset(k for k in blocks if a.get(k)!=b.get(k))
    return Patch(touched,{k:a[k] for k in touched if k in a},{k:b[k] for k in touched if k in b})
