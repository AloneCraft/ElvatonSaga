# 試験用の専用レベル L_EvsTest を作る。本番の地図 L_EvsWorld_W1 を「常に読み込む下の地図」として載せるだけで、
# 本番の地図は書き換えない。ここに試験用のものを足していく。
import unreal

TEST = "/Game/Evs/Maps/L_EvsTest"
WORLD = "/Game/Evs/Maps/L_EvsWorld_W1"

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(TEST):
    unreal.log("既にあります: " + TEST)
else:
    les.new_level(TEST)
    world = unreal.EditorLevelLibrary.get_editor_world()
    streaming = unreal.EditorLevelUtils.add_level_to_world(world, WORLD, unreal.LevelStreamingAlwaysLoaded)
    unreal.log("下の地図を載せた: %s" % streaming)
    unreal.EditorLoadingAndSavingUtils.save_map(world, TEST)
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
unreal.log("完了")
