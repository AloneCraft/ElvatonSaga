# 店の仮の露店（グレイボックス）を作る（DEC-181）。原作の店の一覧を、ワールドの中の対面の露店で開く。
# UE5 の形づくりの仕組み（GeometryScripting。エディターの中だけで有効）で、箱を組み合わせて 1 つの形にする。
# 画面なしで実行する：UnrealEditor-Cmd.exe ElvatonSaga.uproject -run=pythonscript -script="Tools/make_stall.py" -unattended -nullrhi
# 形：原点は地面の中央。+X が客の側（店の前）。台・台の天板・奥の棚・柱 4 本・傾いた屋根・看板。単位は cm。
# 既にあれば作り直さない（あとで本物の模型に置き換える。利用者が手で直したものを上書きしない）。
import unreal

PATH = "/Game/Evs/Meshes/SM_EvsStall"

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


def main():
    if unreal.EditorAssetLibrary.does_asset_exist(PATH):
        unreal.log("EVSSTALL exists " + PATH)
        return
    mesh = unreal.DynamicMesh()
    options = unreal.GeometryScriptPrimitiveOptions()
    for name, x, y, z, dx, dy, dz, pitch in PARTS:
        transform = unreal.Transform(unreal.Vector(x, y, z), unreal.Rotator(0.0, pitch, 0.0), unreal.Vector(1.0, 1.0, 1.0))
        unreal.GeometryScript_Primitives.append_box(mesh, options, transform, dx, dy, dz, 0, 0, 0, unreal.GeometryScriptPrimitiveOriginMode.BASE)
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
    unreal.log("EVSSTALL made " + PATH)


main()
