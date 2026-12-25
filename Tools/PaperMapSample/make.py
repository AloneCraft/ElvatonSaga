# 紙の地図 2 枚の見本を描く（DEC-450）。リポジトリの根元で流す：python -X utf8 Tools/PaperMapSample/make.py
# 出力は Work/PaperMapSample/。絵にするのは shot.sh（Edge を画面なしで使う）。字体は ExternalFonts/YujiBoku-Regular.ttf。
# south.html が南の地図の描き方。世界地図は、それを下の置きかえで描き替える。
import json,glob,base64,os,shutil
HERE='Tools/PaperMapSample/'; OUT='Work/PaperMapSample/'; os.makedirs(OUT,exist_ok=True)
shutil.copy('ExternalFonts/YujiBoku-Regular.ttf',OUT)
def data(world,out,mask=None):
    D='WorldData/%s/'%world; b=mask or open(D+'terrain_mask.evsmask','rb').read()[16:]
    N=int(len(b)**.5); k=N//1024; m=b''.join(b[y*N:(y+1)*N:k] for y in range(0,N,k))
    T=[json.load(open(f,encoding='utf-8-sig')) for f in sorted(glob.glob(D+'towns/*.json'))]
    mp={'towns':[(t['id'],t['name'],t['center']['x'],t['center']['y'],t['radiusM']) for t in T],'roads':[(c['fromTown'],c['toTown'],[(w['x'],w['y']) for w in c['waypoints']]) for c in json.load(open(D+'roads.json',encoding='utf-8-sig'))['connections']]}
    riv=[[(p['x'],p['y']) for p in r['points']] for r in json.load(open(D+'sketch.json',encoding='utf-8-sig'))['rivers']]
    open(OUT+out,'w',encoding='utf8').write('const map=%s;const RIV=%s;const MASK="%s";'%(json.dumps(mp,ensure_ascii=False),json.dumps(riv),base64.b64encode(m).decode()))
data('W1','south.js')
raw='Work/WorldPlan/world_plan_mask.raw'   # 雪の分類は、ここにだけある（Tools/WorldPlan/run.ps1 が作る）
if not os.path.exists(raw): print('雪の土地は平地の色になる：先に Tools/WorldPlan/run.ps1 を流すと白くなる')
data('W2','world.js',open(raw,'rb').read() if os.path.exists(raw) else None)
s=open(HERE+'south.html',encoding='utf8').read()
def r(a,b,n=1):
    global s
    assert s.count(a)>=1 and (n==0 or s.count(a)==n),(s.count(a),a[:80]); s=s.replace(a,b)
def cut(a,b,new):
    global s
    i=s.index(a); j=s.index(b,i); s=s[:i]+new+s[j:]
