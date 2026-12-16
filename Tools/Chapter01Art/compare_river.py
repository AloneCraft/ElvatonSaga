"""同一の地図・同一カメラで撮った実画像を、元ファイルのままスライダーで比較する。"""
from pathlib import Path
import json
import sys

root=Path(__file__).resolve().parents[2]/'Work/Screens/RiverLight'
shots={'Pebbles':'川底 17cm','Gravel':'岸の砂利 24cm','Shore':'川岸 77cm','Brook':'対岸 128cm','Sandbar':'砂州 78cm','Sediment':'足元 175cm'}
modes={'Standard':'通常の影・Naniteなし','Nanite':'Nanite・通常の影','Virtual':'Nanite・仮想シャドウマップ'}
sources={}
chapter=sys.argv[1:2]==['--chapter']
bars=sys.argv[1:2]==['--bars']
wheel=sys.argv[1:2]==['--wheel']
edge=sys.argv[1:2]==['--edge']
ridge=sys.argv[1:2]==['--ridge']
water=wheel or sys.argv[1:2]==['--water']
if bars:
    shots.update(Grains='近景 19cm',Fan='堆積の分布 320cm')
    modes={'Control':'追加前','Bars':'砂利の筋を追加'}
if chapter:
    root=root.parent/'GroundLab'
    shots={'Ferry':'渡し場','Shingle':'川底','Bank':'川岸','River':'川の全景','Path':'街道',
           'Market':'市場口','Castle':'サイナス城','Slide':'山崩れ','Wheel':'湖の車輪'}
    poses=json.loads((root/'Before/views.json').read_text(encoding='utf8'))
    for folder,label in [('Before','変更前'),('After','初回適用'),('Refresh','更新後'),('Footprint','舟底の除外・朝の光'),('Reload','再読込後'),('Colony','市場の下草と川砂利'),('Leaf','葉の高さと光を調整'),('Wood','板と籠の質感を調整'),('Rebuilt','再生成後'),('Riparian','砂利と河畔林'),('RiparianReload','河畔林の再読込'),('Outcrops','岩の高低差'),('Cascade','上流と岩肌'),('SandRelief','砂の起伏'),('Rapids','急流と砂8cm'),('CoarseSand','急流と砂16cm'),('Inventory','16cm再読込'),('Fresh','最新データで全生成'),('FreshReload','全生成後の再読込'),('GravelBands','砂利の帯'),('GradedGrit','細粒と傾き'),('Crags','岩壁と砂の濃淡'),('Ridge','上流の岩肌'),('Debris','山崩れの土砂'),('DebrisReload','山崩れの再読込'),('LakeSave','湖面の保存'),('LakeVerify','湖面の再読込'),('Installed','共有W1の反映後'),('InstalledWheel','破損した車輪と湖面')]:
        path=root/folder
        if not path.exists() and folder in ('Refresh','Footprint','Reload','Colony','Leaf','Wood','Rebuilt','Riparian','RiparianReload','Outcrops','Cascade','SandRelief','Rapids','CoarseSand','Inventory','Fresh','FreshReload','GravelBands','GradedGrit','Crags','Ridge','Debris','DebrisReload','LakeSave','LakeVerify','Installed','InstalledWheel'):continue
        if json.loads((path/'views.json').read_text(encoding='utf8'))!=poses:raise ValueError(folder)
        rows=[json.loads(line) for line in (path/'observations.jsonl').read_text(encoding='utf8').splitlines()]
        if sorted(row['view'] for row in rows)!=sorted(shots):raise ValueError(folder)
        if len({row['map_sha256'] for row in rows})!=1:raise ValueError(folder)
        for name in shots:
            with (path/(name+'.png')).open('rb') as f:
                if f.read(8)!=bytes.fromhex('89504e470d0a1a0a'):raise ValueError(name)
        sources[folder+'/']=label
    above={}
    position=None
    for key,name in sources.items():
        base=root/key
        if not (base/'SurfaceWheel.png').is_file():continue
        view=json.loads((base/'water-view.json').read_text(encoding='utf8'))
        if position and position!=view:raise ValueError('車輪撮影位置が異なります')
        position=view
        above[key]=name
    if len(above)>1:
        shots.pop('Wheel')
        shots['SurfaceWheel']='湖の赤い車輪（水上）'
