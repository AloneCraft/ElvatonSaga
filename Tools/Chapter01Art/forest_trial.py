"""W1の林内を同じ9視点から非表示撮影。保存指定は検証コピーの林床だけに適用。"""
from pathlib import Path
import unreal as u
import hashlib,json,sys,traceback
lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
flags=u.SystemLibrary.get_command_line().lower().split()
save='-evsforestsave' in flags
verify='-evsforestverify' in flags
shared=lab==Path('G:/UE/5.8/ElvatonSaga') and verify and not save and '-evsinstalledaudit' in flags and Path(__file__).resolve()==lab/'Tools/Chapter01Art/forest_trial.py'
if (not shared and lab.parts[-3:]!=('Work','Scratch','PaintLab')) or not {'-evsforest','-unattended','-renderoffscreen'}<=set(flags):raise RuntimeError('検証専用')
tools=(lab if shared else lab.parents[2])/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
if save and verify:raise RuntimeError('保存と再読込は別の起動で行います')
outcrop='-evsoutcropgroup' in flags
bench='-evsforestcost' in flags
stones='-evsbankstones' in flags
if stones and (save or verify or shared or bench or '-evscrown' in flags):raise RuntimeError('露岩比較は検証コピー専用')
sm6=bench and '-sm6' in flags
if bench and (save or verify or shared):raise RuntimeError('比較計測は検証コピーのみ')
work=lab/'Work' if shared else lab.parents[1]
folder=work/('Screens/Outcrop' if outcrop else 'Screens/Forest')/('Installed' if shared else 'Saved' if save else 'Reopened' if verify else 'Bends' if stones else 'Nanite' if sm6 else 'Cost' if bench else 'Crown' if '-evscrown' in flags else 'Shade')
folder.mkdir(parents=True,exist_ok=False)
def log(*args):
    with (folder/'report.txt').open('a',encoding='utf8') as f:print(*args,file=f)
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
api=u.get_editor_subsystem(u.EditorActorSubsystem)
world=editor.get_editor_world()
def run():
    from forest_floor import install as place
    from paint_masks import PaintState
    from ground_editor import GroundEditor
    from ground_apply import measure
    if world.get_name()!='L_EvsWorld_W1':raise RuntimeError('W1')
    actors=api.get_all_level_actors()
    data=json.loads((tools/'Registration/W1PaintState.json' if shared else lab/'chapter-state.json').read_text(encoding='utf-8-sig'))
    state=PaintState.restore(data['data'])
    if shared:
        digest=hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest()
        if digest!=(work/('Scratch/Install-Outcrop/checked.txt' if outcrop else 'Scratch/Install-Forest/checked.txt')).read_text(encoding='utf-8-sig').splitlines()[1]:raise RuntimeError('地図変更')
    else:
        land,=[o for o in actors if isinstance(o,u.Landscape)]
        base=next(e for e in land.get_edit_layers_bp() if e.get_class().get_name()=='LandscapeEditLayer')
        ed=GroundEditor(land,lab/'Ground.dll',str(base.get_name_bp()))
        if measure(ed,data['rect'],state.applied)!=state.applied:raise RuntimeError('塗装差分')
    if save or verify:
        from forest_floor import verify as check
        from lake_install import verify as lake
        lake(u,actors,log)
        from river_edge import verify as edge
        edge(u,actors,state.geometry,state.applied,log)
        if outcrop:
            import bank_stone
            if save:
                bank_stone.preview(u,world,actors,tools/'Registration',log,False,grouped=True,persist=True)
                actors=api.get_all_level_actors()
            bank_stone.verify(u,actors,tools/'Registration',log)
        if save and not outcrop:
            for step in range(2):
                log('林床作成',step+1)
                place(u,world,actors,state.geometry,state.applied,log,persist=True)
                actors=api.get_all_level_actors()
                if step==0:check(u,actors,state.geometry,state.applied,log)
        check(u,actors,state.geometry,state.applied,log)
        if verify and not shared and not outcrop:
            from forest_floor import fingerprint
            a,=[o for o in actors if o.get_actor_label()=='Morning_ForestLitter']
            c=a.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)[0]
            original=c.get_instance_transform(0,True)
            changed=c.get_instance_transform(0,True)
            changed.translation=changed.translation+u.Vector(10,0,0)
            if not c.update_instance_transform(0,changed,True,True,True):raise RuntimeError('手修正試験の移動失敗')
            moved=fingerprint(u,a)
            try:
                place(u,world,actors,state.geometry,state.applied,log,persist=True)
            except RuntimeError as err:
                if '林床に手修正' not in str(err) or fingerprint(u,a)!=moved:raise
                log('手修正を保持',str(err))
            else:raise RuntimeError('手修正が消えました')
            if not c.update_instance_transform(0,original,True,True,True):raise RuntimeError('手修正試験の復元失敗')
            check(u,actors,state.geometry,state.applied,log)
        if save and not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('林床の地図保存失敗')
    log('地図',hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest())
    old=json.loads((work/'Screens/GroundLab/Before/views.json').read_text(encoding='utf8'))
    poses={'Bank':old['Bank']}
    for k,pair in {
        'Walk':[(-943,-3012,1.52),(-940,-3007,1.36)],
        'Roots':[(-942,-3010,.22),(-939.5,-3008.6,.53)],
        'Floor':[(-938,-3013,.21),(-936,-3016,.59)],
        'Opening':[(-914,-2979,1.4),(-919,-2987,1.1)],
        'Canopy':[(-943,-3012,.27),(-942,-3008,6.7)],
        'Trail':[(-937,-3010,1.37),(-943,-3004,1.58)],
        'Moss':[(-943,-3012,.28),(-941,-3009,.46)],
        'Ferns':[(-944,-3015,.19),(-939,-3014,.61)]}.items():
        poses[k]=[position(world,p) for p in pair]
    poses['Bank']=poses.pop('Bank')
    (folder/'poses.json').write_text(json.dumps(poses),encoding='utf8')
    rig=api.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    cap=rig.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1440,810,u.TextureRenderTargetFormat.RTF_RGBA8)
    for k,v in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=65.).items():cap.set_editor_property(k,v)
    todo=[(k,v) for k in ('Grove','Detail','Shade') for v in poses]
    if '-evscrown' in flags:todo=[('Crown',v) for v in poses]
    if stones:todo=[(k,v) for k in ('Base','Tilt','Rubble') for v in ('Walk','Opening','Trail','Bank')]
    if save or verify:todo=[('Fixed',v) for v in poses]
    if bench:
        from time import perf_counter
        from statistics import median,quantiles
        from forest_floor import verify as check
        check(u,actors,state.geometry,state.applied,log)
        floor=[o for o in actors if o.actor_has_tag('EvsForestGenerated')]
        todo=[(mode,view) for mode in ('Off','Floor','Fern','Tree','Fine','FineOff') for view in ('Walk','Trail','Bank')]
        if sm6:
            todo=[(mode,view) for mode in ('Off','Floor','Tint') for view in ('Walk','Trail','Bank','Moss','Canopy')]
            for name in ('r.Nanite','r.Nanite.ProjectEnabled','r.Nanite.AllowSceneCaptures','r.Shadow.Virtual.Enable'):
                u.SystemLibrary.execute_console_command(world,name)
        samples=[]
        last=0
        u.SystemLibrary.execute_console_command(world,'t.MaxFPS 0')
        u.SystemLibrary.execute_console_command(world,'r.VSync 0')
    frame=0
    prev=-1
    items=[]
    def tick(dt):
        nonlocal frame,prev,last
        try:
            current=u.SystemLibrary.get_frame_count()
            if prev==current:return
            prev=current
            mode,view=todo[0]
            if frame==0:
                if bench and view=='Walk':
                    from forest_leaf import detail,shade
                    for actor in floor:
                        for comp in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
                            comp.set_visibility(mode not in ('Off','FineOff'),True)
                    if mode=='Tint':shade(u,log)
                    if mode=='Fern':
                        detail(u,log)
                        shade(u,log)
                    if mode=='Tree':detail(u,log,.10,trees=True)
                    if mode=='Fine':detail(u,log,.25,trees=True)
                if view=='Walk' and mode in ('Tilt','Rubble'):
                    from bank_stone import preview
                    for obj in items:
                        if not api.destroy_actor(obj):raise RuntimeError('検証用の岩')
                    items.clear()
                    items.extend(preview(u,world,actors,tools/'Registration',log,mode=='Rubble'))
                if view=='Walk' and mode=='Crown':
                    from forest_leaf import detail,shade
                    detail(u,log)
                    shade(u,log)
                    detail(u,log,.25,trees=True)
                    u.SystemLibrary.execute_console_command(world,'foliage.ForceLOD 0')
                    items.extend(place(u,world,actors,state.geometry,state.applied,log))
                if view=='Walk' and mode=='Grove':
                    items.extend(place(u,world,actors,state.geometry,state.applied,log))
                if view=='Walk' and mode=='Detail':
                    from forest_leaf import detail
                    detail(u,log)
                if view=='Walk' and mode=='Shade':
                    from forest_leaf import shade
                    shade(u,log)
                eye,target=[u.Vector(*p) for p in poses[view]]
                rot=u.MathLibrary.find_look_at_rotation(eye,target)
                editor.set_level_viewport_camera_info(eye,rot)
                rig.set_actor_location_and_rotation(eye,rot,False,False)
            frame+=1
            if bench:
                now=perf_counter()
                if frame>80:samples.append((now-last)*1000)
                last=now
                cap.capture_scene()
                if frame<200:return
                log('所要ミリ秒',mode,view,len(samples),round(median(samples),3),round(quantiles(samples,n=100)[94],3))
                samples.clear()
            else:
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
def position(world,p):
    x,y,h=p
    hit=u.SystemLibrary.line_trace_single(world,u.Vector(x*100,y*100,90000),u.Vector(x*100,y*100,-10000),u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
    if not hit:raise RuntimeError(p)
    return [x*100,y*100,hit.to_tuple()[4].z+h*100]
try:run()
except Exception:
    log(traceback.format_exc())
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
