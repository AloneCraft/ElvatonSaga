"""怪物の材質を作る。UE のエディターの中で実行する（MonsterForge で書き出した画像とモデルを取り込んだ後）。"""
import unreal as u

ROOT = '/Game/Characters/Creatures'
MEL = u.MaterialEditingLibrary
EAL = u.EditorAssetLibrary
P = u.MaterialProperty
T = u.CustomMaterialOutputType
DECODE = 'float4 C=float4(pow(max(Vc.rgb,0),2.2),Vc.a);\n'  # 取り込みで頂点の色が sRGB に変わるので、線形へ戻す


def material(path, **props):
    folder, name = path.rsplit('/', 1)
    m = u.load_asset(path) if EAL.does_asset_exist(path) else u.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, u.Material, u.MaterialFactoryNew())
    MEL.delete_all_material_expressions(m)
    for k, v in props.items():
        m.set_editor_property(k, v)
    m.set_editor_property('used_with_skeletal_mesh', True)
    return m


def struct(cls, **props):
    x = cls()
    for k, v in props.items():
        x.set_editor_property(k, v)
    return x


class Graph:
    def __init__(self, m):
        self.m, self.n = m, 0

    def node(self, cls, **props):
        e = MEL.create_material_expression(self.m, cls, -900 + 260 * (self.n % 3), 120 * self.n)
        self.n += 1
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def tex(self, path, sampler=u.MaterialSamplerType.SAMPLERTYPE_COLOR):
        return self.node(u.MaterialExpressionTextureObject, texture=u.load_asset(path), sampler_type=sampler)

    def uv(self, i):
        return self.node(u.MaterialExpressionTextureCoordinate, coordinate_index=i)

    def vertex_color(self):
        v, a = self.node(u.MaterialExpressionVertexColor), self.node(u.MaterialExpressionAppendVector)
        assert MEL.connect_material_expressions(v, '', a, 'A') and MEL.connect_material_expressions(v, 'A', a, 'B')
        return a, ''

    def custom(self, code, out, inputs, extra=()):
        """inputs: 名前→(ノード, 出力名)。extra: (名前, 型) の追加出力。"""
        e = self.node(u.MaterialExpressionCustom, code=code, output_type=out,
                      inputs=[struct(u.CustomInput, input_name=k) for k in inputs],
                      additional_outputs=[struct(u.CustomOutput, output_name=k, output_type=t) for k, t in extra])
        for k, (src, name) in inputs.items():
            assert MEL.connect_material_expressions(src, name, e, k), k
        return e

    def out(self, e, name, prop):
        # 追加の出力が無い式では、出力の名前は空になる
        assert MEL.connect_material_property(e, name, prop) or MEL.connect_material_property(e, '', prop), (name, prop)

    def value(self, x, prop):
        self.out(self.node(u.MaterialExpressionConstant, r=x), '', prop)

    def param(self, name, x):
        return self.node(u.MaterialExpressionScalarParameter, parameter_name=name, default_value=x)

    def done(self):
        MEL.recompile_material(self.m)
        EAL.save_loaded_asset(self.m, False)
        return self.m


F1, F2, F3, F4 = T.CMOT_FLOAT1, T.CMOT_FLOAT2, T.CMOT_FLOAT3, T.CMOT_FLOAT4
MASKS = u.MaterialSamplerType.SAMPLERTYPE_MASKS
NORMAL = u.MaterialSamplerType.SAMPLERTYPE_NORMAL
TR = f'{ROOT}/Elda/Textures/'
TI = f'{ROOT}/Ido/Textures/'

# ---------------------------------------------------------------- エルダ


