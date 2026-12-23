"""川底の塗装を使い、角石だけに流れに沿った密度差を付ける。"""

HLSL = """float2 local = (Position.xy - float2(-80400.0, -310140.0)) * 0.01;
float along = dot(local, float2(0.7508, -0.6605));
float across = dot(local, float2(0.6605, 0.7508));
float channel = across + 1.7 * sin(along * 0.29) + 0.6 * sin(along * 0.77 + across * 0.20);
float bars = 0.5 + 0.5 * sin(channel * 0.89 + 0.45 * sin(along * 0.17));
float patches = 0.5 + 0.5 * sin(along * 0.58 + across * 0.45 + sin(across * 0.88));
float banks = smoothstep(0.22, 0.82, bars * (0.58 + 0.42 * patches));
return 0.13 + 0.87 * banks;"""

ROOT = "/Game/Evs/Art/Ground/"
PLANTS = ["Meadow", "Understory", "Shore"]
SPLIT = ["ShingleCoarse", "ShingleFine"]


def river_rock_material(u, *, verify=False):
    """川底の角石2種だけを対象にする。共有メッシュと道の石は変更しない。"""
    from river_stone_surface import BASE

    grass = u.load_asset(ROOT + 'GT_ShingleCoarse')
    tone = u.load_asset(BASE)
    rock = u.load_asset('/Game/Evs/Art/Quixel/SM_HovsBeachRock')
    if not grass or not tone or not rock or len(rock.get_editor_property('static_materials')) != 1:
        raise RuntimeError('川底の角石または材質の構成が異なります')
    varieties = list(grass.get_editor_property('grass_varieties'))
    if len(varieties) != 2 or any(row.get_editor_property('grass_mesh') != rock for row in varieties):
        raise RuntimeError('川底の角石の配置設定が異なります')
    current = [list(row.get_editor_property('override_materials')) for row in varieties]
    if all(slots == [tone] for slots in current):
        return False
    if verify:
        raise RuntimeError('川底の角石に川石の材質が適用されていません')
    if any(slots not in ([], [None]) for slots in current):
        raise RuntimeError('角石に個別の材質設定があるため保持します')
    for row in varieties:
        row.set_editor_property('override_materials', [tone])
    grass.set_editor_property('grass_varieties', varieties)
    river_rock_material(u, verify=True)
    return True


def saved_inputs():
    from trail_grass import NAMES, VERGE

    base = PLANTS + SPLIT
    trail = base + list(NAMES)
    return base, trail, trail + [VERGE]


def connect(ed, source, target, pin):
    if not ed.connect_material_expressions(source, "", target, pin):
        raise RuntimeError((target.get_name(), pin))


def mask(u, material, source):
    ed = u.MaterialEditingLibrary
    position = ed.create_material_expression(material, u.MaterialExpressionWorldPosition, -3430, 9400)
    expression = ed.create_material_expression(material, u.MaterialExpressionCustom, -3100, 9400)
    channel = u.CustomInput()
    channel.set_editor_property("input_name", "Position")
    expression.set_editor_property("inputs", [channel])
    expression.set_editor_property("description", "River shingle deposits")
    expression.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT1)
    expression.set_editor_property("code", HLSL)
    weight = ed.create_material_expression(material, u.MaterialExpressionMultiply, -2670, 9400)
    connect(ed, position, expression, "Position")
    connect(ed, expression, weight, "B")
    connect(ed, source, weight, "A")
    return weight


def output_node(u, material):
    nodes = u.MaterialEditingLibrary.get_material_expressions(material)
    output, = [node for node in nodes if isinstance(node, u.MaterialExpressionLandscapeGrassOutput)]
    return output


