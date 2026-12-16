"""同じW1・同じカメラで比較した林床の画像を並べる。"""
from pathlib import Path
import json

def compare(root):
    groups=[('Leaves','Before','既存のW1'),('Shade','Grove','林床を追加'),('Shade','Detail','シダの輪郭'),('Shade','Shade','シダの色'),('Crown','Crown','枝と葉の輪郭')]
    cameras=json.loads((root/'Shade/poses.json').read_text())
    page=['<!doctype html><meta charset="utf-8"><title>川沿いの林</title><style>body{background:#17201b;color:#fff;font:16px sans-serif}img{width:100%}figure{margin:6px}section{display:grid;grid-template-columns:1fr 1fr}</style><h1>川沿いの林　同一視点での比較</h1><p>検証コピーのUE5描画。画像を選ぶと原寸で開きます。</p>']
    for view in cameras:
        page.append(f'<h2>{view}</h2><section>')
        for folder,mode,title in groups:
            if cameras!=json.loads((root/folder/'poses.json').read_text()):raise ValueError(folder)
            src=f'{folder}/{mode}{view}.png'
            if not (root/src).is_file():raise FileNotFoundError(src)
            page.append(f'<figure><figcaption>{title}</figcaption><a href="{src}"><img loading="lazy" src="{src}" alt="{title}"></a></figure>')
        page.append('</section>')
    (root/'Compare.html').write_text('\n'.join(page),encoding='utf8')

if __name__=='__main__':
    compare(Path(__file__).resolve().parents[2]/'Work/Screens/Forest')
