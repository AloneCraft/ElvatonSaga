"""UEで実際に評価したカメラから抽出した静止画だけを時刻に沿って表示する。"""
import json
from pathlib import Path

tools=Path(__file__).resolve().parent
root=tools.parents[1]/'Work/Screens/GroundLab'
config=json.loads((tools/'morning_shots.json').read_text(encoding='utf8'))
data={}
for version in ('Reload','Colony','Leaf','Wood','Rebuilt','Riparian','RiparianReload','Outcrops','Cascade','SandRelief','Rapids','CoarseSand','Inventory','Fresh','FreshReload','GravelBands','GradedGrit','Crags','Ridge','Debris','DebrisReload','LakeSave','LakeVerify'):
    folder=root/version/'Cinema'
    if not (folder/'complete.txt').is_file():continue
    frames=[json.loads(l) for l in (folder/'frames.jsonl').read_text(encoding='utf8').splitlines()]
    timeline=[]
    for scene in config['sequences']:
        start=0
        for shot in scene['shots']:
            length=shot['keys'][-1][0]
            for offset in sorted({*range(0,length,8),length-1}):
                item=frames[len(timeline)]
                if (item['sequence'],item['frame'],item['title'],item['source'])!=(scene['asset'],start+offset,shot['name'],'cut'):
                    raise ValueError(item)
                file=folder/(item['sequence']+'_%03d.png'%item['frame'])
                with file.open('rb') as f:
                    if f.read(8)!=bytes.fromhex('89504e470d0a1a0a'):raise ValueError(file)
                item['file']=file.relative_to(root).as_posix()
                timeline.append(item)
            start+=length
    if len(timeline)!=len(frames):raise ValueError(version)
    data[version]=timeline
if not data:raise ValueError('全カットの撮影結果がありません')
html="""<!DOCTYPE html><html lang="ja"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>舟の出ない朝　演出プレビュー</title>
<style>
body{background:#101815;color:#edeae0;margin:3vh auto;width:min(94vw,1280px);font:16px/1.5 system-ui}
h1{font:normal 26px serif;margin:0}small{color:#a4b9b3}img{display:block;width:100%;aspect-ratio:16/9;object-fit:contain;background:black}
nav,header{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin:.7rem 0}
select,button{cursor:pointer;color:inherit;padding:.52rem .78rem;border-radius:5px;background:#223730;border:1px solid #476555;font:inherit}
button[aria-current=true],#play{background:#e8cc91;color:#17251d}input{flex:1;accent-color:#e8cc91;min-width:160px}
#meta{margin-left:auto;font-variant-numeric:tabular-nums}#shot{font:normal 20px serif}
</style><small>ELVATON SAGA　 /　 第1章</small>
<header><h1>舟の出ない朝</h1><select id="version" aria-label="撮影時の設定"></select><span id="meta"></span></header>
<img id="picture" alt="演出の撮影結果"><nav><button id="play">再生</button><button id="back">前へ</button><input aria-label="コマ送り" id="range" type="range" min="0" value="0"><button id="next">次へ</button><span id="shot"></span></nav>
<nav id="cuts"></nav><small>UE5.8で撮影した連続画像を毎秒約3枚で表示します。市場と渡し場は別々のイベントです。実際のゲーム進行やスキップは含みません。</small>
<script>
const data=DATA,by=id=>document.getElementById(id),sel=by('version'),bar=by('range');
const names={Reload:'初回撮影',Colony:'下草・川砂利を追加',Leaf:'葉の高さと光を調整',Wood:'板と籠の質感を調整',Rebuilt:'再生成後',Riparian:'砂利と河畔林',RiparianReload:'河畔林の再読込',Outcrops:'岩の高低差',Cascade:'上流と岩肌',SandRelief:'砂の起伏',Rapids:'急流と砂8cm',CoarseSand:'急流と砂16cm',Inventory:'16cm再読込',Fresh:'最新データで全生成',FreshReload:'全生成後の再読込',GravelBands:'砂利の帯',GradedGrit:'細粒と傾き',Crags:'岩壁と砂の濃淡',Ridge:'上流の岩肌',Debris:'山崩れの土砂',DebrisReload:'山崩れの再読込',LakeSave:'湖面の保存',LakeVerify:'湖面の再読込'};
for(const key of Object.keys(data))sel.add(new Option(names[key],key));
sel.selectedIndex=sel.options.length-1;
const list=()=>data[sel.value],current=()=>list()[Number(bar.value)];
bar.max=list().length-1;
let timer;
function stop(){clearTimeout(timer);timer=null;by('play').textContent='再生'}
function draw(){
 const f=current();by('picture').src=f.file;by('shot').textContent=f.title;
 by('meta').textContent=(f.sequence.endsWith('Morning')?'市場口':'渡し場')+'　'+(f.frame/24).toFixed(2)+' 秒　'+f.lens+' mm　焦点 '+Math.round(f.focus_cm)+' cm';
 for(const b of by('cuts').children)b.setAttribute('aria-current',b.textContent===f.title);
}
function seek(i){stop();bar.value=i;draw()}
function run(){
 by('play').textContent='停止';const i=Number(bar.value),a=current(),b=list()[i+1];
 const delay=b&&a.sequence===b.sequence?(b.frame-a.frame)*1000/24:600;
 timer=setTimeout(()=>{if(!b)return stop();bar.value=i+1;draw();run()},delay);
}
list().forEach((f,i)=>{if(i&&list()[i-1].title===f.title)return;const b=document.createElement('button');b.textContent=f.title;b.onclick=()=>seek(i);by('cuts').append(b)});
by('play').onclick=()=>{if(timer)return stop();if(bar.value===bar.max)seek(0);run()};
by('back').onclick=()=>seek(Number(bar.value)-1);by('next').onclick=()=>seek(Number(bar.value)+1);
sel.onchange=draw;bar.oninput=()=>seek(bar.value);draw();
</script></html>"""
(root/'Cinema.html').write_text(html.replace('DATA',json.dumps(data,ensure_ascii=False)),encoding='utf8')
print({k:len(v) for k,v in data.items()})
