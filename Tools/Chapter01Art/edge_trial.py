"""W1の川辺を同じ4視点から非表示撮影。編集内容は保存しない。"""
from pathlib import Path
import unreal as u
import hashlib,json,sys,traceback
lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
flags=u.SystemLibrary.get_command_line().lower().split()
save='-evsedgesave' in flags
verify='-evsedgeverify' in flags
gravel_only='-evsedgegravelonly' in flags
shared=lab==Path('G:/UE/5.8/ElvatonSaga') and verify and not save and '-evsinstalledaudit' in flags and Path(__file__).resolve()==lab/'Tools/Chapter01Art/edge_trial.py'
if (not shared and lab.parts[-3:]!=('Work','Scratch','PaintLab')) or not {'-evsedge','-unattended','-renderoffscreen'}<=set(flags):raise RuntimeError('検証専用')
tools=(lab if shared else lab.parents[2])/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
if save and verify:raise RuntimeError('保存と再読込は別の起動で行います')
if gravel_only and (not save or '-evsgradededge' not in flags):
    raise RuntimeError('砂利だけの更新には細砂利の保存を指定してください')
compare='-evscompareedge' in flags
if compare and (save or verify or not {'-evsgradededge','-dx12','-sm6'}<=set(flags)):
    raise RuntimeError('比較撮影は保存しない検証コピーでDX12・SM6と細砂利を指定してください')
work=lab/'Work' if shared else lab.parents[1]
folder=work/'Screens/RiverEdge'/('GradedAB' if compare else 'Installed' if shared else 'Saved' if save else 'Reopened' if verify else 'Mixed')
folder.mkdir(parents=True,exist_ok=False)
def log(*args):
    with (folder/'report.txt').open('a',encoding='utf8') as f:print(*args,file=f)
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
api=u.get_editor_subsystem(u.EditorActorSubsystem)
world=editor.get_editor_world()
def run():
    from river_edge import place
    from paint_masks import PaintState
    from ground_editor import GroundEditor
    from ground_apply import measure
    if world.get_name()!='L_EvsWorld_W1':raise RuntimeError('W1')
    actors=api.get_all_level_actors()
    data=json.loads((tools/'Registration/W1PaintState.json' if shared else lab/'chapter-state.json').read_text(encoding='utf-8-sig'))
    state=PaintState.restore(data['data'])
    if shared:
        digest=hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest()
        if digest!=(work/'Scratch/Install-Edge/checked.txt').read_text(encoding='utf-8-sig').splitlines()[1]:raise RuntimeError('地図変更')
    else:
        land,=[o for o in actors if isinstance(o,u.Landscape)]
        base=next(e for e in land.get_edit_layers_bp() if e.get_class().get_name()=='LandscapeEditLayer')
        ed=GroundEditor(land,lab/'Ground.dll',str(base.get_name_bp()))
        if measure(ed,data['rect'],state.applied)!=state.applied:raise RuntimeError('塗装差分')
    if save or verify:
        from river_edge import verify as check
        from lake_install import verify as lake
        lake(u,actors,log)
        if save:
            place(u,world,actors,state.geometry,state.applied,log,persist=True,gravel_only=gravel_only)
            actors=api.get_all_level_actors()
        check(u,actors,state.geometry,state.applied,log)
        if save and not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('川岸の地図保存失敗')
    if compare:
        from river_edge import verify as check
        check(u,actors,state.geometry,state.applied,log)
        original,=[a for a in actors if a.get_actor_label()=='Morning_RiverEdgeGravel']
        alternative,=place(u,world,actors,state.geometry,state.applied,log,comparison=True)
        def show(mode):
            graded=mode!='Original'
            extra=0
            for a,visible in ((original,not graded),(alternative,graded)):
                components=a.get_components_by_class(u.InstancedStaticMeshComponent)
                if not components:raise RuntimeError('砂利の配置が空です')
                for comp in components:
                    near=comp.get_editor_property('instance_end_cull_distance')==1250 and a==alternative
                    extra+=int(near)
                    enabled=visible and not (near and mode=='Seated')
                    comp.set_visibility(enabled)
                    if bool(comp.get_editor_property('visible'))!=enabled:raise RuntimeError('表示切替失敗')
            if extra!=1:raise RuntimeError('近距離の砂利グループが特定できません')
    log('地図',hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest())
    old=json.loads((work/'Screens/GroundLab/Before/views.json').read_text(encoding='utf8'))
    poses={k:old[k] for k in ('Shingle','Bank')}
    for k,pair in {'Fern':[(-916,-2991,.24),(-914,-2993,.67)],'Drift':[(-922,-2999,.24),(-917,-3001,.69)]}.items():
        poses[k]=[position(world,p) for p in pair]
    if compare:
        poses={k:poses[k] for k in ('Shingle','Drift','Bank')}
        poses['Sand']=[position(world,p) for p in ((-920.3,-2996.9,.13),(-918,-2999,.29))]
    (folder/'poses.json').write_text(json.dumps(poses),encoding='utf8')
    rig=api.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    cap=rig.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1440,810,u.TextureRenderTargetFormat.RTF_RGBA8)
    for k,v in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=65.).items():cap.set_editor_property(k,v)
    todo=[(k,v) for k in ('Before','Gravel','Grove') for v in poses]
    if save or verify:todo=[('Fixed',v) for v in poses]
    if compare:todo=[(mode,v) for v in poses for mode in ('Original','Seated','Graded')]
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
                if compare:show(mode)
                if view=='Shingle' and mode=='Gravel':
                    items.extend(place(u,world,actors,state.geometry,state.applied,log))
                    for c in items[1].get_components_by_class(u.InstancedStaticMeshComponent):c.set_visibility(False)
                if view=='Shingle' and mode=='Grove':
                    for c in items[1].get_components_by_class(u.InstancedStaticMeshComponent):c.set_visibility(True)
                eye,target=[u.Vector(*p) for p in poses[view]]
                rot=u.MathLibrary.find_look_at_rotation(eye,target)
                editor.set_level_viewport_camera_info(eye,rot)
                rig.set_actor_location_and_rotation(eye,rot,False,False)
            frame+=1
            if frame%30==0:cap.capture_scene()
            if frame<151:return
            u.RenderingLibrary.export_render_target(world,rt,str(folder),mode+view+'.png')
            if compare:
                shot=folder/(mode+view+'.png')
                with shot.open('rb') as stream:
                    if stream.read(8)!=bytes.fromhex('89504e470d0a1a0a'):raise RuntimeError('画像の書き出し失敗 '+shot.name)
            log(mode,view)
            frame=0
            todo.pop(0)
            if todo:return
            if compare:show('Original')
            log('撮影終了')
        except Exception:log(traceback.format_exc())
        u.unregister_slate_post_tick_callback(handle)
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
    handle=u.register_slate_post_tick_callback(tick)
def position(world,p):
    x,y,h=p
    hit=u.SystemLibrary.line_trace_single(world,u.Vector(x*100,y*100,90000),u.Vector(x*100,y*100,-10000),u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
    if not hit:raise RuntimeError(p)
    return [x*100,y*100,hit.to_tuple()[4].z+h*100]
try:run()
except Exception:
    log(traceback.format_exc())
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
