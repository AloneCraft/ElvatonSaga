"""葉の色のアルファと切り抜き輪郭を検証する。検証コピーのみ。"""
def mask(u,log):
    ed=u.MaterialEditingLibrary
    p='/Game/Evs/Art/Quixel/Plants/'
    for key,name in [('BeechFern_01_BC','BeechFern_Ground'),('Elderberry_01_BC','Elderberry_01'),('KikuyuGrass_01_BC','KikuyuGrass_01'),('CloverVarieties_01_BC','Clover'),('EuropeanHornbeam_TwoSided_Summer_Albedo','EuropeanHornbeam_TwoSided_Summer')]:
        tex=u.load_asset(p+'T_'+key)
        mat=u.load_asset(p+'M_'+name if name!='Clover' else '/Game/Evs/Art/Ground/M_EvsClover')
        if not tex or not mat:raise RuntimeError(name)
        tags=u.EditorAssetLibrary.get_tag_values(tex.get_path_name())
        log(name,mat.get_class().get_name(),[(str(k),str(v)) for k,v in tags.items() if str(k) in ('HasAlphaChannel','Format','Dimensions','CompressionSettings')])
        if not isinstance(mat,u.Material):continue
        log('元の設定',mat.get_editor_property('blend_mode'),str(ed.get_material_property_input_node(mat,u.MaterialProperty.MP_OPACITY_MASK)))
        n=ed.create_material_expression(mat,u.MaterialExpressionTextureSample,-950,-780)
        n.set_editor_property('texture',tex)
        n.set_editor_property('sampler_type',getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+('VIRTUAL_' if tex.get_editor_property('virtual_texture_streaming') else '')+'COLOR'))
        if not ed.connect_material_property(n,'A',u.MaterialProperty.MP_OPACITY_MASK):raise RuntimeError(name)
        mat.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
        ed.recompile_material(mat)

def detail(u,log,ratio=.18,trees=False):
    """SM5で使う簡略形状をシダと樹木で比較する。"""
    api=u.get_editor_subsystem(u.StaticMeshEditorSubsystem)
    keys=('EuropeanHornbeam_Forest_04','EuropeanHornbeam_Forest_06') if trees else ('BeechFern_04','BeechFern_15')
    for key in keys:
        mesh=u.load_asset('/Game/Evs/Art/Quixel/Plants/SM_'+key)
        s=api.get_nanite_settings(mesh)
        if not s.enabled:raise RuntimeError('前提の異なる形状 '+key)
        before=api.get_number_verts(mesh,0)
        s.fallback_target=u.NaniteFallbackTarget.PERCENT_TRIANGLES
        s.fallback_percent_triangles=ratio
        api.set_nanite_settings(mesh,s,True)
        log('頂点数',key,before,api.get_number_verts(mesh,0))

def shade(u,log):
    mat=u.load_asset('/Game/Evs/Art/Quixel/Plants/M_BeechFern_Ground')
    ed=u.MaterialEditingLibrary
    prop=u.MaterialProperty
    src=ed.get_material_property_input_node(mat,prop.MP_BASE_COLOR)
    if not isinstance(src,u.MaterialExpressionTextureSample):raise RuntimeError('元の色の入力が変更されています')
    tint=ed.create_material_expression(mat,u.MaterialExpressionConstant3Vector,-865,-285)
    tint.set_editor_property('constant',u.LinearColor(.37,.56,.42,1.))
    mix=ed.create_material_expression(mat,u.MaterialExpressionMultiply,-420,-215)
    if not ed.connect_material_expressions(src,'RGB',mix,'A') or not ed.connect_material_expressions(tint,'',mix,'B'):raise RuntimeError('色補正')
    if not ed.connect_material_property(mix,'',prop.MP_BASE_COLOR):raise RuntimeError('葉の表')
    trans=ed.get_material_property_input_node(mat,prop.MP_SUBSURFACE_COLOR)
    if not ed.connect_material_expressions(mix,'',trans,'A'):raise RuntimeError('葉の裏')
    ed.recompile_material(mat)
    log('シダの色調整',mat.get_name())


def temper_fern(u, log):
    """林縁の日なたで白く見えるシダの色と透過光を抑える。"""
    lib = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    mat = u.load_asset('/Game/Evs/Art/Quixel/Plants/M_BeechFern_Ground')
    tag = 'EvsFernShade1217'
    if lib.get_metadata_tag(mat, tag):
        return

    changes = (
        (u.MaterialProperty.MP_BASE_COLOR, u.LinearColor(.76, .88, .73, 1.)),
        (u.MaterialProperty.MP_SUBSURFACE_COLOR, u.LinearColor(.68, .79, .66, 1.)),
    )
    for index, (prop, color) in enumerate(changes):
        source = ed.get_material_property_input_node(mat, prop)
        if not source:
            raise RuntimeError(str(prop))
        output = ed.get_material_property_input_node_output_name(mat, prop)
        y = -2000 - index * 260
        tint = ed.create_material_expression(mat, u.MaterialExpressionConstant3Vector, -640, y)
        tint.set_editor_property('constant', color)
        product = ed.create_material_expression(mat, u.MaterialExpressionMultiply, -340, y)
        if not (ed.connect_material_expressions(source, output, product, 'A')
                and ed.connect_material_expressions(tint, '', product, 'B')
                and ed.connect_material_property(product, '', prop)):
            raise RuntimeError(str(prop))
    ed.recompile_material(mat)
    lib.set_metadata_tag(mat, tag, '1')
    if not lib.save_loaded_asset(mat, False):
        raise RuntimeError(mat.get_path_name())
    log('シダの色と透過光を調整')
