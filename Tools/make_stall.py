# 店の対面の露店を作る（DEC-181）。-EvsStallFinish を付けると既存の形に板材と天幕を割り当てる。
# UE5 の形づくりの仕組み（GeometryScripting。エディターの中だけで有効）で、箱を組み合わせて 1 つの形にする。
# 画面なしで実行する：UnrealEditor-Cmd.exe ElvatonSaga.uproject -run=pythonscript -script="Tools/make_stall.py" -unattended -nullrhi
# 形：原点は地面の中央。+X が客の側（店の前）。台・台の天板・奥の棚・柱 4 本・傾いた屋根・看板。単位は cm。
# 既存アセットへの仕上げは元の形状と単一の材質枠を持つものに限る。
from hashlib import sha256

import unreal

PATH = "/Game/Evs/Meshes/SM_EvsStall"
ART = "/Game/Evs/Art/Ground/"
AWNING = ART + "M_EvsStallCanvas"
SLOTS = ("GameOverride", "FrameWood", "CounterWood", "Awning", "SignWood")
PART_SLOTS = (1, 2, 1, 1, 1, 1, 1, 3, 4)

# (名前, 中心の X, Y, 底の Z, 幅 X, 奥行き Y, 高さ Z, 傾き（Y 軸まわりの度）)
PARTS = [
    ("台", 55, 0, 0, 70, 260, 95, 0),
    ("台の天板", 60, 0, 95, 90, 280, 8, 0),
    ("奥の棚", -95, 0, 0, 35, 240, 170, 0),
    ("柱 前右", 95, 135, 0, 12, 12, 250, 0),
    ("柱 前左", 95, -135, 0, 12, 12, 250, 0),
    ("柱 奥右", -115, 135, 0, 12, 12, 285, 0),
    ("柱 奥左", -115, -135, 0, 12, 12, 285, 0),
    ("屋根", -10, 0, 262, 250, 310, 8, 8),
    ("看板", 100, 0, 200, 6, 170, 40, 0),
]


def build_parts(finish=False):
    mesh = unreal.DynamicMesh()
    options = unreal.GeometryScriptPrimitiveOptions()
    for (_, x, y, z, dx, dy, dz, pitch), slot in zip(PARTS, PART_SLOTS, strict=True):
        start = mesh.get_triangle_count()
        transform = unreal.Transform(unreal.Vector(x, y, z), unreal.Rotator(0.0, pitch, 0.0), unreal.Vector(1.0, 1.0, 1.0))
        unreal.GeometryScript_Primitives.append_box(mesh, options, transform, dx, dy, dz, 0, 0, 0, unreal.GeometryScriptPrimitiveOriginMode.BASE)
        if finish:
            for i in range(start, mesh.get_triangle_count()):
                _, valid = unreal.GeometryScript_Materials.set_triangle_material_id(mesh, i, slot)
                if not valid:
                    raise RuntimeError(f"露店の材質番号を設定できません {i}")
    return mesh


def geometry_digest(mesh):
    triangles = []
    for i in range(mesh.get_triangle_count()):
        valid, *points = unreal.GeometryScript_MeshQueries.get_triangle_positions(mesh, i)
        if not valid:
            raise RuntimeError(f"露店の面が見つかりません {i}")
        rows = [tuple(round(value, 3) for value in p.to_tuple()) for p in points]
        triangles.append(min(tuple(rows[k:]+rows[:k]) for k in range(3)))
    return sha256(repr(sorted(triangles)).encode()).hexdigest()


