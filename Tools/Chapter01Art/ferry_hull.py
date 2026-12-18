"""渡し舟の船底、通し板、船首尾の板と船内の補強材を組み立てる。単位はm。"""


def hull_width(x, t):
    return (1.35 + .25 * t) * (1 - .46 * (x / 4) ** 4)


def rise(x):
    return .38 * (x / 4) ** 4


def build_ferry(loft, box):
    stations = [-4 + .2 * i for i in range(41)]
    # 船底の短い板は材質上の木目で表し、メッシュは一枚につなぐ。
    loft([
        [(x, side * hull_width(x, 0), rise(x) + z)
         for z, side in ((0, -1), (0, 1), (.12, 1), (.12, -1))]
        for x in stations
    ], 4)
    for side in (-1, 1):
        for row in range(6):
            bottom, top = row / 6, (row + .983) / 6
            # 各段の四隅を両端までつなぎ、途中の断面に蓋を作らない。
            # 上の板の下端が奥に隠れるため、板の継ぎ目に明るい穴が開かない。
            loft([
                [(x, side * (hull_width(x, t) - inset), rise(x) + .90 * t)
                 for t, inset in ((bottom, .018), (top, 0), (top, .073), (bottom, .073))]
                for x in stations
            ], 6 if row == 5 else 4 + row % 2, smooth_edge=0)
        for x in (-2.8, -1.6, -.4, .8, 2, 3.2):
            # 外板の内側に沿わせ、各高さで板の外へ出ないようにする。
            loft([
                [(u, side * (hull_width(u, t) - inset), rise(u) + .90 * t)
                 for t, inset in ((.10, .090), (.93, .090), (.93, .165), (.10, .165))]
                for u in (x - .038, x + .038)
            ], 6)
        # 腰掛けは船首・船尾側ほど狭い。板の端と下面の位置で内幅を求める。
        seat_end = 2.7 + .21
        seat_bottom = (.67 - rise(seat_end)) / .90
        seat_half_width = hull_width(seat_end, seat_bottom) - .085
        box((side * 2.7, 0, .72), (.42, 2 * seat_half_width, .10), 5)
        inner = hull_width(2.7, .36) - .20
        for y in (-inner, inner):
            box((side * 2.7, y, .76), (.14, .14, 1.20), 6)
        for row in range(6):
            bottom, top = row / 6, (row + .985) / 6
            loft([
                [(x, edge * (hull_width(4, t) - .012), rise(4) + .90 * t)
                 for t, edge in ((bottom, -1), (bottom, 1), (top, 1), (top, -1))]
                for x in (side * 3.945, side * 4.015)
            ], 6 if row == 5 else 4 + row % 2)
