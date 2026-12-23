import json
from collections import deque
N=2048
pl=json.load(open('Tools/WorldPlan/data/w2_places.json',encoding='utf-8-sig'))
want=[p for p in pl if p['kind']=='n' or p['name'] in ('メモル','アドル','ベタ','旅立ちの洞窟（北の口）','守りの洞窟')]
for f in ['world_plan_mask_base.raw','world_plan_mask.raw']:
    M=open('Work/WorldPlan/'+f,'rb').read()
    for label,ok in [('高い山は通れない',{3,4,5,7,8,9,10}),('山も通れない',{3,4,7,8,9,10})]:
        comp=[0]*(N*N); c=0; res={}
        for p in want:
            x,y=int(p['u']*N),int(p['v']*N)
            near=[(dx*dx+dy*dy,(y+dy)*N+x+dx) for dy in range(-12,13) for dx in range(-12,13) if M[(y+dy)*N+x+dx] in ok]
            if not near: res[p['name']]='足場なし'; continue
            s=min(near)[1]
            if not comp[s]:
                c+=1; comp[s]=c; q=deque([s])
                while q:
                    i=q.popleft()
                    for j in (i-1,i+1,i-N,i+N):
                        if 0<=j<N*N and not comp[j] and M[j] in ok: comp[j]=c; q.append(j)
            res[p['name']]=comp[s]
        print(f,label,res)
    print('海岸線が同じ', all((a==1)==(b==1) for a,b in zip(open('Work/WorldPlan/world_plan_mask_base.raw','rb').read(),M)))