def check(u, material):
    from trail_grass import checked as check_trail

    ed = u.MaterialEditingLibrary
    output = output_node(u,material)
    entries = list(output.get_editor_property("grass_types"))
    types = [row.get_editor_property("grass_type").get_name() for row in entries[3:5]]
    inputs = ed.get_inputs_for_material_expression(material,output)
    names = ed.get_material_expression_input_names(output)
    if (names not in saved_inputs()
            or types != ["GT_"+name for name in SPLIT] or len(inputs) != len(names)):
        raise RuntimeError(("川底の草タイプが異なります", material.get_name()))
    if len(names)>5:
        check_trail(u,material,output)
    coarse = ed.get_inputs_for_material_expression(material, inputs[3])
    if inputs[4] not in coarse or not any(
        isinstance(node,u.MaterialExpressionCustom) and node.get_editor_property("code")==HLSL
        for node in coarse
    ):
        raise RuntimeError(("川底の密度の接続が異なります", material.get_name()))


def apply(u, material):
    ed = u.MaterialEditingLibrary
    output = output_node(u,material)
    names = ed.get_material_expression_input_names(output)
    inputs = ed.get_inputs_for_material_expression(material,output)
    if names in saved_inputs():
        check(u,material)
        return False
    if names != PLANTS+["Shingle"] or len(inputs) != 4:
        raise RuntimeError(("川底の草の入力が異なります", material.get_name(), list(names)))
    previous = inputs[3]
    entries = list(output.get_editor_property("grass_types"))
    varieties = list(entries[-1].get_editor_property("grass_type").get_editor_property("grass_varieties"))
    if len(varieties) != 6 or any(v.get_editor_property("grass_mesh").get_name()!="SM_HovsBeachRock" for v in varieties[:2]):
        raise RuntimeError("既存の川底の石の内訳が異なります")
    entries.pop()
    for name,items in zip(SPLIT,(varieties[:2],varieties[2:])):
        path = ROOT+"GT_"+name
        grass = u.EditorAssetLibrary.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else None
        if grass is None:
            grass = u.AssetToolsHelpers.get_asset_tools().create_asset("GT_"+name,ROOT.rstrip("/"),
                u.LandscapeGrassType,u.LandscapeGrassTypeFactory())
            if not grass:
                raise RuntimeError(path)
            grass.set_editor_property("grass_varieties",items)
            if not u.EditorAssetLibrary.save_loaded_asset(grass,False):
                raise RuntimeError(path)
        entry = u.GrassInput()
        entry.set_editor_property("name",name)
        entry.set_editor_property("grass_type",grass)
        entries.append(entry)
    output.set_editor_property("grass_types",entries)
    connect(ed,mask(u,material,previous),output,"ShingleCoarse")
    connect(ed,previous,output,"ShingleFine")
    if list(ed.get_inputs_for_material_expression(material,output))[:3] != list(inputs)[:3]:
        raise RuntimeError("地表の植生の入力が変わりました")
    check(u,material)
    ed.recompile_material(material)
    return True


def materials_for(u, actors):
    targets = {}
    for actor in actors:
        if not isinstance(actor,u.LandscapeProxy):
            continue
        for component in actor.get_components_by_class(u.LandscapeComponent):
            assigned = component.get_editor_property("override_material") or actor.get_editor_property("landscape_material")
            if assigned and assigned.get_name() in ("M_EvsGroundRidge","M_EvsGroundRidgeClose"):
                targets[assigned.get_name()] = assigned
    if not targets:
        raise RuntimeError("川底の地表材質が見つかりません")
    return targets


