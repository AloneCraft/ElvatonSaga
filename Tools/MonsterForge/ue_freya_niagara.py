"""フレイアの炎の Niagara（NS_Freya）と、その材質（M_Freya_Flame）を作る。UE のエディターの中で、モデルを取り込んだ後に実行する。

顔は骨付きモデル（SK_Freya）で、ここでは青白い炎の髪・顔の後ろの火・火の粉・後ろへ残る火・攻撃で吐く火を作る。
ゲームでは body の骨に付くので、顔の動きに炎もついていく。値は Fury（攻撃）・Hurt（食らい）・Fade（倒れた後の残り）。
炎の絵は画像でなく、材質の中の式で描く。雲形の模様だけ、イドの T_Ido_Smoke を使う。
"""
import importlib.util
import pathlib
import unreal as u


def _tool(name):
    s = importlib.util.spec_from_file_location(name, str(pathlib.Path(__file__).with_name(name + '.py')))
    k = importlib.util.module_from_spec(s)
    s.loader.exec_module(k)
    return k


N, M = _tool('ue_ido_niagara'), _tool('ue_materials')
ROOT = '/Game/Characters/Creatures/Freya'
N.SYS = {'refPath': f'{ROOT}/NS_Freya.NS_Freya'}
FLAME = f'{ROOT}/Materials/M_Freya_Flame.M_Freya_Flame'
F, V2, V3, LC, POS, SPAWN, UPDATE, EM = N.F, N.V2, N.V3, N.LC, N.POS, N.SPAWN, N.UPDATE, N.EM
H1, H2, H3, H4, T, SIZE = N.H1, N.H2, N.H3, N.H4, N.T, N.SIZE
H5 = N.H.format('55.317')
MID = 'float3(0,2,112)'  # 顔の中心（cm）。Freya.cs の c と合わせる。モデルの正面は +Y、上は +Z


def flame_material():
    """炎の舌 1 本。下がふくらみ、上へ細くなって、縁が波打ってちぎれる。根元は濃い青、芯は青白い。

    粒の色：RGB＝明るさの倍率、A＝濃さ。明るい昼でも暗い洞窟でも読めるよう、足し算と塗り重ねを半分ずつ混ぜる。"""
    m = M.material(f'{ROOT}/Materials/M_Freya_Flame', blend_mode=u.BlendMode.BLEND_ALPHA_COMPOSITE, shading_model=u.MaterialShadingModel.MSM_UNLIT, two_sided=True)
    m.set_editor_property('used_with_niagara_sprites', True)
    g = M.Graph(m)
    c = g.custom('''
float2 p=float2(Uv.x*2-1,1-Uv.y); float seed=Pc.g*7.31; float up=p.y;
float3 a=Texture2DSample(Tile,TileSampler,float2(Uv.x*.35+seed,Uv.y*.45+seed*.7+Time*.55)).rgb; float3 b=Texture2DSample(Tile,TileSampler,float2(Uv.x*.9-seed,Uv.y*.9+Time*.95)).rgb;
float x=p.x+(a.r-.5)*1.1*up*up+.18*sin(up*7-Time*6+seed*9)*up; float width=.62*pow(saturate(up*3.2),.55)*pow(saturate(1-up),.75)+.0001;
float body=1-abs(x)/width; float e=body-(b.g-.35)*(.35+1.1*up)-.25*up; float s=smoothstep(0,.38,e)*smoothstep(0,.10,up)*smoothstep(1,.86,up); float core=smoothstep(.42,1.05,e*(1.25-.6*up));
float3 deep=float3(.020,.035,.62), blue=float3(.055,.085,1.25), ice=float3(.42,.80,1.9); float3 col=lerp(lerp(deep,blue,smoothstep(.05,.5,e)),ice,core*core*Pc.b);
Alpha=saturate(s*Pc.a)*lerp(.82,.55,core); return col*s*Pc.a*Pc.r;
''', M.F3, {'Uv': (g.uv(0), ''), 'Pc': M.particle_color(g), 'Time': (g.node(u.MaterialExpressionTime), ''), 'Tile': (g.tex(M.TI + 'T_Ido_Smoke', M.MASKS), '')}, [('Alpha', M.F1)])
    g.out(c, 'return', M.P.MP_EMISSIVE_COLOR)
    M.fade(g, c, 6.0)
    return g.done()


def flames(name, rate, life, order, local=True):
    e = N.Emitter(name, dict(bLocalSpace=local, CalculateBoundsMode='Fixed', FixedBounds=N.box(150, -10, 280), SimTarget='CPUSim'))
    e.module(EM, 'Emitter/SpawnRate')
    e.set(EM, 'SpawnRate', 'SpawnRate', N.data(F, value=rate))
    e.set(SPAWN, 'InitializeParticle', 'Lifetime', N.expr(f'{life[0]}+{life[1] - life[0]}*{H1}'))
    e.renderer('Sprite', Material=FLAME, SortMode='ViewDepth', SortOrderHint=order, Alignment='CustomAlignment')
    return e


