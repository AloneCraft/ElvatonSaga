"""市場口の外れの草地を、既存の地表層と同じ格子に沿って広げる。"""
from math import hypot

from surface import noise

# 市場の荷車を基準に、道を挟む草地と家並みの手前に草のまとまりを作る。
PATCHES = ((17., -9., 20., 12.), (37., -11., 23., 15.),
           (30., 15., 22., 12.), (54., 19., 20., 12.))


# 草と落ち葉を補う狭い区画。章の自動配置と標準ブラシのプレビューで共用する。
PCG_PATCHES = ((-1020., -2848., 12.), (-1004., -2854., 13.), (-1010., -2815., 12.))

# 市場の開始カメラから見える丘の尾根と、その手前へつながる斜面。
RISE_PATCHES = ((-924., -2874., 22., 16.), (-920., -2857., 24., 17.),
                (-944., -2850., 19., 19.), (-903., -2837., 22., 12.))


def meadow(geometry, layers, excluded, market, seed):
    """既存の草地だけを強める。河床・石畳・建物のマスクはそのまま使う。"""
    width, height = geometry['size']
    x0, y0 = geometry['origin']
    step = geometry['spacing']
    grass = layers['Meadow']
    road = layers['Trail']
    bed = layers['Riverbed']
    forest = layers['ForestFloor']
    output = bytearray(grass)
    if len(excluded) != width * height:
        raise ValueError('市場口の地表と除外範囲が一致しません')
    for row in range(height):
        y = y0 + step*row
        dy = y - market[1]
        if not -30. < dy < 36.:
            continue
        for col in range(width):
            index = row*width + col
            x = x0 + step*col
            dx = x - market[0]
            if not -4. < dx < 77. or excluded[index] or grass[index] < 12:
                continue
            if road[index] > 110 or bed[index] > 22 or forest[index] > 105:
                continue
            cover = max(1. - hypot((dx-cx)/rx,(dy-cy)/ry) for cx,cy,rx,ry in PATCHES)
            if cover <= 0:
                continue
            blend = min(1., cover*2.5)*(1.-road[index]/130.)
            cluster = noise(x/5.1,y/5.1,seed+981)
            edge = noise(x/2.4,y/2.4,seed+193)
            target = (160. + 70.*cluster + 23.*edge) * (1. - forest[index]/255.)
            output[index] = max(grass[index],round(target*blend))
    return bytes(output)


def rise_meadow(geometry, layers, excluded, seed):
    """丘には草地と土の濃淡を残し、道路・建物・川底には草地を足さない。"""
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    grass = bytearray(layers['Meadow'])
    if len(excluded) != width*height:
        raise ValueError('丘の地表と除外範囲が一致しません')
    for row in range(height):
        y = oy+row*spacing
        if not -2890 < y < -2825:
            continue
        for col in range(width):
            x = ox+col*spacing
            idx = row*width+col
            if (not -963 < x < -879 or excluded[idx] or grass[idx]<12
                    or layers['Trail'][idx]>8 or layers['Riverbed'][idx]>12 or layers['ForestFloor'][idx]>105):
                continue
            coverage = max(1.-hypot((x-cx)/rx,(y-cy)/ry) for cx,cy,rx,ry in RISE_PATCHES)
            if coverage<=0:
                continue
            large = noise(x/13.8,y/13.8,seed+340)
            small = noise(x/3.1,y/3.1,seed+215)
            target = (123.+105.*large+25.*small)*min(1.,2.55*coverage)
            grass[idx] = max(grass[idx],round(target))
    return bytes(grass)
