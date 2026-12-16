"""専用コピーでシーケンスを作り、再読込時に各カットのカメラを確認する。"""
import sys
import traceback
from pathlib import Path
import unreal as u

lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower():
    raise RuntimeError('専用の非表示検証プロセスで実行してください')
tools=lab.parents[2]/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()


def note(*items):
    with (lab/'cinema.txt').open('a',encoding='utf8') as f:
        print(*items,file=f)


def height(x,y):
    hit=u.SystemLibrary.line_trace_single(world,u.Vector(x*100,y*100,6200),u.Vector(x*100,y*100,-500),
                    u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
    if not hit:
        raise RuntimeError(('地面がありません',x,y))
    return hit.to_tuple()[5].z/100


def check(scene):
    path='/Game/Evs/Art/Ground/Sequences/'+scene['asset']
    seq=u.load_asset(path)
    tracks=[t for t in seq.get_tracks() if isinstance(t,u.MovieSceneCameraCutTrack)]
    if len(tracks)!=1 or len(tracks[0].get_sections())!=len(scene['shots']):
        raise RuntimeError('カメラカットが不足 '+path)
    start=0
    for section,shot in zip(tracks[0].get_sections(),scene['shots']):
        end=start+shot['keys'][-1][0]
        note(shot['name'],section.get_start_frame(),section.get_end_frame())
        if section.get_start_frame()!=start or section.get_end_frame()!=end:
            raise RuntimeError('映像の空白または重複')
        start=end
    if start!=seq.get_playback_end():
        raise RuntimeError('終了時間不一致')
    note('カットと尺を照合',path,start)


try:
    from morning_camera import produce
    from ground_chapter import read
    assert world.get_name()=='L_EvsWorld_W1'
    config=read(tools/'morning_shots.json')
    if not any(u.EditorAssetLibrary.does_asset_exist('/Game/Evs/Art/Ground/Sequences/'+s['asset']) for s in config['sequences']):
        for path,duration in produce(tools,height):
            note('作成',path,duration)
    for scene in config['sequences']:
        check(scene)
except Exception:
    note(traceback.format_exc())
finally:
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
