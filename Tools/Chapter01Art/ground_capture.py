"""専用の非表示UEで、地面からの高さを基準に同じ構図を繰り返し撮影する。"""
from pathlib import Path
import json
import hashlib
import traceback
import unreal as u

lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
cmd=u.SystemLibrary.get_command_line().lower()
installed=(lab==Path('G:/UE/5.8/ElvatonSaga') and '-evsinstalledaudit' in cmd.split() and
           '-execcmds=' in cmd and 'ground_capture.py' in cmd and Path(__file__).resolve()==lab/'Tools/Chapter01Art/ground_capture.py')
if (not installed and lab.parts[-3:]!=('Work','Scratch','PaintLab')) or not all(k in cmd for k in ('-unattended','-renderoffscreen')):
    raise RuntimeError('非表示の検証コピー専用')
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
world=editor.get_editor_world()
actors=u.get_editor_subsystem(u.EditorActorSubsystem)
out=(lab/'Work' if installed else lab.parents[1])/'Screens/GroundLab'
views={
    'Market':((-1035.6,-2830.2,2.5),(-1039.3,-2833.4,1.1)),
    'Path':((-1014,-2836,1.6),(-989,-2839,1.1)),
    'Ferry':((-994,-2832,3.6),(-988.6,-2839.4,.7)),
    'Castle':((-1019,-2855,9),(-1031.4,-2889,5)),
    'Bank':((-927,-2981,1.5),(-918,-3000,.25)),
    'Shingle':((-921,-2998,.17),(-917,-3001.5,.32)),
    'River':((-927,-2943,17),(-908,-3008,.55)),
    'Slide':((-802,-3091,21),(-760,-3137,2)),
    'Wheel':((-736,-3157,2.4),(-733.05,-3159.4,.45))
}


