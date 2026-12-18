"""川底と林縁の地表に、既存の砂利の細かな色と法線を重ねる。"""

from collections import Counter

from river_edge import FIELD_CENTER


ROOT = '/Game/Evs/Art/Ground/'
SOURCES = ('M_EvsGround', 'M_EvsGroundRidge')
SUFFIX = 'Close'
HALF_SIZE_CM = 2500.
EDGE_CM = 450.


def build(u, source):
    library = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    props = u.MaterialProperty
    name = source.get_name() + SUFFIX
    target = ROOT + name
    if library.does_asset_exist(target):
        raise RuntimeError('接写用の材質が既にあります '+target)
    mat = library.duplicate_asset(ROOT+source.get_name(), target)
    if not mat:
        raise RuntimeError(target)
    color = ed.get_material_property_input_node(mat, props.MP_BASE_COLOR)
    normal = ed.get_material_property_input_node(mat, props.MP_NORMAL)
    if not color or not normal:
        raise RuntimeError('既存の地表材質の入力なし '+source.get_name())

    def node(kind, x, y, **attrs):
        result = ed.create_material_expression(mat, getattr(u, 'MaterialExpression'+kind), x, y)
        for key, value in attrs.items():
            result.set_editor_property(key, value)
        return result

    def link(source, target, pin=''):
        if not ed.connect_material_expressions(source, '', target, pin):
            raise RuntimeError((source.get_name(), target.get_name(), pin))
        return target

    def op(kind, x, y, **pins):
        result = node(kind, x, y)
        for name, source in pins.items():
            link(source, result, name)
        return result

    def scalar(kind, source, value, x, y):
        return link(source, node(kind, x, y, const_b=value), 'A')

    def saturate(source, x, y):
        return link(source, node('Saturate', x, y))

    def sample(path, coords, x, y, sampler):
        texture = u.load_asset(ROOT+'Sediment/'+path)
        if not texture:
            raise RuntimeError(path)
        return link(coords, node('TextureSample', x, y, texture=texture,
                                 sampler_type=getattr(u.MaterialSamplerType, 'SAMPLERTYPE_'+sampler)), 'UVs')

    def paint(layer, y):
        return node('LandscapeLayerSample', -4250, y, parameter_name=layer)

    xy = link(node('WorldPosition', -4700, 17900),
              node('ComponentMask', -4470, 17900, r=True, g=True, b=False, a=False))
    center = node('Constant2Vector', -4470, 18100, r=FIELD_CENTER[0]*100, g=FIELD_CENTER[1]*100)
    offset = op('Subtract', -4240, 17900, A=xy, B=center)
    distance = link(offset, node('Abs', -4010, 17900))
    dx = link(distance, node('ComponentMask', -3780, 17900, r=True, g=False, b=False, a=False))
    dy = link(distance, node('ComponentMask', -3780, 18100, r=False, g=True, b=False, a=False))
    extent = op('Max', -3550, 17900, A=dx, B=dy)
    edge = scalar('Subtract', extent, HALF_SIZE_CM, -3320, 17900)
    region = saturate(scalar('Multiply', edge, -1/EDGE_CM, -3090, 17900), -2860, 17900)

    forest = scalar('Multiply', paint('ForestFloor', 18400), .72, -4000, 18400)
    bank = op('Max', -3780, 18400, A=forest, B=paint('BankGrowth', 18600))
    painted = op('Max', -3550, 18400, A=bank, B=paint('Riverbed', 18800))
    trail = link(paint('Trail', 19000), node('OneMinus', -4010, 19000))
    surface = op('Multiply', -3320, 18400, A=painted, B=trail)
    depth = node('PixelDepth', -4240, 19300)
    near = saturate(scalar('Multiply', scalar('Subtract', depth, 1000., -4010, 19300),
                           -1/560., -3780, 19300), -3550, 19300)
    local = op('Multiply', -2630, 18100, A=region, B=surface)
    weight = op('Multiply', -2400, 18100, A=local, B=near)

    # 砂利の色で明暗を細かく崩し、広い範囲の地色を残す。
    texcoords = scalar('Multiply', xy, 1/63., -4000, 19600)
    albedo = sample('T_EvsGravel_A', texcoords, -3770, 19600, 'COLOR')
    tone = link(albedo, node('DotProduct', -3540, 19600), 'A')
    link(node('Constant3Vector', -3760, 19850, constant=u.LinearColor(.28, .55, .17, 1)), tone, 'B')
    factor = scalar('Add', scalar('Multiply', tone, 1.58, -3310, 19600), .70, -3080, 19600)
    colored = op('Multiply', -2850, 19600, A=color, B=factor)
    rgb = op('LinearInterpolate', -2160, 18900, A=color, B=colored, Alpha=weight)

    detail = sample('T_EvsGravel_N', texcoords, -3770, 20100, 'NORMAL')
    detail_xy = link(detail, node('ComponentMask', -3530, 20100, r=True, g=True, b=False, a=False))
    detail_vector = op('AppendVector', -3300, 20100, A=detail_xy,
                       B=node('Constant', -3540, 20300, r=0.))
    gain = scalar('Multiply', weight, .89, -2160, 18100)
    relief = op('Multiply', -3070, 20100, A=detail_vector, B=gain)
    final_normal = link(op('Add', -2820, 20100, A=normal, B=relief), node('Normalize', -2570, 20100))
    if not (ed.connect_material_property(rgb, '', props.MP_BASE_COLOR)
            and ed.connect_material_property(final_normal, '', props.MP_NORMAL)):
        raise RuntimeError('接写用材質の出力をつなげません')
    ed.recompile_material(mat)
    if not library.save_loaded_asset(mat, only_if_is_dirty=False):
        raise RuntimeError('材質を保存できません '+target)
    return mat


def assign(u, actors, log, *, create=False, verify=False):
    center_x, center_y = (value*100 for value in FIELD_CENTER)
    variants = {}
    counts = Counter()
    for actor in actors:
        if not isinstance(actor, u.LandscapeProxy):
            continue
        for tile in actor.get_components_by_class(u.LandscapeComponent):
            center, half, _ = u.SystemLibrary.get_component_bounds(tile)
            if abs(center.x-center_x) >= half.x+HALF_SIZE_CM or abs(center.y-center_y) >= half.y+HALF_SIZE_CM:
                continue
            material = tile.get_editor_property('override_material') or actor.get_editor_property('landscape_material')
            full_name = material.get_path_name() if material else ''
            source = next((name for name in SOURCES if full_name in
                           (ROOT+name+'.'+name, ROOT+name+SUFFIX+'.'+name+SUFFIX)), None)
            if source is None:
                raise RuntimeError('比較範囲に他の地表材質があります '+full_name)
            if verify and material.get_name() != source+SUFFIX:
                raise RuntimeError('接写用材質の割り当てがありません '+tile.get_name())
            if material.get_name() == source:
                if source not in variants:
                    variants[source] = u.load_asset(ROOT+source+SUFFIX) or (build(u, material) if create else None)
                    if not variants[source]:
                        raise RuntimeError('接写用材質がありません '+source)
                tile.modify()
                tile.set_editor_property('override_material', variants[source])
            counts[source+SUFFIX] += 1
    if not counts:
        raise RuntimeError('比較範囲の地表がありません')
    log('足元の細部を適用した地表', dict(counts))
    return counts
