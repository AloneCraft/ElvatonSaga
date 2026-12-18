"""第1章の林縁で下草の背丈を変え、樹木の差し替え時に根元を保つ。"""
from math import cos, hypot, sin

BEECH_ASSET_ROOT = '/Game/Evs/Art/Forest/Beech/Meshes/Trees/'
BEECH_TREES = {
    'SM_EuropeanHornbeam_Forest_04': 'SM_Beech_Tree_a',
    'SM_EuropeanHornbeam_Forest_06': 'SM_Beech_Tree_c',
}


def is_bank_tree(name):
    return name.startswith('SM_EuropeanHornbeam') or name in BEECH_TREES.values()


def beech_clear_of_bank_camera(x, y):
    # 林縁から川底への通常視点で、カメラの旋回と樹冠の張り出しを見込む。
    viewpoints = ((-914.4, -2990.4), (-917.0, -2993.7), (-920.3, -2996.9))
    return all(hypot(x - px, y - py) >= 15. for px, py in viewpoints)


def fit_tree(u, transform, before, after):
    """同じ高さに合わせ、幹の水平位置と外接箱の底を保つ。"""
    if before.box_extent.z <= 0 or after.box_extent.z <= 0:
        raise ValueError('高さのない樹木を配置できません')
    ratio = before.box_extent.z / after.box_extent.z
    old_base = before.origin.z - before.box_extent.z
    new_base = after.origin.z - after.box_extent.z
    scale = transform.scale3d
    p = transform.translation
    p.z += scale.z * (old_base - ratio * new_base)
    transform.translation = p
    transform.scale3d = u.Vector(scale.x * ratio, scale.y * ratio, scale.z * ratio)
    return transform


def form(key, x, y):
    species = key.rsplit('/', 1)[-1].removeprefix('SM_')
    if not species.startswith(('BeechFern_', 'KikuyuGrass_', 'CloverVarieties_')):
        return 1., 1.
    a, b = x + 921., y + 2997.633
    reach, across = .7508*a - .6605*b, .6605*a + .7508*b
    edge = min(1., max(0., (25.-max(abs(reach), abs(across)))/3.5))
    if not edge:
        return 1., 1.
    # 長い群落を作り、短い変化を混ぜて背丈の切り替えを崩す。
    group = .5 + .24*sin(.83*reach + .36*across) + .17*cos(1.34*across - .27*reach) + .09*sin(3.28*reach + 1.7*across)
    if species.startswith('BeechFern_'):
        spread, height = .71 + .30*group, .39 + .72*group
    elif species.startswith('KikuyuGrass_'):
        spread, height = .80 + .25*group, .54 + .56*group
    else:
        spread, height = .92 + .16*group, .80 + .22*group
    return 1.+edge*(spread-1.), 1.+edge*(height-1.)


def reshape(u, transform, mesh, factors):
    """メッシュの根元を固定し、風で揺れる草の寸法だけ変える。"""
    spread, height = factors
    if (spread, height)==(1., 1.):
        return transform
    bounds=mesh.get_bounds()
    pivot=u.Vector(bounds.origin.x,bounds.origin.y,bounds.origin.z-bounds.box_extent.z)
    contact=u.MathLibrary.transform_location(transform,pivot)
    scale=transform.scale3d
    transform.scale3d=u.Vector(scale.x*spread,scale.y*spread,scale.z*height)
    transform.translation+=contact-u.MathLibrary.transform_location(transform,pivot)
    return transform
