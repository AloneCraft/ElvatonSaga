"""上流の木立だけで葉の強い反射と透過を抑える。"""

FOLDER = '/Game/Evs/Art/Ground/Grove'
MESH_NAMES = ('SM_BeechFern_04','SM_BeechFern_15','SM_CloverVarieties_02')
STYLE = {
    'M_BeechFern_Ground': ('BeechFern_01',(.65,.78,.62),(.30,.48,.29)),
    'M_EvsClover': ('CloverVarieties_01',(.29,.44,.26),(.07,.11,.06)),
}


def available(u):
    assets = [u.EditorAssetLibrary.does_asset_exist(f'{FOLDER}/{name}_UpperGrove') for name in STYLE]
    if any(assets) and not all(assets):
        raise RuntimeError('木立の葉材質が揃っていません')
    return all(assets)


def tint_material(u, original):
    ed = u.MaterialEditingLibrary
    lib = u.EditorAssetLibrary
    prop = u.MaterialProperty
    name = original.get_base_material().get_name()
    path = f'{FOLDER}/{name}_UpperGrove'
    existing = u.load_asset(path) if lib.does_asset_exist(path) else None
    if existing:
        assert lib.get_metadata_tag(existing,'EvsGroveOriginal') == original.get_path_name()
        return existing
    stem, albedo, translucency = STYLE[name]
    target = u.AssetToolsHelpers.get_asset_tools().create_asset(
        name+'_UpperGrove',FOLDER,u.Material,u.MaterialFactoryNew())
    assert target
    target.set_editor_property('blend_mode',u.BlendMode.BLEND_OPAQUE)
    target.set_editor_property('two_sided',True)
    target.set_editor_property('shading_model',u.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    ed.set_material_usage(target,u.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    ed.set_material_usage(target,u.MaterialUsage.MATUSAGE_NANITE)
    maps={}
    for suffix,channel,y in (('BC','COLOR',0),('N','NORMAL',420)):
        texture=u.load_asset(f'/Game/Evs/Art/Quixel/Plants/T_{stem}_{suffix}')
        sample=ed.create_material_expression(target,u.MaterialExpressionTextureSample,-980,y)
        sample.set_editor_property('texture',texture)
        prefix='VIRTUAL_' if texture.get_editor_property('virtual_texture_streaming') else ''
        sample.set_editor_property('sampler_type',getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+prefix+channel))
        maps[suffix]=sample
    assert ed.connect_material_property(maps['N'],'RGB',prop.MP_NORMAL)
    for i,(kind,scale) in enumerate(((prop.MP_BASE_COLOR,albedo),(prop.MP_SUBSURFACE_COLOR,translucency))):
        y=-460-i*240
        multiplier=ed.create_material_expression(target,u.MaterialExpressionConstant3Vector,-610,y)
        multiplier.set_editor_property('constant',u.LinearColor(*scale,1.))
        result=ed.create_material_expression(target,u.MaterialExpressionMultiply,-300,y)
        assert ed.connect_material_expressions(maps['BC'],'RGB',result,'A')
        assert ed.connect_material_expressions(multiplier,'',result,'B')
        assert ed.connect_material_property(result,'',kind)
    for i,(kind,val) in enumerate(((prop.MP_SPECULAR,.19),(prop.MP_ROUGHNESS,.72))):
        value=ed.create_material_expression(target,u.MaterialExpressionConstant,-180,-2800-160*i)
        value.set_editor_property('r',val)
        assert ed.connect_material_property(value,'',kind)
    lib.set_metadata_tag(target,'EvsGroveOriginal',original.get_path_name())
    ed.recompile_material(target)
    assert lib.save_loaded_asset(target,False)
    return target


def dress(u,actor,verify=False):
    proof={}
    for comp in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
        mesh=comp.get_editor_property('static_mesh')
        if mesh.get_name() not in MESH_NAMES:
            continue
        assert str(comp.get_collision_profile_name())=='NoCollision'
        slots={}
        for slot in range(comp.get_num_materials()):
            original=mesh.get_material(slot)
            current=comp.get_material(slot)
            assert original and current
            if verify:
                replacement=current
            else:
                assert current==original or current.get_path_name().startswith(FOLDER+'/')
                replacement=tint_material(u,original)
                comp.modify()
                comp.set_material(slot,replacement)
            assert replacement.get_path_name().startswith(FOLDER+'/')
            assert u.EditorAssetLibrary.get_metadata_tag(replacement,'EvsGroveOriginal')==original.get_path_name()
            slots[slot]=replacement.get_path_name()
        proof[mesh.get_name()]=dict(materials=slots,instances=comp.get_instance_count())
    return proof
