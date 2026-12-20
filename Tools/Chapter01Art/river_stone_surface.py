"""川底の湿りの塗装を丸石の色と粗さに反映する。"""

from math import floor
from pathlib import Path

from surface import noise

BASE = '/Game/Evs/Art/Ground/M_EvsRiverStone'
WET = '/Game/Evs/Art/Ground/M_EvsRiverStoneRecentWater'
REVISION_TAG = 'EvsRiverStoneWetness'


def wetness(geometry, layers, x, y):
    ox,oy = geometry['origin']
    width,height = geometry['size']
    spacing = geometry['spacing']
    a,b = (x-ox)/spacing,(y-oy)/spacing
    i,j = floor(a),floor(b)
    if not (0<=i<width-1 and 0<=j<height-1):
        return 0.
    t,v = a-i,b-j
    data = layers['RiverMoisture']
    k = j*width+i
    near = data[k]*(1-t)+data[k+1]*t
    far = data[k+width]*(1-t)+data[k+width+1]*t
    paint = (near*(1-v)+far*v)/255
    patch = .23+.77*noise(x*.54,y*.54,14383)
    amount = max(0.,min(1.,(paint-.28)*1.65))*patch
    return round(amount,3)


def material(u, *, verify=False):
    lib = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    if lib.does_asset_exist(WET):
        result = lib.load_asset(WET)
        if not isinstance(result,u.Material) or lib.get_metadata_tag(result,REVISION_TAG)!='1':
            raise RuntimeError('丸石の湿り材質と名前が衝突しています')
        return result
    if verify:
        raise RuntimeError('丸石の湿り材質がありません')
    from ground_material import save

    flags = u.SystemLibrary.get_command_line().lower().split()
    project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if project.parts[-3:] != ('Work','Scratch','PaintLab') or '-unattended' not in flags:
        raise RuntimeError('湿り材質の新規作成は非表示の検証コピー専用です')
    result = lib.duplicate_asset(BASE,WET)
    if not isinstance(result,u.Material):
        raise RuntimeError('川石の材質を複製できません')

    def node(kind,x,y,**properties):
        expression = ed.create_material_expression(result,getattr(u,'MaterialExpression'+kind),x,y)
        for key,value in properties.items():
            expression.set_editor_property(key,value)
        return expression

    def link(source,target,pin=''):
        if not ed.connect_material_expressions(source,'',target,pin):
            raise RuntimeError(f'丸石の湿り材質を接続できません {pin}')

    data = node('PerInstanceCustomData',-540,1120,data_index=0)
    interp = node('VertexInterpolator',-320,1120)
    link(data,interp)
    strength = node('ScalarParameter',-320,1290,parameter_name='WetStoneStrength',default_value=1.)
    mix = node('Multiply',-80,1140)
    link(interp,mix,'A')
    link(strength,mix,'B')
    wet = node('Saturate',100,1140)
    link(mix,wet)
    for name,factor in (('MP_BASE_COLOR',.51),('MP_ROUGHNESS',.55)):
        attribute = getattr(u.MaterialProperty,name)
        dry = ed.get_material_property_input_node(result,attribute)
        if not dry:
            raise RuntimeError('既存の丸石の材質に入力がありません '+name)
        dark = node('Multiply',200,1280,const_b=factor)
        link(dry,dark,'A')
        final = node('LinearInterpolate',440,1250)
        link(dry,final,'A')
        link(dark,final,'B')
        link(wet,final,'Alpha')
        if not ed.connect_material_property(final,'',attribute):
            raise RuntimeError('丸石の湿り材質の出力に接続できません '+name)
    lib.set_metadata_tag(result,REVISION_TAG,'1')
    ed.recompile_material(result)
    save(result)
    return result


def instance_values(component,geometry,layers):
    values = []
    for index in range(component.get_instance_count()):
        location = component.get_instance_transform(index,True).translation
        values.append(wetness(geometry,layers,location.x/100,location.y/100))
    return values


def matches(component,values):
    actual = tuple(component.get_editor_property('per_instance_sm_custom_data'))
    return len(actual)==len(values) and all(abs(a-b)<=1.e-5 for a,b in zip(actual,values))


def changed(u,actor,geometry,layers):
    return any(not matches(component,instance_values(component,geometry,layers))
               for component in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)
               if component.get_editor_property('static_mesh').get_name().startswith('SM_EvsWaterworn'))


def apply(u, component, geometry, layers, *, verify=False, surface=None):
    """保存済みの丸石の位置から値を求め、インスタンスに一つずつ保存する。"""
    values = instance_values(component,geometry,layers)
    if verify:
        if component.get_material(0)!=surface or not matches(component,values):
            raise RuntimeError('丸石の湿りが塗装または材質と一致しません')
    else:
        component.set_num_custom_data_floats(1)
        for index,value in enumerate(values):
            if not component.set_custom_data_value(index,0,value,index==len(values)-1):
                raise RuntimeError('丸石に湿りを保存できません')
        component.set_material(0,surface)
    return values
