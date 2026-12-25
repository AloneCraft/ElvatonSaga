"""布の確かめ：ゲームの世界に 1 体だけ置き、5 つの動きを背中・横・正面から撮る。
ゲームを -ExecCmds="py <このファイル>" で起動して使う。環境変数 EVS_SHOT_DIR（出力先）、EVS_SHOT_MODEL（モデルの名前。既定 Agura）、EVS_SHOT_SCALE（大きさ。既定 3）。"""
import math
import os
import unreal as u

DIR = os.environ['EVS_SHOT_DIR']
NAME = os.environ.get('EVS_SHOT_MODEL', 'Agura')
WAIT = float(os.environ.get('EVS_SHOT_WAIT', '12'))
SCALE = float(os.environ.get('EVS_SHOT_SCALE', '3'))
ROOT = f'/Game/Characters/Creatures/{NAME}'
# 動き、くり返すか、前へ進む速さ（cm/秒）、見る時間（秒）、撮る時刻、カメラの向き（度。0 が正面）
PLAN = [('Idle', True, 0, 4.0, (0.2, 3.5), 180), ('Idle', True, 0, 2.0, (1.5,), 0), ('Walk', True, 380, 4.0, (1.5, 2.3, 3.6), 130),
        ('Attack', False, 0, 1.6, (0.3, 0.55, 0.9), 140), ('Attack', False, 0, 1.2, (0.55,), 20), ('Hurt', False, 0, 1.2, (0.15, 0.4, 1.0), 140), ('Death', False, 0, 4.5, (0.5, 1.0, 1.4, 4.0), 120)]
S = dict(wait=0.0, step=-1, t=0.0, shot=0, actor=None, cam=None, base=None)


def find_world():
    for w in u.ObjectIterator(u.World):
        if u.GameplayStatics.get_player_pawn(w, 0):
            return w
    return None


def spawn(w, cls, loc):
    """Python からは物を直接出せないので、開発用の命令で出し、増えた 1 つを受け取る。"""
    pc = u.GameplayStatics.get_player_controller(w, 0)
    old = set(u.GameplayStatics.get_all_actors_of_class(w, cls))
    u.SystemLibrary.execute_console_command(w, 'EnableCheats', pc)
    u.SystemLibrary.execute_console_command(w, f'summon /Script/Engine.{cls.__name__}', pc)
    a = [x for x in u.GameplayStatics.get_all_actors_of_class(w, cls) if x not in old][0]
    a.set_actor_location_and_rotation(loc, u.Rotator(0, 0, 0), False, True)  # 出した直後は主人公の視線の向きに傾いている
    return a


def ahead(yaw):
    return u.Vector(math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0)


def place(p, yaw):
    """カメラを、モデルの正面から yaw 度まわった所へ置く。"""
    f = ahead(S['yaw'] + yaw)
    aim = p + u.Vector(0, 0, 105 * SCALE)
    eye = aim + f * (300 * SCALE) + u.Vector(0, 0, 45 * SCALE)
    S['cam'].set_actor_location_and_rotation(eye, u.MathLibrary.find_look_at_rotation(eye, aim), False, True)


def begin(w):
    u.GameplayStatics.set_game_paused(w, False)  # 題名の画面では時間が止まっている
    pawn = u.GameplayStatics.get_player_pawn(w, 0)
    at = pawn.get_actor_location() + u.Vector(-3000, -3000, 0)
    hit = u.SystemLibrary.line_trace_single(w, at + u.Vector(0, 0, 5000), at - u.Vector(0, 0, 9000), u.TraceTypeQuery.ECC_VISIBILITY, False, [], u.DrawDebugTrace.NONE, True)
    if hit:
        at = hit.to_tuple()[4]
    a = spawn(w, u.SkeletalMeshActor, at)
    c = a.skeletal_mesh_component
    c.set_mobility(u.ComponentMobility.MOVABLE)
    c.set_skeletal_mesh_asset(u.load_asset(f'{ROOT}/Meshes/SK_{NAME}'))
    a.set_actor_scale3d(u.Vector(SCALE, SCALE, SCALE))
    S.update(actor=a, base=at, yaw=float(os.environ.get('EVS_SHOT_FRONT', '90')), cam=spawn(w, u.CameraActor, at))
    u.GameplayStatics.get_player_controller(w, 0).set_view_target_with_blend(S['cam'])
    print('EVS_CLOTH_SPAWN', at)


def step(w):
    S['step'] += 1
    S['t'], S['shot'] = 0.0, 0
    if S['step'] >= len(PLAN):
        u.unregister_slate_post_tick_callback(HANDLE)
        print('EVS_CLOTH_DONE')
        if os.environ.get('EVS_SHOT_QUIT', '1') == '1':
            u.SystemLibrary.quit_game(w, None, u.QuitPreference.QUIT, True)
        return
    S['now'] = u.GameplayStatics.get_time_seconds(w)
    clip, loop, *_ = PLAN[S['step']]
    S['actor'].set_actor_location(S['base'], False, True)
    S['actor'].skeletal_mesh_component.play_animation(u.load_asset(f'{ROOT}/Animations/AS_{NAME}_{clip}'), loop)


def tick(dt):
    try:
        w = find_world() if S['wait'] < WAIT or S['actor'] is None else S['actor'].get_world()
        if not w:
            return
        S['wait'] += dt
        if S['wait'] < WAIT:  # 場面の組み立てと材質の用意を待つ
            return
        if S['actor'] is None:
            begin(w)
            step(w)
            return
        now = u.GameplayStatics.get_time_seconds(w)  # 描くのが遅いときも動きとずれないよう、ゲームの時計で測る
        S['t'] += now - S['now']
        S['now'] = now
        clip, loop, speed, sec, shots, yaw = PLAN[S['step']]
        f = ahead(S['yaw'])
        if speed:
            S['actor'].set_actor_location(S['base'] + f * (speed * S['t']), False, False)
        place(S['actor'].get_actor_location(), yaw)
        if S['shot'] < len(shots) and S['t'] >= shots[S['shot']]:
            u.SystemLibrary.execute_console_command(w, f'HighResShot 1280x720 filename="{DIR}/{S["step"]}_{clip}_{S["shot"]}.png"')
            S['shot'] += 1
        if S['t'] >= sec:
            step(w)
    except Exception as e:
        print('EVS_CLOTH_ERROR', e)
        u.unregister_slate_post_tick_callback(HANDLE)
        raise


HANDLE = u.register_slate_post_tick_callback(tick)
