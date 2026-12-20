"""村のBlueprintで編集した設定を、既存の地表生成へ渡す。"""

FOLDER = '/Game/Evs/Art/Procedural/Settlement'
BASE_CLASS = FOLDER + '/BP_SettlementMeadow'
FIELD_FOLDER = FOLDER + '/Fields'
FIELDS_CLASS = FIELD_FOLDER + '/BP_SettlementFields'
PLOT_CLASS = FIELD_FOLDER + '/BP_SettlementFieldPlot'


def meadow_profile(u, blueprint, town):
    """Blueprintのクラス既定値を読み、その村の設定として返す。"""
    cls = u.EditorAssetLibrary.load_blueprint_class(blueprint)
    base = u.EditorAssetLibrary.load_blueprint_class(BASE_CLASS)
    if not cls or not base or not u.MathLibrary.class_is_child_of(cls,base):
        raise ValueError('村の草地設定を継承したBlueprintを指定してください')
    defaults = u.get_default_object(cls)
    town_id = defaults.get_editor_property('TownId')
    if town_id and town_id != town['id']:
        raise ValueError(f'草地設定の町IDが異なります {town_id}')
    profile = {
        'density': defaults.get_editor_property('Density'),
        'patchSizeM': defaults.get_editor_property('PatchSizeM'),
        'edgeFadeM': defaults.get_editor_property('EdgeFadeM'),
    }
    if defaults.get_editor_property('UseFixedSeed'):
        profile['seed'] = defaults.get_editor_property('FixedSeed')
    return profile


def groundcover_profile(u, blueprint, town, *, patches=None, step_m=.36):
    """町の子Blueprintから低草と小石の配置設定を作る。"""
    settings = meadow_profile(u,blueprint,town)
    center = town['center']
    coverage = patches if patches is not None else [(center['x'],center['y'],town['radiusM'])]
    return {
        'townId': town['id'],
        'blueprint': blueprint,
        'stepM': step_m,
        'density': settings['density'],
        'seed': settings.get('seed',town['seed']),
        'edgeFadeM': settings['edgeFadeM'],
        'patchSizeM': settings['patchSizeM'],
        'patches': [list(patch) for patch in coverage],
    }


def field_profile(u, blueprint, town):
    """町の子Blueprintが参照する区画を、世界座標の保存設定にする。"""
    from town_fields import field_plots

    lib = u.EditorAssetLibrary
    cls = lib.load_blueprint_class(blueprint)
    base = lib.load_blueprint_class(FIELDS_CLASS)
    plot_base = lib.load_blueprint_class(PLOT_CLASS)
    if not cls or not base or not plot_base or not u.MathLibrary.class_is_child_of(cls, base):
        raise ValueError('畑と水田の設定を継承した町Blueprintを指定してください')
    defaults = u.get_default_object(cls)
    if defaults.get_editor_property('TownId') != town['id']:
        raise ValueError('畑と水田の町IDが一致しません')
    origin = [round(town['center'][axis]*100) for axis in ('x', 'y')]
    plots = []
    for cls in defaults.get_editor_property('PlotClasses'):
        if not cls or not u.MathLibrary.class_is_child_of(cls, plot_base):
            raise ValueError('町Blueprintの区画に畑または水田のクラスを指定してください')
        plot = u.get_default_object(cls)
        value = plot.get_editor_property
        parameters = dict(id=value('PlotId'), kind='Rice' if value('RicePaddy') else 'Dry',
                          centerCm=[origin[0]+value('OffsetNorthCm'), origin[1]+value('OffsetEastCm')],
                          halfCm=[value('HalfDepthCm'), value('HalfWidthCm')], seed=value('Seed'))
        for property_name, key in (('RowCm','rowCm'), ('PlantCm','plantCm')):
            interval = value(property_name)
            if interval != 0:
                parameters[key] = interval
        plots.append(parameters)
    result = dict(townId=town['id'], plots=plots)
    field_plots(result)
    return result
