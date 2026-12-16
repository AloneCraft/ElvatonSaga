"""登録済みの荷車・舟を基準に、焦点移動を含む朝のカメラ軌道を組む。"""
from pathlib import Path
from math import atan2,degrees,hypot
from ground_chapter import read,absolute


def evaluate(shot, frame, ground):
    previous=None
    for tick,eye,target,focus in shot['keys']:
        ex,ey=absolute(frame,eye[:2])
        tx,ty=absolute(frame,target[:2])
        ez=ground(ex,ey)+eye[2]
        tz=ground(tx,ty)+target[2]
        yaw=degrees(atan2(ty-ey,tx-ex))
        if previous is not None:
            yaw=previous+((yaw-previous+180)%360)-180
        previous=yaw
        pitch=degrees(atan2(tz-ez,hypot(tx-ex,ty-ey)))
        yield tick,(ex*100,ey*100,ez*100,0.,pitch,yaw,1.,1.,1.),focus*100


def produce(tools,ground):
    import unreal as u
    config=read(tools/'morning_shots.json')
    frames=read(tools/'Registration/W1.json')['frames']
    root=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if root.parts[-3:]!=('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower():
        raise RuntimeError('検証コピー専用です')
    actors=u.get_editor_subsystem(u.EditorActorSubsystem)
    package='/Game/Evs/Art/Ground/Sequences'
    for scene in config['sequences']:
        path=package+'/'+scene['asset']
        if u.EditorAssetLibrary.does_asset_exist(path):
            raise RuntimeError('既存の演出を保護 '+path)
        seq=u.AssetToolsHelpers.get_asset_tools().create_asset(scene['asset'],package,u.LevelSequence,u.LevelSequenceFactoryNew())
        seq.set_display_rate(u.FrameRate(config['fps'],1))
        start=0
        cuts=seq.add_track(u.MovieSceneCameraCutTrack)
        for shot in scene['shots']:
            keys=list(evaluate(shot,frames[shot['anchor']],ground))
            end=start+keys[-1][0]
            pose=keys[0][1]
            cam=actors.spawn_actor_from_class(u.CineCameraActor,u.Vector(*pose[:3]),u.Rotator(*pose[3:6]),transient=True)
            try:
                c=cam.get_cine_camera_component()
                c.set_editor_property('current_focal_length',float(shot['lens']))
                c.set_editor_property('current_aperture',float(shot['aperture']))
                f=c.get_editor_property('focus_settings')
                f.set_editor_property('focus_method',u.CameraFocusMethod.MANUAL)
                f.set_editor_property('manual_focus_distance',keys[0][2])
                c.set_editor_property('focus_settings',f)
                binding=seq.add_spawnable_from_instance(cam)
                binding.set_display_name(shot['name'])
                component=seq.add_possessable(c)
                component.set_parent(binding)
                transform=binding.add_track(u.MovieScene3DTransformTrack).add_section()
                transform.set_range(start,end)
                channels=transform.get_channels_by_type(u.MovieSceneScriptingDoubleChannel)
                if len(channels)<9:
                    raise RuntimeError('カメラの移動チャンネルが不足')
                track=component.add_track(u.MovieSceneFloatTrack)
                track.set_property_name_and_path('ManualFocusDistance','FocusSettings.ManualFocusDistance')
                foc=track.add_section()
                foc.set_range(start,end)
                focus_channel=foc.get_channels_by_type(u.MovieSceneScriptingFloatChannel)[0]
                for tick,values,focus in keys:
                    time=u.FrameNumber(start+tick)
                    for channel,val in zip(channels,values):
                        channel.add_key(time,val)
                    focus_channel.add_key(time,focus)
                cut=cuts.add_section()
                cut.set_range(start,end)
                cut.set_camera_binding_id(seq.get_binding_id(binding))
            finally:
                actors.destroy_actor(cam)
            start=end
        seq.set_playback_start(0)
        seq.set_playback_end(start)
        if not u.EditorAssetLibrary.save_loaded_asset(seq,False):
            raise RuntimeError('演出の保存失敗 '+path)
        yield path,start
