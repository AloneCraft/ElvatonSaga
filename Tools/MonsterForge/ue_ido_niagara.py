"""イドの Niagara（NS_Ido）を組み立てる。UE のエディターの中で、ue_import.ido と ue_materials.build_ido の後に実行する。

NiagaraToolsets プラグインが要る。光るのは目と口（Fire・Flame）だけで、顔の線・たてがみ・頭は光らない煙でできている。
粒の動きは力の部品を使わず、湧いた場所と経過の割合から式で直接決める（同じ見た目を安く、崩れずに出すため）。
"""
import json
import unreal as u

ROOT = '/Game/Characters/Creatures/Ido'
MOD = '/Niagara/Modules/'
TPL = '/Niagara/DefaultAssets/Templates/'
SYS = {'refPath': f'{ROOT}/NS_Ido.NS_Ido'}
SPAWN, UPDATE, EM = 'ParticleSpawnScript', 'ParticleUpdateScript', 'EmitterUpdateScript'
V3, V2, LC, F, I, POS = '/Script/CoreUObject.Vector3f', '/Script/CoreUObject.Vector2f', '/Script/CoreUObject.LinearColor', '/Script/Niagara.NiagaraFloat', '/Script/Niagara.NiagaraInt32', '/Script/Niagara.NiagaraPosition'


def call(tool, **a):
    r = u.ToolsetRegistry.execute_tool('NiagaraToolsets.NiagaraToolset_System', tool, json.dumps(a, ensure_ascii=False))
    if r.get_editor_property('error'):
        raise RuntimeError(f"{tool}: {r.get_editor_property('error')}\n{json.dumps(a, ensure_ascii=False)[:600]}")
    v = r.get_editor_property('value')
    return json.loads(v)['returnValue'] if v and 'returnValue' in v else None


def ref(emitter='', script='', module='', renderer=-1, inputs=()):
    return dict(system=SYS, emitterName=emitter, scriptName=script, moduleName=module, rendererIndex=renderer, inputNameStack=list(inputs))


def data(kind, **v):
    return {'struct': {'refPath': kind}, 'value': v}


def expr(code):
    return data('/Script/NiagaraEditor.NiagaraExt_StackInputData_HlslExpression', hlslExpression=' '.join(code.split()))


class Emitter:
    def __init__(self, name, props):
        self.n = name
        call('AddEmitter', system=SYS, templateEmitter={'refPath': TPL + 'Emitters/Minimal.Minimal'}, emitterName=name)
        call('SetEmitterData', emitter=ref(name), emitterData={'propertyValues': json.dumps(props)})

    def module(self, script, path):
        call('AddModule', moduleLocationRef=ref(self.n, script), moduleAsset={'refPath': f'{MOD}{path}.{path.split("/")[-1]}'})
        return path.split('/')[-1]

    def set(self, script, module, name, value):
        call('SetStackInputData', stackInputRef=ref(self.n, script, module, inputs=[name]), inputData=value)

    def write(self, script, **vars_):
        """粒の値を式で決める。vars_: 名前 → (型, 式)。Particles. は自動で付ける。書いた順に実行される。"""
        zero = {F: dict(value=0), I: dict(value=0), V2: dict(x=0, y=0), V3: dict(x=0, y=0, z=0), POS: dict(x=0, y=0, z=0), LC: dict(r=0, g=0, b=0, a=0)}
        for k, (t, code) in vars_.items():
            var = {'name': f'Particles.{k}', 'type': {'classStructOrEnum': {'refPath': t}}}
            r = call('AddSetParametersModule', moduleLocationRef=ref(self.n, script), parameters=[{'variable': var, 'defaultValue': {'struct': {'refPath': t}, 'value': zero[t]}}])
            self.set(script, r['moduleName'], f'Particles.{k}', expr(code))

    def renderer(self, cls, **props):
        """0 番の描き方を入れ替える。"""
        if cls != 'Sprite':
            call('RemoveRenderer', rendererToRemove=ref(self.n, renderer=0))
            call('AddRenderer', newRendererLocation=ref(self.n), rendererClass={'refPath': f'/Script/Niagara.Niagara{cls}RendererProperties'})
        call('SetRendererData', renderer=ref(self.n, renderer=0), rendererData={'propertyValues': json.dumps(props)})


