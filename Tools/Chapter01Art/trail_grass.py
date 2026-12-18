"""標準ペイントの道の重みから、踏み土の小石と道端の落ち葉を出す。"""

NAMES = ('TrailStones', 'TrailLitter')
VERGE = 'TrailVerge'
VERGE_CULL = 2370
NORMAL_NODE = 'Trail compacted gravel normal'
HLSL = """float2 p = Position.xy * 0.01;
float scattered = 0.5 + 0.5 * sin(p.x * 0.76 + p.y * 0.41 + sin(p.y * 0.92) * 1.6);
float flecks = 0.5 + 0.5 * sin(p.x * 2.12 - p.y * 1.75);
float trail = smoothstep(0.18, 0.86, Trail);
float dry = 1.0 - smoothstep(0.13, 0.46, Bed);
float edge = smoothstep(0.20, 0.45, Trail) * (1.0 - smoothstep(0.64, 0.98, Trail));
float trees = smoothstep(0.03, 0.26, max(Forest, Bank));
return float2(trail * dry * (0.35 + 0.65 * scattered * flecks),
              edge * trees * dry * (0.30 + 0.70 * scattered));"""

VERGE_HLSL = """float2 p = Position.xy * 0.01;
float edge = smoothstep(0.07, 0.24, Trail) * (1.0 - smoothstep(0.38, 0.69, Trail));
float surrounding = smoothstep(0.09, 0.41, max(Meadow, max(Forest, Bank)));
float dry = 1.0 - smoothstep(0.06, 0.25, Bed);
float tuft = 0.5 + 0.5 * sin(p.x * 1.43 + sin(p.y * 2.17) + p.y * 0.61);
float leaves = 0.5 + 0.5 * sin(p.y * 3.11 - p.x * 1.96);
return edge * surrounding * dry * (0.18 + 0.82 * smoothstep(0.10, 0.78, tuft * (0.55 + 0.45 * leaves)));"""


def apply_verge(u, material, output, *, verify=False):
    from ground_material import grass
    from shingle_bands import connect

    ed = u.MaterialEditingLibrary
    names = tuple(ed.get_material_expression_input_names(output))
    entries = list(output.get_editor_property('grass_types'))
    inputs = list(ed.get_inputs_for_material_expression(material, output))
    if len(inputs) != len(entries):
        raise RuntimeError('道端の草を追加する前の接続が不完全です')
    if names and names[-1] == VERGE:
        kind = entries[-1].get_editor_property('grass_type')
        if kind.get_name() != 'GT_'+VERGE or not isinstance(inputs[-1], u.MaterialExpressionCustom):
            raise RuntimeError('道端の草タイプが異なります')
        if inputs[-1].get_editor_property('code') != VERGE_HLSL:
            raise RuntimeError('道端の密度式が異なります')
        return False
    if verify or names[-2:] != NAMES:
        raise RuntimeError('道端の草を追加する位置を確認できません')

    existing = u.load_asset('/Game/Evs/Art/Ground/GT_'+VERGE)
    if existing:
        entry = u.GrassInput()
        entry.set_editor_property('name', VERGE)
        entry.set_editor_property('grass_type', existing)
    else:
        entry = grass(VERGE, [
            ('Plants/SM_KikuyuGrass_01', 820, .34, .65, VERGE_CULL, .68),
            ('Plants/SM_CloverVarieties_02', 420, .33, .66, VERGE_CULL),
            ('Plants/SM_BeechFern_04', 105, .30, .54, VERGE_CULL, .84),
        ])
    output.set_editor_property('grass_types', entries + [entry])
    mask = ed.create_material_expression(material, u.MaterialExpressionCustom, -630, 13300)
    mask.set_editor_property('description', 'Trail verge plant density')
    mask.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT1)
    mask.set_editor_property('code', VERGE_HLSL)
    layers = {'Trail':'Trail', 'Meadow':'Meadow', 'Forest':'ForestFloor', 'Bank':'BankGrowth', 'Bed':'Riverbed'}
    pins = []
    for name in ('Position', *layers):
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    mask.set_editor_property('inputs', pins)
    pos = ed.create_material_expression(material, u.MaterialExpressionWorldPosition, -1390, 13200)
    connect(ed, pos, mask, 'Position')
    for index, (pin, layer) in enumerate(layers.items()):
        sample = ed.create_material_expression(material, u.MaterialExpressionLandscapeLayerSample,
                                               -1390, 13380 + 165*index)
        sample.set_editor_property('parameter_name', layer)
        connect(ed, sample, mask, pin)
    connect(ed, mask, output, VERGE)
    if list(ed.get_inputs_for_material_expression(material, output))[:-1] != inputs:
        raise RuntimeError('道端の追加で既存の地表配置が変わりました')
    return True


def checked(u, material, output):
    ed = u.MaterialEditingLibrary
    names = tuple(ed.get_material_expression_input_names(output))
    inputs = ed.get_inputs_for_material_expression(material, output)
    entries = list(output.get_editor_property('grass_types'))
    stop = len(names) - (1 if names[-1:] == (VERGE,) else 0)
    trail = slice(stop-2, stop)
    if (names[trail] != NAMES or len(inputs) != len(entries)
            or [entry.get_editor_property('grass_type').get_name() for entry in entries[trail]]
                != ['GT_'+name for name in NAMES]):
        raise RuntimeError('道の小石と落ち葉の草タイプが異なります '+material.get_name())
    for node in inputs[trail]:
        source, = ed.get_inputs_for_material_expression(material, node)
        if not isinstance(source, u.MaterialExpressionCustom) or source.get_editor_property('code') != HLSL:
            raise RuntimeError('道の塗装への接続が異なります '+material.get_name())


