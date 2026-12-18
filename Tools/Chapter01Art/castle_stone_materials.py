"""サイナス城の平面には、石材アトラスの石面部分だけを使う。"""

NAMES = ('Lime', 'Sand', 'Ash')
PREFIX = '/Game/Evs/Art/Morning/M_Chapter_'
TAG = 'EvsCastleStoneSurface'


def update(u, name):
    editing = u.MaterialEditingLibrary
    library = u.EditorAssetLibrary
    assert name in NAMES, name
    mat = u.load_asset(PREFIX + name)
    assert isinstance(mat, u.Material)
    if library.get_metadata_tag(mat, TAG) == '1':
        return mat
    assert not library.get_metadata_tag(mat, TAG), name
    textures = set()

    def expression(kind, x, y, **properties):
        node = editing.create_material_expression(mat, getattr(u, 'MaterialExpression'+kind), x, y)
        for name, value in properties.items():
            node.set_editor_property(name, value)
        return node

    def wire(source, target, pin, output=''):
        assert editing.connect_material_expressions(source, output, target, pin), (target.get_name(), pin)

    def custom(x, y, name, code, output_type, pins):
        inputs = []
        for pin in pins:
            argument = u.CustomInput()
            argument.set_editor_property('input_name', pin)
            inputs.append(argument)
        return expression('Custom',x,y,code=code,description=name,output_type=output_type,inputs=inputs)

    original = editing.get_material_property_input_node(mat, u.MaterialProperty.MP_NORMAL)
    assert original and mat.get_editor_property('tangent_space_normal'), name
    detail = custom( 320, 530, '石材の凹凸を弱める',
                    'return normalize(lerp(float3(0,0,1), SourceNormal, 0.42));',
                    u.CustomMaterialOutputType.CMOT_FLOAT3, ('SourceNormal',))
    output_name = getattr(editing, 'get_material_property_input_node_output_name', None)
    wire(original, detail, 'SourceNormal',
         output_name(mat, u.MaterialProperty.MP_NORMAL) if output_name else '')
    assert editing.connect_material_property(detail,'',u.MaterialProperty.MP_NORMAL)
    origin = expression('ObjectPositionWS',-1230,-130)
    world_position = expression('WorldPosition',-1230,-260)
    local = expression('Subtract',-1030,-220)
    wire(world_position,local,'A')
    wire(origin,local,'B')
    vertex_normal = expression('VertexNormalWS',-1200,10)
    uv = custom(-810,-200,'平らな石の面へ投影',
                '''float3 Axis=abs(FaceNormal);
float2 Plane=Axis.z >= max(Axis.x,Axis.y) ? LocalPosition.xy
: (Axis.x >= Axis.y ? float2(LocalPosition.y,-LocalPosition.z)
                    : float2(LocalPosition.x,-LocalPosition.z));
// 段の縁に地衣類の模様が一列に並ぶのを抑える。
float2 Shift=float2(sin(Plane.y*0.0023+Plane.x*0.0011), sin(Plane.x*0.0020-Plane.y*0.0014));
float2 Tile=1.0-abs(frac(Plane*0.004+Shift*0.22+float2(0.14,0.21))*2.0-1.0);
return (float2(780,765)+Tile*float2(152,170))/1024.0;''',
                u.CustomMaterialOutputType.CMOT_FLOAT2, ('LocalPosition','FaceNormal'))
    wire(local,uv,'LocalPosition')
    wire(vertex_normal,uv,'FaceNormal')
    for node in u.ObjectIterator(u.MaterialExpressionTextureSample):
        if node.get_outer() != mat:
            continue
        texture=node.get_editor_property('texture')
        if texture and texture.get_name() in ('T_StoneWall_A','T_StoneWall_N'):
            wire(uv,node,'UVs')
            textures.add(texture.get_name())
    assert textures == {'T_StoneWall_A','T_StoneWall_N'}, textures
    editing.recompile_material(mat)
    library.set_metadata_tag(mat, TAG, '1')
    assert library.save_loaded_asset(mat, False), name
    return mat