H = 'abs(frac(sin(Particles.UniqueID*{0})*43758.5453))'  # 粒ごとに決まる乱数 0〜1。CPU の計算では負の数の frac が負になるので abs が要る
H1, H2, H3, H4 = (H.format(k) for k in ('12.9898', '78.233', '37.719', '4.1414'))
T = 'Particles.NormalizedAge'
SIZE = 'Engine.Owner.Scale.x'
SMOKE = f"{ROOT}/Materials/M_Ido_Smoke.M_Ido_Smoke"
FLAME = f"{ROOT}/Materials/M_Ido_Flame.M_Ido_Flame"


def scatter(amount, home='Particles.Home'):
    """食らいで、顔の真ん中から外へ散り、後ろ（-Y）へ流れる量。粒ごとに違うので、輪郭がほどけて見える。"""
    return f'(({home}-float3(0,0,95))*(.12+.55*{H3})+float3(16*({H2}-.5),-34*{H4},14*({H1}-.3)))*User.Hurt*{amount}'


def box(x, z0, z1):
    return dict(min=dict(x=-x, y=-x, z=z0), max=dict(x=x, y=x, z=z1), isValid=True)


def smoke(name, mesh, rate, life, order, local=True):
    e = Emitter(name, dict(bLocalSpace=local, CalculateBoundsMode='Fixed', FixedBounds=box(130, -10, 260), SimTarget='CPUSim'))
    e.module(EM, 'Emitter/SpawnRate')
    e.set(EM, 'SpawnRate', 'SpawnRate', data(F, value=rate))
    e.set(SPAWN, 'InitializeParticle', 'Lifetime', expr(f'{life[0]}+{life[1]-life[0]}*{H1}'))
    m = e.module(SPAWN, 'Spawn/Location/StaticMeshLocation')
    # DefaultMeshOnly：既定のままだと、ゲームでは同じ親に付いた別の部品（仮の円柱など）のモデルを拾い、煙が出ない
    e.set(SPAWN, m, 'Static Mesh', data('/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface', propertyValues=json.dumps({'SourceMode': 'DefaultMeshOnly', 'DefaultMesh': f'{ROOT}/Meshes/{mesh}.{mesh}'})))
    e.renderer('Sprite', Material=SMOKE, SubImageSize=dict(x=4, y=4), SortMode='ViewDepth', SortOrderHint=order)
    return e