def elda_skin():
    m = material(f'{ROOT}/Elda/Materials/M_Elda_Skin', shading_model=u.MaterialShadingModel.MSM_SUBSURFACE_PROFILE)
    g = Graph(m)
    c = g.custom(DECODE + '''
float3 b=Texture2DSample(Base,BaseSampler,Uv).rgb; float2 rm=Texture2DSample(RM,RMSampler,Uv).gb;
float3 n=UnpackNormalMap(Texture2DSample(Nrm,NrmSampler,Uv)); n.y=-n.y; n.xy*=1.15; Normal=normalize(n);
float eye=C.r, violet=saturate((min(b.r,b.b)-b.g)*7.0)*eye;
float lum=dot(b,float3(.3,.59,.11)); float lip=saturate((min(b.r,b.b)-b.g)*9.0)*(1-eye); float blood=saturate((b.r-max(b.g,b.b)*2.2)*4.0);
Rough=lerp(lerp(clamp(rm.x*1.05,.34,.75),.24,max(lip*.8,blood*.7)),.07,eye*saturate(lum*2.5+violet));
Scatter=lerp(.85,.15,max(eye,saturate(1-lum*3)));
Glow=b*violet*EyeGlow; float3 skin=b*lerp(1,1.25,violet);
skin=lerp(skin,skin*float3(.62,.16,.60)+float3(.05,.002,.05),C.g*.85*(1-eye*violet)); return lerp(skin,float3(.035,.004,.032)*(.6+lum),C.b);
''', F3, {'Uv': (g.uv(0), ''), 'Base': (g.tex(TR + 'T_Elda_BaseColor'), ''), 'RM': (g.tex(TR + 'T_Elda_RM', MASKS), ''), 'Nrm': (g.tex(TR + 'T_Elda_Normal', NORMAL), ''),
         'Vc': g.vertex_color(), 'EyeGlow': (g.param('EyeGlow', 2.2), '')},
        [('Normal', F3), ('Rough', F1), ('Scatter', F1), ('Glow', F3)])
    for name, prop in (('return', P.MP_BASE_COLOR), ('Normal', P.MP_NORMAL), ('Rough', P.MP_ROUGHNESS), ('Scatter', P.MP_OPACITY), ('Glow', P.MP_EMISSIVE_COLOR)):
        g.out(c, name, prop)
    g.value(.42, P.MP_SPECULAR)
    return g.done()


def elda_bone():
    m = material(f'{ROOT}/Elda/Materials/M_Elda_Bone')
    g = Graph(m)
    c = g.custom(DECODE + 'float bone=Vc.a; Rough=lerp(.26,.58,bone); return C.rgb*lerp(1,.92,bone);', F3, {'Vc': g.vertex_color()}, [('Rough', F1)])
    g.out(c, 'return', P.MP_BASE_COLOR)
    g.out(c, 'Rough', P.MP_ROUGHNESS)
    g.value(.45, P.MP_SPECULAR)
    return g.done()


def elda_hair_under():
    m = material(f'{ROOT}/Elda/Materials/M_Elda_HairUnder')
    g = Graph(m)
    g.out(g.custom('return float3(.012,.0013,.011);', F3, {'Uv': (g.uv(0), '')}), 'return', P.MP_BASE_COLOR)
    g.value(.8, P.MP_ROUGHNESS)
    g.value(.15, P.MP_SPECULAR)
    return g.done()


def elda_hair():
    m = material(f'{ROOT}/Elda/Materials/M_Elda_Hair', shading_model=u.MaterialShadingModel.MSM_HAIR, blend_mode=u.BlendMode.BLEND_MASKED, two_sided=True, dithered_lod_transition=False)
    g = Graph(m)
    c = g.custom(DECODE + '''
float4 h=Texture2DSample(Hair,HairSampler,Uv); float tone=.55+C.r*.9, t=C.g;
float3 col=h.rgb*float3(.92,.62,.95)*tone*lerp(.45,1.05,smoothstep(0,.30,t))*Bright; col=lerp(col,col*float3(1.12,.95,1.0),t*.5);
Mask=h.a; Rough=lerp(.40,.54,C.b); return col;
''', F3, {'Uv': (g.uv(0), ''), 'Hair': (g.tex(TR + 'T_Elda_Hair'), ''), 'Vc': g.vertex_color(), 'Bright': (g.param('Bright', .62), '')},
        [('Mask', F1), ('Rough', F1)])
    g.out(c, 'return', P.MP_BASE_COLOR)
    g.out(c, 'Rough', P.MP_ROUGHNESS)
    d = MEL.create_material_expression(m, u.MaterialExpressionMaterialFunctionCall, 100, 300)
    d.set_material_function(u.load_asset('/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA'))
    assert MEL.connect_material_expressions(c, 'Mask', d, 'Alpha Threshold')
    g.out(d, '', P.MP_OPACITY_MASK)
    g.out(g.node(u.MaterialExpressionConstant3Vector, constant=u.LinearColor(0, 1, 0, 0)), '', P.MP_NORMAL)
    g.value(.14, P.MP_SPECULAR)
    g.value(.35, P.MP_METALLIC)  # 髪の計算ではここが「光の散り方」になる
    return g.done()


