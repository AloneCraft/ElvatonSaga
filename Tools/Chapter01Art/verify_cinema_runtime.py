"""第1章を非表示で起動し、シーケンス終了時のカメラと入力の復帰を調べる。"""
from hashlib import file_digest
import json
from pathlib import Path
from time import monotonic
import traceback

import unreal as u

root = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
flags = set(u.SystemLibrary.get_command_line().lower().split())
saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())).resolve()
if not {"-game", "-nullrhi", "-renderoffscreen", "-unattended", "-evsverifycinema"} <= flags:
    raise RuntimeError("非表示・描画なしの演出確認でのみ実行してください")
if not saved.is_relative_to(root/"Work/Scratch"):
    raise RuntimeError("確認専用の保存先を Work/Scratch に指定してください")
out = saved/"CinemaVerification"
out.mkdir(parents=True, exist_ok=False)
config = json.loads((root/"Tools/Chapter01Art/morning_shots.json").read_text(encoding="utf8"))
cases = [(scene, False) for scene in config["sequences"]] + [(config["sequences"][0], True)]
base = "/Game/Evs/Art/Ground/Sequences/"
V = u.Vector
with (root/"Content/Evs/Maps/L_EvsWorld_W1.umap").open("rb") as stream:
    state = {"map_sha256": file_digest(stream,"sha256").hexdigest(), "runs": []}
stage = "title"
player = owner = None
world = None
deadline = monotonic()+580

def input_action(controller, name, x, y):
    action, = [a for a in u.ObjectIterator(u.InputAction)
               if a.get_outer() == controller and a.get_name() == name]
    local, = [s for s in u.ObjectIterator(u.EnhancedInputLocalPlayerSubsystem)
              if s.get_outer().get_class().get_name() == "LocalPlayer"]
    local.inject_input_vector_for_action(action, V(x,y,0), [], [])

def finish(error=None):
    if error is not None:
        state["error"] = error
    state["result"] = "failed" if error else "passed"
    (out/"result.json").write_text(json.dumps(state,ensure_ascii=False,indent=2),encoding="utf8")
    u.unregister_slate_post_tick_callback(callback)
    if world:
        u.SystemLibrary.execute_console_command(world,"QUIT")

def tick(_):
    global world, stage, player, owner, run, initial, scene, stop
    try:
        if monotonic() > deadline:
            raise RuntimeError(f"検証時間を超えました {stage}")
        world = next((w for w in u.ObjectIterator(u.World)
                  if w.get_name()=="L_EvsWorld_W1" and u.GameplayStatics.get_player_pawn(w,0)), None)
        if not world:
            return
        controller = u.GameplayStatics.get_player_controller(world,0)
        pawn = u.GameplayStatics.get_player_pawn(world,0)
        if stage == "title":
            if u.GameplayStatics.is_game_paused(world):
                if not state.get("confirmed"):
                    input_action(controller, "IA_Confirm", 1, 0)
                    state["confirmed"] = True
                return
            stage = "start"
            return
        if stage == "start":
            assert controller.get_view_target()==pawn
            index = len(state["runs"])
            scene, stop = cases[index]
            sequence = u.load_asset(base+scene["asset"])
            settings = u.MovieSceneSequencePlaybackSettings()
            settings.set_editor_property("disable_movement_input",True)
            settings.set_editor_property("disable_look_at_input",True)
            settings.set_editor_property("hide_hud",True)
            settings.set_editor_property("finish_completion_state_override",u.MovieSceneCompletionModeOverride.FORCE_RESTORE_STATE)
            player, owner = u.LevelSequencePlayer.create_level_sequence_player(world,sequence,settings)
            assert player and owner
            run = dict(asset=scene["asset"], stop_requested=stop, cameras=[], ticks=0)
            player.play()
            stage = "play"
            return
        if stage == "play":
            run["ticks"] += 1
            if player.is_playing():
                camera = player.get_active_camera_component()
                if camera and controller.get_view_target()==camera.get_owner():
                    assert controller.is_move_input_ignored()
                    name = camera.get_owner().get_name()
                    if not run["cameras"] or run["cameras"][-1]["name"] != name:
                        run["cameras"].append(dict(name=name,tick=run["ticks"],
                            eye=camera.get_world_location().to_tuple(),
                            rotation=camera.get_world_rotation().to_tuple()))
                if stop and run["cameras"] and run["ticks"] >= 9:
                    player.stop()
                return
            assert len(run["cameras"])==(1 if stop else len(scene["shots"])), run
            assert controller.get_view_target()==pawn
            assert not controller.is_move_input_ignored() and not controller.is_look_input_ignored()
            run["camera_restored"]=True
            owner.destroy_actor()
            state["runs"].append(run)
            if len(state["runs"])!=len(cases):
                stage = "start"
                return
            stage = "input"
            initial = pawn.get_actor_location()
        if stage == "input":
            distance = (pawn.get_actor_location()-initial).length()
            if distance > 25:
                state["post_cinema_move_cm"] = distance
                finish()
                return
            state["input_ticks"]=state.get("input_ticks",0)+1
            if state["input_ticks"]>12:
                raise RuntimeError(f"復帰後に移動できませんでした {distance:.2f}cm")
            input_action(controller,"IA_Move",0,1)
    except Exception:
        state["active_run"]=globals().get("run")
        finish(traceback.format_exc())

callback = u.register_slate_post_tick_callback(tick)
