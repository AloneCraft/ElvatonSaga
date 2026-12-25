# 世界は東西につながっている（DEC-449）。右端で切れる陸の続きを、左端の海に作る。右端と、右下の南（W1）は変えない。
# 順番: north_terrain.py の後、make_w2.py の前。上端と下端は全部海なので、そのままつながる。
import math, random
N = 2048
PATH = 'Work/WorldPlan/world_plan_mask.raw'
SEA = 1
G = {}
def noise(x, y, s):
    def h(a, b):
        k = (a, b, s)
        if k not in G: G[k] = random.Random(a * 374761393 + b * 668265263 + s * 1442695040).random()
        return G[k]
    a, b = math.floor(x), math.floor(y); u, v = x - a, y - b; u = u*u*(3-2*u); v = v*v*(3-2*v)
    p = h(a, b) + (h(a+1, b) - h(a, b)) * u; q = h(a, b+1) + (h(a+1, b+1) - h(a, b+1)) * u
    return p + (q - p) * v
def fbm(x, y, s, k=1.0): return .55*noise(x/70/k, y/70/k, s) + .3*noise(x/30/k, y/30/k, s+1) + .15*noise(x/11/k, y/11/k, s+2)
def land_runs(P):
    out, s = [], None
    for y in range(N + 1):
        on = y < N and P[y*N + N-1] != SEA
        if on and s is None: s = y
        if not on and s is not None: out.append((s, y-1)); s = None
    return out
def wrap(P):
    for k, (a, b) in enumerate(land_runs(P)):
        half, mid = (b - a + 1) / 2, (a + b) / 2
        reach = min(235, half * 3.3)                 # 岬の長さ（1 画素 = 7.875m）
        size = min(1, half / 69)                     # 小さい陸は、ゆらぎも小さくする
        for x in range(int(reach * 1.25)):
            t = min(1, x / reach); grow = min(1, x / (26 * size + 1)); grow *= grow
            hh = half * (1 + .16 * math.sin(math.pi * min(1, t * 1.5))) * (1 - t ** 2.3) ** .62
            c = mid - half * .38 * math.sin(t * 2.6)
            for y in range(max(0, int(mid - half * 2.2)), min(N, int(mid + half * 2.2))):
                d = hh + .5 - abs(y - c) + (fbm(x, y, 1500 + k*20, size) - .5) * 84 * size * grow - max(0, x - reach * .8) * .45   # 岬の先は細って終わる
                if d <= 0 or P[y*N + x] != SEA: continue
                row = min(b, max(a, round(mid + (y - c) / max(1, hh + .5) * half + (fbm(x, y, 1560 + k*20, size) - .5) * 40 * size * grow)))
                cls = P[row*N + N-1]
                f = fbm(x, y, 1600 + k*20)
                if size > .5 and x > 10:
                    if cls == 3 and row < 1054 and x > 24 + f * 60: cls = 5                # 山の中の細い平地は、右端のそばだけ
                    if cls == 5 and (d < 9 + f * 14 or t > .72 + (f - .5) * .5): cls = 3   # 海ぎわと岬の先は平地
                    elif cls == 5 and d > 24 and x > 34 and fbm(x, y, 1660) + min(0, (x - 90) / 260) > .45: cls = 6
                    if cls == 3 and d < 9 and t > .45 and f > .5: cls = 7
                    elif cls == 3 and d > 8 and fbm(x, y, 1640) > .55: cls = 4
                P[y*N + x] = cls
if __name__ == '__main__':
    P = bytearray(open(PATH, 'rb').read()); before = bytes(P)
    wrap(P)
    bad = [y for y in range(N) if P[y*N] != P[y*N + N-1]]
    assert not bad, ('左右の端の分類が違う行', bad[:10])
    assert all(P[x] == P[(N-1)*N + x] == SEA for x in range(N)), '上下の端が海でない'
    print('右端の陸', land_runs(P), '左端へ足した画素', sum(p != q for p, q in zip(P, before)))
    open(PATH, 'wb').write(P)