# ---------------------------------------------------------------- イド（Niagara で使う材質）


def ido_material(name, **props):
    m = material(f'{ROOT}/Ido/Materials/{name}', **props)
    m.set_editor_property('used_with_skeletal_mesh', False)
    return m


def particle_color(g):
    v, a = g.node(u.MaterialExpressionParticleColor), g.node(u.MaterialExpressionAppendVector)
    assert MEL.connect_material_expressions(v, '', a, 'A') and MEL.connect_material_expressions(v, 'A', a, 'B')
    return a, ''


def fade(g, c, dist):
    f = g.node(u.MaterialExpressionDepthFade, fade_distance_default=dist)
    assert MEL.connect_material_expressions(c, 'Alpha', f, 'Opacity')
    g.out(f, '', P.MP_OPACITY)


def ido_smoke():
    """煙。光らず、まわりの明かりを受ける。色と濃さは粒が決める。"""
    m = ido_material('M_Ido_Smoke', blend_mode=u.BlendMode.BLEND_TRANSLUCENT, translucency_lighting_mode=u.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL, two_sided=True)
    m.set_editor_property('used_with_niagara_sprites', True)
    g = Graph(m)
    c = g.custom('float4 t=Texture2DSample(Puffs,PuffsSampler,Uv); Alpha=saturate(t.a*Pc.a); return Pc.rgb*lerp(.45,1.15,t.r);', F3,
                 {'Uv': (g.uv(0), ''), 'Puffs': (g.tex(TI + 'T_Ido_Puffs'), ''), 'Pc': particle_color(g)}, [('Alpha', F1)])
    g.out(c, 'return', P.MP_BASE_COLOR)
    fade(g, c, 8.0)
    return g.done()


def ido_flame():
    """目と口からもれる小さな炎と火の粉。"""
    m = ido_material('M_Ido_Flame', blend_mode=u.BlendMode.BLEND_ADDITIVE, shading_model=u.MaterialShadingModel.MSM_UNLIT, two_sided=True)
    m.set_editor_property('used_with_niagara_sprites', True)
    g = Graph(m)
    c = g.custom('float4 t=Texture2DSample(Puffs,PuffsSampler,Uv); Alpha=saturate(t.a*Pc.a); return Pc.rgb*(.3+t.r)*Alpha;', F3,
                 {'Uv': (g.uv(0), ''), 'Puffs': (g.tex(TI + 'T_Ido_Puffs'), ''), 'Pc': particle_color(g)}, [('Alpha', F1)])
    g.out(c, 'return', P.MP_EMISSIVE_COLOR)
    fade(g, c, 5.0)
    return g.done()


