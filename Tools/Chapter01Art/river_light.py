"""第1章の川筋で光と植生を比較する。地図は保存しない。"""
import unreal as u
import math, random, sys, traceback, collections, time
from pathlib import Path
lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
cmd=u.SystemLibrary.get_command_line().lower()
if lab.parts[-3:]!=('Work','Scratch','PaintLab') or not all(k in cmd for k in ('-unattended','-renderoffscreen')):
    raise RuntimeError('専用の非表示コピーで実行してください')
tools=lab.parents[2]/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
out=lab.parents[1]/'Screens/RiverLight'/time.strftime('%Y%m%d-%H%M%S')
out.mkdir(parents=True)
compare='-evsrivercompare' in cmd
bars_enabled='-evsgravelbars' in cmd
soft_bars='-evsroundedbars' in cmd
extra_gravel=[]
if bars_enabled and not all(flag in cmd for flag in ('-evsrivercompare','-evswaterworn','-evsrelief','-evsgrit','-evsworn')):
    raise RuntimeError('砂利の比較には砂の起伏、細砂利、丸石と材質が必要です')
rounded='-evswaterworn' in cmd
grit_enabled='-evsgrit' in cmd
raised='-evsrelief' in cmd
from river_relief import deposit,relief,contact
worn='-evsworn' in cmd
rocks={}
ed=u.get_editor_subsystem(u.UnrealEditorSubsystem)
a=u.get_editor_subsystem(u.EditorActorSubsystem)
world=ed.get_editor_world()
V=u.Vector
def note(*args):
    with (out/'record.txt').open('a',encoding='utf8') as f:print(*args,file=f)
def stop():
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
def xy(s,d):
    return -921+.7508*s+.6605*d,-2997.633-.6605*s+.7508*d
def pt(s,d,h=0):
    x,y=xy(s,d)
    hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,9000),V(x*100,y*100,-5000),u.TraceTypeQuery.ECC_VISIBILITY,True,ignored,u.DrawDebugTrace.NONE,True)
    if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError((x,y,str(hit)))
    return V(x*100,y*100,hit.to_tuple()[4].z+h*100)
def prepare():
    global objs,lights,ignored
    assert world.get_name()=='L_EvsWorld_W1'
    global attach,D
    helper=dict(__file__=str(lab/'common.py'))
    exec((lab/'common.py').read_text(encoding='utf-8-sig'),helper)
    attach,D=helper['attach'],helper['D']
    objs=a.get_all_level_actors()
    ignored=[o for o in objs if not isinstance(o,u.LandscapeProxy)]
    lights=[o for o in objs if isinstance(o,u.DirectionalLight)]
    note('照明',[(o.get_actor_label(),str(o.get_actor_rotation())) for o in lights])
    note('断面',[(d,round(pt(0,d).z)) for d in range(-20,21,2)])
    for o in objs:
        if 'VegetationTile' in o.get_actor_label() or o.get_actor_label().startswith(('EVS_Barrier_','EVS_LandslideBoulders_SLD-001643')):
            for c in o.get_components_by_class(u.InstancedStaticMeshComponent):
                c.set_visibility(False)
    for o in objs:
        if isinstance(o,u.SkyLight):
            sky=o.get_component_by_class(u.SkyLightComponent)
            sky.set_mobility(u.ComponentMobility.MOVABLE)
            sky.set_intensity(2.5)
            sky.recapture_sky()
            note('天空光',o.get_actor_label())
    fog=next((o for o in objs if isinstance(o,u.ExponentialHeightFog)),None)
    if fog is None:
        fog=a.spawn_actor_from_class(u.ExponentialHeightFog,pt(0,0,2),transient=True)
    fc=fog.get_component_by_class(u.ExponentialHeightFogComponent)
    fc.set_fog_density(.033)
    fc.set_fog_height_falloff(.08)
    fc.set_start_distance(480.)
    fc.set_fog_inscattering_color(u.LinearColor(.46,.57,.68,1))
    key=lights[0].get_component_by_class(u.DirectionalLightComponent)
    key.set_light_color(u.LinearColor(1,.82,.61,1))
    sun=key.get_editor_property('intensity')
    note('太陽',sun)
    for yaw,pitch,ratio,color in [(0,-65,.092,(.70,.83,1)),(165,-24,.065,(.84,.92,1)),(73,61,.045,(1,.85,.61))]:
        bounce=a.spawn_actor_from_class(u.DirectionalLight,pt(0,0,12),u.Rotator(pitch=pitch,yaw=yaw),transient=True)
        l=bounce.get_component_by_class(u.DirectionalLightComponent)
        l.set_mobility(u.ComponentMobility.MOVABLE)
        l.set_cast_shadows(False)
        l.set_intensity(sun*ratio)
        l.set_light_color(u.LinearColor(*color,1))
    u.SystemLibrary.execute_console_command(world,'r.Streaming.FullyLoadUsedTextures 1')
    from ground_material import LAYERS
    from ground_editor import GroundEditor
    from ground_chapter import chapter
    land,=[o for o in objs if isinstance(o,u.Landscape)]
    ge=GroundEditor(land,lab/'Ground.dll','Layer')
    forest=[(*xy(s,d),9) for s in range(-44,45,5) for d in (-26,-19,-14,14,19,26)]
    geo,rect,layers,_=chapter(lab,tools/'Registration',forest,(-972,-3050,-870,-2946))
    for k in LAYERS:
        ge.register(k)
        ge.region(k,rect,layers[k])
    from ground_material import build
    mat=build(river_study=True)
    note('地表材質',mat.get_path_name())
    if not mat:raise RuntimeError('地表材質なし')
    u.SystemLibrary.execute_console_command(world,'grass.Enable 0')
    land.set_editor_property('landscape_material',mat)
    note('地表',rect)
