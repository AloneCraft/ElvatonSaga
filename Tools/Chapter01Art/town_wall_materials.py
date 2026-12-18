"""家並みの石と梁を、面の向きに合わせて同じ縮尺で貼る。"""

MATERIALS = {
    'M_VillageStone': (0.0035, 'T_StoneWall_N', 0.42),
    'M_VillageBeam': (0.003, 'T_WoodenBeam04_N', 0.30),
}
FOLDER = '/Game/Evs/Art/Morning/'
TAG = 'EvsTownWallProjection'

FACE_NORMAL = """float3 Face = normalize(cross(ddx(Position), ddy(Position)));
Face *= dot(Face, ShadingNormal) < 0.0 ? -1.0 : 1.0;
if (abs(Face.z) > 0.8) return float3(0.0, 0.0, Face.z > 0.0 ? 1.0 : -1.0);
// 壁の向きを5度刻みで安定させ、画面上の微分誤差が模様に出るのを防ぐ。
const float Step = 0.0872664626;
float Angle = Step * round(atan2(Face.y, Face.x) / Step);
return float3(cos(Angle), sin(Angle), 0.0);"""

UV_CODE = """float3 Face = FaceNormal;
float2 Along = normalize(float2(-Face.y, Face.x) + float2(1e-7, 0.0));
Along *= (Along.x < -1e-5 || (abs(Along.x) <= 1e-5 && Along.y < 0.0)) ? -1.0 : 1.0;
float2 WallUV = float2(dot(Position.xy, Along), -Position.z);
return (abs(Face.z) > 0.8 ? Position.xy : WallUV) * TileScale;"""

STONE_UV_CODE = UV_CODE.replace(
    'return (abs(Face.z) > 0.8 ? Position.xy : WallUV) * TileScale;',
    '''float2 Plane = abs(Face.z) > 0.8 ? Position.xy : WallUV;
// アトラスの余白と石の輪郭を避け、連続した石面だけを壁に使う。
float2 Shift = float2(sin(Plane.y * 0.0023 + Plane.x * 0.0011),
                      sin(Plane.x * 0.0020 - Plane.y * 0.0014));
float2 Tile = 1.0 - abs(frac(Plane * TileScale + Shift * 0.18 + float2(0.14, 0.21)) * 2.0 - 1.0);
return (float2(780.0, 765.0) + Tile * float2(152.0, 170.0)) / 1024.0;''',
)


NORMAL_CODE = """float3 Face = FaceNormal;
float3 Along = float3(-Face.y, Face.x, 0.0);
Along = normalize(Along + float3(1e-7, 0.0, 0.0));
Along *= (Along.x < -1e-5 || (abs(Along.x) <= 1e-5 && Along.y < 0.0)) ? -1.0 : 1.0;
float3 Down = normalize(float3(0.0, 0.0, -1.0) + Face * Face.z + float3(1e-7, 0.0, 0.0));
float3 WallNormal = normalize(Face + Strength * (Along * Detail.x + Down * Detail.y));
return abs(Face.z) > 0.8 ? Face : WallNormal;"""


def update(u, name):
    """元の色・粗さを残し、座標と法線の接続だけを変更する。"""
    scale, normal_name, strength = MATERIALS[name]
    library, editing = u.EditorAssetLibrary, u.MaterialEditingLibrary
    material = u.load_asset(FOLDER + name)
    if not isinstance(material, u.Material):
        raise RuntimeError(name)
    revision = library.get_metadata_tag(material, TAG)
    if revision == '5' and name == 'M_VillageStone':
        return material
    if revision == '4':
        if name == 'M_VillageStone':
            uv, = [node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                   if node.get_outer() == material and node.get_editor_property('code') == UV_CODE]
            uv.set_editor_property('code', STONE_UV_CODE)
            editing.recompile_material(material)
            library.set_metadata_tag(material, TAG, '5')
            if not library.save_loaded_asset(material, False):
                raise RuntimeError('石壁材を保存できません ' + name)
        return material
    if revision:
        raise RuntimeError('未対応の壁材の版 ' + revision)
    uv, = [node for node in u.ObjectIterator(u.MaterialExpressionCustom)
           if node.get_outer() == material]
    old_code = uv.get_editor_property('code')
    if f'return float2(Pos.x*.73+Pos.y*.81,-Pos.z+Pos.y*.12)*{scale};' != old_code.strip():
        raise RuntimeError('既存の壁材が変更されています ' + name)
    texture = u.load_asset('/Game/Evs/Art/Quixel/' + normal_name)
    if not isinstance(texture, u.Texture2D):
        raise RuntimeError(normal_name)

    def create(kind, x, y, **props):
        expression = editing.create_material_expression(material, getattr(u, 'MaterialExpression' + kind), x, y)
        for key, value in props.items():
            expression.set_editor_property(key, value)
        return expression

    def connect(source, target, pin, output=''):
        if not editing.connect_material_expressions(source, output, target, pin):
            raise RuntimeError((name, target.get_name(), pin))

    def set_inputs(node, names):
        inputs = []
        for key in names:
            value = u.CustomInput()
            value.set_editor_property('input_name', key)
            inputs.append(value)
        node.set_editor_property('inputs', inputs)

    position = create('WorldPosition', -940, -50)
    center = create('ObjectPositionWS', -1220, 15)
    local = create('Subtract', -715, -65)
    connect(position, local, 'A')
    connect(center, local, 'B')
    shading = create('VertexNormalWS', -940, 120)
    face = create('Custom', -715, 170, code=FACE_NORMAL, output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
    set_inputs(face, ('Position', 'ShadingNormal'))
    connect(local, face, 'Position')
    connect(shading, face, 'ShadingNormal')
    tile = create('Constant', -940, 250, r=scale)
    uv.set_editor_property('code', STONE_UV_CODE if name == 'M_VillageStone' else UV_CODE)
    set_inputs(uv, ('Position', 'FaceNormal', 'TileScale'))
    connect(local, uv, 'Position')
    connect(face, uv, 'FaceNormal')
    connect(tile, uv, 'TileScale')
    mode = (u.MaterialSamplerType.SAMPLERTYPE_VIRTUAL_NORMAL
            if texture.get_editor_property('virtual_texture_streaming')
            else u.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    detail = create('TextureSample', -440, 395, texture=texture, sampler_type=mode)
    connect(uv, detail, 'UVs')
    amount = create('Constant', -460, 685, r=strength)
    normal = create('Custom', -155, 420, code=NORMAL_CODE, output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
    set_inputs(normal, ('FaceNormal', 'Detail', 'Strength'))
    connect(face, normal, 'FaceNormal')
    connect(detail, normal, 'Detail', 'RGB')
    connect(amount, normal, 'Strength')
    material.set_editor_property('tangent_space_normal', False)
    if not editing.connect_material_property(normal, '', u.MaterialProperty.MP_NORMAL):
        raise RuntimeError('法線を接続できません ' + name)
    editing.recompile_material(material)
    library.set_metadata_tag(material, TAG, '5' if name == 'M_VillageStone' else '4')
    if not library.save_loaded_asset(material, False):
        raise RuntimeError('壁材を保存できません ' + name)
    return material
