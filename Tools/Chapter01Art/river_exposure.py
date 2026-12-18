"""川岸の50m区画で、日なたの植生と砂利の露出を整える。"""
from river_edge import FIELD_CENTER


def verify(u, actors, log):
    actor, = (actor for actor in actors if actor.get_actor_label() == 'Morning_RiverExposure')
    box, = actor.get_components_by_class(u.BoxComponent)
    volume, = actor.get_components_by_class(u.PostProcessComponent)
    location = actor.get_actor_location()
    settings = volume.get_editor_property('settings')
    if (not actor.actor_has_tag('EvsRiverExposure')
            or abs(location.x - 100 * FIELD_CENTER[0]) > .1
            or abs(location.y - 100 * FIELD_CENTER[1]) > .1
            or abs(location.z - 2300) > .1
            or box.get_scaled_box_extent().to_tuple() != (2500., 2500., 1750.)
            or volume.get_attach_parent() != box
            or volume.get_editor_property('unbound')
            or not volume.get_editor_property('enabled')
            or abs(volume.get_editor_property('blend_radius') - 1100) > .1
            or not settings.get_editor_property('override_auto_exposure_bias')
            or abs(settings.get_editor_property('auto_exposure_bias') + .3) > .001):
        raise RuntimeError('川岸の露出範囲が保存した設定と一致しません')
    if (box.get_collision_enabled() != u.CollisionEnabled.QUERY_ONLY
            or box.get_editor_property('generate_overlap_events')):
        raise RuntimeError('露出範囲の照会設定が変わりました')
    ignore = ignore_response(u)
    for name in ('ECC_WORLD_STATIC', 'ECC_PAWN', 'ECC_VISIBILITY', 'ECC_CAMERA'):
        channel = getattr(u.CollisionChannel, name)
        if box.get_collision_response_to_channel(channel) != ignore:
            raise RuntimeError('露出範囲がゲームの当たりを遮っています ' + name)
    log('川岸の露出範囲を再照合', location, settings.get_editor_property('auto_exposure_bias'))


def place(u, actors, log):
    label = 'Morning_RiverExposure'
    tag = 'EvsRiverExposure'
    folder = 'EVS/美術/第01章/岸辺'
    old = [actor for actor in actors if actor.get_actor_label() == label]
    if len(old) > 1 or any(not actor.actor_has_tag(tag) for actor in old):
        raise RuntimeError('川岸の露出範囲と同名の手置きアクターがあります')

    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    x, y = FIELD_CENTER
    actor = api.spawn_actor_from_class(u.Actor, u.Vector(x * 100, y * 100, 2300.))
    actor.set_folder_path(folder)
    actor.set_editor_property('tags', [u.Name(tag)])
    subs = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    root = subs.k2_gather_subobject_data_for_instance(actor)[0]

    def add(parent, component_class):
        handle, reason = subs.add_new_subobject(
            u.AddNewSubobjectParams(parent_handle=parent, new_class=component_class)
        )
        result = u.SubobjectDataBlueprintFunctionLibrary.get_object(subs.k2_find_subobject_data_from_handle(handle))
        if not result:
            raise RuntimeError(str(reason))
        return handle, result

    try:
        box_handle, box = add(root, u.BoxComponent)
        box.set_box_extent(u.Vector(2500., 2500., 1750.), False)
        box.set_editor_property('generate_overlap_events', False)
        # 露出の距離照会にだけ形状を使う。地面・人物・カメラの照会には応答しない。
        box.set_collision_response_to_all_channels(ignore_response(u))
        box.set_collision_enabled(u.CollisionEnabled.QUERY_ONLY)

        _, volume = add(box_handle, u.PostProcessComponent)
        if volume.get_attach_parent() != box:
            raise RuntimeError('露出の距離を測る箱が見つかりません')
        volume.set_editor_property('unbound', False)
        volume.set_editor_property('blend_radius', 1100.)
        volume.set_editor_property('priority', 5.)
        settings = volume.get_editor_property('settings')
        settings.set_editor_property('override_auto_exposure_bias', True)
        settings.set_editor_property('auto_exposure_bias', -.30)
        volume.set_editor_property('settings', settings)
        if old and not api.destroy_actor(old[0]):
            raise RuntimeError('既存の露出範囲を置き換えられません')
    except Exception:
        api.destroy_actor(actor)
        raise
    actor.set_actor_label(label)
    log('川岸の露出範囲を配置', label, actor.get_actor_location())


def ignore_response(u):
    response, = [
        getattr(u.CollisionResponseType, name)
        for name in dir(u.CollisionResponseType)
        if name in ('IGNORE', 'ECR_IGNORE')
    ]
    return response