def build():
    call, ref, data, expr = N.call, N.ref, N.data, N.expr
    if u.EditorAssetLibrary.does_asset_exist(f'{ROOT}/NS_Freya'):
        u.EditorAssetLibrary.delete_asset(f'{ROOT}/NS_Freya')
    call('CreateNiagaraSystem', assetName='NS_Freya', assetPath=ROOT, templateSystem={'refPath': N.TPL + 'Systems/RadialBurst.RadialBurst'})
    for e in call('GetSystemSummary', system=N.SYS)['emitters']:
        call('RemoveEmitter', emitterToRemove=ref(e['emitterName']))
    kind = {'classStructOrEnum': {'refPath': F}}
    call('AddUserVariables', system=N.SYS, variablesToAdd=[
        {'name': 'Fade', 'description': '炎の残り 1〜0。倒れたとき縮めて消す', 'type': kind, 'defaultValue': data(F, value=1)},
        {'name': 'Fury', 'description': '攻撃の強さ 0〜1。炎がふくらみ、口から火を吐く', 'type': kind, 'defaultValue': data(F, value=0)},
        {'name': 'Hurt', 'description': '食らい 0〜1。炎がちぎれて後ろへ流れ、小さくなる', 'type': kind, 'defaultValue': data(F, value=0)}])
    loop = '/Niagara/Enums/ENiagara_EmitterStateOptions.ENiagara_EmitterStateOptions'
    call('SetStackInputData', stackInputRef=ref('', 'SystemUpdateScript', 'SystemState', inputs=['Loop Behavior']),
         inputData=data('/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum', enum={'refPath': loop}, enumName='ENiagara_EmitterStateOptions::NewEnumerator0', displayName='Infinite'))

    power = '(User.Fade*(1+.45*User.Fury)*(1-.45*User.Hurt))'
    back = f'float3(26*({H4}-.5),-46*{H3},8*({H2}-.5))*User.Hurt'
    # 髪：顔のふちから外へ、上へとがって立つ。左右へも張り、あごの横では短い。先は内や外へうねる
    ang = f'(({H2}*2-1)*2.35)'  # 真上から左右への角度（ラジアン）
    e = flames('Mane', 84, (.75, 1.35), 0)
    e.write(SPAWN, Turn=(F, ang), Home=(V3, f'{MID}+float3(sin(Particles.Turn)*(35-8*{H3}),17-38*{H3},6+cos(Particles.Turn)*(44-6*{H3}))'),
            Flow=(V3, f'normalize(float3(sin(Particles.Turn)*1.0,-.55-.35*{H4},cos(Particles.Turn)*.75+.80))'), Tall=(F, f'(46+44*{H3})*(1-.42*pow(abs(Particles.Turn)/2.35,1.6))'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+Particles.Flow*(Particles.Tall*.30+24*{T})*{power}+float3(5*sin({H4}*6.28+{T}*6),0,0)*{T}+{back}'),
            SpriteAlignment=(V3, f'Particles.Flow+float3(.32*sin({H3}*6.28+{T}*5),-.5*User.Hurt,.25*{T})'),
            SpriteSize=(V2, f'float2(.60,1)*Particles.Tall*(.55+.75*{T})*{power}*{SIZE}'),
            Color=(LC, f'float4(1.0+.9*User.Fury,{H1},.35+.65*{H4},min(1,{T}*5)*min(1,(1-{T})*2.2)*User.Fade)'))

    # 顔のすぐ後ろの、幅の広い濃い火。すき間から向こうが見えないようにする
    e = flames('Back', 66, (.8, 1.3), -1)
    e.write(SPAWN, Turn=(F, f'({H2}*2-1)*1.75'), Rise=(F, f'{H4}*2-1'), Home=(V3, f'{MID}+float3(sin(Particles.Turn)*42*sqrt(1-.8*Particles.Rise*Particles.Rise),-14-34*cos(Particles.Turn)*sqrt(1-.8*Particles.Rise*Particles.Rise),-16+48*Particles.Rise)'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(sin(Particles.Turn)*6*{T},-9*{T}*cos(Particles.Turn),(12+34*{T})*{power})+{back}'), SpriteAlignment=(V3, f'float3(.45*sin(Particles.Turn)+.2*sin({H3}*6.28+{T}*4),-.30,1)'),
            SpriteSize=(V2, f'float2(.72,1)*(52+22*{H1})*(.75+.4*{T})*{power}*{SIZE}'), Color=(LC, f'float4(.85,{H3},.35,min(1,{T}*4)*min(1,(1-{T})*2)*User.Fade)'))

    # 生え際：額の青い所から、後ろ上へなでつけるように燃える短い炎。頭の丸みは中心 (0,-1,123)・半径 (37,45,43) の卵形で、その 8cm ほど外に湧かせる（内側だと頭に隠れる）
    e = flames('Hairline', 120, (.45, .85), 1)
    e.write(SPAWN, Turn=(F, f'({H2}*2-1)*1.75'), Rise=(F, f'lerp(lerp(.50,-.30,abs({H2}*2-1)),1.25,pow({H4},1.5))'),
            Way=(V3, 'float3(sin(Particles.Turn)*cos(Particles.Rise),cos(Particles.Turn)*cos(Particles.Rise),sin(Particles.Rise))'), Home=(V3, 'float3(0,-1,123)+Particles.Way*float3(45,54,52)'),
            Flow=(V3, 'normalize(Particles.Way*float3(.75,.30,.35)+float3(0,-.50,.80))'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+Particles.Flow*(3+15*{T})*{power}+{back}*.6'), SpriteAlignment=(V3, f'Particles.Flow+float3(.25*sin({H3}*6.28+{T}*6),0,0)'),
            SpriteSize=(V2, f'float2(.66,1)*(27+14*{H3})*(.7+.5*{T})*{power}*{SIZE}'), Color=(LC, f'float4(.95+.6*User.Fury,{H1},.45,min(1,{T}*5)*min(1,(1-{T})*2.2)*User.Fade)'))

    # 火の粉：離れて舞い上がる、青白い小さな粒
    e = flames('Ember', 13, (.7, 1.4), 1)
    e.write(SPAWN, Turn=(F, ang), Home=(V3, f'{MID}+float3(sin(Particles.Turn)*44,-14+24*{H3},10+cos(Particles.Turn)*54)'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(sin(Particles.Turn)*20*{T}+6*sin({H4}*6.28+{T}*8),-8*{T},52*{T})+{back}*1.6'), SpriteAlignment=(V3, f'float3(.4*sin({T}*9+{H3}*6.28),0,1)'),
            SpriteSize=(V2, f'float2(.7,1)*(6+6*{H2})*(1-.5*{T})*{SIZE}'), Color=(LC, f'float4(2.4,{H1},1,min(1,{T}*6)*(1-{T}))'))

    # 動いたあとに残る火。これだけは世界に置いていく。止まっているときは髪の後ろに隠れる
    e = flames('Trail', 15, (.5, .9), -2, local=False)
    m = f'Engine.Owner.Position+(Engine.Owner.SystemXAxis*(40*({H2}-.5))-Engine.Owner.SystemYAxis*34+Engine.Owner.SystemZAxis*(98+45*{H3}))*{SIZE}'
    e.write(SPAWN, Home=(V3, m))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(6*sin({H4}*6.28+{T}*4),6*cos({H3}*6.28+{T}*4),30*{T})*{SIZE}'), SpriteAlignment=(V3, f'float3(.3*sin({T}*6+{H1}*6.28),0,1)'),
            SpriteSize=(V2, f'float2(.7,1)*(48-18*{T})*User.Fade*{SIZE}'), Color=(LC, f'float4(.7,{H2},.35,.55*min(1,{T}*5)*(1-{T}))'))

    # 吐く火：攻撃の間だけ、口から前へふくらみながら飛ぶ。ふだんは湧いても見えない
    e = flames('Breath', 70, (.30, .50), 3)
    e.write(SPAWN, Rage=(F, 'saturate(User.Fury*1.6-.5)'), Way=(V3, f'normalize(float3(.42*({H2}-.5),1,.30*({H3}-.5)-.06))'))
    e.write(UPDATE, Position=(POS, f'{MID}+float3(0,40,-28)+Particles.Way*210*{T}*(1-.25*{T})'), SpriteAlignment=(V3, 'Particles.Way'),
            SpriteSize=(V2, f'float2(.62,1)*(20+78*{T})*Particles.Rage*User.Fade*{SIZE}'), Color=(LC, f'float4(1.7,{H1},1,Particles.Rage*min(1,{T}*8)*min(1,(1-{T})*2.4))'))

    call('SetSystemData', system=N.SYS, systemData={'propertyValues': N.json.dumps(dict(WarmupTime=1.5, WarmupTickDelta=.1, bFixedBounds=True, FixedBounds=N.box(260, -20, 300)))})
    u.EditorAssetLibrary.save_asset(f'{ROOT}/NS_Freya', False)


def finish():
    """build の計算の組み立てが終わってから呼ぶ。欠けていれば知らせ、最後の部品の値を書き直して組み立て直させる（ue_ido_niagara.finish と同じ理由）。"""
    for e in ('Mane', 'Back', 'Hairline', 'Ember', 'Trail', 'Breath'):
        for script, need in ((EM, 2), (SPAWN, 2), (UPDATE, 4)):
            got = [m['moduleName'] for m in N.call('GetScriptStackInputValues', scriptRef=N.ref(e, script))]
            if len(got) < need:
                raise RuntimeError(f'NS_Freya の組み立てが欠けている（{e} の {script}：{got}）。build() からやり直す')
    N.call('SetStackInputData', stackInputRef=N.ref('Breath', SPAWN, 'InitializeParticle', inputs=['Lifetime']), inputData=N.expr(f'.31+.2*{H1}'))
    for e in ('Trail', 'Breath'):  # 描き直しの計算も組み立て直させる。無いと、最後の部品の粒が動かないまま残る
        x = N.Emitter.__new__(N.Emitter)
        x.n = e
        x.write(UPDATE, SpriteRotation=(F, '0'))