def position(p):
    x,y,z=p
    hit=u.SystemLibrary.line_trace_single(world,u.Vector(x*100,y*100,90000),u.Vector(x*100,y*100,-10000),
        u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
    if not hit:
        raise RuntimeError(('地表を取得できない',p))
    return u.Vector(x*100,y*100,hit.to_tuple()[4].z+z*100)


def snap():
    if world.get_name()!='L_EvsWorld_W1':
        raise RuntimeError(world.get_name())
    if installed:
        if any(k in cmd.split() for k in ('-evsreloadcinema','-evscolony','-evswood')):raise RuntimeError('撮影専用')
        receipt='Install-Wheel' if '-evsrestorewheel' in cmd.split() else 'Install-dd0bc35'
        expected=(lab/'Work/Scratch'/receipt/'checked.txt').read_text(encoding='utf-8-sig').splitlines()[1]
        if hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest()!=expected:
            raise RuntimeError('反映後に地図が変更されています')
    stage='Installed' if installed else 'Reload' if '-evsreloadcinema' in cmd else (lab/'capture.txt').read_text(encoding='utf-8-sig').strip()
    if '-evscolony' in cmd:stage='Leaf' if '-evsleaf' in cmd else 'Colony'
    if '-evswood' in cmd:stage='Wood'
    if '-evsreapply' in cmd:stage='Rebuilt'
    if '-evsriparian' in cmd:stage='Riparian'
    if stage=='Riparian' and '-evsreloadcinema' in cmd:stage='RiparianReload'
    if '-evsoutcrops' in cmd:stage='Outcrops'
    if '-evscascade' in cmd:stage='Cascade'
    if '-evspaintedbars' in cmd:stage='SandRelief'
    if '-evsrapids' in cmd:stage='Rapids'
    if '-evscoarsesand' in cmd:stage='CoarseSand'
    if '-evsinventory' in cmd:stage='Inventory'
    if '-evsgravelbands' in cmd:stage='GravelBands'
    if '-evsgradedgrit' in cmd:stage='GradedGrit'
    if '-evscrags' in cmd:stage='Crags'
    if '-evsridge' in cmd:stage='Ridge'
    if '-evsdebris' in cmd:stage='DebrisReload' if '-evsreloadcinema' in cmd else 'Debris'
    if '-evslakesave' in cmd:stage='LakeSave'
    if '-evslakeverify' in cmd:stage='LakeVerify'
    if installed:stage='InstalledWheel' if '-evsrestorewheel' in cmd.split() else 'Installed'
    if stage not in ('InstalledWheel','Installed','LakeSave','LakeVerify','Debris','DebrisReload','Ridge','Crags','GradedGrit','GravelBands','Before','After','Rebuilt','Refresh','Footprint','Reload','Colony','Leaf','Wood','Riparian','RiparianReload','Outcrops','Cascade','SandRelief','Rapids','CoarseSand','Inventory'):
        raise ValueError(stage)
    folder=out/stage
    folder.mkdir(exist_ok=False)
    ref=out/'Before/views.json'
    if installed:
        import sys
        sys.path.insert(0,str(lab/'Tools/Chapter01Art'))
        from ground_lake import preview
        def audit(*args):
            with (folder/'check.txt').open('a',encoding='utf8') as f:print(*args,file=f)
        if stage=='InstalledWheel':
            from lake_install import verify as verify_wheel
            verify_wheel(u,actors.get_all_level_actors(),audit)
        else:
            preview(u,actors.get_all_level_actors(),audit,verify=True)
        for label in ['Morning_SlideDebris','Morning_MeadowAndShingle','Morning_UpperCrags','Morning_Wheel','Morning_Ferry','Morning_Cart']:
            actor,=[o for o in actors.get_all_level_actors() if o.get_actor_label()==label]
            if actor.get_actor_enable_collision():raise RuntimeError(label)
            audit(label,actor.get_actor_location(),sum(c.get_instance_count() for c in actor.get_components_by_class(u.InstancedStaticMeshComponent)))
    if stage=='Before':
        poses={k:[list(position(p).to_tuple()) for p in pair] for k,pair in views.items()}
    else:
        poses=json.loads(ref.read_text(encoding='utf8'))
    (folder/'views.json').write_text(json.dumps(poses,indent=2),encoding='utf8')
    digest=hashlib.sha256((lab/'Content/Evs/Maps/L_EvsWorld_W1.umap').read_bytes()).hexdigest()
    cam=actors.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    c=cam.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1440,810,u.TextureRenderTargetFormat.RTF_RGBA8)
    for key,value in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,
            always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=65.).items():
        c.set_editor_property(key,value)
    todo=list(poses)
    # 追加の診断だけで上流の水面をカメラから除き、青い柱の由来を調べる。
    # 通常の比較画像と地図には手を加えない。
    upstream=[]
    if stage=='RiparianReload':
        upstream=[o for o in actors.get_all_level_actors() if o.get_actor_label()=='EVS_RiverSurface_RIV-001641']
        (folder/'upstream.txt').write_text(str([(o.get_actor_label(),str(o.get_actor_bounds(False))) for o in upstream]),encoding='utf8')
        if len(upstream)==1:
            todo.extend(['ProbeShingle','ProbeSlide'])
    if stage in ('InstalledWheel','Installed','LakeSave','LakeVerify','Debris','DebrisReload') or (stage in ('Crags','Ridge') and '-evsreloadcinema' in cmd):
        # 地面への照射は湖底に当たる。水面の車輪には登録済み中心からの相対座標を使う。
        registration=(lab if installed else lab.parents[2])/'Tools/Chapter01Art/Registration/W1.json'
        x,y,z=json.loads(registration.read_text(encoding='utf-8-sig'))['frames']['Wheel']['position_m']
        poses['SurfaceWheel']=[[(x-2.95)*100,(y+2.4)*100,(z+1.24)*100],[x*100,y*100,z*100]]
        (folder/'water-view.json').write_text(json.dumps(poses['SurfaceWheel']),encoding='utf8')
        todo.append('SurfaceWheel')
        if installed:stage='Installed'
    if stage not in ('Installed','LakeSave','LakeVerify'):todo.extend(['LakeSlide','LakeSurfaceWheel','LakeShingle'])
    frame=0
    previous=-1
    def tick(dt):
        nonlocal frame,previous
        try:
            current=u.SystemLibrary.get_frame_count()
            if previous==current:return
            previous=current
            key=todo[0]
            if frame==0:
                if key=='LakeSlide':
                    # 試験中の湖面は通常撮影と分離し、失敗時にも直前の9地点の記録を残す。
                    def lake_log(*args):
                        with (folder/'lake.txt').open('a',encoding='utf8') as f:print(*args,file=f)
                    try:
                        from ground_lake import preview
                        preview(u,actors.get_all_level_actors(),lake_log)
                    except Exception:
                        lake_log(traceback.format_exc())
                        todo.clear()
                        raise
                if key=='ProbeShingle':
                    c.hide_actor_components(upstream[0],False)
                eye,target=[u.Vector(*p) for p in poses[key.removeprefix('Probe').removeprefix('Lake')]]
                rot=u.MathLibrary.find_look_at_rotation(eye,target)
                editor.set_level_viewport_camera_info(eye,rot)
                cam.set_actor_location_and_rotation(eye,rot,False,False)
            frame+=1
            if frame in (30,60,90,120):
                c.capture_scene()
            if frame<121:
                return
            counts={}
            for comp in u.GameplayStatics.get_all_actors_of_class(world,u.LandscapeProxy):
                for inst in comp.get_components_by_class(u.InstancedStaticMeshComponent):
                    mesh=inst.get_editor_property('static_mesh')
                    if mesh:
                        n=mesh.get_name()
                        counts[n]=counts.get(n,0)+inst.get_instance_count()
            u.RenderingLibrary.export_render_target(world,rt,str(folder),key+'.png')
            report='diagnostics.jsonl' if key.startswith(('Probe','Lake','SurfaceWheel')) else 'observations.jsonl'
            with (folder/report).open('a',encoding='utf8') as f:
                print(json.dumps(dict(view=key,map_sha256=digest,loaded_landscape_instances=counts)),file=f)
            todo.pop(0)
            frame=0
            if todo:
                return
        except Exception:
            (folder/'error.txt').write_text(traceback.format_exc(),encoding='utf8')
        u.unregister_slate_post_tick_callback(handle)
        actors.destroy_actor(cam)
        if ('-evsreloadcinema' in cmd or '-evscolony' in cmd or '-evswood' in cmd) and not todo:
            try:
                from cinema_preview import preview
                preview(lab,world,editor,actors,folder)
                return
            except Exception:
                (folder/'cinema-error.txt').write_text(traceback.format_exc(),encoding='utf8')
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
    handle=u.register_slate_post_tick_callback(tick)


try:
    snap()
except Exception:
    u.log_error(traceback.format_exc())
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
