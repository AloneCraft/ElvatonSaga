"""非表示UEによる山肌の材質比較。検証コピーのみ使用。"""
from pathlib import Path
import unreal as u
import hashlib,json,sys,traceback
lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
flags=u.SystemLibrary.get_command_line().lower().split()
shared=lab==Path('G:/UE/5.8/ElvatonSaga') and '-evsinstalledaudit' in flags and Path(__file__).resolve()==lab/'Tools/Chapter01Art/ridge_trial.py'
if (not shared and lab.parts[-3:]!=('Work','Scratch','PaintLab')) or not {'-evsridgeprobe','-unattended','-renderoffscreen'}<=set(flags):raise RuntimeError('検証専用')
sys.path.insert(0,str((lab if shared else lab.parents[2])/'Tools/Chapter01Art'))
work=lab/'Work' if shared else lab.parents[1]
verify='-evsridgeread' in flags
geo='-evsridgegeo' in flags
bake='-evsridgebake' in flags
store='-evsridgestore' in flags
final='-evsridgefinal' in flags
if shared and (not verify or not final or store or geo or bake or '-evsridgediagnose' in flags):raise RuntimeError('共有地図は読込専用')
folder=work/'Screens/Ridge'/('Installed' if shared else 'Stored' if store else 'Final' if final else 'Smoothed' if bake else 'Geometric' if geo else 'Read' if verify else 'Coverage')
folder.mkdir(parents=True,exist_ok=False)
def log(*args):
    with (folder/'report.txt').open('a',encoding='utf8') as f:print(*args,file=f)
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
api=u.get_editor_subsystem(u.EditorActorSubsystem)
world=editor.get_editor_world()
def run():
    from ridge_material import prepare
    if world.get_name()!='L_EvsWorld_W1':raise RuntimeError('W1')
    if shared and hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest()!=(work/'Scratch/Install-Ridge/checked.txt').read_text(encoding='utf-8-sig').splitlines()[1]:
        raise RuntimeError('反映後の地図に変更あり')
    poses=json.loads((work/'Screens/RiverEdge/Reopened/poses.json').read_text(encoding='utf8'))
    old=json.loads((work/'Screens/GroundLab/Before/views.json').read_text(encoding='utf8'))
    poses={'Drift':poses['Drift'],'Fern':poses['Fern'],'Path':old['Path'],'Slide':old['Slide'],'Castle':old['Castle'],'Bank':poses['Bank']}
    from ridge_tiles import fill
    if verify:fill(u,api.get_all_level_actors(),log,verify=True,ridge=final)
    if store:
        from ridge_tiles import create
        create(u,world,lab,log)
    if final or store:
        from lake_install import verify as lake
        from river_edge import verify as edge
        from paint_masks import PaintState
        state=PaintState.restore(json.loads((lab/'Tools/Chapter01Art/Registration/W1PaintState.json' if shared else lab/'chapter-state.json').read_text(encoding='utf-8-sig'))['data'])
        actors=api.get_all_level_actors()
        lake(u,actors,log)
        edge(u,actors,state.geometry,state.applied,log)
    mat=u.load_asset('/Game/Evs/Art/Ground/M_EvsGround')
    tiles=[]
    for a in api.get_all_level_actors():
        if not isinstance(a,u.LandscapeProxy):continue
        for c in a.get_components_by_class(u.LandscapeComponent):
            p,d,_=u.SystemLibrary.get_component_bounds(c)
            m=c.get_editor_property('override_material') or a.get_editor_property('landscape_material')
            tiles.append((p,d,m))
    for name,(start,target) in poses.items():
        eye=u.Vector(*start)
        rot=u.MathLibrary.find_look_at_rotation(eye,u.Vector(*target))
        for x in (-.44,.05,.32,.48):
            direction=u.MathLibrary.get_forward_vector(rot)+u.MathLibrary.get_right_vector(rot)*x+u.MathLibrary.get_up_vector(rot)*.25
            hit=u.SystemLibrary.line_trace_single(world,eye,eye+direction*280000,u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
            if hit:
                point=hit.to_tuple()[4]
                log(name,x,hit.to_tuple()[9].get_actor_label(),point.to_tuple(),[m.get_name() if m else '未設定' for p,d,m in tiles if abs(point.x-p.x)<=d.x and abs(point.y-p.y)<=d.y])
    log('地図',hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest())
    (folder/'poses.json').write_text(json.dumps(poses),encoding='utf8')
    (folder/'poses.json').write_text(json.dumps(poses),encoding='utf8')
    rig=api.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    cap=rig.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1440,810,u.TextureRenderTargetFormat.RTF_RGBA8)
    for k,v in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=65.).items():cap.set_editor_property(k,v)
    todo=[(k,v) for k in (('Read',) if verify else ('Before','Filled','Rock')) for v in poses]
    if verify and '-evsridgediagnose' in flags:
        todo.extend((mode,view) for mode in ('Unshadowed','Constant','Emission') for view in ('Drift','Path'))
    if geo:todo=[(k,v) for k in ('Surface','Stone') for v in poses]
    if bake:
        from ridge_normals import bake as sample_normals
        tex=sample_normals(u,world,lab,log)
    frame=0
    prev=-1
    items=[]
    def tick(dt):
        nonlocal frame,prev
        try:
            current=u.SystemLibrary.get_frame_count()
            if prev==current:return
            prev=current
            mode,view=todo[0]
            if frame==0:
                if view=='Drift' and mode=='Unshadowed':
                    u.SystemLibrary.execute_console_command(world,'r.ShadowQuality 0')
                if view=='Drift' and mode in ('Constant','Emission'):
                    ed=u.MaterialEditingLibrary
                    def constant(prop,r,g,b):
                        n=ed.create_material_expression(mat,u.MaterialExpressionConstant3Vector,-300,-700)
                        n.set_editor_property('constant',u.LinearColor(r,g,b,1))
                        if not ed.connect_material_property(n,'',prop):raise RuntimeError(prop)
                    if mode=='Constant':
                        constant(u.MaterialProperty.MP_BASE_COLOR,.31,.2,.1)
                        constant(u.MaterialProperty.MP_NORMAL,0,0,1)
                    else:
                        mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)
                        constant(u.MaterialProperty.MP_EMISSIVE_COLOR,.04,.33,.06)
                    ed.recompile_material(mat)
                if view=='Drift' and mode=='Filled':
                    if not fill(u,api.get_all_level_actors(),log):raise RuntimeError('対象なし')
                    if '-evsridgewrite' in flags:
                        if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('保存失敗')
                        log('保存後',hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest())
                if view=='Drift' and mode=='Rock':
                    flatten,rock,_=prepare(u,mat)
                    flatten()
                    rock()
                if view=='Drift' and mode=='Surface':
                    _,stone,geom=prepare(u,mat)
                    items.append(stone)
                    geom(tex if bake else None)
                if view=='Drift' and mode=='Stone':items[0]()
                eye,target=[u.Vector(*p) for p in poses[view]]
                rot=u.MathLibrary.find_look_at_rotation(eye,target)
                editor.set_level_viewport_camera_info(eye,rot)
                rig.set_actor_location_and_rotation(eye,rot,False,False)
            frame+=1
            if frame%30==0:cap.capture_scene()
            if frame<151:return
            u.RenderingLibrary.export_render_target(world,rt,str(folder),mode+view+'.png')
            log(mode,view)
            frame=0
            todo.pop(0)
            if todo:return
            log('撮影終了')
        except Exception:log(traceback.format_exc())
        u.unregister_slate_post_tick_callback(handle)
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
    handle=u.register_slate_post_tick_callback(tick)
try:run()
except Exception:
    log(traceback.format_exc())
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
