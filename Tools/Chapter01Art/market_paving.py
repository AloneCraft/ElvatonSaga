"""広場と街路の既存材質に、世界座標でつながる石と土を割り当てる。"""

MATERIAL = '/Game/Evs/Art/Morning/M_Paving'
QUIXEL = '/Game/Evs/Art/Quixel/'
SEDIMENT = '/Game/Evs/Art/Ground/Sediment/'


STONE_TAG = 'EvsMarketPavingStoneFace'
STONE_CODE = """
float2 Bend = float2(6.0,3.5)*sin(float2(Position.y*0.025+Position.x*0.004,
                                        Position.x*0.016+Position.y*0.009));
float2 Shifted = Position+Bend;
float Row = floor(Shifted.y/38.0);
float2 Grid = float2(Shifted.x/58.0 + 0.5*fmod(abs(Row),2.0), Shifted.y/38.0);
float2 Cell = floor(Grid), P = frac(Grid);
float Seed = frac(sin(dot(Cell,float2(12.9898,78.233)))*43758.5453);
float2 Edge = abs(P-0.5)-float2(0.33+0.03*Seed,0.31+0.03*Seed);
float Chamfer = length(max(Edge,0.0))+min(max(Edge.x,Edge.y),0.0);
float Uneven = 0.012*sin(P.y*18.0+Seed*7.0)*cos(P.x*13.0);
float Stone = 1.0-smoothstep(0.075,0.112,Chamfer+Uneven);
float2 Patch = float2(Seed>0.5 ? P.x : 1.0-P.x, Seed>0.27 ? P.y : 1.0-P.y);
float2 UV = (float2(780,765)+(0.06+Patch*0.88)*float2(152,170))/1024.0;
float Drift = 0.5 + 0.24*sin(Position.x*0.017 + sin(Position.y*0.007)*2.1)
                  + 0.26*sin(Position.y*0.028 - Position.x*0.011);
float Dirt = saturate(Wear+0.82*smoothstep(0.49,0.83,Drift));
return float3(UV,1.0-Stone*(1.0-Dirt));
"""


def finish_stone(u, material):
    library, editing = u.EditorAssetLibrary, u.MaterialEditingLibrary
    revision = library.get_metadata_tag(material, STONE_TAG)
    if revision == '1':
        return material
    if revision or library.get_metadata_tag(material, 'EvsMarketPaving') != '2':
        raise RuntimeError('対象の舗装材質を確認できません')

    def inputs(node):
        return editing.get_inputs_for_material_expression(material, node)

    def nodes(kind):
        return [n for n in u.ObjectIterator(kind) if n.get_outer() == material]

    stone = [n for n in nodes(u.MaterialExpressionTextureSample) if
             (tex := n.get_editor_property('texture')) and tex.get_name() in ('T_StoneWall_A', 'T_StoneWall_N')]
    if len(stone) != 2:
        raise RuntimeError('舗装の色と法線の石材を確認できません')
    scales = [[node for node in inputs(sample) if isinstance(node,u.MaterialExpressionMultiply)]
              for sample in stone]
    if len(scales[0])!=1 or scales[1]!=scales[0]:
        raise RuntimeError('舗装の色と法線の座標が別です')
    position, = [node for node in inputs(scales[0][0]) if isinstance(node,u.MaterialExpressionSubtract)]
    lerps = nodes(u.MaterialExpressionLinearInterpolate)
    candidates = [(node,[blend for blend in lerps if node in inputs(blend)])
                  for node in nodes(u.MaterialExpressionSaturate)]
    matches = [(node,blends) for node,blends in candidates if len(blends)==3]
    if len(matches)!=1:
        raise RuntimeError('踏み土・法線・粗さの接続を確認できません')
    wear,blends = matches[0]

    def connect(source, target, pin, channel=''):
        if not editing.connect_material_expressions(source, channel, target, pin):
            raise RuntimeError((target.get_name(), pin))

    result = editing.create_material_expression(material,u.MaterialExpressionCustom,-840,-1200)
    result.set_editor_property('description','石の表面と目地の踏み土')
    result.set_editor_property('code',STONE_CODE)
    result.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
    args=[]
    for name in ('Position','Wear'):
        arg=u.CustomInput()
        arg.set_editor_property('input_name',name)
        args.append(arg)
    result.set_editor_property('inputs',args)
    connect(position,result,'Position')
    connect(wear,result,'Wear')
    uv = editing.create_material_expression(material,u.MaterialExpressionComponentMask,-610,-1050)
    mix = editing.create_material_expression(material,u.MaterialExpressionComponentMask,-610,-1260)
    for target, flags in ((uv,(True,True,False)),(mix,(False,False,True))):
        for pin,value in zip(('r','g','b'),flags):
            target.set_editor_property(pin,value)
        target.set_editor_property('a',False)
        connect(result,target,'')
    for sample in stone:
        connect(uv,sample,'UVs')
    for blend in blends:
        connect(mix,blend,'Alpha')
    editing.recompile_material(material)
    library.set_metadata_tag(material,STONE_TAG,'1')
    if not library.save_loaded_asset(material,False):
        raise RuntimeError('舗装材質を保存できません')
    return material