def ido_fire():
    """目と口の中。イドで光るのはここだけ。粒の色の R が「怒り」（攻撃のときに強く光る）。"""
    m = ido_material('M_Ido_Fire', shading_model=u.MaterialShadingModel.MSM_UNLIT, two_sided=True)
    m.set_editor_property('used_with_niagara_mesh_particles', True)
    g = Graph(m)
    c = g.custom(DECODE + """
float3 a=Texture2DSample(Tile,TileSampler,Uv*float2(.9,.7)+float2(.02,.16)*Time).rgb; float3 b=Texture2DSample(Tile,TileSampler,Uv*1.7+a.bg*.12+float2(-.03,.30)*Time).rgb;
float flow=saturate(.25+a.g*.55+b.r*.75-.35*b.g); float heat=saturate(C.r*lerp(flow*1.35,.55+.45*flow,C.b)); float3 deep=float3(.42,.018,.001), mid=float3(1.9,.20,.008), hot=float3(4.6,1.75,.26);
float3 col=heat<.45?lerp(deep,mid,heat/.45):lerp(mid,hot,(heat-.45)/.55); float pulse=.88+.12*sin(Time*3.3)*sin(Time*1.7+1); return col*lerp(.42,1,C.b)*Heat*pulse*(1+Pc.r*1.6);
""", F3, {'Uv': (g.uv(0), ''), 'Vc': g.vertex_color(), 'Pc': particle_color(g), 'Time': (g.node(u.MaterialExpressionTime), ''), 'Tile': (g.tex(TI + 'T_Ido_Smoke', MASKS), ''), 'Heat': (g.param('Heat', 1), '')})
    g.out(c, 'return', P.MP_EMISSIVE_COLOR)
    return g.done()


def ido_teeth():
    m = ido_material('M_Ido_Teeth')
    m.set_editor_property('used_with_niagara_mesh_particles', True)
    g = Graph(m)
    c = g.custom(DECODE + 'float k=C.r; Rough=lerp(.6,.28,k); return lerp(float3(.20,.065,.025),float3(.62,.55,.42),smoothstep(0,.42,k));', F3, {'Vc': g.vertex_color()}, [('Rough', F1)])
    g.out(c, 'return', P.MP_BASE_COLOR)
    g.out(c, 'Rough', P.MP_ROUGHNESS)
    return g.done()


# ---------------------------------------------------------------- Creature（材質 1 つ・画像 3 枚の怪物）


def creature_body(name):
    """荒さの画像は R=くぼみの暗さ、G=荒さ、B=光のにじみ、A=1−金属。色の画像の A は 1−光る強さ。にじむ所ほど、影の側へ色が抜ける。"""
    m = material(f'{ROOT}/{name}/Materials/M_{name}', shading_model=u.MaterialShadingModel.MSM_SUBSURFACE)
    g = Graph(m)
    t = f'{ROOT}/{name}/Textures/T_{name}_'
    c = g.custom('''
float4 bc=Texture2DSample(Base,BaseSampler,Uv); float3 b=bc.rgb; float4 rm=Texture2DSample(RM,RMSampler,Uv);
float3 n=UnpackNormalMap(Texture2DSample(Nrm,NrmSampler,Uv)); n.y=-n.y; Normal=normalize(n);
Rough=rm.g; Ao=rm.r; Scatter=lerp(.98,.72,rm.b); Metal=saturate(1-rm.a); Glow=b*saturate(1-bc.a)*GlowPower; Under=b*b*.45*rm.b*(1-Metal); return b*lerp(.55,1,rm.r);
''', F3, {'Uv': (g.uv(0), ''), 'Base': (g.tex(t + 'BaseColor'), ''), 'RM': (g.tex(t + 'RM', MASKS), ''), 'Nrm': (g.tex(t + 'Normal', NORMAL), ''), 'GlowPower': (g.param('GlowPower', 3.5), '')},
        [('Normal', F3), ('Rough', F1), ('Ao', F1), ('Scatter', F1), ('Under', F3), ('Metal', F1), ('Glow', F3)])
    for out, prop in (('return', P.MP_BASE_COLOR), ('Normal', P.MP_NORMAL), ('Rough', P.MP_ROUGHNESS), ('Ao', P.MP_AMBIENT_OCCLUSION), ('Scatter', P.MP_OPACITY), ('Under', P.MP_SUBSURFACE_COLOR), ('Metal', P.MP_METALLIC), ('Glow', P.MP_EMISSIVE_COLOR)):
        g.out(c, out, prop)
    g.value(.45, P.MP_SPECULAR)
    return g.done()


