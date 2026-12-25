"""怪物のモデルを UE へ取り込む。UE のエディターの中で実行する。OUT に MonsterForge の書き出し先を入れて呼ぶ。"""
import os
import unreal as u

ROOT = '/Game/Characters/Creatures'
EAL = u.EditorAssetLibrary
C, G = u.TextureCompressionSettings, u.TextureGroup


def _interchange(path, dest, skeletal):
    p = u.InterchangeGenericAssetsPipeline()
    p.set_editor_property('use_source_name_for_asset', True)
    c = p.get_editor_property('common_meshes_properties')
    for k, v in dict(recompute_normals=False, recompute_tangents=True, vertex_color_import_option=u.InterchangeVertexColorImportOption.IVCIO_REPLACE).items():
        c.set_editor_property(k, v)
    m = p.mesh_pipeline
    m.set_editor_property('import_static_meshes', not skeletal)
    m.set_editor_property('import_skeletal_meshes', skeletal)
    m.set_editor_property('create_physics_asset', False)
    m.set_editor_property('build_nanite', False)
    m.set_editor_property('collision', False)
    m.set_editor_property('combine_static_meshes_behavior', u.InterchangeCombineStaticMeshesBehavior.ALL) if hasattr(u, 'InterchangeCombineStaticMeshesBehavior') else None
    p.material_pipeline.set_editor_property('import_materials', False)
    p.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    p.animation_pipeline.set_editor_property('import_animations', skeletal)
    o = u.ImportAssetParameters()
    o.set_editor_property('is_automated', True)
    o.set_editor_property('replace_existing', True)
    o.set_editor_property('override_pipelines', [u.SoftObjectPath(p.get_path_name())])
    man = u.InterchangeManager.get_interchange_manager_scripted()
    assert man.import_asset(dest, man.create_source_data(path), o), path


def _textures(out, name, files):
    tasks = []
    for f in files:
        t = u.AssetImportTask()
        t.filename, t.destination_path, t.destination_name = f'{out}/{name}/{f}.png', f'{ROOT}/{name}/Textures', f
        t.automated, t.replace_existing, t.save = True, True, False
        tasks.append(t)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for f, (srgb, comp, group) in files.items():
        x = u.load_asset(f'{ROOT}/{name}/Textures/{f}')
        for k, v in dict(srgb=srgb, compression_settings=comp, lod_group=group).items():
            x.set_editor_property(k, v)
        EAL.save_loaded_asset(x, False)


def _animations(name):
    """取り込むと動きの名前の頭にモデルの名前が付くので、取り除いて Animations へ移す。"""
    base = f'{ROOT}/{name}'
    for a in [str(a).split('.')[0] for a in EAL.list_assets(f'{base}/Meshes', False)]:
        leaf = a.split('/')[-1]
        if leaf.startswith(f'SK_{name}AS_'):
            to = f'{base}/Animations/{leaf[len("SK_" + name):]}'
            if EAL.does_asset_exist(to):
                EAL.delete_asset(to)
            assert EAL.rename_asset(a, to), a


def _save(name):
    for a in EAL.list_assets(f'{ROOT}/{name}'):
        EAL.save_loaded_asset(u.load_asset(str(a)), False)


def _clean(name):
    """前の素材を消してから入れる。残したまま重ねて取り込むと、新しく足した動きが抜ける。"""
    if EAL.does_directory_exist(f'{ROOT}/{name}'):
        assert EAL.delete_directory(f'{ROOT}/{name}'), name


def elda(out):
    _clean('Elda')
    _interchange(f'{out}/Elda/SK_Elda.glb', f'{ROOT}/Elda/Meshes', True)
    _animations('Elda')
    _textures(out, 'Elda', {'T_Elda_BaseColor': (True, C.TC_DEFAULT, G.TEXTUREGROUP_CHARACTER), 'T_Elda_Normal': (False, C.TC_NORMALMAP, G.TEXTUREGROUP_CHARACTER_NORMAL_MAP),
                            'T_Elda_RM': (False, C.TC_MASKS, G.TEXTUREGROUP_CHARACTER_SPECULAR), 'T_Elda_Hair': (True, C.TC_DEFAULT, G.TEXTUREGROUP_CHARACTER)})
    _save('Elda')


def creature(out, name):
    """MonsterForge の Creature（材質 1 つ・画像 3 枚）を取り込む。"""
    _clean(name)
    _interchange(f'{out}/{name}/SK_{name}.glb', f'{ROOT}/{name}/Meshes', True)
    _animations(name)
    _textures(out, name, {f'T_{name}_BaseColor': (True, C.TC_DEFAULT, G.TEXTUREGROUP_CHARACTER), f'T_{name}_Normal': (False, C.TC_NORMALMAP, G.TEXTUREGROUP_CHARACTER_NORMAL_MAP),
                          f'T_{name}_RM': (False, C.TC_MASKS, G.TEXTUREGROUP_CHARACTER_SPECULAR)})
    if os.path.exists(f'{out}/{name}/T_{name}_Cape_BaseColor.png'):  # 布のマント（色の A は破れの透明）
        _textures(out, name, {f'T_{name}_Cape_BaseColor': (True, C.TC_DEFAULT, G.TEXTUREGROUP_CHARACTER), f'T_{name}_Cape_RM': (False, C.TC_MASKS, G.TEXTUREGROUP_CHARACTER_SPECULAR),
                              f'T_{name}_Cape_Normal': (False, C.TC_NORMALMAP, G.TEXTUREGROUP_CHARACTER_NORMAL_MAP)})
    _save(name)


def ido(out):
    dest = f'{ROOT}/Ido/Meshes'
    for f in ('SM_Ido_Lines', 'SM_Ido_Body', 'SM_Ido_Fire'):
        _interchange(f'{out}/Ido/{f}.glb', dest, False)
        m = u.load_asset(f'{dest}/{f}')
        m.set_editor_property('allow_cpu_access', f != 'SM_Ido_Fire')  # 粒の湧く場所を実行中に読むため
        EAL.save_loaded_asset(m, False)
    _textures(out, 'Ido', {'T_Ido_Smoke': (False, C.TC_MASKS, G.TEXTUREGROUP_EFFECTS), 'T_Ido_Puffs': (True, C.TC_DEFAULT, G.TEXTUREGROUP_EFFECTS)})