def build(u):
    library = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    material = u.load_asset(MATERIAL)
    if not isinstance(material, u.Material):
        raise RuntimeError('市場と街路の材質を開けません')
    if library.get_metadata_tag(material, 'EvsMarketPaving') == '2':
        return finish_stone(u, material)

    specs = {
        'stone_color': (QUIXEL + 'T_StoneWall_A', False),
        'stone_normal': (QUIXEL + 'T_StoneWall_N', True),
        'soil_color': (QUIXEL + 'T_ForestGround_A', False),
        'soil_normal': (QUIXEL + 'T_ForestGround_N', True),
        'sand_color': (SEDIMENT + 'T_EvsSand_A', False),
    }
    textures = {key: (u.load_asset(path), normal) for key, (path, normal) in specs.items()}
    if not all(isinstance(tex, u.Texture2D) for tex, _ in textures.values()):
        raise RuntimeError('市場の既存の石材または土のテクスチャがありません')
    ed.delete_all_material_expressions(material)

    def node(kind, x, y, **props):
        expression = ed.create_material_expression(material, getattr(u, 'MaterialExpression' + kind), x, y)
        for key, value in props.items():
            expression.set_editor_property(key, value)
        return expression

    def link(source, target, pin='', channel=''):
        if not ed.connect_material_expressions(source, channel, target, pin):
            raise RuntimeError((source.get_name(), target.get_name(), pin))
        return target

    def op(kind, x, y, **inputs):
        target = node(kind, x, y)
        for key, value in inputs.items():
            link(value, target, key)
        return target

    def scalar(kind, source, value, x, y):
        return link(source, node(kind, x, y, const_b=value), 'A')

    def vector(x, y, r, g, b):
        return node('Constant3Vector', x, y, constant=u.LinearColor(r, g, b, 1))

    def sample(name, uv, x, y):
        texture, normal = textures[name]
        sampler = u.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else u.MaterialSamplerType.SAMPLERTYPE_COLOR
        return link(uv, node('TextureSample', x, y, texture=texture, sampler_type=sampler), 'UVs')

    # 隣り合う街路のメッシュをまたいでもUVを連続させる。
    world = node('WorldPosition', -1600, 90)
    xy = link(world, node('ComponentMask', -1400, 90, r=True, g=True, b=False, a=False))
    origin = node('Constant2Vector', -1420, 270, r=-103560., g=-280740.)
    offset = op('Subtract', -1210, 90, A=xy, B=origin)
    stone_uv = scalar('Multiply', offset, 1/245., -1020, -350)
    soil_uv = scalar('Multiply', offset, 1/156., -1020, 170)
    patch_uv = scalar('Multiply', offset, 1/640., -1020, 720)

    stone = op('Multiply', -490, -320, A=sample('stone_color', stone_uv, -820, -510),
               B=vector(-800, -280, .56, .49, .39))
    soil = op('Multiply', -490, 90, A=sample('soil_color', soil_uv, -820, 20),
              B=vector(-800, 220, .83, .72, .59))
    patch = link(sample('sand_color', patch_uv, -820, 700),
                 node('ComponentMask', -600, 700, r=True, g=False, b=False, a=False))
    shifted = scalar('Subtract', patch, .23, -450, 700)
    spread = scalar('Multiply', shifted, 4.5, -260, 700)
    wear = link(spread, node('Saturate', -70, 700))
    color = op('LinearInterpolate', 185, -240, A=stone, B=soil, Alpha=wear)
    stone_normal = sample('stone_normal', stone_uv, -810, -880)
    soil_normal = sample('soil_normal', soil_uv, -810, 400)
    detail = op('LinearInterpolate', 170, 185, A=stone_normal, B=soil_normal, Alpha=wear)
    # 面ごとの接線に依存せず、同じ世界の向きで浅い凹凸を出す。
    material.set_editor_property('tangent_space_normal', False)
    slope = link(detail, node('ComponentMask', 370, 160, r=True, g=True, b=True, a=False))
    planar = op('Multiply', 580, 170, A=slope, B=vector(325, 300, .26, .26, 0))
    surface = op('Add', 800, 185, A=node('VertexNormalWS', 580, 365), B=planar)
    normal = link(surface, node('Normalize', 1000, 185))
    roughness = node('LinearInterpolate', 405, 400, const_a=.77, const_b=.92)
    link(wear, roughness, 'Alpha')
    for expression, prop in (
        (color, u.MaterialProperty.MP_BASE_COLOR),
        (normal, u.MaterialProperty.MP_NORMAL),
        (roughness, u.MaterialProperty.MP_ROUGHNESS),
    ):
        if not ed.connect_material_property(expression, '', prop):
            raise RuntimeError(f'市場の材質を接続できません {prop}')
    library.set_metadata_tag(material, 'EvsMarketPaving', '2')
    return finish_stone(u, material)


if __name__ == '__main__':
    import unreal

    if '-evsmarketpavingrebuild' not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('市場材質を作り直す場合は -EvsMarketPavingRebuild を指定してください')
    build(unreal)
