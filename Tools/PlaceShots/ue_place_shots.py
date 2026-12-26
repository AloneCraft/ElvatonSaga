"""世界の決めた場所を、空の上のカメラから撮る。ゲームを画面なしで起動し、-ExecCmds="py <このファイル>" で使う（README.md）。
環境変数 EVS_SHOT_DIR（出力先）、EVS_SHOT_PLACES（場所の表の JSON）、EVS_SHOT_WAIT（撮り始めるまで待つ秒。既定 25）。
場所 1 つ：{"name": 画像の名前, "x": 北 m, "y": 東 m, "dist": 離れる m, "up": 見下ろす度, "from": どちらの側から見るか（北 0・東 90・南 180・西 270）}"""
import json
import math
import os
import unreal as u

DIR = os.environ['EVS_SHOT_DIR']
PLACES = json.load(open(os.environ['EVS_SHOT_PLACES'], encoding='utf-8'))
WAIT = float(os.environ.get('EVS_SHOT_WAIT', '25'))
SETTLE = 6.0  # カメラを動かしてから、材質と影がそろうまで
S = dict(t=0.0, i=-1, shot=False, cam=None, world=None)


def find_world():
    for w in u.ObjectIterator(u.World):
        if u.GameplayStatics.get_player_pawn(w, 0):
            return w
    return None


def spawn_camera(w):
    """Python からは物を直接出せないので、開発用の命令で出す。"""
    pc = u.GameplayStatics.get_player_controller(w, 0)
    old = set(u.GameplayStatics.get_all_actors_of_class(w, u.CameraActor))
    u.SystemLibrary.execute_console_command(w, 'EnableCheats', pc)
    u.SystemLibrary.execute_console_command(w, 'summon /Script/Engine.CameraActor', pc)
    cam = [a for a in u.GameplayStatics.get_all_actors_of_class(w, u.CameraActor) if a not in old][0]
    cam.camera_component.set_editor_property('constrain_aspect_ratio', False)
    pc.set_view_target_with_blend(cam)
    return cam


def ground(w, x, y):
    hit = u.SystemLibrary.line_trace_single(w, u.Vector(x, y, 200000), u.Vector(x, y, -50000), u.TraceTypeQuery.ECC_VISIBILITY, False, [], u.DrawDebugTrace.NONE, True)
    return hit.to_tuple()[4].z if hit else 0.0


def aim(w, p):
    x, y = p['x'] * 100, p['y'] * 100
    to = u.Vector(x, y, ground(w, x, y) + p.get('z', 5) * 100)
    a, e, d = math.radians(p.get('from', 180)), math.radians(p.get('up', 30)), p.get('dist', 200) * 100
    eye = to + u.Vector(math.cos(e) * math.cos(a) * d, math.cos(e) * math.sin(a) * d, math.sin(e) * d)
    eye.z = max(eye.z, ground(w, eye.x, eye.y) + 300)  # 手前の山に埋まらない
    S['cam'].set_actor_location_and_rotation(eye, u.MathLibrary.find_look_at_rotation(eye, to), False, True)
    print('EVS_PLACE', p['name'], to, eye)


def tick(dt):
    try:
        S['t'] += dt
        if S['i'] < 0:
            S['world'] = find_world()
            if not S['world'] or S['t'] < WAIT:
                return
            S['cam'] = spawn_camera(S['world'])
        elif S['t'] >= SETTLE and not S['shot']:
            u.SystemLibrary.execute_console_command(S['world'], f'HighResShot 1600x900 filename="{DIR}/{PLACES[S["i"]]["name"]}.png"')
            S['shot'] = True
            return
        elif S['t'] < SETTLE + 1.5:
            return
        S.update(i=S['i'] + 1, t=0.0, shot=False)
        if S['i'] >= len(PLACES):
            u.unregister_slate_post_tick_callback(HANDLE)
            print('EVS_PLACE_DONE')
            u.SystemLibrary.quit_game(S['world'], None, u.QuitPreference.QUIT, True)
            return
        aim(S['world'], PLACES[S['i']])
    except Exception as e:
        print('EVS_PLACE_ERROR', e)
        u.unregister_slate_post_tick_callback(HANDLE)
        raise


HANDLE = u.register_slate_post_tick_callback(tick)