elif ridge:
    root=root.parent/'Ridge'
    shots={'Drift':'砂州','Path':'街道','Fern':'林床','Slide':'山崩れ','Castle':'サイナス城','Bank':'川岸'}
    reference=None
    digest=None
    for sub,mode,label in [('Coverage','Before','変更前'),('Coverage','Rock','岩の投影も変更（試作）'),
                           ('Coverage','Filled','地表の未設定区画を補完'),('Read','Read','補完後の再読込'),
                           ('Geometric','Stone','面の向きから計算'),('Smoothed','Stone','広域法線の試作'),
                           ('Stored','Read','広域法線を保存'),('Final','Read','保存版の再読込'),('Installed','Read','共有W1')]:
        path=root/sub
        if sub!='Coverage' and not path.exists():continue
        log=(path/'report.txt').read_text(encoding='utf8')
        if '撮影終了' not in log or 'Traceback' in log:raise ValueError(sub)
        poses=json.loads((path/'poses.json').read_text(encoding='utf8'))
        if set(poses)!=set(shots) or reference and reference!=poses:raise ValueError('カメラが異なります')
        reference=poses
        if sub=='Coverage':
            digest=next(row.split()[1] for row in log.splitlines() if row.startswith('保存後 '))
        elif sub=='Stored':
            digest=next(row.split()[1] for row in log.splitlines() if row.startswith('地図 '))
        elif '地図 '+digest not in log.splitlines():raise ValueError(sub)
        for key in shots:
            with (path/(mode+key+'.png')).open('rb') as f:
                if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError(key)
        sources[sub+'/'+mode]=label
elif edge:
    root=root.parent/'RiverEdge'
    shots={'Bank':'岸の全景','Shingle':'川底','Fern':'林床 24cm','Drift':'砂州 24cm'}
    path=root/'Trial'
    record=(path/'report.txt').read_text(encoding='utf8')
    if '撮影終了' not in record or 'Traceback' in record:raise ValueError('撮影未完了')
    poses=json.loads((path/'poses.json').read_text(encoding='utf8'))
    if set(poses)!=set(shots):raise ValueError('視点が異なります')
    for mode,label in [('Before','変更前'),('Gravel','砂利を追加'),('Grove','砂利と林床を追加')]:
        for key in shots:
            with (path/(mode+key+'.png')).open('rb') as f:
                if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError(key)
        sources['Trial/'+mode]=label
    for sub,label in [('LowGrass','草丈を調整・細砂利を追加'),('Mixed','川石と小さな葉')]:
        extra=root/sub
        if not extra.is_dir():continue
        log=(extra/'report.txt').read_text(encoding='utf8')
        if '撮影終了' not in log or 'Traceback' in log:raise ValueError(sub)
        if record.splitlines()[0]!=log.splitlines()[0] or poses!=json.loads((extra/'poses.json').read_text(encoding='utf8')):
            raise ValueError('地図か視点が異なります')
        for mode in ('Before','Gravel','Grove'):
            for key in shots:
                with (extra/(mode+key+'.png')).open('rb') as f:
                    if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError(key)
        sources[sub+'/Gravel']='細砂利を追加' if sub=='LowGrass' else '丸い川石を混ぜる'
        sources[sub+'/Grove']=label
    installed=root/'Installed'
    if installed.is_dir():
        report=(installed/'report.txt').read_text(encoding='utf8')
        saved=(root/'Reopened/report.txt').read_text(encoding='utf8')
        if not any(line.startswith('地図 ') and line in saved.splitlines() for line in report.splitlines()):raise ValueError('保存版と違う地図')
        if '撮影終了' not in report or 'Traceback' in report or poses!=json.loads((installed/'poses.json').read_text(encoding='utf8')):
            raise ValueError('共有地図の撮影を確認してください')
        for key in shots:
            with (installed/('Fixed'+key+'.png')).open('rb') as f:
                if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError(key)
        sources['Installed/Fixed']='共有W1の保存版'
