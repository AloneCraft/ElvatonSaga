"""選定した5形状と色・法線だけを専用の検証プロジェクトへ複製する。"""
from pathlib import Path
import unreal as u
import traceback

root=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
if root.parts[-3:]!=('Work','Scratch','GroundPrep') or '-unattended' not in u.SystemLibrary.get_command_line().lower():
    raise RuntimeError('検証用の素材準備コピー専用です')
E=u.EditorAssetLibrary
L=u.MaterialEditingLibrary
folder='/Game/Evs/Art/Quixel/Plants/'
source='/Game/Megascans/3D_Plants/'
choices={'BeechFern':(['04','15'],2048),'CloverVarieties':(['02'],1024),'DeadLeaves':(['04','10'],1024)}


def note(*args):
    with (root/'plants.txt').open('a',encoding='utf8') as f:
        print(*args,file=f)


def clone(group,name):
    obj=E.duplicate_asset(source+group+'/'+name,folder+name)
    if not obj:
        raise RuntimeError(name)
    return obj


def save(obj):
    if not E.save_loaded_asset(obj,False):
        raise RuntimeError(obj.get_name())


def connect(n,pin,prop):
    if not L.connect_material_property(n,pin,getattr(u.MaterialProperty,'MP_'+prop)):
        raise RuntimeError(prop)


def prepare():
    if E.does_directory_exist(folder) and E.list_assets(folder):
        raise RuntimeError('空の出力先が必要です')
    E.make_directory(folder)
    for group,(ids,size) in choices.items():
        mat=u.AssetToolsHelpers.get_asset_tools().create_asset('M_'+group+'_Ground',folder.rstrip('/'),u.Material,u.MaterialFactoryNew())
        mat.set_editor_property('two_sided',True)
        mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        for i,suffix in enumerate(('BC','N')):
            tex=clone(group,'T_'+group+'_01_'+suffix)
            changed=u.TextureAssetActionsBlueprintFns.resize_texture_source(tex,size)
            note(tex.get_name(),changed,tex.blueprint_get_size_x(),tex.blueprint_get_size_y())
            save(tex)
            node=L.create_material_expression(mat,u.MaterialExpressionTextureSample,-820,310*i)
            node.set_editor_property('texture',tex)
            mode=('VIRTUAL_' if tex.get_editor_property('virtual_texture_streaming') else '')+('NORMAL' if i else 'COLOR')
            node.set_editor_property('sampler_type',getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode))
            if i:
                connect(node,'RGB','NORMAL')
            else:
                connect(node,'RGB','BASE_COLOR')
                tint=L.create_material_expression(mat,u.MaterialExpressionMultiply,-360,180)
                tint.set_editor_property('const_b',.34 if group=='DeadLeaves' else .61)
                if not L.connect_material_expressions(node,'RGB',tint,'A'):
                    raise RuntimeError('透過色')
                connect(tint,'','SUBSURFACE_COLOR')
        rough=L.create_material_expression(mat,u.MaterialExpressionConstant,-360,420)
        rough.set_editor_property('r',.82 if group=='DeadLeaves' else .58)
        connect(rough,'','ROUGHNESS')
        L.recompile_material(mat)
        save(mat)
        for version in ids:
            m=clone(group,'SM_'+group+'_'+version)
            if not m.static_materials:
                raise ValueError('材質スロットがありません')
            for index in range(len(m.static_materials)):
                m.set_material(index,mat)
            save(m)
            note(m.get_name(),m.get_bounding_box())
    note('複製と保存終了',len(E.list_assets(folder)))


try:
    prepare()
except Exception:
    note(traceback.format_exc())
    raise