def finish_normal(u, material, *, verify=False):
    ed = u.MaterialEditingLibrary
    prop = u.MaterialProperty.MP_NORMAL
    source = ed.get_material_property_input_node(material, prop)
    if source and source.get_class().get_name()=='MaterialExpressionCustom' and source.get_editor_property('description')==NORMAL_NODE:
        return False
    if verify or not source:
        raise RuntimeError('踏み土の法線への接続がありません '+material.get_name())

    def node(kind, x, y, **properties):
        item = ed.create_material_expression(material,getattr(u,'MaterialExpression'+kind),x,y)
        for name,value in properties.items():
            item.set_editor_property(name,value)
        return item

    pins = []
    for name in ('Original','Detail','Trail','Bed'):
        pin = u.CustomInput()
        pin.set_editor_property('input_name',name)
        pins.append(pin)
    mix = node('Custom',-400,12000,description=NORMAL_NODE,inputs=pins,
               output_type=u.CustomMaterialOutputType.CMOT_FLOAT3,
               code='float w=0.57*smoothstep(0.18,0.88,Trail)*(1.0-smoothstep(0.16,0.55,Bed)); return normalize(lerp(Original,Detail,w));')
    pos = node('WorldPosition',-1550,12100)
    xy = node('ComponentMask',-1370,12100,r=True,g=True,b=False,a=False)
    uv = node('Multiply',-1190,12100,const_b=1/98.)
    texture = u.load_asset('/Game/Evs/Art/Ground/Sediment/T_EvsGravel_N')
    sampler = (u.MaterialSamplerType.SAMPLERTYPE_VIRTUAL_NORMAL if texture.get_editor_property('virtual_texture_streaming')
               else u.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    detail = node('TextureSample',-970,12100,texture=texture,sampler_type=sampler)
    inputs = [(source,ed.get_material_property_input_node_output_name(material,prop),mix,'Original'),
              (pos,'',xy,''),(xy,'',uv,'A'),(uv,'',detail,'UVs'),(detail,'RGB',mix,'Detail')]
    for index,(pin, layer) in enumerate((('Trail','Trail'),('Bed','Riverbed'))):
        sample = node('LandscapeLayerSample',-970,12400+180*index,parameter_name=layer)
        inputs.append((sample,'',mix,pin))
    if not all(ed.connect_material_expressions(a,output,b,pin) for a,output,b,pin in inputs):
        raise RuntimeError('踏み土の細かな凹凸を接続できません')
    if not ed.connect_material_property(mix,'',prop):
        raise RuntimeError('踏み土の法線を割り当てられません')
    ed.recompile_material(material)
    return True


def apply(u, material, output, *, verify=False):
    from ground_material import grass
    from shingle_bands import connect

    ed = u.MaterialEditingLibrary
    names = tuple(ed.get_material_expression_input_names(output))
    if names[-2:] == NAMES or names[-3:] == (*NAMES, VERGE) or verify:
        checked(u, material, output)
        return finish_normal(u,material,verify=verify)

    inputs = list(ed.get_inputs_for_material_expression(material, output))
    entries = list(output.get_editor_property('grass_types'))
    if len(inputs) != len(entries):
        raise RuntimeError('道の入力追加前に地表の草を照合できません')
    grit = u.load_asset('/Game/Evs/Art/Ground/Sediment/SM_EvsGrit_0/StaticMeshes/SM_EvsGrit_0')
    if not grit:
        raise RuntimeError('既存の細砂利が見つかりません')
    entries.extend((grass(NAMES[0], [('SM_HovsBeachRock', 160, .024, .079, 1700, .48),
                                     (grit, 720, .009, .027, 670, .82)]),
                    grass(NAMES[1], [('Plants/SM_DeadLeaves_04', 100, .52, 1.08, 1300),
                                     ('Plants/SM_DeadLeaves_10', 64, .48, .86, 1050)])))
    output.set_editor_property('grass_types', entries)

    mask = ed.create_material_expression(material, u.MaterialExpressionCustom, -950, 10400)
    mask.set_editor_property('description', 'Trail gravel and leaf litter')
    mask.set_editor_property('code', HLSL)
    mask.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT2)
    params = (('Trail','Trail'), ('Bed','Riverbed'), ('Forest','ForestFloor'), ('Bank','BankGrowth'))
    pins = []
    for name in ('Position', *(key for key,_ in params)):
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    mask.set_editor_property('inputs', pins)
    pos = ed.create_material_expression(material, u.MaterialExpressionWorldPosition, -1390, 10300)
    connect(ed, pos, mask, 'Position')
    for index,(pin,layer) in enumerate(params):
        node = ed.create_material_expression(material, u.MaterialExpressionLandscapeLayerSample,-1360,10500+150*index)
        node.set_editor_property('parameter_name', layer)
        connect(ed, node, mask, pin)
    for index,name in enumerate(NAMES):
        channel = ed.create_material_expression(material, u.MaterialExpressionComponentMask, -625, 10400+210*index)
        for prop,enabled in zip(('r','g','b','a'),(index==0,index==1,False,False)):
            channel.set_editor_property(prop, enabled)
        connect(ed, mask, channel, '')
        connect(ed, channel, output, name)
    if list(ed.get_inputs_for_material_expression(material,output))[:len(inputs)] != inputs:
        raise RuntimeError('既存の地表の植生または川石の入力が変わりました')
    checked(u, material, output)
    finish_normal(u,material)
    return True