elif water:
    root=root.parent/'WaterStudy'
    shots={'Wheel':'赤い車輪','Low':'水面すれすれ','Slide':'山崩れ','Shore':'岸向き'}
    modes={'Base':'現在の湖','Clear':'透明度高め','Silt':'濁りあり'}
    reference=None
    groups=[('Optics','水の吸収と散乱'),('Wind','さざ波')]
    if wheel:
        shots.pop('Slide')
        modes={'Clear':'従来の形と塗装','Worn':'木目と擦れ','Broken':'木目・擦れ・破損・傾き'}
        groups=[('Salvage','車輪')]
    for folder,label in groups:
        path=root/folder
        if not path.is_dir():continue
        log=(path/'report.txt').read_text(encoding='utf8')
        if '撮影終了' not in log or 'Traceback' in log:raise ValueError(folder)
        poses=json.loads((path/'poses.json').read_text(encoding='utf8'))
        signature=(poses,next(row for row in log.splitlines() if row.startswith('地図 ')))
        if reference and reference!=signature:raise ValueError('地図か視点が異なります')
        reference=signature
        for mode,name in modes.items():
            for view in shots:
                with (path/(mode+view+'.png')).open('rb') as f:
                    if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError((mode,view))
            sources[folder+'/'+mode]=label+'　'+name
        if folder=='Wind':
            for view in ('Wheel','Low'):
                with (path/('WheelDetail'+view+'.png')).open('rb') as f:
                    if f.read(24)!=bytes.fromhex('89504e470d0a1a0a0000000d49484452000005a00000032a'):raise ValueError(view)
            sources['Wind/WheelDetail']='さざ波　透明度高め＋車輪の木目・濡れ'
    if not sources:raise ValueError('撮影がまだありません')
else:
    for item in sys.argv[2 if bars else 1:]:
        label,folder=item.split('=')
        if not folder.replace('-','').isdigit():raise ValueError(folder)
        path=root/folder
        record=(path/'record.txt').read_text(encoding='utf8')
        if '撮影終了' not in record:raise ValueError(folder)
        for mode,name in modes.items():
            if not all((path/(mode+s+'.png')).is_file() for s in shots):raise ValueError(mode)
            sources[folder+'/'+mode]=label+'　'+name