def asset_geometry(asset):
    mesh = unreal.DynamicMesh()
    _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(
        asset, mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("露店の元の形状を読み込めません")
    return mesh


def awning_material():
    lib = unreal.EditorAssetLibrary
    if lib.does_asset_exist(AWNING):
        return unreal.load_asset(AWNING)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset("M_EvsStallCanvas", ART.rstrip('/'), unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError("露店の天幕の材質を作れません")
    ed = unreal.MaterialEditingLibrary

    def node(kind, x, y):
        return ed.create_material_expression(material, getattr(unreal, 'MaterialExpression' + kind), x, y)

    weave = node('TextureSample', -700, 0)
    weave.set_editor_property('texture', unreal.load_asset(ART + 'Sediment/T_EvsWicker_A'))
    uv = node('TextureCoordinate', -900, 0)
    uv.set_editor_property('u_tiling', 8.0)
    uv.set_editor_property('v_tiling', 8.0)
    color = node('Constant3Vector', -680, 250)
    color.set_editor_property('constant', unreal.LinearColor(.36, .47, .39, 1.0))
    mix = node('Multiply', -390, 0)
    surface = node('Constant', -300, 260)
    surface.set_editor_property('r', .87)
    prop = unreal.MaterialProperty
    if not (ed.connect_material_expressions(uv, '', weave, 'UVs')
            and ed.connect_material_expressions(weave, 'RGB', mix, 'A')
            and ed.connect_material_expressions(color, '', mix, 'B')
            and ed.connect_material_property(mix, '', prop.MP_BASE_COLOR)
            and ed.connect_material_property(surface, '', prop.MP_ROUGHNESS)):
        raise RuntimeError("露店の天幕の材質を接続できません")
    ed.recompile_material(material)
    if not lib.save_loaded_asset(material, False):
        raise RuntimeError("露店の天幕の材質を保存できません")
    return material


def finish_stall(asset):
    original = asset_geometry(asset)
    decorated = build_parts(finish=True)
    if geometry_digest(original) != geometry_digest(decorated):
        raise RuntimeError("露店の形状が登録時と異なるため停止しました")
    lib = unreal.EditorAssetLibrary
    if lib.get_metadata_tag(asset, 'EvsStallMaterials') == '1':
        return
    if len(asset.static_materials) != 1:
        raise RuntimeError("露店の材質枠が登録時と異なるため停止しました")
    woods = [unreal.load_asset(ART + 'M_EvsWeathered' + name) for name in ('Pitch', 'Oak', 'Cedar')]
    if not all(woods):
        raise RuntimeError("露店に使う既存の板材がありません")
    body = asset.get_editor_property('body_setup')
    if body.get_editor_property('collision_trace_flag') != unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE:
        raise RuntimeError("露店の当たりの設定が変わりました")
    options = unreal.GeometryScriptCopyMeshToAssetOptions()
    options.set_editor_property('replace_materials', True)
    options.set_editor_property('new_materials', [woods[0], woods[0], woods[1], awning_material(), woods[2]])
    options.set_editor_property('new_material_slot_names', [unreal.Name(name) for name in SLOTS])
    _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(
        decorated, asset, options, unreal.GeometryScriptMeshWriteLOD())
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("露店に材質を割り当てられません")
    if geometry_digest(asset_geometry(asset)) != geometry_digest(original):
        raise RuntimeError("露店の材質割り当て後に形状が変わりました")
    lib.set_metadata_tag(asset, 'EvsStallMaterials', '1')
    if not lib.save_loaded_asset(asset, False):
        raise RuntimeError("露店の外観を保存できません")


def main():
    finish = '-evsstallfinish' in unreal.SystemLibrary.get_command_line().lower().split()
    if unreal.EditorAssetLibrary.does_asset_exist(PATH):
        if finish:
            finish_stall(unreal.load_asset(PATH))
        else:
            unreal.log("EVSSTALL exists " + PATH)
        return
    mesh = build_parts()
    create = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    create.set_editor_property("enable_collision", True)
    result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, PATH, create)
    static_mesh = result[0] if isinstance(result, (tuple, list)) else result
    if not static_mesh:
        unreal.log_error("EVSSTALL failed " + str(result))
        return
    # 当たりは形そのもの（箱の組み合わせなので軽い）。客は台の前に立ち、台を通り抜けない。
    body = static_mesh.get_editor_property("body_setup")
    if body:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    unreal.EditorAssetLibrary.save_asset(PATH)
    if finish:
        finish_stall(static_mesh)
    unreal.log("EVSSTALL made " + PATH)


if __name__ == '__main__':
    main()