def breeze():
    # この検証用コピーのメモリー上だけで葉先を揺らす。位置によって位相をずらす。
    m=u.load_asset(D+'Plants/M_BeechFern_Ground')
    e=u.MaterialEditingLibrary
    def node(name,x,y,**props):
        n=e.create_material_expression(m,getattr(u,'MaterialExpression'+name),x,y)
        for prop,val in props.items():n.set_editor_property(prop,val)
        return n
    def connect(n,other,pin='',src=''):
        if not e.connect_material_expressions(n,src,other,pin):raise ValueError(pin)
        return other
    pos=node('WorldPosition',-1650,870)
    pos.set_editor_property('world_position_shader_offset',u.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    coord=connect(pos,node('ComponentMask',-1410,870,r=True,g=False,b=False,a=False))
    phase=connect(coord,node('Multiply',-1160,870,const_b=.002),'A')
    clock=connect(node('Time',-1420,1060),node('Multiply',-1160,1060,const_b=.39),'A')
    combined=connect(phase,node('Add',-930,870),'A')
    connect(clock,combined,'B')
    wave=connect(combined,node('Sine',-710,870))
    shift=connect(wave,node('Multiply',-400,870),'A')
    connect(node('Constant3Vector',-730,1090,constant=u.LinearColor(.66,.35,.09,1)),shift,'B')
    if not e.connect_material_property(shift,'',u.MaterialProperty.MP_WORLD_POSITION_OFFSET):raise ValueError('風')
    e.recompile_material(m)
    note('シダの風を設定')

def pebble_meshes():
    folder='/Game/Evs/Art/Ground/Sediment'
    models={}
    for i in range(4 if grit_enabled else 3):
        key='SM_EvsWaterworn_v2_'+str(i) if i<3 else 'SM_EvsGrit_0'
        path=folder+'/'+key+'/StaticMeshes/'+key
        lib=u.EditorAssetLibrary
        if not lib.does_asset_exist(path):
            task=u.AssetImportTask()
            for k,v in dict(filename=str(lab/'Sediment'/(key+'.glb')),destination_path=folder,
                            automated=True,save=False,replace_existing=False).items():
                task.set_editor_property(k,v)
            u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            paths=list(task.get_editor_property('imported_object_paths'))
            note('丸石の取り込み',paths)
            meshes=[m for m in task.get_objects() if isinstance(m,u.StaticMesh)]
            if len(meshes)!=1:raise RuntimeError(paths)
            m=meshes[0]
            if not lib.save_loaded_asset(m,False):raise RuntimeError(path)
        else:
            m=lib.load_asset(path)
        b=m.get_bounds()
        e=b.box_extent
        if not 30<e.x<70 or e.z>e.x or max(m.get_num_triangles(0),m.get_num_nanite_triangles())<(32 if i==3 else 2000):
            raise RuntimeError((key,str(b),m.get_num_triangles(0)))
        models[key]=(m,2*e.z,b.origin.z-e.z,2*max(e.x,e.y))
        note(key,str(b),m.get_num_triangles(0),m.get_num_nanite_triangles(),len(m.static_materials))
    return models


def scatter():
    r=random.Random(761)
    U=r.uniform
    groups=collections.defaultdict(list)
    models=pebble_meshes() if rounded else {}
    def put(name,s,d,size,burial=.04,tilt=4,squash=1):
        # 配置順と乱数を維持して形状だけを比較できるよう、世界位置から種類を決める。
        if rounded and name in ('HovsBeachRock','IcelandicBoulder') and size<.34:
            code=(int(10000*s)*73856093)^(int(10000*d)*19349663)
            if code%5<3 or (soft_bars and adding_bars and (code//5)%3!=0):
                name='SM_EvsWaterworn_v2_'+str(code%3)
                squash=.30+.47*squash+.021*(code%19)
                tilt*=.76
                burial=max(.28,burial-.12)
        if name not in models:
            m=u.load_asset(D+('Plants/' if name.startswith(('European','Elder','Beech','Dead','Clover','Kikuyu')) else '')+'SM_'+name)
            if not m:raise RuntimeError(name)
            b=m.get_bounds()
            extent=b.box_extent
            height=extent.z*2
            models[name]=(m,height,b.origin.z-extent.z,max(extent.x,extent.y)*2)
            note(name,str(b))
        m,h,base,w=models[name]
        scale=size*100/(w if name.startswith(('SM_EvsWaterworn_','SM_EvsGrit_')) or name in ('HovsBeachRock','MossyLog','FallenFirTree','IcelandicBoulder','DeadLeaves_04','DeadLeaves_10') else h)
        z=scale*squash
        p=pt(s,d)
        if raised:p.z+=contact(s,d) if worn else max(0.,deposit(s,d))
        if worn and name.startswith(('SM_EvsWaterworn_','SM_EvsGrit_')):
            burial+=.07
        p.z-=z*(base+burial*h)
        rot=u.Rotator(roll=U(-tilt,tilt),pitch=U(-tilt,tilt),yaw=U(-180,180))
        groups[name].append(u.Transform(p,rot,V(scale,scale*U(.84,1.12),z)))
    adding_bars=False
    for j in range(230):
        s=U(24,82)
        d=r.choice([-1,1])*U(8,54)
        put(r.choice(['EuropeanHornbeam_Forest_04','EuropeanHornbeam_Forest_06']),s,d,U(10,25),.06,4)
    for j in range(110):
        put('Elderberry_02',U(18,50),r.choice([-1,1])*U(7,27),U(1,3))
    for side in [-1,1]:
        for i in range(65):
            s=U(-35,47);d=U(10,34)*side
            if abs(s)<10 and abs(d)<15:continue
            put(r.choice(['EuropeanHornbeam_Forest_04','EuropeanHornbeam_Forest_06']),s,d,U(12,24),.04,3)
        for i in range(74):
            s=U(-25,31);d=U(8,25)*side
            put(r.choice(['Elderberry_02','Elderberry_05']),s,d,U(.52,1.45),.08)
        for i in range(36):
            put('IcelandicBoulder',U(-22,24),side*U(6,19),U(.45,2.8),.53,21)
        for i in range(10):
            put('MossyLog',U(-19,25),side*U(6,20),U(.75,3.7),.41)
        for i in range(340):
            s,d=U(-23,25),side*U(6.6,23)
            plant=r.choice(['BeechFern_15','BeechFern_04','KikuyuGrass_01','KikuyuGrass_01'])
            for j in range(11):
                put(plant,s+r.gauss(0,.58),d+r.gauss(0,.46),U(.16,.41) if plant.startswith(('Clover','Kikuyu')) else U(.17,.52),.29 if plant.startswith('Kikuyu') else .085,5)
        for i in range(475):
            put(r.choice(['DeadLeaves_04','DeadLeaves_10']),U(-20,21),U(7,17)*side,U(.04,.095),.15,2)
    # 冠水跡の外側は枝やシダの低い群落でつなぐ。川底の中央は空ける。
    for side in (-1,1):
        for j in range(2350):
            s,d=U(-20,28),side*U(6.5,24)
            t=.5+.5*math.sin(s*1.32+d*.72)*math.cos(d*1.22)
            put(r.choice(['BeechFern_04','BeechFern_15']),s,d,U(.10,.29)*(.68+t),.09,8)
        for i in range(540):
            s=U(-20,28)
            d=side*U(5.6,10.6)
            put('HovsBeachRock',s,d,U(.1,.59),.61,25,U(.35,.65))
        for j in range(78):
            put('EuropeanHornbeam_Forest_06',U(-24,32),side*U(24,50),U(8,19),.04,5)
    for i in range(11200):
        s=U(-19,25)
        d=r.choice([-1,1])*min(7.6,abs(r.gauss(2.85+1.75*math.sin(s*.44),.57 if i%4 else 2.15)))
        put('HovsBeachRock',s,d,.018+.31*r.random()**4,.55,29,U(.32,.59))
    for j in range(145):
        s=U(-14,19)
        d=U(-6.3,6.3)
        for i in range(42):
            put('HovsBeachRock',s+r.gauss(0,.48),d+r.gauss(0,.29),U(.032,.18),.52,28,U(.3,.55))
    for i in range(30):
        put('IcelandicBoulder',U(-17,23),r.choice([-1,1])*U(3.1,7.7),U(.35,1.5),.49,18)
    # 岸の奥に若木と低木を加え、疎らな林縁から奥へつなぐ。
    for side in (-1,1):
        for i in range(230):
            put('Elderberry_05',U(-24,38),side*U(18,36),U(.8,2.6),.1,6)
        for i in range(62):
            put('EuropeanHornbeam_Forest_04',U(-23,34),side*U(19,39),U(4,10),.08,8)
        for i in range(14):
            put('IcelandicBoulder',U(-18,29),side*U(16,26),U(1.4,4.6),.54,15)
    for i in range(54):
        put('IcelandicBoulder',U(38,49),U(-13,13),U(1.5,6.4),.45,12)
    for i in range(160):
        put('EuropeanHornbeam_Forest_06',U(42,75),U(-14,16),U(7,23),.085,4)
    # 5〜40mmの砂利。帯の外に細砂が見える間を残す。
    for i in range(350):
        t=U(-14,16)
        center=U(-5.8,5.8) if i%3==0 else r.choice([-1,1])*(2.85+1.75*math.sin(t*.44))
        for j in range(66):
            put('HovsBeachRock',t+r.gauss(0,.43),center+r.gauss(0,.15),U(.012,.058),.28,23,U(.55,.85))
    # 大きな石の周囲と砂州に小粒を混ぜる。既存の岩の配置はそのまま。
    for i in range(23600):
        t=U(-12,13)
        d=U(-6.8,6.8)
        frac=.45+.23*math.cos(d*3.1+.72*math.sin(t))+.22*math.sin(t*.92+d*.8)
        if r.random()<frac:
            put('HovsBeachRock',t,d,U(.011,.061),.29,21,U(.44,.94))
    for i in range(225):
        t,d=U(-11,13),U(-6,6)
        for j in range(29):
            put('IcelandicBoulder',t+r.gauss(0,.24),d+r.gauss(0,.096),U(.013,.080),.39,27,U(.73,1.27))
    if grit_enabled:
        # 砂の低い部分に細かい粒が残る。流れに沿う短い筋と独立した小粒を混ぜる。
        for i in range(1650):
            t,d=U(-10,10),U(-5.5,5.5)
            if deposit(t,d)>2.7 and r.random()<.62:continue
            spread=U(.035,.19)
            for j in range(54):
                ds=r.gauss(0,.23)
                put('SM_EvsGrit_0',t+ds,d+r.gauss(0,spread)+.062*math.sin(ds*7+t),
                    .004+.019*r.random()**2,.35,23,U(.55,1.12))
        note('細砂利',len(groups['SM_EvsGrit_0']))
    if raised:
        from ground_material import build
        sand_actor=a.spawn_actor_from_class(u.Actor,V(),transient=True)
        sand_actor.set_actor_enable_collision(False)
        note('砂の堆積',relief(u,sand_actor,pt,build(river_study=True,deposit=True)))
    obj=a.spawn_actor_from_class(u.Actor,pt(0,0),transient=True)
    obj.set_actor_enable_collision(False)
    if worn:
        from ground_material import build
        stone=build(river_study=True,stone=True)
        note('川石の材質',stone.get_path_name())
    batches=[(k,ts,False) for k,ts in groups.items()]
    if bars_enabled:
        from river_gravel import bars
        adding_bars=True
        groups=collections.defaultdict(list)
        for s,d,size in bars():
            put('HovsBeachRock' if size>.027 else 'SM_EvsGrit_0',s,d,size,.30,16,U(.69,1.17))
        batches.extend((k,ts,True) for k,ts in groups.items())
    for k,ts,extra in batches:
        ins=attach(obj)
        ins.set_static_mesh(models[k][0])
        if k.startswith(('SM_EvsWaterworn_','SM_EvsGrit_')):
            mat=stone if worn else u.load_asset(D+('M_IcelandicBoulder' if k.endswith('_1') else 'M_HovsBeachRock'))
            if not mat:raise RuntimeError(k)
            ins.set_material(0,mat)
        if compare and (k in ('HovsBeachRock','IcelandicBoulder','MossyLog') or k.startswith('SM_EvsWaterworn_')):
            rocks[k]=models[k][0]
        ins.set_collision_profile_name('NoCollision')
        ins.add_instances(ts,False,True,False)
        if extra:
            ins.set_visibility(False)
            extra_gravel.append(ins)
        note('追加の砂利' if extra else '配置',k,ins.get_instance_count())


def switch_render(mode):
    sm=u.get_editor_subsystem(u.StaticMeshEditorSubsystem)
    for key,m in rocks.items():
        settings=sm.get_nanite_settings(m)
        on=settings.get_editor_property('enabled')
        if mode=='Nanite' and not on:
            settings.set_editor_property('enabled',True)
            sm.set_nanite_settings(m,settings,True)
        note(mode,key,'有効',sm.get_nanite_settings(m).get_editor_property('enabled'),
             'LOD0三角形',m.get_num_triangles(0),'Nanite',m.get_num_nanite_triangles())
    for name,value in [('r.Nanite',int(mode!='Standard')),('r.Shadow.Virtual.Enable',int(mode=='Virtual'))]:
        u.SystemLibrary.execute_console_command(world,name+' '+str(value))
        note(mode,name,u.SystemLibrary.get_console_variable_int_value(name))


def shoot():
    cam=a.spawn_actor_from_class(u.SceneCapture2D,V(),transient=True)
    c=cam.capture_component2d
    c.set_editor_property("always_persist_rendering_state",True)
    rt=u.RenderingLibrary.create_render_target2d(world,1600,900,u.TextureRenderTargetFormat.RTF_RGBA8)
    for k,val in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR).items():
        c.set_editor_property(k,val)
    shots=[
      ('River',(-8,-1,1.38),(4,9,.41),69),
      ('Gravel',(-3,3.5,.24),(2,6,.34),62),
      ('Shore',(-4,9.5,.77),(3,-4,.67),68),
      ('Fern',(-4,10,.47),(1,15,1.12),61),
      ('Wood',(0,12,1.13),(10,17,1.3),67),('Moss',(-3,9.4,.55),(2,14,.4),52),('Mud',(-7,-2,.43),(1,-5,.10),51),('Light',(-1,14,.24),(6,15,2.4),62),('Riffle',(-8,1,.25),(-3,4.5,.22),52),('Canopy',(-2,12,.8),(4,21,2),65),('Brook',(-6,6,1.28),(-1,-7,.52),64),('Pebbles',(-5,-2,.17),(-1,-6,.25),47),('Shade',(3,11,.22),(6,16,1.42),59),('Trail',(-3,15,.89),(6,20,1.26),55)]
    shots=[item for item in shots if item[0] in ('River','Gravel','Shore','Brook','Pebbles','Riffle','Mud')]
    shots.extend([('Sand',(-5,-2,.48),(-3,-3,.02),48),('Fan',(-5,1.3,3.2),(-2,2.8,0),61),('Grains',(-4,-2,.19),(-3,-3,.05),48)])
    shots.extend([('Sandbar',(-4,2.4,.78),(1,4.1,.13),55),('Sediment',(-4,2.4,1.75),(-3,2.7,.01),64)])
    tasks=[(name,angle,yaw,shot) for name,angle,yaw in [('Sun',-53,64),('Dawn',-28,112),('Amber',-21,151)] for shot in shots]
    if compare:
        tasks=[(name,-53,64,shot) for name in ('Standard','Nanite','Virtual') for shot in shots
               if shot[0] in ('Gravel','Sandbar','Brook','Pebbles','Sediment','Shore')]
    if bars_enabled:
        tasks=[(name,-53,64,shot) for name in ('Control','Bars') for shot in shots
               if shot[0] in ('Gravel','Sandbar','Brook','Pebbles','Sediment','Shore','Grains','Fan')]
    frame=0
    previous=None
    def tick(dt):
        nonlocal frame,previous
        try:
            if frame<0:return
            mode,angle,yaw,(label,eye,target,lens)=tasks[0]
            if frame==0:
                if compare and previous!=mode:
                    frame=-1
                    if bars_enabled:
                        if mode=='Control':switch_render('Virtual')
                        for component in extra_gravel:
                            component.set_visibility(mode=='Bars')
                    else:
                        switch_render(mode)
                    previous=mode
                    frame=0
                for light in lights:light.set_actor_rotation(u.Rotator(pitch=angle,yaw=yaw),False)
                pos=pt(*eye)
                rot=u.MathLibrary.find_look_at_rotation(pos,pt(*target))
                ed.set_level_viewport_camera_info(pos,rot)
                cam.set_actor_location_and_rotation(pos,rot,False,False)
                c.set_editor_property('fov_angle',float(lens))
                try:
                    pp=c.get_editor_property('post_process_settings')
                    focus={'Sediment':195,'Sandbar':340,'Grains':127,'Sand':190,'Fan':470,'Gravel':180,'Moss':190,'Shade':120,'Pebbles':125,'Riffle':155,'Light':160,'Fern':215}.get(label,720)
                    for key,value in [('depth_of_field_focal_distance',float(focus)),('depth_of_field_fstop',8.0 if focus<300 else 6.3),('color_saturation',u.Vector4(.94,.86,.92,1.)),('bloom_intensity',.32)]:
                        pp.set_editor_property('override_'+key,True)
                        pp.set_editor_property(key,value)
                    c.set_editor_property('post_process_settings',pp)
                    c.set_editor_property('post_process_blend_weight',1.)
                except Exception:
                    if len(tasks)==len(shots)*3:note(traceback.format_exc())
                note(mode,label,str(pos))
            frame+=1
            if frame<62:return
            if frame<=81:
                c.capture_scene()
                return
            u.RenderingLibrary.export_render_target(world,rt,str(out),mode+label+'.png')
            tasks.pop(0)
            frame=0
            if tasks:return
            note('撮影終了')
        except Exception:
            note(traceback.format_exc())
        u.unregister_slate_post_tick_callback(handle)
        stop()
    handle=u.register_slate_post_tick_callback(tick)
try:
    prepare()
    try:
        breeze()
    except Exception:
        note(traceback.format_exc())
    scatter()
    shoot()
except Exception:
    note(traceback.format_exc())
    stop()
