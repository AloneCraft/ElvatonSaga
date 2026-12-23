"""川底の砂と湿った泥に、同じ堆積の分布を使う。"""

from shingle_bands import HLSL as SHINGLE_MASK, check as check_shingle


DESCRIPTION = 'Evs river sediment finish'
INPUTS = ('World', 'Base', 'Rough', 'Sand', 'Bed', 'Moisture', 'Trail', 'Shingle')
ORIGIN = """float2 riverOffset = (World.xy - float2(-80400.0, -310140.0)) * 0.01;
"""
SEDIMENT = """float along = dot(riverOffset, float2(0.7508, -0.6605));
float across = dot(riverOffset, float2(0.6605, 0.7508));
float trough = smoothstep(0.36, 0.78, Shingle);
float ripple = 0.5 + 0.5 * sin(across * 5.4 + along * 0.21 + 0.7 * sin(along * 1.1));
float pool = smoothstep(0.29, 0.86, 0.67 * trough + 0.33 * ripple);
float damp = saturate(Moisture * 1.18 + Bed * 0.18) * pool;
float drySand = (1.0 - trough) * (0.26 + 0.52 * ripple);
float3 sandColor = Sand * float3(0.90, 0.83, 0.75);
float3 sediment = lerp(Base * 0.92, max(sandColor, Base * 0.75), drySand);
sediment *= 1.0 - 0.32 * damp;
float roughness = lerp(0.89, 0.44, damp);
return float4(lerp(Base, sediment, coverage), lerp(Rough, roughness, coverage));
"""
TRIAL_SHADER = ORIGIN + """float regionWeight = 1.0 - smoothstep(19.0, 25.0, max(abs(riverOffset.x), abs(riverOffset.y)));
float coverage = regionWeight * smoothstep(0.12, 0.73, Bed) * (1.0 - saturate(Trail));
""" + SEDIMENT

# 保存済みの上流試験版と同じ模様を保ち、適用範囲は川底と道の塗装から決める。
SHADER = ORIGIN + """float coverage = smoothstep(0.12, 0.73, Bed) * (1.0 - saturate(Trail));
""" + SEDIMENT


def apply(u, material, *, verify=False, painted_extent=False):
    ed = u.MaterialEditingLibrary
    nodes = list(ed.get_material_expressions(material))
    check_shingle(u, material)
    props = u.MaterialProperty
    color = ed.get_material_property_input_node(material, props.MP_BASE_COLOR)
    roughness = ed.get_material_property_input_node(material, props.MP_ROUGHNESS)
    existing = [
        node for node in nodes if isinstance(node, u.MaterialExpressionCustom)
        and node.get_editor_property('description') == DESCRIPTION
    ]
    if existing or verify:
        if (len(existing) != 1 or existing[0].get_editor_property('code') not in (SHADER, TRIAL_SHADER)
                or list(ed.get_inputs_for_material_expression(material, color)) != existing
                or list(ed.get_inputs_for_material_expression(material, roughness)) != existing):
            raise RuntimeError('川底の仕上げの接続が異なります '+material.get_name())
        if painted_extent and existing[0].get_editor_property('code') == TRIAL_SHADER:
            if verify:
                raise RuntimeError('川底の仕上げが上流の試験範囲に限定されています '+material.get_name())
            existing[0].set_editor_property('code', SHADER)
            ed.recompile_material(material)
            apply(u, material, verify=True, painted_extent=True)
            return True
        return False

    deposits, = [node for node in nodes if isinstance(node, u.MaterialExpressionCustom)
                 and node.get_editor_property('code') == SHINGLE_MASK]
    position, = ed.get_inputs_for_material_expression(material, deposits)
    if not color or not roughness:
        raise RuntimeError('川底の色または粗さの入力がありません '+material.get_name())

    def create(kind, x, y, **properties):
        node = ed.create_material_expression(material, kind, x, y)
        for name, value in properties.items():
            node.set_editor_property(name, value)
        return node

    def link(source, output, node, pin=''):
        if not ed.connect_material_expressions(source, output, node, pin):
            raise RuntimeError((source.get_name(), output, node.get_name(), pin))

    texture = u.load_asset('/Game/Evs/Art/Ground/Sediment/T_EvsSand_A')
    if not texture:
        raise RuntimeError('既存の砂のテクスチャがありません')
    sampler = (u.MaterialSamplerType.SAMPLERTYPE_VIRTUAL_COLOR
               if texture.get_editor_property('virtual_texture_streaming')
               else u.MaterialSamplerType.SAMPLERTYPE_COLOR)
    xy = create(u.MaterialExpressionComponentMask, -1500, 14400, r=True, g=True, b=False, a=False)
    uv = create(u.MaterialExpressionMultiply, -1290, 14400, const_b=1.0/102.4)
    sand = create(u.MaterialExpressionTextureSample, -1080, 14400, texture=texture, sampler_type=sampler)
    link(position, '', xy)
    link(xy, '', uv, 'A')
    link(uv, '', sand, 'UVs')

    masks = {
        name: create(u.MaterialExpressionLandscapeLayerSample, -900, 13600+i*165,
                     parameter_name=name)
        for i, name in enumerate(('Riverbed', 'RiverMoisture', 'Trail'))
    }
    expression = create(u.MaterialExpressionCustom, -600, 13800,
                        description=DESCRIPTION, code=SHADER if painted_extent else TRIAL_SHADER,
                        output_type=u.CustomMaterialOutputType.CMOT_FLOAT4)
    pins = []
    for name in INPUTS:
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    expression.set_editor_property('inputs', pins)
    for name, node in zip(INPUTS, (position, color, roughness, sand, *masks.values(), deposits)):
        link(node, 'RGB' if node == sand else '', expression, name)

    rgb = create(u.MaterialExpressionComponentMask, -230, 13760, r=True, g=True, b=True, a=False)
    alpha = create(u.MaterialExpressionComponentMask, -230, 13920, r=False, g=False, b=False, a=True)
    link(expression, '', rgb)
    link(expression, '', alpha)
    if not (ed.connect_material_property(rgb, '', props.MP_BASE_COLOR)
            and ed.connect_material_property(alpha, '', props.MP_ROUGHNESS)):
        raise RuntimeError('砂と泥の出力を接続できません '+material.get_name())
    apply(u, material, verify=True, painted_extent=painted_extent)
    ed.recompile_material(material)
    return True
