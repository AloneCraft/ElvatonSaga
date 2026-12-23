"""エレメンタル（超立方体）の取り込み、材質、荷電粒子砲の Niagara（NS_Elemental）。UE のエディターの中で実行する。

順番：load(書き出し先) → build() → 計算の組み立てを待つ → finish() → 待つ → 保存（ue_freya_niagara.py と同じ）。
骨は移動だけをするので、モデルの面の向き（法線）は動きについてこない。材質が、画面の上の位置の変わり方から面の向きを求める。
Niagara は body の骨に付く。値は Charge（溜め 0→1）・Beam（光線の強さ 0〜1）・Fade（倒れた後の残り）。どれも C++（EvsCreatureVisuals.cpp）が渡す。
"""
import importlib.util
import pathlib
import unreal as u


def _tool(name):
    s = importlib.util.spec_from_file_location(name, str(pathlib.Path(__file__).with_name(name + '.py')))
    k = importlib.util.module_from_spec(s)
    s.loader.exec_module(k)
    return k


N, M, I = _tool('ue_ido_niagara'), _tool('ue_materials'), _tool('ue_import')
ROOT = '/Game/Characters/Creatures/Elemental'
N.SYS = {'refPath': f'{ROOT}/NS_Elemental.NS_Elemental'}
RAY = f'{ROOT}/Materials/M_Elemental_Ray.M_Elemental_Ray'
F, V2, V3, LC, POS, SPAWN, UPDATE, EM = N.F, N.V2, N.V3, N.LC, N.POS, N.SPAWN, N.UPDATE, N.EM
H1, H2, H3, H4, T, SIZE = N.H1, N.H2, N.H3, N.H4, N.T, N.SIZE
MID = 'float3(0,0,100)'  # 体の中心（cm）。Elemental.cs の C と合わせる。モデルの正面は +Y、上は +Z
REACH = 1800  # 光線の長さ（cm）。C++ の EvsCombat::ParticleBeam::RangeCm と同じ値にする
EMITTERS = ('Ray', 'Flash', 'Glow', 'Inflow', 'Bolt')
FACET = '''
float3 n=normalize(cross(ddy(Wp),ddx(Wp))); n*=dot(n,Wp)>0?-1:1; float3 v=normalize(Wp); float3 r=reflect(v,n); float rim=pow(1-saturate(-dot(v,n)),3);
float sky=smoothstep(-.45,.95,r.z), glint=pow(saturate(dot(r,normalize(float3(.35,.5,.8)))),24);
'''