html="""<!doctype html><html lang="ja"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>舟の出ない朝 | 川底の比較</title>
<style>
body{background:#111a19;color:#f2efe2;margin:2% auto;width:min(96%,1600px);font:16px/1.6 system-ui}
h1{font:500 25px serif;margin:0} small{color:#a6c5bb}
nav{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin:15px 0}
select,button{color:inherit;background:#253532;border:1px solid #53675c;border-radius:5px;padding:7px}
main{position:relative;aspect-ratio:16/9;overflow:hidden;background:#232825}
img{display:block;width:100%;position:absolute;inset:0} #divider{position:absolute;top:0;bottom:0;width:2px;background:#f2e7bf}
input{width:100%;accent-color:#efc978;margin:14px 0}
</style><small>ELVATON SAGA　/　第1章　舟の出ない朝</small>
<h1>サイナスの川　地面と影の比較</h1>
<nav>視点<select id="view"></select>左<select id="a"></select>右<select id="b"></select><button id="swap">左右を交換</button></nav>
<main><img id="right" alt="右の条件"><img id="left" alt="左の条件"><div id="divider"></div></main>
<input type="range" aria-label="比較の境界" id="slider" value="50" min="0" max="100">
<small>スライダーを左右に動かして比較。UE5.8 の非表示エディターで撮影した 1600×900 の画像です。全景の明るさや葉の揺れも変わるため、石の輪郭と接地影に注目してください。</small>
<script>
const shots=SHOTS, sources=SOURCES;
const by=id=>document.getElementById(id);
for(const [id,data] of [['view',shots],['a',sources],['b',sources]])
 for(const [key,name] of Object.entries(data)) by(id).add(new Option(name,key));
if(Object.keys(sources).length>3)by('a').selectedIndex=2;
by('b').selectedIndex=Object.keys(sources).length-1;
function sync(){
 by('left').src=by('a').value+by('view').value+'.png';
 by('right').src=by('b').value+by('view').value+'.png';
}
function slide(){by('left').style.clipPath='inset(0 '+(100-by('slider').value)+'% 0 0)';by('divider').style.left=by('slider').value+'%'}
by('slider').oninput=slide;
by('swap').onclick=()=>{let x=by('a').value;by('a').value=by('b').value;by('b').value=x;sync()};
for(const id of ['view','a','b'])by(id).onchange=sync;sync();slide();
</script></html>"""
if chapter:
    html=html.replace('function sync(){','''const above='''+json.dumps(above)+''';
function sync(){
 const water=by('view').value==='SurfaceWheel';
 for(const id of ['a','b']){
   const picker=by(id);
   for(const option of picker.options)option.disabled=water && !(option.value in above);
   if(water && !(picker.value in above))picker.value=Object.keys(above).at(id==='a'?0:-1);
 }
''')
    html=html.replace('川底の比較','第1章の景観比較').replace('サイナスの川　地面と影の比較','第1章の景観　同じ場所での比較')
    html=html.replace('1600×900','1440×810').replace('全景の明るさや葉の揺れも変わるため、石の輪郭と接地影に注目してください。','保存済みW1の検証コピーで撮影。場所を選ぶと両側の視点が同時に変わります。')
    html=html.replace("if(Object.keys(sources).length>3)by('a').selectedIndex=2;","")
if water:
    html=html.replace('function sync(){','''function sync(){
 const hideDetail=!['Wheel','Low'].includes(by('view').value);
 for(const id of ['a','b']){
   const picker=by(id);
   for(const option of picker.options)option.disabled=hideDetail && option.value==='Wind/WheelDetail';
   if(hideDetail && picker.value==='Wind/WheelDetail')picker.value='Wind/Clear';
 }
''')
    html=html.replace('川底の比較','湖面の比較').replace('サイナスの川　地面と影の比較','サイナスの湖　水の見え方').replace('1600×900','1440×810')
    html=html.replace('全景の明るさや葉の揺れも変わるため、石の輪郭と接地影に注目してください。','同じ地図とカメラで撮影。波の時刻は異なります。').replace("if(Object.keys(sources).length>3)by('a').selectedIndex=2;","")
if bars:
    html=html.replace('地面と影の比較','砂利の分布比較')
if ridge:
    html=html.replace("if(Object.keys(sources).length>3)by('a').selectedIndex=2;","")
    html=html.replace('川底の比較','山肌の比較').replace('サイナスの川　地面と影の比較','第1章　遠景の山肌').replace('1600×900','1440×810')
if edge:
    html=html.replace("if(Object.keys(sources).length>3)by('a').selectedIndex=2;","")
    html=html.replace('サイナスの川　地面と影の比較','サイナスの川　砂利と林床の比較').replace('1600×900','1440×810').replace('全景の明るさや葉の揺れも変わるため、石の輪郭と接地影に注目してください。','同じカメラで撮影。草の揺れや影は時刻によって変わります。')
if wheel:
    html=html.replace('湖面の比較','車輪の比較').replace('サイナスの湖　水の見え方','湖の赤い車輪　塗装と破損')
(root/('Wheel.html' if wheel else 'Bars.html' if bars else 'Compare.html')).write_text(html.replace('SHOTS',json.dumps(shots)).replace('SOURCES',json.dumps(sources)),encoding='utf8')