def apply_to_map(u, actors, lab, log, *, verify=False):
    from ctypes import CDLL, POINTER, byref, c_int32, c_wchar_p
    from river_finish import apply as finish_river
    from trail_grass import NAMES as TRAIL_NAMES, VERGE, apply as finish_trail, apply_verge

    targets = materials_for(u,actors)
    trail_assets = [u.EditorAssetLibrary.does_asset_exist(ROOT+'GT_'+name) for name in TRAIL_NAMES]
    if any(trail_assets) and not all(trail_assets):
        raise RuntimeError("道の補助配置の草タイプが揃っていません")
    flags = u.SystemLibrary.get_command_line().lower().split()
    painted_extent = '-evspaintedriverfinish' in flags
    tone_rocks = '-evsriverangulartone' in flags
    with_verge = '-evstrailverge' in flags or u.EditorAssetLibrary.does_asset_exist(ROOT+'GT_'+VERGE)
    with_trail = all(trail_assets) or '-evstraildetails' in flags or with_verge
    if verify:
        if tone_rocks:
            river_rock_material(u, verify=True)
        for material in targets.values():
            finish_river(u,material,verify=True,painted_extent=painted_extent)
            if with_trail:
                finish_trail(u,material,output_node(u,material),verify=True)
            if with_verge:
                apply_verge(u,material,output_node(u,material),verify=True)
        log("川底の角石と細砂利を照合",sorted(targets))
        log("川底の砂と湿りの材質を照合",sorted(targets))
        return
    dll = CDLL(str(lab/"Ground.dll"))
    bake = dll.BakeShingleGrass
    bake.argtypes = [c_wchar_p,POINTER(c_int32)]
    bake.restype = c_int32
    try:
        inspect = dll.ShingleGrassMapState
    except AttributeError as error:
        raise RuntimeError('現在の Ground.cpp から Ground.dll を作り直してください') from error
    inspect.argtypes = [c_wchar_p, POINTER(c_int32), POINTER(c_int32)]
    inspect.restype = c_int32

    def pending_components(components):
        missing = []
        stale = []
        weighted = 0
        empty = 0
        for component in components:
            slots = c_int32()
            painted = c_int32(1)
            code = inspect(component.get_path_name(), byref(slots), byref(painted))
            if code == 0:
                weighted += int(slots.value > 0)
            elif code in (1, 2):
                if slots.value == 0 and not painted.value:
                    empty += 1
                    continue
                (missing if code == 1 else stale).append(component.get_name())
            else:
                raise RuntimeError(('草マップを照合できません', component.get_path_name(), code))
        return missing, stale, weighted, empty
    for material in targets.values():
        changed = apply(u,material)
        finished = finish_river(u,material,painted_extent=painted_extent)
        trailed = with_trail and finish_trail(u,material,output_node(u,material))
        verge = with_verge and apply_verge(u,material,output_node(u,material))
        if verge:
            u.MaterialEditingLibrary.recompile_material(material)
        if changed or finished or trailed or verge:
            if not u.EditorAssetLibrary.save_loaded_asset(material,False):
                raise RuntimeError(material.get_name())
        finish_river(u,material,verify=True,painted_extent=painted_extent)
    if tone_rocks and river_rock_material(u):
        grass = u.load_asset(ROOT + 'GT_ShingleCoarse')
        if not u.EditorAssetLibrary.save_loaded_asset(grass, False):
            raise RuntimeError('川底の角石の材質指定を保存できません')
        log('川底の角石2種に川石の材質を指定', grass.get_path_name())
    for actor in actors:
        if not isinstance(actor,u.LandscapeProxy):
            continue
        default = actor.get_editor_property('landscape_material')
        terrain = actor.get_components_by_class(u.LandscapeComponent)
        components = [component for component in terrain
                      if (component.get_editor_property('override_material') or default) in targets.values()]
        if not components:
            continue
        pending = c_int32(-1)
        missing, stale, weighted, empty = pending_components(components)
        for _ in range(4):
            if not (missing or stale):
                break
            previous = (missing, stale)
            before = bake(actor.get_path_name(),byref(pending))
            if before < 0 or pending.value < 0:
                raise RuntimeError(("川底の草マップを作れません",actor.get_actor_label(),before,pending.value))
            missing, stale, weighted, empty = pending_components(components)
            if (missing, stale) == previous:
                break
        if missing or stale:
            raise RuntimeError(('地表の草マップが不足', actor.get_actor_label(), {'未生成': missing, '旧版': stale}))
        log('川底の草マップを照合', actor.get_actor_label(), len(components)-empty, '重みあり', weighted,
            '塗装と草データが空の区画', empty)