def _facet(g, code, extra):
    wp = g.node(u.MaterialExpressionWorldPosition, world_position_shader_offset=u.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
    return g.custom(FACET + code, M.F3, {'Uv': (g.uv(0), ''), 'Wp': (wp, '')}, extra)


def materials():
    P = M.P
    # わく：光る稜線。面のふちに近いほど明るい
    m = M.material(f'{ROOT}/Materials/M_Elemental_Frame', two_sided=True, tangent_space_normal=False)
    g = M.Graph(m)
    c = _facet(g, 'float2 q=min(Uv,1-Uv); float edge=1-saturate(min(q.x,q.y)/.10); Normal=n; Glow=lerp(float3(.55,.035,.27),float3(2.1,.62,1.35),edge*edge)*(.35+.65*sky)+rim*float3(.5,.2,.45); return lerp(float3(.30,.012,.16),float3(.75,.20,.52),edge);', [('Normal', M.F3), ('Glow', M.F3)])
    for out, prop in (('return', P.MP_BASE_COLOR), ('Normal', P.MP_NORMAL), ('Glow', P.MP_EMISSIVE_COLOR)):
        g.out(c, out, prop)
    g.value(.16, P.MP_ROUGHNESS)
    g.done()
    # 面：空を映す赤紫の結晶。奥の立方体が少し透ける
    m = M.material(f'{ROOT}/Materials/M_Elemental_Glass', two_sided=True, blend_mode=u.BlendMode.BLEND_ALPHA_COMPOSITE, shading_model=u.MaterialShadingModel.MSM_UNLIT)
    g = M.Graph(m)
    c = _facet(g, 'Alpha=saturate(.62+.38*rim); float3 col=lerp(float3(.030,.001,.022),float3(.50,.030,.27),sky)+rim*float3(.75,.35,.65)+glint*float3(1.6,1.1,1.4); return col*Alpha;', [('Alpha', M.F1)])
    g.out(c, 'return', P.MP_EMISSIVE_COLOR)
    g.out(c, 'Alpha', P.MP_OPACITY)
    g.done()
    # 芯
    m = M.material(f'{ROOT}/Materials/M_Elemental_Core', shading_model=u.MaterialShadingModel.MSM_UNLIT)
    g = M.Graph(m)
    g.out(g.node(u.MaterialExpressionConstant3Vector, constant=u.LinearColor(7, 4.2, 6.2, 1)), '', P.MP_EMISSIVE_COLOR)
    g.done()
    # 光線と光。粒の色：R＝明るさ、G＝粒ごとの違い、B＝形（0 光線・1 丸い光・2 すじ）、A＝濃さ
    m = M.material(f'{ROOT}/Materials/M_Elemental_Ray', blend_mode=u.BlendMode.BLEND_ALPHA_COMPOSITE, shading_model=u.MaterialShadingModel.MSM_UNLIT, two_sided=True)
    m.set_editor_property('used_with_niagara_sprites', True)
    g = M.Graph(m)
    c = g.custom('''
float2 p=float2(Uv.x*2-1,1-Uv.y); float seed=Pc.g*9.7; float3 pink=float3(1.0,.10,.50), hot=float3(1.0,.80,.95); float core, halo;
if(Pc.b<.5) { float n=Texture2DSampleLevel(Tile,TileSampler,float2(p.x*.25+seed,p.y*5-Time*7),0).r-.5; float x=abs(p.x+n*.10); float ends=smoothstep(0,.006,p.y)*smoothstep(1,.90,p.y);
 core=smoothstep(.36,.20,x)*ends; halo=exp(-x*x*7)*smoothstep(1,.75,x)*ends*(.80+.5*n); }
else if(Pc.b<1.5) { float2 q=Uv*2-1; float d=length(q); core=smoothstep(.34,.05,d); halo=pow(saturate(1-d),2.2); float ray=pow(abs(cos(atan2(q.y,q.x)*2+seed)),18); halo+=ray*pow(saturate(1-d),1.4)*.5; }
else { core=smoothstep(.5,.0,abs(p.x))*smoothstep(0,.3,p.y)*smoothstep(1,.6,p.y); halo=smoothstep(1,0,abs(p.x))*smoothstep(0,.4,p.y)*smoothstep(1,.5,p.y); }
Alpha=saturate(core*.95+halo*.40)*Pc.a; return (hot*core*5.0+pink*halo*2.6)*Pc.r*Pc.a;
''', M.F3, {'Uv': (g.uv(0), ''), 'Pc': M.particle_color(g), 'Time': (g.node(u.MaterialExpressionTime), ''), 'Tile': (g.tex(M.TI + 'T_Ido_Smoke', M.MASKS), '')}, [('Alpha', M.F1)])
    g.out(c, 'return', P.MP_EMISSIVE_COLOR)
    M.fade(g, c, 12.0)
    g.done()


def load(out):
    """モデルと動きを取り込み、材質を付ける。面が少ないので、遠くで使う軽い形は作らない。"""
    I._clean('Elemental')
    I._interchange(f'{out}/Elemental/SK_Elemental.glb', f'{ROOT}/Meshes', True)
    I._animations('Elemental')
    materials()
    M.assign(f'{ROOT}/Meshes/SK_Elemental', {k: u.load_asset(f'{ROOT}/Materials/M_Elemental_{k}') for k in ('Frame', 'Glass', 'Core')})
    I._save('Elemental')


def _bounds():
    return dict(min=dict(x=-320, y=-320, z=-200), max=dict(x=320, y=REACH + 150, z=420), isValid=True)


def _emitter(name, rate, life, order):
    e = N.Emitter(name, dict(bLocalSpace=True, CalculateBoundsMode='Fixed', FixedBounds=_bounds(), SimTarget='CPUSim'))
    e.module(EM, 'Emitter/SpawnRate')
    e.set(EM, 'SpawnRate', 'SpawnRate', N.data(F, value=rate))
    e.set(SPAWN, 'InitializeParticle', 'Lifetime', N.expr(f'{life[0]}+{life[1] - life[0]}*{H1}'))
    e.renderer('Sprite', Material=RAY, SortMode='ViewDepth', SortOrderHint=order, Alignment='CustomAlignment')
    return e


def build():
    call, ref, data = N.call, N.ref, N.data
    if u.EditorAssetLibrary.does_asset_exist(f'{ROOT}/NS_Elemental'):
        u.EditorAssetLibrary.delete_asset(f'{ROOT}/NS_Elemental')
    call('CreateNiagaraSystem', assetName='NS_Elemental', assetPath=ROOT, templateSystem={'refPath': N.TPL + 'Systems/RadialBurst.RadialBurst'})
    for e in call('GetSystemSummary', system=N.SYS)['emitters']:
        call('RemoveEmitter', emitterToRemove=ref(e['emitterName']))
    kind = {'classStructOrEnum': {'refPath': F}}
    call('AddUserVariables', system=N.SYS, variablesToAdd=[{'name': k, 'description': d, 'type': kind, 'defaultValue': data(F, value=v)} for k, d, v in (
        ('Fade', '残り 1〜0。倒れたとき消す', 1), ('Charge', '荷電粒子砲の溜め 0→1', 0), ('Beam', '荷電粒子砲の光線の強さ 0〜1', 0), ('Fury', '攻撃の強さ 0〜1', 0), ('Hurt', '食らい 0〜1', 0))])
    loop = '/Niagara/Enums/ENiagara_EmitterStateOptions.ENiagara_EmitterStateOptions'
    call('SetStackInputData', stackInputRef=ref('', 'SystemUpdateScript', 'SystemState', inputs=['Loop Behavior']),
         inputData=data('/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum', enum={'refPath': loop}, enumName='ENiagara_EmitterStateOptions::NewEnumerator0', displayName='Infinite'))

    # 光線：正面へまっすぐのびる 1 本。短い命の粒を重ねて、太さを細かく震わせる
    e = _emitter('Ray', 40, (.09, .13), 1)
    e.write(UPDATE, Position=(POS, f'{MID}+float3(0,{REACH / 2 + 40},0)'), SpriteAlignment=(V3, 'float3(0,1,0)'), SpriteSize=(V2, f'float2((150+45*{H2})*User.Beam,{REACH - 80})*{SIZE}'),
            Color=(LC, f'float4(.75,{H3},0,min(1,(1-{T})*2)*saturate(User.Beam*1.5)*User.Fade)'))
    # 砲口の光
    e = _emitter('Flash', 26, (.10, .16), 3)
    e.write(UPDATE, Position=(POS, f'{MID}+float3(0,78,0)'), SpriteAlignment=(V3, f'float3(sin({H2}*6.28),0,cos({H2}*6.28))'), SpriteSize=(V2, f'float2(1,1)*(230+130*{H3})*User.Beam*{SIZE}'),
            Color=(LC, f'float4(.8,{H4},1,(1-{T})*User.Beam*User.Fade)'))
    # 溜めの光：芯がだんだん強く光る
    e = _emitter('Glow', 16, (.18, .28), 2)
    e.write(UPDATE, Position=(POS, MID), SpriteAlignment=(V3, f'float3(sin({H2}*6.28),0,cos({H2}*6.28))'), SpriteSize=(V2, f'float2(1,1)*(30+190*User.Charge*User.Charge)*(.85+.3*{H3})*{SIZE}'),
            Color=(LC, f'float4(.35+.65*User.Charge,{H4},1,min(1,{T}*4)*min(1,(1-{T})*2)*saturate(User.Charge*1.4)*User.Fade)'))
    # まわりから芯へ吸い込まれる粒
    e = _emitter('Inflow', 90, (.32, .60), 2)
    e.write(SPAWN, Way=(V3, f'normalize(float3({H2}*2-1,{H3}*2-1,{H4}*2-1)+float3(.001,.001,.001))'), Far=(F, f'150+130*{H1}'))
    e.write(UPDATE, Position=(POS, f'{MID}+Particles.Way*Particles.Far*(1-{T}*{T})'), SpriteAlignment=(V3, 'Particles.Way'), SpriteSize=(V2, f'float2(5,20+44*{T})*{SIZE}'),
            Color=(LC, f'float4(.9,{H3},2,min(1,{T}*4)*min(1,(1-{T})*5)*saturate(User.Charge*2.5)*User.Fade)'))
    # 光線のまわりを、らせんに走る粒子のすじ
    e = _emitter('Bolt', 110, (.16, .26), 2)
    e.write(UPDATE, Turn=(F, f'{H2}*6.28+{T}*9'), Position=(POS, f'{MID}+float3(sin(Particles.Turn)*(34+34*{H3}),60+{REACH - 240}*{T},cos(Particles.Turn)*(34+34*{H3}))'), SpriteAlignment=(V3, 'float3(0,1,0)'),
            SpriteSize=(V2, f'float2(7,110+160*{H4})*{SIZE}'), Color=(LC, f'float4(.9,{H3},2,min(1,{T}*8)*min(1,(1-{T})*4)*User.Beam*User.Fade)'))
    call('SetSystemData', system=N.SYS, systemData={'propertyValues': N.json.dumps(dict(WarmupTime=.5, WarmupTickDelta=.1, bFixedBounds=True, FixedBounds=_bounds()))})
    u.EditorAssetLibrary.save_asset(f'{ROOT}/NS_Elemental', False)


def finish():
    """build の計算の組み立てが終わってから呼ぶ。欠けていれば知らせ、値を書き直して組み立て直させる（ue_ido_niagara.finish と同じ理由）。"""
    for e in EMITTERS:
        for script, need in ((EM, 2), (SPAWN, 1), (UPDATE, 4)):
            got = [m['moduleName'] for m in N.call('GetScriptStackInputValues', scriptRef=N.ref(e, script))]
            if len(got) < need:
                raise RuntimeError(f'NS_Elemental の組み立てが欠けている（{e} の {script}：{got}）。build() からやり直す')
    # 書き直さなかった部品は、組み立てが古いまま残り、原点に丸い光が出ることがある。だから全部に掛ける
    for e, life in (('Ray', '.09+.041'), ('Flash', '.10+.061'), ('Glow', '.18+.101'), ('Inflow', '.33+.28'), ('Bolt', '.17+.1')):
        N.call('SetStackInputData', stackInputRef=N.ref(e, SPAWN, 'InitializeParticle', inputs=['Lifetime']), inputData=N.expr(f'{life}*{H1}'))
        x = N.Emitter.__new__(N.Emitter)
        x.n = e
        x.write(UPDATE, SpriteRotation=(F, '0'))