def cape_settings():
    """マントの布の決め方（長さは cm、モデルのもとの大きさ）。動ける距離を広げすぎると、裾の広がりが保てず細く垂れる。"""
    s = u.EvsCapeSettings()
    for k, v in dict(slope=.35, max_distance=38, backstop_distance=2, backstop_radius=60).items():
        s.set_editor_property(k, v)
    s.set_editor_property('config', {'IterationCount': 5, 'SubdivisionCount': 2})
    return s


def creature_cape(name):
    """布のマント。両面を描き、色の画像の A が無い所（破れと穴）は描かない。照り返しが強いと、日なたで灰色に見える。"""
    m = material(f'{ROOT}/{name}/Materials/M_{name}_Cape', blend_mode=u.BlendMode.BLEND_MASKED, two_sided=True)
    m.set_editor_property('used_with_clothing', True)
    g = Graph(m)
    t = f'{ROOT}/{name}/Textures/T_{name}_Cape_'
    c = g.custom('''
float4 bc=Texture2DSample(Base,BaseSampler,Uv); Rough=Texture2DSample(RM,RMSampler,Uv).g; Mask=bc.a;
float3 n=UnpackNormalMap(Texture2DSample(Nrm,NrmSampler,Uv)); n.y=-n.y; Normal=normalize(n);
return bc.rgb*Shade;
''', F3, {'Uv': (g.uv(0), ''), 'Base': (g.tex(t + 'BaseColor'), ''), 'RM': (g.tex(t + 'RM', MASKS), ''), 'Nrm': (g.tex(t + 'Normal', NORMAL), ''), 'Shade': (g.param('Shade', .6), '')},
        [('Rough', F1), ('Mask', F1), ('Normal', F3)])
    for out, prop in (('return', P.MP_BASE_COLOR), ('Rough', P.MP_ROUGHNESS), ('Mask', P.MP_OPACITY_MASK), ('Normal', P.MP_NORMAL)):
        g.out(c, out, prop)
    g.value(.08, P.MP_SPECULAR)
    return g.done()


def build_creature(name):
    table = {'Body': creature_body(name)}
    if EAL.does_asset_exist(f'{ROOT}/{name}/Textures/T_{name}_Cape_BaseColor'):
        table['Cape'] = creature_cape(name)
    assign(f'{ROOT}/{name}/Meshes/SK_{name}', table)
    if 'Cape' in table:  # マントを布にする（Source/EvsWorldEditor の EvsClothTool）
        mesh = u.load_asset(f'{ROOT}/{name}/Meshes/SK_{name}')
        error = u.EvsClothTool.setup_cape(mesh, 'Cape', cape_settings())
        assert not error, error
        EAL.save_loaded_asset(mesh, False)


def assign(path, table):
    mesh = u.load_asset(path)
    key = 'materials' if isinstance(mesh, u.SkeletalMesh) else 'static_materials'
    slots = []
    for s in mesh.get_editor_property(key):
        s = s.copy()  # 取り出した構造体は写しなので、書き換えた物を並べ直して渡す
        s.set_editor_property('material_interface', table[str(s.material_slot_name)])
        slots.append(s)
    mesh.set_editor_property(key, slots)
    assert all(s.material_interface for s in mesh.get_editor_property(key)), path
    EAL.save_loaded_asset(mesh, False)


def build_elda():
    assign(f'{ROOT}/Elda/Meshes/SK_Elda', {'ElderSkin': elda_skin(), 'ElderBone': elda_bone(), 'ElderHairUnder': elda_hair_under(), 'ElderHair': elda_hair()})


def build_ido():
    ido_smoke()
    ido_flame()
    assign(f'{ROOT}/Ido/Meshes/SM_Ido_Fire', {'IdoFire': ido_fire(), 'IdoTeeth': ido_teeth()})
