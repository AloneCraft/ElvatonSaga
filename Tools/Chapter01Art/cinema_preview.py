"""検証コピーで保存済みシーケンスのカメラを評価し、時間順に撮影する。"""
import json
import traceback
from pathlib import Path
import unreal as u


def preview(lab,world,editor,actors,output):
    if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-renderoffscreen' not in u.SystemLibrary.get_command_line().lower():
        raise RuntimeError('専用の非表示コピーのみ')
    folder=output/'Cinema'
    folder.mkdir(exist_ok=False)
    config=json.loads((lab.parents[2]/'Tools/Chapter01Art/morning_shots.json').read_text(encoding='utf8'))
    queue=[]
    for scene in config['sequences']:
        start=0
        for shot in scene['shots']:
            duration=shot['keys'][-1][0]
            for offset in sorted({*range(0,duration,8),duration-1}):
                queue.append((scene['asset'],start+offset,shot['name'],offset==0))
            start+=duration
    rig=actors.spawn_actor_from_class(u.SceneCapture2D,u.Vector(),transient=True)
    cap=rig.capture_component2d
    rt=u.RenderingLibrary.create_render_target2d(world,1280,720,u.TextureRenderTargetFormat.RTF_RGBA8)
    for key,value in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,
        always_persist_rendering_state=True,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR).items():
        cap.set_editor_property(key,value)
    player=owner=current=None
    last=-1
    count=0
    record={}
    def tick(dt):
        nonlocal player,owner,current,last,count,record
        try:
            frame=u.SystemLibrary.get_frame_count()
            if last==frame:return
            last=frame
            name,index,title,cut=queue[0]
            if count==0:
                if name!=current:
                    if player:
                        player.stop()
                        actors.destroy_actor(owner)
                    seq=u.load_asset('/Game/Evs/Art/Ground/Sequences/'+name)
                    if not seq:raise RuntimeError(name)
                    player,owner=u.LevelSequencePlayer.create_level_sequence_player(world,seq,u.MovieSceneSequencePlaybackSettings())
                    current=name
                params=u.MovieSceneSequencePlaybackParams()
                params.set_editor_property('position_type',u.MovieScenePositionType.TIME)
                params.set_editor_property('time',(index+.01)/config['fps'])
                params.set_editor_property('update_method',u.UpdatePositionMethod.JUMP)
                player.set_playback_position(params)
            if count==2:
                camera=player.get_active_camera_component()
                source='cut'
                if camera is None:
                    # 非プレイ中にはカメラの切替先が無い場合がある。生成済みカメラが一意のときだけ使う。
                    cams=[a for a in actors.get_all_level_actors() if isinstance(a,u.CineCameraActor)]
                    if len(cams)!=1:raise RuntimeError(('演出カメラを特定できません',name,index,len(cams)))
                    camera=cams[0].get_cine_camera_component()
                    source='spawned'
                loc,rot=camera.get_world_location(),camera.get_world_rotation()
                lens=camera.get_editor_property('current_focal_length')
                aperture=camera.get_editor_property('current_aperture')
                focus=camera.get_editor_property('focus_settings').get_editor_property('manual_focus_distance')
                fov=camera.get_horizontal_field_of_view()
                editor.set_level_viewport_camera_info(loc,rot)
                rig.set_actor_location_and_rotation(loc,rot,False,False)
                cap.set_editor_property('fov_angle',fov)
                pp=cap.get_editor_property('post_process_settings')
                for key,val in [('depth_of_field_focal_distance',focus),('depth_of_field_fstop',aperture)]:
                    pp.set_editor_property('override_'+key,True)
                    pp.set_editor_property(key,val)
                cap.set_editor_property('post_process_settings',pp)
                cap.set_editor_property('post_process_blend_weight',1.)
                record=dict(sequence=name,frame=index,title=title,source=source,eye=list(loc.to_tuple()),
                            rotation=list(rot.to_tuple()),focus_cm=focus,lens=lens,aperture=aperture,fov=fov)
            count+=1
            total=70 if cut else 14
            if total-5<=count<total:cap.capture_scene()
            if count<total:return
            u.RenderingLibrary.export_render_target(world,rt,str(folder),name+'_%03d.png'%index)
            with (folder/'frames.jsonl').open('a',encoding='utf8') as f:
                print(json.dumps(record,ensure_ascii=False),file=f)
            queue.pop(0)
            count=0
            if queue:return
            player.stop()
            (folder/'complete.txt').write_text('全カットの抽出終了',encoding='utf8')
        except Exception:
            (folder/'error.txt').write_text(traceback.format_exc(),encoding='utf8')
        u.unregister_slate_post_tick_callback(handle)
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
    handle=u.register_slate_post_tick_callback(tick)
