"""専用の検証コピーで水面のみを切り替えて撮影する。共有の地図には書き込まない。"""
from pathlib import Path
import json,sys,traceback,hashlib
import unreal as u
lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
cmd=u.SystemLibrary.get_command_line().lower().split()
if lab.parts[-3:]!=('Work','Scratch','PaintLab') or not {'-evswaterstudy','-unattended','-renderoffscreen'}<=set(cmd):raise RuntimeError('検証専用')
tools=lab.parents[2]/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
salvage='-evssalvage' in cmd
install='-evssavesalvage' in cmd
reload_only='-evsreloadsalvage' in cmd
folder=lab.parents[1]/'Screens/WaterStudy'/('Saved' if install else 'Reopened' if reload_only else 'Salvage' if salvage else 'Wind' if '-evswind' in cmd else 'Optics')
folder.mkdir(parents=True,exist_ok=False)
def log(*args):
    with (folder/'report.txt').open('a',encoding='utf8') as file:print(*args,file=file)
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
world=editor.get_editor_world()
api=u.get_editor_subsystem(u.EditorActorSubsystem)
def run():
    from ground_lake import preview
    from ground_optics import build
    if world.get_name()!='L_EvsWorld_W1':raise RuntimeError(world.get_name())
    actors=api.get_all_level_actors()
    if install:
        from lake_install import apply
        if reload_only or not salvage:raise RuntimeError('保存条件')
        apply(u,actors,log,create=True)
        if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('地図保存失敗')
        log('湖面と車輪を保存')
    elif reload_only:
        from lake_install import verify
        verify(u,actors,log)
    else:preview(u,actors,log,verify=True)
    lake,=[a for a in actors if a.get_actor_label()=='EVS_LakeSurface_LAKES']
    c,=lake.get_components_by_class(u.DynamicMeshComponent)
    old=c.get_material(1)
    materials={'Base':old}
    for key,params in [] if install or reload_only else [('Clear',((.0006,.00125,.0014),(.015,.006,.004),.16,.069)),
                       ('Silt',((.0024,.0039,.0029),(.019,.012,.014),.21,.117))]:
        if '-evswind' in cmd:
            params=((.0011,.0017,.0012),(.014,.008,.009),.23,.085) if key=='Clear' else ((.0027,.0038,.0022),(.018,.012,.017),.27,.14)
        materials[key]=build(u,'M_EvsLake'+key,*params,log)
    views=json.loads((lab.parents[1]/'Screens/GroundLab/Before/views.json').read_text(encoding='utf8'))
    poses={'Wheel':[[-73600,-315700,1926.5],[-73305,-315940,1802.5]],'Slide':views['Slide'],
           'Low':[[-73450,-315840,1829],[-73270,-315970,1807]],
           'Shore':[[-72500,-316500,2000],[-73700,-315650,1800]]}
    (folder/'poses.json').write_text(json.dumps(poses),encoding='utf8')
    log('地図',hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest())
    rig=api.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    cap=rig.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1440,810,u.TextureRenderTargetFormat.RTF_RGBA8)
    for k,v in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,
                    always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=65.).items():
        cap.set_editor_property(k,v)
    todo=[(name,view) for name in materials for view in poses]
    if install or reload_only:
        todo=[('Base',v) for v in poses]
    elif '-evswind' in cmd:
        materials['WheelDetail']=materials['Clear']
        todo.extend([('WheelDetail','Wheel'),('WheelDetail','Low')])
    if salvage and not install and not reload_only:
        materials['Worn']=materials['Clear']
        materials['Broken']=materials['Clear']
        todo=[(k,v) for k in ('Clear','Worn','Broken') for v in ('Wheel','Low','Shore')]
    frame=0
    prev=-1
    def tick(dt):
        nonlocal frame,prev
        try:
            current=u.SystemLibrary.get_frame_count()
            if prev==current:return
            prev=current
            mode,view=todo[0]
            if frame==0:
                if view=='Wheel' and mode=='Worn':
                    from ground_wheel import fit
                    fit(u,actors,log,worn=True)
                if view=='Wheel' and mode=='Broken':
                    from wheel_salvage import replace
                    replace(u,actors,log)
                if mode=='WheelDetail' and view=='Wheel':
                    from ground_wheel import fit
                    fit(u,actors,log)
                c.set_material(1,materials[mode])
                eye,target=[u.Vector(*p) for p in poses[view]]
                rot=u.MathLibrary.find_look_at_rotation(eye,target)
                editor.set_level_viewport_camera_info(eye,rot)
                rig.set_actor_location_and_rotation(eye,rot,False,False)
            frame+=1
            if frame%15==0:cap.capture_scene()
            if frame<151:return
            if c.get_material(1)!=materials[mode]:raise RuntimeError(mode)
            u.RenderingLibrary.export_render_target(world,rt,str(folder),mode+view+'.png')
            log(mode,view,materials[mode].get_name())
            todo.pop(0)
            frame=0
            if todo:return
            log('撮影終了')
        except Exception:log(traceback.format_exc())
        u.unregister_slate_post_tick_callback(handle)
        c.set_material(1,old)
        api.destroy_actor(rig)
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
    handle=u.register_slate_post_tick_callback(tick)
try:run()
except Exception:
    log(traceback.format_exc())
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
