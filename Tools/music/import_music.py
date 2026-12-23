"""書き出した曲（WAV）を /Game/Evs/Audio/Music/ の SoundWave として取り込む。窓は開かない（Tools/import_music.bat から呼ぶ）。

同じ名前の物があれば中身を差し替える。曲は繰り返す設定にし、長さと音の数を WAV と照合する。
"""
from pathlib import Path
import wave

import unreal

DEST = "/Game/Evs/Audio/Music"
SOURCE = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / "Work/Music/out"
NAMES = ("BGM_Title_Oath", "BGM_Field_FarPlains", "BGM_Town_MorningSquare", "BGM_Battle_ClashOfSteel")

for name in NAMES:
    path = SOURCE / (name + ".wav")
    with wave.open(str(path), "rb") as source:
        seconds = source.getnframes() / source.getframerate()
        channels = source.getnchannels()
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", str(path))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    asset = unreal.load_asset(DEST + "/" + name)
    assert isinstance(asset, unreal.SoundWave), "取り込めない: " + name
    asset.set_editor_property("looping", True)
    duration = asset.get_editor_property("duration")
    assert abs(duration - seconds) < 0.01, "%s の長さが違う: %s / %s" % (name, duration, seconds)
    assert asset.get_editor_property("num_channels") == channels, name + " の左右の数が違う"
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset, False), "保存できない: " + name
    unreal.log("EvsMusicImport: OK %s %.2f 秒 %d ch" % (name, duration, channels))
unreal.log("EvsMusicImport: DONE %d" % len(NAMES))
