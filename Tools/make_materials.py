# 生成物の仮のマテリアルを作る（実装仕様 M1_レベルエディター/06「形の作り方」。DEC-163）。
# 画面なしで実行する：UnrealEditor-Cmd.exe ElvatonSaga.uproject -run=pythonscript -script="Tools/make_materials.py" -unattended -nullrhi
#   M_EvsFlat  ：透けない単色。ベクトルの項目 Color（色）。
#   M_EvsWater ：半透明の単色。ベクトルの項目 Color、数の項目 Opacity（不透明さ、初期 0.55）。当たりは作る側で切る。
# 既にあれば作り直さない（利用者が手で直したものを上書きしない）。ただし使い道の印だけは足して保存する。
#   印が無いと、配布物では大量に並べて描く部品（人物の表示）に既定のマテリアルが使われ、色が出ない（DEC-180）。
import unreal

FOLDER = "/Game/Evs/Materials"
tools = unreal.AssetToolsHelpers.get_asset_tools()
lib = unreal.MaterialEditingLibrary


def make(name, translucent):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if not mat.get_editor_property("used_with_instanced_static_meshes"):
            mat.set_editor_property("used_with_instanced_static_meshes", True)
            lib.recompile_material(mat)
            unreal.EditorAssetLibrary.save_asset(path)
            unreal.log("EVSMAT flagged " + path)
        else:
            unreal.log("EVSMAT exists " + path)
        return
    mat = tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    color = lib.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, 0)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(0.5, 0.5, 0.5, 1.0))
    lib.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = lib.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 200)
    rough.set_editor_property("r", 0.2 if translucent else 0.8)
    lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    if translucent:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        mat.set_editor_property("two_sided", True)
        opacity = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, 400)
        opacity.set_editor_property("parameter_name", "Opacity")
        opacity.set_editor_property("default_value", 0.55)
        lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(path)
    unreal.log("EVSMAT made " + path)


make("M_EvsFlat", False)
make("M_EvsWater", True)
