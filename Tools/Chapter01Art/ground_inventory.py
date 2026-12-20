"""再読込後の地図と演出から、UEの資産台帳で参照先をたどる。"""
import hashlib
import json


def inventory(u,lab,actors,log):
    api=u.AssetRegistryHelpers.get_asset_registry()
    api.wait_for_completion()
    opts=u.AssetRegistryDependencyOptions()
    for name in ('include_hard_package_references','include_soft_package_references'):
        opts.set_editor_property(name,True)
    prefix='/Game/Evs/Art/Ground/'
    level='/Game/Evs/Maps/L_EvsWorld_W1'
    queue=[level,prefix+'Sequences/LS_Evs01_MarketMorning',prefix+'Sequences/LS_Evs01_FerryDiscovery']
    packages={}
    while queue:
        path=queue.pop()
        if path in packages:continue
        ext='.umap' if path==level else '.uasset'
        file=lab/'Content'/(path[len('/Game/'):]+ext)
        if not file.is_file():raise RuntimeError(path)
        deps=sorted(set(str(k) for k in api.get_dependencies(path,opts) if str(k).startswith('/Game/')))
        packages[path]=dict(deps=deps,bytes=file.stat().st_size,sha256=hashlib.sha256(file.read_bytes()).hexdigest())
        queue.extend(deps)
    flags=u.SystemLibrary.get_command_line().lower().split()
    ground=('M_EvsGroundRidge','T_EvsRidgeWorld_N') if '-evsridgefinal' in flags else ('M_EvsGround',)
    for name in (*ground,'M_EvsRapids','M_EvsRiverStone','M_EvsWeatheredHullOak'):
        if prefix+name not in packages:raise RuntimeError('参照なし '+name)
    actor,=[o for o in actors if o.get_actor_label()=='Morning_MeadowAndShingle']
    surfaces=actor.get_components_by_class(u.ProceduralMeshComponent)
    if len(surfaces)!=2 or actor.get_actor_enable_collision():raise RuntimeError('砂州の復元失敗')
    for comp in surfaces:
        if comp.get_num_sections()!=1 or not comp.get_material(0):raise RuntimeError('砂州材質がありません')
        log('砂州の再読込',comp.get_material(0).get_name(),str(u.SystemLibrary.get_component_bounds(comp)))
    if '-evsfeatheredbanks' in flags:
        from ground_material import FERRY_SANDBAR,RECENT_WATER_SANDBAR
        for name in (RECENT_WATER_SANDBAR,FERRY_SANDBAR):
            if sum(comp.get_material(0).get_name()==name for comp in surfaces)!=1 or prefix+name not in packages:
                raise RuntimeError('砂州の材質を復元できません '+name)
    (lab/'chapter-dependencies.json').write_text(json.dumps(packages,indent=2,sort_keys=True),encoding='utf8')
    log('地図と演出の参照先',len(packages),'地表関連',sum(p.startswith(prefix) for p in packages))
    if '-evscheckart' in u.SystemLibrary.get_command_line().lower().split():
        import runpy
        runpy.run_path(str(lab/'finalcheck.py'),run_name='evs_verify_library')['verify']()
        log('装飾・植生・城の石段を照合')
    if '-evsdebris' in u.SystemLibrary.get_command_line().lower().split():
        for label in ('Morning_SlideDebris','Morning_UpperCrags'):
            item,=[o for o in actors if o.get_actor_label()==label]
            if item.get_actor_enable_collision():raise RuntimeError('装飾に当たりがあります '+label)
            children=item.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)
            summary={}
            for c in children:
                key=c.get_editor_property('static_mesh').get_name()
                count=c.get_instance_count()
                if count<1 or key in summary:raise RuntimeError((label,key,count))
                summary[key]=count
            if label=='Morning_SlideDebris':
                top,=item.get_components_by_class(u.ProceduralMeshComponent)
                if top.get_num_sections()!=1 or not top.get_material(0):raise RuntimeError('土砂の復元失敗')
                if not {'SM_IcelandicBoulder','SM_HovsBeachRock','SM_FallenFirTree','SM_MossyLog'}<=set(summary):
                    raise RuntimeError(('土砂の種類不足',summary))
            elif set(summary)!={'SM_IcelandicBoulder'}:raise RuntimeError(('岩壁の復元失敗',summary))
            log('再読込した装飾',label,summary)
