"""第1章から見える外周の地形に既存の地表を補う。既設の地表や他の担当の材質を保持する。"""
def fill(u,actors,log,verify=False,ridge=False):
    original=u.load_asset('/Game/Evs/Art/Ground/M_EvsGround')
    mat=u.load_asset('/Game/Evs/Art/Ground/M_EvsGroundRidge') if ridge else original
    if not mat:raise RuntimeError('地表材質なし')
    added=0
    assigned=0
    preserved=0
    for a in actors:
        if not isinstance(a,u.LandscapeProxy):continue
        for c in a.get_components_by_class(u.LandscapeComponent):
            p,d,_=u.SystemLibrary.get_component_bounds(c)
            if p.x+d.x<-197000 or p.x-d.x>64500 or p.y+d.y<-394000 or p.y-d.y>-184000:continue
            current=c.get_editor_property('override_material') or a.get_editor_property('landscape_material')
            if current==mat:
                assigned+=1
                continue
            if current and current!=original:
                preserved+=1
                continue
            if verify:raise RuntimeError(('未設定の地形',c.get_path_name()))
            c.modify()
            c.set_editor_property('override_material',mat)
            if c.get_editor_property('override_material')!=mat:raise RuntimeError(c.get_path_name())
            added+=1
    if not (assigned+added):raise RuntimeError('第1章の地表なし')
    log('地形区画','追加',added,'適用済み',assigned,'他の材質',preserved)
    return added

def create(u,world,lab,log):
    from ground_material import LIB,DEST,save
    from ridge_normals import bake
    from ridge_material import prepare
    path=DEST+'M_EvsGroundRidge'
    if LIB.does_asset_exist(path):raise RuntimeError('既存の山肌材質があります')
    tex=bake(u,world,lab,log)
    save(tex)
    mat=LIB.duplicate_asset(DEST+'M_EvsGround',path)
    if not mat:raise RuntimeError('地表材質の複製失敗')
    _,stone,geom=prepare(u,mat)
    geom(tex)
    stone()
    save(mat)
    actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    fill(u,actors,log,ridge=True)
    fill(u,actors,log,verify=True,ridge=True)
    if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('地図保存失敗')
