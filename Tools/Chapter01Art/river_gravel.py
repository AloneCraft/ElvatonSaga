"""川筋に沿う砂利の堆積。座標と粒径はメートル。"""
import math
import random
from river_relief import deposit


def bars(seed=815):
    rng=random.Random(seed)
    for _ in range(460):
        s=rng.uniform(-10,10)
        d=rng.uniform(-5.4,5.4)
        if deposit(s,d)>2.5 and rng.random()<.78:
            continue
        width=rng.uniform(.046,.21)
        length=rng.uniform(.24,.73)
        bend=rng.uniform(-.38,.38)
        for _ in range(132):
            x=rng.gauss(0,length)
            y=rng.gauss(0,width)
            t=s+x
            cross=d+y+bend*x+.055*math.sin(5*x+1.7*s)
            if abs(t)>11.6 or abs(cross)>5.8:
                continue
            # 越流した縁の粒ほど小さい。大粒の下を砂に埋める。
            size=.012+.054*rng.random()**1.55/(1+.42*abs(y)/width)
            yield t,cross,size

def seams(seed):
    """川筋を横切る砂の間に残る細砂利。外縁は粒数と粒径を減らす。"""
    rng=random.Random(seed+4729)
    for lane in range(-4,5):
        phase=rng.uniform(-.4,.4)
        for i in range(480):
            s=(i-240)*.025
            center=lane*.88-.31+.27*math.sin(1.85*s+phase+lane)+.13*math.sin(4*s+lane)
            width=.095+.19*(.5+.5*math.sin(2.1*s+lane))**2
            for j in range(14):
                t=s+rng.random()*.025
                a=(j+rng.random()-7)/7
                d=center+a*width
                if rng.random()>.88-.55*a*a or deposit(t,d)>4.2:continue
                size=(.014+.041*rng.random()**1.75)*(1-.32*abs(a))
                yield t,d,size


def shoals(seed):
    # 砂利の間を埋める粒。位置ごとに粒径と密度が変わり、砂のまま残る小さな窪みを作る。
    rng=random.Random(seed+19537)
    for i in range(400):
        t=(i-200)*.024
        for j in range(290):
            s=t+.024*rng.random()
            d=(j-145+rng.random())*.024
            flow=d+.31*math.sin(s*1.8)+.11*math.cos(s*4.8+d)
            band=.5+.5*math.sin(flow*8.4+math.cos(s*3.1-d))
            if rng.random()>.19+.68*band:continue
            yield s,d,.008+.018*rng.random()**.8+.01*band
