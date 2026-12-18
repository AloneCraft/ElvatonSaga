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
flags=set(u.SystemLibrary.get_command_line().lower().split())
grove='-evsuppergrovecinema' in flags
lake='-evslakerevealcinema' in flags
market='-evsmarketmorningcinema' in flags
if sum((grove,lake,market))>1:
    raise RuntimeError('木立、湖、市場の演出は別の起動で検証してください')
terrain_only=grove or lake or market
ignore=[]
if terrain_only:
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ignore=[actor for actor in api.get_all_level_actors() if not isinstance(actor,u.LandscapeProxy)]


def note(*items):
    with (lab/'cinema.txt').open('a',encoding='utf8') as f:
        print(*items,file=f)


def height(x,y):
    top,bottom=(9200,-5000) if terrain_only else (6200,-500)
    hit=u.SystemLibrary.line_trace_single(world,u.Vector(x*100,y*100,top),u.Vector(x*100,y*100,bottom),
                    u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
    if not hit or (terrain_only and not isinstance(hit.to_tuple()[9],u.LandscapeProxy)):
        raise RuntimeError(('地面がありません',x,y))
    return hit.to_tuple()[4 if terrain_only else 5].z/100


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
    config_name='lake_reveal_shots.json' if lake else 'upper_grove_shots.json' if grove else 'morning_shots.json'
    config=read(tools/config_name)
    if market:
        config['sequences']=[scene for scene in config['sequences'] if scene['trigger']=='ch01.start']
    for scene in config['sequences']:
        path='/Game/Evs/Art/Ground/Sequences/'+scene['asset']
        if not u.EditorAssetLibrary.does_asset_exist(path):
            selected=dict(config,sequences=[scene])
            [(path,duration)]=produce(tools,height,config=selected,frames=selected.get('frames'))
            note('作成',path,duration)
        check(scene)
except Exception:
    note(traceback.format_exc())
finally:
    u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
