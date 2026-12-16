"""地図の保存前と再読込時に湖と車輪の表示、位置、当たりを照合する。"""
from pathlib import Path

def apply(u,actors,log,create=False):
    from ground_lake import preview
    from ground_material import DEST,LIB,save
    from wheel_salvage import replace
    from ground_wheel import fit
    from ground_optics import build
    lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    flags=set(u.SystemLibrary.get_command_line().lower().split())
    if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-unattended' not in flags:raise RuntimeError('検証専用')
    preview(u,actors,log,verify=True)
    if any(o.get_actor_label()=='Morning_WheelBroken' for o in actors):raise RuntimeError('車輪の重複')
    lake,=[o for o in actors if o.get_actor_label()=='EVS_LakeSurface_LAKES']
    wheel,=[o for o in actors if o.get_actor_label()=='Morning_Wheel']
    if wheel.get_actor_enable_collision():raise RuntimeError('車輪の当たり')
    c,=lake.get_components_by_class(u.DynamicMeshComponent)
    c.modify()
    source=wheel.static_mesh_component
    source.modify()
    slots=list(map(str,source.get_material_slot_names()))
    names=['M_EvsLakeClear']+['M_EvsWorn'+s for s in slots]
    if create:
        if not {'-evswind','-evssalvage','-evssavesalvage'}<=flags or any(LIB.does_asset_exist(DEST+n) for n in names):raise RuntimeError('生成条件')
        water=build(u,names[0],(.0011,.0017,.0012),(.014,.008,.009),.23,.085,log)
        fit(u,actors,log,worn=True)
        for mat in [water]+[source.get_material(i) for i in range(len(slots))]:save(mat)
    else:
        water,*mats=[LIB.load_asset(DEST+n) for n in names]
        if not water or not all(mats):raise RuntimeError('湖または車輪の材質が不足')
        for i,m in enumerate(mats):source.set_material(i,m)
    c.set_material(1,water)
    replace(u,actors,log,persist=True)
    verify(u,u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors(),log)

def verify(u,actors,log):
    from ground_lake import preview
    preview(u,actors,log,verify=True,expected='M_EvsLakeClear')
    def one(label):
        a,=[o for o in actors if o.get_actor_label()==label]
        if a.get_actor_enable_collision():raise RuntimeError(label)
        return a
    src=one('Morning_Wheel')
    dst=one('Morning_WheelBroken')
    base=src.static_mesh_component
    comp,=dst.get_components_by_class(u.DynamicMeshComponent)
    if base.get_editor_property('visible') or not base.get_editor_property('hidden_in_game') or not comp.get_editor_property('visible') or comp.get_editor_property('hidden_in_game'):raise RuntimeError('車輪の表示')
    if (src.get_actor_location()-dst.get_actor_location()).length()>.01:raise RuntimeError('位置')
    names=[comp.get_material(i).get_name() for i in range(3)]
    if names!=['M_EvsWornCrimson','M_EvsWornCedar','M_EvsWornIron']:raise RuntimeError(names)
    count=comp.get_dynamic_mesh().get_triangle_count()
    if count!=11672:raise RuntimeError(count)
    log('破損版照合',names,count,str(dst.get_actor_location()),str(dst.get_actor_rotation()))
