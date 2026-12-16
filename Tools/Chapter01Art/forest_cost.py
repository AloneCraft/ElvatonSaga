"""同じ地図で得られた撮影時間と画像を視点ごとに照合する。"""
from pathlib import Path
import json
from html import escape

VIEWS={'Walk':'林内','Trail':'城方向','Bank':'川岸','Moss':'シダ','Canopy':'樹冠'}
MODES={'Off':'追加の林床なし','Floor':'林床あり','Fern':'シダ18%・色補正','Tree':'さらに樹木10%','Fine':'樹木25%','FineOff':'樹木25%・追加の林床なし','Tint':'林床あり・色補正'}

def read(root,folder,modes,views):
    path=root/folder
    data=(path/'report.txt').read_text(encoding='utf8').splitlines()
    if data[-1]!='撮影終了' or any('Traceback' in line for line in data):raise ValueError(folder)
    digest,=[line.split()[1] for line in data if line.startswith('地図 ')]
    poses=json.loads((path/'poses.json').read_text(encoding='utf8'))
    rows={}
    for line in data:
        if not line.startswith('所要ミリ秒 '):continue
        _,mode,view,n,med,p95=line.split()
        src=folder+'/'+mode+view+'.png'
        if (mode,view) in rows or int(n)!=120 or not 0<float(med)<=float(p95):raise ValueError(line)
        if not (root/src).is_file():raise FileNotFoundError(src)
        rows[mode,view]=(med,p95,src)
    if set(rows)!={(m,v) for m in modes for v in views}:raise ValueError('欠測または別の撮影条件')
    return (digest,poses),rows

def build(root):
    common,base=read(root,'Cost',('Off','Floor','Fern','Tree','Fine','FineOff'),list(VIEWS)[:3])
    compare,high=read(root,'Nanite',('Off','Floor','Tint'),VIEWS)
    if common!=compare:raise ValueError('地図またはカメラの不一致')
    html=['<!doctype html><meta charset="utf-8"><title>W1 林床の撮影時間</title>',
          '<style>body{max-width:1500px;margin:auto;padding:2rem;background:#171d19;color:#eee;font:16px sans-serif}img{width:100%}figure{margin:6px}section{display:grid;grid-template-columns:1fr 1fr;gap:1rem}figcaption{margin-bottom:6px}</style>',
          '<h1>W1　林床の撮影時間と画質</h1><p>UEエディターの非表示撮影。1440×810、各条件で80フレーム経過後の120フレーム。中央値 / 95パーセンタイルをミリ秒で表示。ゲーム中のフレーム時間やGPU単体の値とは異なる。画像をクリックすると原寸で開く。</p>',
          '<p>SM5の比率は代替メッシュの三角形数の目標。SM6は既存メッシュの設定を維持。各条件は1回ずつ。シェーダー準備や読み込みの影響を含む可能性がある。</p>',escape(common[0])]
    for view,name in VIEWS.items():
        html.append(f'<h2>{name}</h2><section>')
        for mode,title in MODES.items():
            for api,rows in [('SM5',base),('SM6',high)]:
                if (mode,view) not in rows:continue
                median,tail,src=rows[mode,view]
                html.append(f'<figure><figcaption>{api}　{title}　{median} / {tail} ms</figcaption><a href="{src}"><img loading="lazy" src="{src}" alt="{name} {title}"></a></figure>')
        html.append('</section>')
    (root/'Cost.html').write_text('\n'.join(html),encoding='utf8')

if __name__=='__main__':
    build(Path(__file__).resolve().parents[2]/'Work/Screens/Forest')