r('<script src=south.js></script>','<script src=world.js></script>')
r('8064','16128',0)
r('let seed=11','let seed=23')
r("const INK='#4b3126',CREAM='#f1e3bd'","const INK='#2f3140',CREAM='#f7f1dd'")
r('land=F(c=>c===1||c===2?0:1,2)','land=F(c=>c===1||c===2?0:1,1)'); r('wide=F(c=>c===1||c===2?0:1,12)','wide=F(c=>c===1||c===2?0:1,9),snow=F(c=>c===10?1:0,2)')
for k in ('mt=F(c=>c===5||c===6?1:0,2)','hi=F(c=>c===6?1:0,2)','fo=F(c=>c===4?1:0,2)','sa=F(c=>c===7?1:0,3)'): r(k,k[:-2]+'1)')
# 色：明るい紙に、うすい水彩
r('let c=[236,219,178];','let c=[247,242,227];')
r('c=mix3([104,160,176],[136,184,186],sm(0,.5,w));c=mix3(c,[196,212,176],sm(.2,.5,L)*.75);const t=pen*34+blot*46+gr*12;','c=mix3([171,204,216],[140,186,206],sm(0,.6,w));c=mix3(c,[104,158,188],sm(.12,.5,L)*.7);const t=pen*9+blot*30+gr*6;')
r('c=mix3([222,208,126],[199,195,98],sm(.5,.95,w));','c=mix3([236,228,178],[214,218,150],sm(.5,.95,w));')
r('[132,140,66]','[150,176,110]'); r('[217,158,80]','[236,200,128]'); r('[196,152,126]','[206,186,160]'); r('[164,114,98]','[178,156,140]')
r('const t=pen*30+blot*50+gr*14;c=[c[0]+t,c[1]+t,c[2]+t*.8]}','c=mix3(c,[250,251,252],sm(.3,.6,at(snow,wx,wy)));const t=pen*9+blot*26+gr*6;c=[c[0]+t,c[1]+t,c[2]+t*.9]}')
r('t=1.3+vn(x/22,y/22,41)*1.5','t=.9+vn(x/22,y/22,41)*.9'); r('[72,46,34]','[44,48,66]')
r("line(wob,8.5,INK,.75);line(wob,5.6,'#e9d58e',1)","for(let i=0;i+3<wob.length;i+=6)line(wob.slice(i,i+4),2.2,'#8c3b30',.9)")
r("line(s,9,INK,.8);line(s,5.5,'#7fb0b6')","line(s,3.2,'#4d86a6',.95)")
r('at(land,a,b)>.8&&at(mt,a,b)<.2','at(land,a,b)>.8&&at(snow,a,b)<.1&&at(mt,a,b)<.2'); r("'#5e6a34',.8","'#7d8f5a',.6")
# 山と木は小さく
r('y+=13)for(let x=X0;x<W-B1;x+=17)','y+=9)for(let x=X0;x<W-B1;x+=12)'); r('at(land,a,b)>.7&&!near(a,b,40)&&!onRoad(a,b-4)','at(land,a,b)>.7&&!near(a,b,17)&&!onRoad(a,b-4)')
r('y+=23)for(let x=X0-10;x<W-B1+10;x+=32)','y+=15)for(let x=X0-10;x<W-B1+10;x+=21)'); r('!near(a,b,50)&&!onRoad(a,b-14)&&!onRoad(a,b-2)','!near(a,b,19)&&!onRoad(a,b-7)')
r('b+26','b+15'); r('b-26','b-15'); r('a+26','a+17'); r('a-26','a-17')
r('const r=6+R()*3,q=R()*16','const r=4+R()*2,q=R()*16'); r('rgb(118+q,126+q,58+q*.6)','rgb(122+q,152+q,92+q*.6)'); r("g.lineWidth=1.25;g.globalAlpha=.8","g.lineWidth=.9;g.globalAlpha=.75"); r("'#4f5a26'","'#587a48'")
cut('const w=(big?25:20)+R()*9,h=(big?44:25)+R()*(big?20:12)',',n=big','const w=(big?16:13)+R()*5,h=(big?27:15)+R()*(big?12:7)')
r('J(3.4)','J(2)',0); r('J(2.5)','J(1.5)',0)
r('rgb(219+q,178+q,146+q)','rgb(240+q,230+q,212+q)'); r('rgb(188+q,138+q,116+q)','rgb(214+q,196+q,174+q)'); r('rgb(134+q,88+q,80+q)','rgb(150+q,132+q,124+q)')
r('line([...Lp,top],1.9);line([top,...Rp.slice().reverse()],2.1);','line([...Lp,top],1.2);line([top,...Rp.slice().reverse()],1.4);'); r('line(rid,1.5,INK,.9)','line(rid,1,INK,.8)')
r('(big?9:6)','(big?6:4)'); r('yy+7+R()*9]],1.15','yy+4+R()*5]],.9'); r('yy+6+R()*6]],1.1','yy+4+R()*3]],.8')
# 羅針盤から海へ伸びる線（新しい海図の印）。陸には引かない
cut('// ---- 5 波 ----','// ---- 6 雲','''// ---- 5 羅針の線と波 ----
{const cx=X0+.155*MW,cy=Y0+.815*MH;for(let i=0;i<32;i++){const a=i*Math.PI/16;let q=[];for(let t=70;t<2600;t+=7){const x=cx+Math.sin(a)*t,y=cy-Math.cos(a)*t;if(x>X0&&x<W-B1&&y>Y0&&y<H-B1&&at(land,x,y)<.1)q.push([x,y]);else{if(q.length>1)line(q,i%4?1:1.5,'#55718a',i%4?.32:.5);q=[]}}if(q.length>1)line(q,i%4?1:1.5,'#55718a',i%4?.32:.5)}}
for(let i=0;i<330;i++){const x=X0+R()*MW,y=Y0+R()*MH;if(at(wide,x,y)<.04){const s=.5+R()*.35;g.globalAlpha=.45;g.strokeStyle='#3d6f8c';g.lineWidth=1.2;g.beginPath();g.moveTo(x-14*s,y);g.quadraticCurveTo(x-7*s,y-7*s,x,y);g.quadraticCurveTo(x+7*s,y-7*s,x+14*s,y);g.stroke();g.globalAlpha=1}}
''')
# 雲は四隅にだけ
cut('for(let y=Y0;y<H-B1;y+=29)','pf.sort',"""for(const q of[[0,0,1.5],[1,0,1.2],[0,1,1.6],[1,1,.75]]){for(let i=0;i<34;i++){const a=R()*1.57,r=Math.pow(R(),.7),x=X0+q[0]*MW+(q[0]?-1:1)*Math.cos(a)*r*120*q[2],y=Y0+q[1]*MH+(q[1]?-1:1)*Math.sin(a)*r*78*q[2];if(at(land,clamp(x,X0+1,W-B1-1),clamp(y,Y0+1,H-B1-1))<.1)pf.push([x,y,200-r*150])}}
""")
r('rgb(238+q,224+q,178+q)','rgb(236+q,238+q,236+q)'); r("'#8a6a48'","'#6a7690'"); r('rgb(248,240,208,.85)','rgb(255,255,252,.9)'); r("'#a98a5c'","'#8d98ac'")
# 町：小さな絵と、札の無い文字
r("castle(t.x,t.y+8,1.12)","castle(t.x,t.y+4,.52)")
r("house(t.x-13,t.y+1,.95,'#a5503c');house(t.x+13,t.y+2,.9,'#8d6a4a');house(t.x,t.y+9,1.05,'#b5653f')","house(t.x-6,t.y+2,.55,'#b9503c');house(t.x+6,t.y+4,.6,'#c4663f')")
r('[t.x-34,t.y-48,t.x+34,t.y+10]:[t.x-26,t.y-24,t.x+26,t.y+10]','[t.x-15,t.y-26,t.x+15,t.y+6]:[t.x-14,t.y-9,t.x+14,t.y+6]')
cut("for(const t of TW){g.font='29px Y'",'// ---- 8',"""for(const t of TW){g.font='28px Y';const w=g.measureText(t.n).width,h=28;let best=null;for(const[a,b]of[[0,20],[0,t.castle?-39:-23],[w/2+18,-2],[-w/2-18,-2],[w/2+8,17],[-w/2-8,17],[w/2+10,-21],[-w/2-10,-21],[w/2+26,28],[-w/2-26,28]]){const x=clamp(t.x+a,X0+w/2+8,W-B1-w/2-8),y=t.y+b,bx=[x-w/2-3,y-h/2,x+w/2+3,y+h/2],fold=[W/3,W*2/3].some(f=>bx[0]<f+4&&bx[2]>f-4)||[H/3,H*2/3].some(f=>bx[1]<f+4&&bx[3]>f-4),c=hit(bx)+Math.hypot(a,b)*.2+(fold?40:0);if(!best||c<best.c)best={c,x,y,bx}}
 boxes.push(best.bx);g.textAlign='center';g.textBaseline='middle';g.lineWidth=6;g.strokeStyle='rgba(250,246,232,.93)';g.strokeText(t.n,best.x,best.y);g.fillStyle='#1d1c2a';g.fillText(t.n,best.x,best.y)}
""")
r('const boxes=[];','const boxes=[[X0+.733*MW-330,H-B1-112,X0+.733*MW+330,H],[X0+.47*MW-330,0,X0+.47*MW+330,Y0+110]];')
r('const x=X0+.335*MW,y=Y0+.835*MH,r=104','const x=X0+.155*MW,y=Y0+.815*MH,r=92')
for a,b in (("'#dfc58a'","'#e8e2cc'"),("'#7f8d6a'","'#4d6f8c'"),("'#e2c98f'","'#efe8d2'"),("'#f0dfb2'","'#fbf7ea'"),("'#8db6b4'","'#a9cbd8'"),("'#dfe0b8'","'#eef4f4'")): r(a,b,0)
r("ship(x-4,y+26,1.12)","ship(x-4,y+24,1)")
# 枠：白黒の目盛り
r("g.fillStyle='rgba(112,94,80,.72)';g.fill('evenodd');g.restore();","g.fillStyle='#efe9d6';g.fill('evenodd');const u0=B0+9,u1=B1-14,nx=36,ny=26;g.fillStyle='#39405a';for(let i=0;i<nx;i++)for(const y of[u0,H-u1]){const L=(W-2*u1)/nx,yy=y===u0?u0:H-u1;g.fillRect(u1+i*L,yy+(i%2?0:(u1-u0)/2),L,(u1-u0)/2)}for(let i=0;i<ny;i++)for(const x of[u0,W-u1]){const L=(H-2*u1)/ny;g.fillRect(x+(i%2?0:(u1-u0)/2),u1+i*L,(u1-u0)/2,L)}g.restore();")
r('wob(B0,3.6);wob(B0+7,1.5);wob(B1-12,2.2);wob(B1,3.4)','wob(B0,2.6);wob(B0+8,1.4);wob(B1-13,1.4);wob(B1,2.8)')
# 題の帯：上に北、下に南
cut('// ---- 10 題の巻物','// ---- 11 紙',"""// ---- 10 地方の名の帯 ----
for(const[txt,fx,y,w]of[['北オフェーリア',.47,Y0+58,520],['南オフェーリア',.733,H-B1-58,520]]){const x=X0+fx*MW,h=84,l=x-w/2,r=x+w/2,t=y-h/2,b=y+h/2;
 for(const q of[-1,1]){const X=q<0?l:r;poly([[X-q*18,t+14],[X+q*58,t+18],[X+q*40,y+16],[X+q*62,b+16],[X-q*18,b+12]],'#b9c6cf',2);poly([[X-q*18,b+12],[X-q*18,b-2],[X,b-2]],'#7f8fa0',1.6)}
 g.beginPath();g.moveTo(l,t+3);g.quadraticCurveTo(x,t-9,r,t+3);g.lineTo(r,b+1);g.quadraticCurveTo(x,b-11,l,b+1);g.closePath();g.fillStyle='#fbf8ec';g.fill();g.strokeStyle=INK;g.lineWidth=2.4;g.stroke();
 g.beginPath();g.moveTo(l+8,t+9);g.quadraticCurveTo(x,t-2,r-8,t+9);g.moveTo(l+8,b-6);g.quadraticCurveTo(x,b-17,r-8,b-6);g.lineWidth=1;g.stroke();
 g.font='56px Y';g.textAlign='center';g.textBaseline='middle';g.fillStyle='#1d1c2a';g.fillText(txt,x,y-3)}
""")
# 紙：すき目のある白い紙。折り目は縦 2・横 2、鋭く、破れない
cut('// ---- 11 紙','// ---- 12',"""// ---- 11 紙：すき目、折り目（縦 2・横 2） ----
const FX=[W/3,W*2/3],FY=[H/3,H*2/3],src=g.getImageData(0,0,W,H),s=src.data;
for(let y=0;y<H;y++)for(let x=0;x<W;x++){const k=(y*W+x)*4;
 const st=fb(x/420,y/420,181,3),ed=Math.min(x,y,W-x,H-y),laid=Math.sin(y*1.26+vn(x/90,y/60,190)*1.2)*2.1,chain=Math.exp(-Math.pow(((x+vn(y/200,1,191)*4)%74)-37,2)/2.4)*-5,fl=(vn(x/2,y/2,183)-.5)*5+(hs(x,y,184)>.9993?-26:0);
 const m=1-.05*sm(.5,.85,st)-.075*sm(70,0,ed);
 let c=[s[k],s[k+1],s[k+2]];c=[c[0]*mix(1,m,.7)*.995+laid+chain+fl,c[1]*m*.988+laid+chain+fl,c[2]*mix(1,m,1.35)*.955+laid+chain+fl];
 let sh=0,wear=0;const px=[0,1,2].findIndex(i=>x<(FX[i]??1e9)),py=[0,1,2].findIndex(i=>y<(FY[i]??1e9));
 const cr=(dd,sg,al,id)=>{const a=Math.abs(dd),q=dd<0?-1:1;sh+=-sg*q*(.115*Math.exp(-a/5)+.05*Math.exp(-a/120));wear=Math.max(wear,sm(1.5,.2,a)*(.3+.4*vn(al/30,id,197)),sm(3.6,0,a)*sm(.6,.8,fb(al/16,id*9,199,2))*.55)};
 for(let i=0;i<2;i++){const dd=x-FX[i]-(vn(y/300,i,185)-.5)*2;if(Math.abs(dd)<500)cr(dd,(i?-1:1)*(py===1?-1:1),y,i)}
 for(let i=0;i<2;i++){const dd=y-FY[i]-(vn(x/300,i,186)-.5)*2;if(Math.abs(dd)<500)cr(dd,(i?-.8:.8)*(px===1?-1:1),x,i+4)}
 for(const X of FX)for(const Y of FY){const q=Math.hypot(x-X,y-Y);wear=Math.max(wear,sm(9+vn(x/3,y/3,201)*6,2,q)*.75)}
 const cx=(fb((x+4)/330,y/330,211)-fb((x-4)/330,y/330,211))*2.2;sh+=clamp(cx,-.05,.05);
 // 縁：まっすぐ切った紙。角はすこし丸い。右下の角に小さな折れ
 const R0=9,ax=Math.max(0,R0-Math.min(x,W-1-x)),ay=Math.max(0,R0-Math.min(y,H-1-y));let e=Math.min(ed,ax&&ay?R0-Math.hypot(ax,ay):99)-1-(vn((x+y)/50,3,203))*1.2,al=sm(-.7,.7,e);
 const dog=(W-x)+(H-y)*1.15-96;if(dog<0)sh+=.07;sh-=.13*Math.exp(-Math.abs(dog)/3);
 c=mix3(c,[250,246,234],clamp(wear)*.85);c=mix3(c,[255,252,242],sm(3.5,0,e)*.5);
 const z=1+sh;d[k]=c[0]*z;d[k+1]=c[1]*z;d[k+2]=c[2]*z;d[k+3]=al*255}
g.putImageData(im,0,0);
""")
# 紙だけの画（机なし）も出せるように
def paper(t):
    a='q.putImageData(bi,0,0);'; assert t.count(a)==1
    t=t.replace(a,'if(!location.hash)q.putImageData(bi,0,0);').replace('body{margin:0;background:#000}','body{margin:0}')
    return t.replace("q.shadowColor='rgba(0,0,0,.62)'","if(!location.hash)q.shadowColor='rgba(0,0,0,.62)'")
open(OUT+'south.html','w',encoding='utf8').write(paper(open(HERE+'south.html',encoding='utf8').read()))
open(OUT+'world.html','w',encoding='utf8').write(paper(s))
