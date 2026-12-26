# ゲームの地形は、分類の表を「ゆがめた位置」で読む（FEvsMaskTerrain::WarpPoint。DEC-121）。ここはその式の写し。
# C++ の式や既定値（WarpAmplitudeM・WarpWavelengthM・種）を変えたら、ここも直して make_w2.py を流し直す。
import os
from concurrent.futures import ThreadPoolExecutor
import numpy as np
AMP, WAVE = 200.0, 1200.0
U = np.uint64
def mix(z):
    z = z + U(0x9E3779B97F4A7C15); z = (z ^ (z >> U(30))) * U(0xBF58476D1CE4E5B9); z = (z ^ (z >> U(27))) * U(0x94D049BB133111EB); return z ^ (z >> U(31))
def unit(seed, a, b, layer):
    h = mix(mix(np.full(a.shape, seed, U)) ^ a.astype(np.int64).astype(U)); h = mix(h ^ (b.astype(np.int64).astype(U) + U(0x632BE59BD9B4E019)))
    return (mix(h ^ U((layer + 0xD6E8FEB86659FD93) % 2 ** 64)) >> U(11)).astype(float) / 2 ** 53
def noise(x, y, layer, seed):                # FEvsTerrainSampler::GradientNoise
    ix, iy = np.floor(x), np.floor(y); fx, fy = x - ix, y - iy; fade = lambda t: t * t * t * (t * (t * 6 - 15) + 10)
    x0, y0 = int(ix.min()), int(iy.min())    # 角の向きは先に表にする（同じ角を何度も計算しない）
    gx, gy = np.meshgrid(np.arange(x0, int(ix.max()) + 2), np.arange(y0, int(iy.max()) + 2), indexing='ij'); an = unit(seed, gx, gy, layer) * 2 * np.pi; ca, sa = np.cos(an), np.sin(an)
    i, j = ix.astype(int) - x0, iy.astype(int) - y0; at = lambda a, b: ca[i + a, j + b] * (fx - a) + sa[i + a, j + b] * (fy - b)
    u, v = fade(fx), fade(fy); a = at(0, 0) + (at(1, 0) - at(0, 0)) * u; b = at(0, 1) + (at(1, 1) - at(0, 1)) * u
    return (a + (b - a) * v) * 1.41421356237
def offset(x, y, seed=1):                    # 位置 (x, y) の高さを読むときの、ずれ［m］
    f = lambda x, y, layer: AMP * sum(noise(x * 2 ** k / WAVE, y * 2 ** k / WAVE, layer + k, seed) * .5 ** k for k in range(3)) / 1.75
    cut = [slice(i, i + 64) for i in range(0, len(x), 64)]                  # 小さく分けて並べて計算する（結果は同じ）
    with ThreadPoolExecutor(os.cpu_count()) as pool: return tuple(np.concatenate(list(pool.map(lambda s: f(x[s], y[s], layer), cut))) for layer in (2000, 2100))
def inverse(x, y, seed=1):                   # 読む位置が (x, y) になる、元の位置
    px, py = x.copy(), y.copy()
    for _ in range(60):
        dx, dy = offset(px, py, seed); nx, ny = x - dx, y - dy; e = max(abs(nx - px).max(), abs(ny - py).max()); px, py = nx, ny
        if e < .5: break
    return px, py, e
def pixels(n, cell):                         # 表の画素の中心（行 0 が北の端、列 0 が西の端）
    return np.meshgrid(n * cell / 2 - (np.arange(n) + .5) * cell, (np.arange(n) + .5) * cell - n * cell / 2, indexing='ij')
def read(table, cell, x, y):                 # 表の (x, y) の画素。外は端の値
    n = len(table); at = lambda v: np.clip(np.floor((v + n * cell / 2) / cell), 0, n - 1).astype(int)
    return table[n - 1 - at(x), at(y)]
