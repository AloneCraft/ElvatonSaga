"""川砂利の配置費用の比較。可視性や距離による削減前のLOD0合計で、実描画の計測ではない。"""
import csv
from collections import Counter
from pathlib import Path
from ground_chapter import read
from ground_colony import grouped
from paint_masks import PaintState


def report(tools):
    screens=tools.parents[1]/'Work/Screens'
    registry=tools/'Registration'
    state=read(registry/'W1PaintState.json')['data']
    layers=PaintState.restore(state).applied
    sizes={}
    for line in (screens/'RiverLight/20261216-030230/record.txt').read_text(encoding='utf-8-sig').splitlines():
        if line.startswith('SM_Evs') and 'BoxSphereBounds' in line:
            sizes[line.split()[0]]=int(line.split()[-3])
    with (screens/'W1Merge/Assets.csv').open(encoding='utf-8-sig') as file:
        row,=[row for row in csv.reader(file) if row[0].endswith('SM_HovsBeachRock.uasset')]
        sizes['SM_HovsBeachRock']=int(row[5])
    with (screens/'GroundLab/GravelCost.csv').open('w',encoding='utf-8-sig',newline='') as file:
        out=csv.writer(file)
        out.writerow(['比較','種類','配置個数','単体LOD0','全配置LOD0（推定）'])
        for name,fines,graded in [('FreshReload',False,False),('GravelBands',True,False),('GradedGrit',True,True),('Crags',True,True)]:
            counts=Counter(key.split('/')[-1] for key,*_ in grouped(state['geometry'],layers,registry,True,fines,graded,name=='Crags') if 'Plants/' not in key)
            total=0
            for key,count in sorted(counts.items()):
                total+=count*sizes[key]
                out.writerow([name,key,count,sizes[key],count*sizes[key]])
            out.writerow([name,'合計',sum(counts.values()),'',total])
            print(name,sum(counts.values()),total)


if __name__=='__main__':
    report(Path(__file__).resolve().parent)