def build():
    eal = u.EditorAssetLibrary
    if eal.does_asset_exist(f'{ROOT}/NS_Ido'):
        eal.delete_asset(f'{ROOT}/NS_Ido')
    call('CreateNiagaraSystem', assetName='NS_Ido', assetPath=ROOT, templateSystem={'refPath': TPL + 'Systems/RadialBurst.RadialBurst'})
    for e in call('GetSystemSummary', system=SYS)['emitters']:
        call('RemoveEmitter', emitterToRemove=ref(e['emitterName']))
    call('AddUserVariables', system=SYS, variablesToAdd=[{'name': 'Fade', 'description': '形の残り具合 1〜0。倒れたとき目と口と牙を縮めて消す', 'type': {'classStructOrEnum': {'refPath': F}}, 'defaultValue': data(F, value=1)}, {'name': 'Fury', 'description': '怒り 0〜1。攻撃のとき目と口を強く光らせる', 'type': {'classStructOrEnum': {'refPath': F}}, 'defaultValue': data(F, value=0)}, {'name': 'Hurt', 'description': '食らい 0〜1。顔の煙を外と後ろへ散らし、目と口を細める', 'type': {'classStructOrEnum': {'refPath': F}}, 'defaultValue': data(F, value=0)}])

    # ひな形は 1 回きりで止まるので、終わりなく続ける
    loop = '/Niagara/Enums/ENiagara_EmitterStateOptions.ENiagara_EmitterStateOptions'
    call('SetStackInputData', stackInputRef=ref('', 'SystemUpdateScript', 'SystemState', inputs=['Loop Behavior']),
         inputData=data('/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum', enum={'refPath': loop}, enumName='ENiagara_EmitterStateOptions::NewEnumerator0', displayName='Infinite'))

    # 頭の中の暗い煙。向こうの景色を隠し、線と目を読みやすくする
    e = smoke('Dark', 'SM_Ido_Body', 70, (1.7, 2.7), -2)
    e.write(SPAWN, Home=(V3, 'Particles.StaticMeshLocation.SampledPosition'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(4*sin({H2}*6.28+{T}*2),-5*{T},7*{T})+{scatter(.6)}'),
            SpriteSize=(V2, f'float2(1,1)*(33+10*{H3})*(.8+.3*{T})*{SIZE}'), SpriteRotation=(F, f'360*{H2}+30*({H3}-.5)*{T}'), SubImageIndex=(F, f'8+floor({H4}*7.99)'),
            Color=(LC, f'float4(.016,.014,.018,min(1,{T}*5)*min(1,(1-{T})*2.6))'))

    # 顔の線とたてがみ。線に沿って流れる細い煙。U=粒の大きさ、V=ほどけやすさ
    e = smoke('Lines', 'SM_Ido_Lines', 850, (.8, 1.5), 1)
    e.write(SPAWN, Home=(V3, 'Particles.StaticMeshLocation.SampledPosition'), Flow=(V3, 'Particles.StaticMeshLocation.SampledNormal'), Kind=(V2, 'Particles.StaticMeshLocation.SampledUV'))
    loose = 'Particles.Kind.y'
    e.write(UPDATE, Position=(POS, f'Particles.Home+Particles.Flow*({T}-.5)*(3.5+13*{loose})+float3(1.5*sin({H2}*6.28+{T}*4),-6*{T},9*{T})*{loose}+{scatter(1)}'),
            SpriteAlignment=(V3, 'Particles.Flow+float3(.12*sin(' + H2 + f'*6.28+{T}*3),0,.12*cos(' + H3 + f'*6.28))'),
            SpriteSize=(V2, f'float2(lerp(.95,.36,{loose}),lerp(3.0,2.7,{loose}))*Particles.Kind.x*(8.5+3.5*{H3})*(1+{loose}*(.25+.9*{T}))*{SIZE}'), SubImageIndex=(F, f'floor({H4}*7.99)'),
            Color=(LC, f'float4(lerp(float3(1,.82,.36),float3(.52,.37,.15),min(1,{loose}*1.4))*(.75+.4*{H2}),(.95-.45*{loose})*min(1,{T}*4)*min(1,(1-{T})*2.2)*(1-.35*User.Hurt))'))

    # 動いたあとに残る薄い煙。これだけは世界に置いていく
    e = smoke('Trail', 'SM_Ido_Body', 11, (1.2, 2.0), -3, local=False)
    e.write(SPAWN, Home=(V3, 'Particles.StaticMeshLocation.SampledPosition'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(8*sin({H2}*6.28+{T}*2),8*cos({H3}*6.28+{T}*2),26*{T})*{SIZE}'),
            SpriteSize=(V2, f'float2(1,1)*(20+26*{T})*{SIZE}'), SpriteRotation=(F, f'360*{H2}+60*({H3}-.5)*{T}'), SubImageIndex=(F, f'8+floor({H4}*7.99)'),
            Color=(LC, f'float4(.20,.185,.15,.26*min(1,{T}*4)*(1-{T}))'))

    # 目と口の中と牙。モデル 1 個を出し続ける
    e = Emitter('Fire', dict(bLocalSpace=True, CalculateBoundsMode='Fixed', FixedBounds=box(130, -10, 260), SimTarget='CPUSim'))
    e.module(EM, 'Emitter/SpawnBurst_Instantaneous')
    e.set(EM, 'SpawnBurst_Instantaneous', 'Spawn Count', data(I, value=1))
    e.set(EM, 'SpawnBurst_Instantaneous', 'UseLoopCountLimit', data('/Script/Niagara.NiagaraBool', value=-1))  # くり返しのたびに増えないように。同じ物が 2 個重なって止まる。上限を 0 にすると 1 個も出ない
    e.set(SPAWN, 'InitializeParticle', 'Lifetime', data(F, value=100000.0))
    e.write(UPDATE, Position=(POS, 'float3(0,30,92)*(1-User.Fade*(1-.22*User.Hurt))'), Scale=(V3, 'float3(1,1,1)*User.Fade*(1-.22*User.Hurt)'), Color=(LC, 'float4(User.Fury,0,0,1)'))
    e.renderer('Mesh', Meshes=[dict(Mesh=f'{ROOT}/Meshes/SM_Ido_Fire.SM_Ido_Fire')])

    flame()

    # 出た瞬間に顔ができているように、少し先まで進めてから見せる
    call('SetSystemData', system=SYS, systemData={'propertyValues': json.dumps(dict(WarmupTime=2.5, WarmupTickDelta=.1, bFixedBounds=True, FixedBounds=box(140, -20, 280)))})
    eal.save_asset(f'{ROOT}/NS_Ido', False)


def flame():
    """目と口からもれる炎と火の粉。湧く場所は Ido.cs の目と口の位置（cm）。"""
    e = Emitter('Flame', dict(bLocalSpace=True, CalculateBoundsMode='Fixed', FixedBounds=box(130, -10, 260), SimTarget='CPUSim'))
    e.module(EM, 'Emitter/SpawnRate')
    e.set(EM, 'SpawnRate', 'SpawnRate', data(F, value=34))
    e.set(SPAWN, 'InitializeParticle', 'Lifetime', expr(f'.35+.5*{H1}'))
    eye, ember = f'step({H2},.45)', f'step(.72,{H4})'  # 1 か 0。場合分けは lerp で書く
    e.write(SPAWN, Home=(V3, f'lerp(float3(.9+34*({H3}-.5),42,62+9*{H1}),float3(lerp(-24.7,19.7,step(.5,{H3}))+8*({H1}-.5),34,118.8+4*({H4}-.5)),{eye})'))
    e.write(UPDATE, Position=(POS, f'Particles.Home+float3(3*sin({H3}*6.28+{T}*7),5*{T},lerp(lerp(15,9,{eye}),30,{ember})*{T})'),
            SpriteSize=(V2, f'lerp(lerp(float2(11,16),float2(5,8),{eye}),float2(.8,.8),{ember})*(1-.45*{T})*{SIZE}'), SpriteRotation=(F, f'40*({H3}-.5)'), SubImageIndex=(F, f'8+floor({H1}*7.99)'),
            Color=(LC, f'float4(lerp(float3(1.5,.22,.016),float3(5,1.1,.10),{ember})*(1+User.Fury),lerp(.55,1,{ember})*min(1,{T}*6)*(1-{T}))'))
    e.renderer('Sprite', Material=FLAME, SubImageSize=dict(x=4, y=4), SortOrderHint=2)


def check():
    """部品がそろっているかを確かめる。欠けた NS_Ido をゲームで読むと、読み込みの途中でゲームが落ちる。"""
    for e in ('Dark', 'Lines', 'Trail', 'Fire', 'Flame'):
        for script, need in ((EM, 2), (SPAWN, 1 if e == 'Fire' else 2), (UPDATE, 4)):
            got = [m['moduleName'] for m in call('GetScriptStackInputValues', scriptRef=ref(e, script))]
            if len(got) < need:
                raise RuntimeError(f'NS_Ido の組み立てが欠けている（{e} の {script}：{got}）。build() からやり直す')


def finish():
    """build の計算の組み立てが全部終わってから呼ぶ。最後の方に足した部品は古い計算のまま残ることがあるので、値を書き直して組み立て直させる。"""
    check()
    call('SetStackInputData', stackInputRef=ref('Flame', SPAWN, 'InitializeParticle', inputs=['Lifetime']), inputData=expr(f'.36+.5*{H1}'))
    call('SetStackInputData', stackInputRef=ref('Fire', SPAWN, 'InitializeParticle', inputs=['Lifetime']), inputData=data(F, value=200000.0))
