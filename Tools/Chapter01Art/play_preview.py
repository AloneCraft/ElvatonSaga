"""確認用のゲーム起動で「はじめから」の後に一行を川辺へ移す。"""

from pathlib import Path
from time import monotonic

import unreal as u


SPOTS = {
    "forest": (-91440, -299040),
    "bank": (-91700, -299370),
    "riverbed": (-92030, -299690),
}


def register() -> None:
    expected_world = "/Game/Evs/Maps/L_EvsWorld_W1.L_EvsWorld_W1"
    args = u.SystemLibrary.get_command_line().lower().split()
    prefix = "-evschapter01preview="
    spot = next((arg[len(prefix):] for arg in args if arg.startswith(prefix)), "")
    project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())).resolve()
    preview_folder = project / "Work/Scratch/Chapter01ArtPreview"
    if spot not in SPOTS or "-game" not in args or not saved.is_relative_to(preview_folder):
        raise RuntimeError("確認用バッチから起動してください")

    x, y = SPOTS[spot]
    deadline = monotonic() + 600

    def move_after_title(_delta_seconds):
        try:
            if monotonic() >= deadline:
                raise RuntimeError("確認地点への移動が時間内に始まりませんでした")
            for world in u.ObjectIterator(u.World):
                if world.get_path_name() != expected_world or u.GameplayStatics.is_game_paused(world):
                    continue
                pawn = u.GameplayStatics.get_player_pawn(world, 0)
                controller = u.GameplayStatics.get_player_controller(world, 0)
                if not pawn or not controller or pawn.get_class().get_name() != "EvsPlayerCharacter":
                    continue
                hit = u.SystemLibrary.line_trace_single(
                    world,
                    u.Vector(x, y, 9000),
                    u.Vector(x, y, -5000),
                    u.TraceTypeQuery.ECC_VISIBILITY,
                    True,
                    [pawn],
                    u.DrawDebugTrace.NONE,
                    True,
                )
                if not hit:
                    raise RuntimeError(f"地面を確認できません {spot}")
                result = hit.to_tuple()
                if not isinstance(result[9], u.LandscapeProxy):
                    raise RuntimeError(f"地形の上が塞がっています {spot}")
                mode = u.GameplayStatics.get_game_mode(world)
                if not mode or not mode.move_party_for_chapter_preview(result[4]):
                    raise RuntimeError(f"一行を移動できません {spot}")
                rotation = controller.get_control_rotation()
                controller.set_control_rotation(u.Rotator(pitch=rotation.pitch, yaw=-42, roll=0))
                u.log(f"第1章の美術確認地点 {spot} に一行を移動しました")
                break
            else:
                return
        except Exception as error:
            u.log_error(str(error))
        u.unregister_slate_post_tick_callback(callback)

    callback = u.register_slate_post_tick_callback(move_after_title)


register()
