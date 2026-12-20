"""川の堆積物のBlueprint設定を読み取る。"""

FOLDER = '/Game/Evs/Art/Procedural/River'
BASE_CLASS = FOLDER + '/BP_RiverDebris'
WOODLAND = BASE_CLASS + '_Woodland'


def debris_profile(u, blueprint):
    cls = u.EditorAssetLibrary.load_blueprint_class(blueprint)
    base = u.EditorAssetLibrary.load_blueprint_class(BASE_CLASS)
    if not cls or not base or not u.MathLibrary.class_is_child_of(cls,base):
        raise ValueError('川の堆積物の設定を継承したBlueprintを指定してください')
    settings = u.get_default_object(cls)
    return {
        'seed': settings.get_editor_property('Seed'),
        'spacingM': settings.get_editor_property('SpacingM'),
        'skipChance': settings.get_editor_property('SkipChance'),
        'woodLengthScale': settings.get_editor_property('WoodLengthScale'),
    }
