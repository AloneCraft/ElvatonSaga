// 紙の地図の描き方（DEC-450）。make.py が作るページの中で動く。JOB（世界のデータと大きさ）は make.py が渡す。
// 座標はすべて、横 2400 の紙の上の長さ。出す絵の細かさ（倍率 Z）を変えても、配置・乱れ方・乱数の順番は変わらない。
'use strict';
const WORLD=JOB.style==='world';
// 2 枚の違い。左が南オフェーリア全図、右が世界地図
const pick=(south,world)=>WORLD?world:south;
// 紙の大きさ（A4・B5 と同じ横縦の比）
const W=2400,H=1697,B0=40,B1=86;                  // B0：外の線まで、B1：地図の始まりまで
const Z=JOB.width/W,PW=JOB.width,PH=JOB.height;   // Z：倍率、PW・PH：出す絵の画素の数
const LX=i=>(i+.5)/Z-.5;                          // 出す絵の画素 → 紙の上の長さ（倍率 1 なら同じ数）
const X0=B1,Y0=B1,MW=W-2*B1,MH=H-2*B1,N=1024;
const raw=Uint8Array.from(atob(JOB.mask),c=>c.charCodeAt(0)); // 地形の分類。10 は雪
let seed=pick(11,23);const R=()=>(seed=(seed*16807)%2147483647)/2147483647,J=a=>(R()-.5)*2*a;
const clamp=(v,a=0,b=1)=>v<a?a:v>b?b:v,mix=(a,b,t)=>a+(b-a)*t,mix3=(a,b,t)=>[mix(a[0],b[0],t),mix(a[1],b[1],t),mix(a[2],b[2],t)],sm=(a,b,x)=>{x=clamp((x-a)/(b-a));return x*x*(3-2*x)};
// 格子の乱れ
const hs=(x,y,s)=>{let h=Math.imul(x,374761393)^Math.imul(y,668265263)^Math.imul(s,1274126177);h=Math.imul(h^(h>>>13),1274126177);return((h^(h>>>16))>>>0)/4294967296};
const vn=(x,y,s)=>{const xi=Math.floor(x),yi=Math.floor(y);let u=x-xi,v=y-yi;u=u*u*(3-2*u);v=v*v*(3-2*v);return mix(mix(hs(xi,yi,s),hs(xi+1,yi,s),u),mix(hs(xi,yi+1,s),hs(xi+1,yi+1,s),u),v)};
const fb=(x,y,s,o=3)=>{let a=0,k=.5,t=0;for(let i=0;i<o;i++){a+=k*vn(x,y,s+i);t+=k;x*=2.03;y*=2.03;k*=.5}return a/t};
function blur(a,r){let s=a;for(let q=0;q<4;q++){const o=new Float32Array(N*N),h=q%2===0;for(let j=0;j<N;j++){let t=0;const id=h?(i=>j*N+i):(i=>i*N+j);for(let i=-r;i<=r;i++)t+=s[id(clamp(i,0,N-1))];for(let i=0;i<N;i++){o[id(i)]=t/(2*r+1);t+=s[id(Math.min(N-1,i+r+1))]-s[id(Math.max(0,i-r))]}}s=o}return s}
const F=(f,r)=>blur(Float32Array.from(raw,f),r);
const B=pick(2,1),land=F(c=>c===1||c===2?0:1,B),wide=F(c=>c===1||c===2?0:1,pick(12,9)),mt=F(c=>c===5||c===6?1:0,B),hi=F(c=>c===6?1:0,B),fo=F(c=>c===4?1:0,B),sa=F(c=>c===7?1:0,pick(3,1)),snow=F(c=>c===10?1:0,2);
const smp=(f,u,v)=>{const x=clamp(u*N-.5,0,N-1.001),y=clamp(v*N-.5,0,N-1.001),i=x|0,j=y|0,a=x-i,b=y-j,k=j*N+i;return mix(mix(f[k],f[k+1],a),mix(f[k+N],f[k+N+1],a),b)};
const at=(f,px,py)=>smp(f,(px-X0)/MW,(py-Y0)/MH);
const P=(x,y)=>[X0+(y/JOB.sizeM+.5)*MW,Y0+(.5-x/JOB.sizeM)*MH]; // 世界（x が北、y が東）から紙へ
const cv=document.createElement('canvas');cv.width=PW;cv.height=PH;const g=cv.getContext('2d',{willReadFrequently:true});
const INK=pick('#4b3126','#2f3140'),CREAM=pick('#f1e3bd','#f7f1dd');
function paint(){
// ---- 1 色えんぴつと水彩の下塗り ----
const im=g.createImageData(PW,PH),d=im.data;
for(let j=0;j<PH;j++)for(let i=0;i<PW;i++){
 const x=LX(i),y=LX(j),k=(j*PW+i)*4;let c=pick([236,219,178],[247,242,227]);
 if(x>=X0&&x<W-B1&&y>=Y0&&y<H-B1){
  const wx=x+(fb(x/46,y/46,1)-.5)*20+(vn(x/9,y/9,5)-.5)*3,wy=y+(fb(x/46,y/46,9)-.5)*20+(vn(x/9,y/9,6)-.5)*3;
  const L=at(land,wx,wy),w=at(wide,wx,wy),m=at(mt,wx,wy),h=at(hi,wx,wy),f=at(fo,wx,wy),s=at(sa,wx,wy);
  const pen=(vn((x+y*.55)/2.1,(y-x*.55)/15,21)-.5),blot=fb(x/90,y/90,31)-.5,gr=vn(x,y,3)-.5;
  if(L<.5){
   if(WORLD){c=mix3([171,204,216],[140,186,206],sm(0,.6,w));c=mix3(c,[104,158,188],sm(.12,.5,L)*.7)}
   else{c=mix3([104,160,176],[136,184,186],sm(0,.5,w));c=mix3(c,[196,212,176],sm(.2,.5,L)*.75)}
   const t=pick(pen*34+blot*46+gr*12,pen*9+blot*30+gr*6);c=[c[0]+t,c[1]+t*.9,c[2]+t*.8]}
  else{
   c=mix3(pick([222,208,126],[236,228,178]),pick([199,195,98],[214,218,150]),sm(.5,.95,w));
   c=mix3(c,pick([132,140,66],[150,176,110]),sm(.3,.7,f));c=mix3(c,pick([217,158,80],[236,200,128]),sm(.3,.7,s));
   c=mix3(c,pick([196,152,126],[206,186,160]),sm(.35,.6,m)*.95);c=mix3(c,pick([164,114,98],[178,156,140]),sm(.35,.65,h)*.9);
   c=mix3(c,[250,251,252],sm(.3,.6,at(snow,wx,wy)));
   const t=pick(pen*30+blot*50+gr*14,pen*9+blot*26+gr*6);c=[c[0]+t,c[1]+t,c[2]+t*pick(.8,.9)]}
  const gx=(at(land,wx+2,wy)-at(land,wx-2,wy))/4,gy=(at(land,wx,wy+2)-at(land,wx,wy-2))/4,q=Math.hypot(gx,gy);
  if(q>.002){const e=(L-.5)/q,t=pick(1.3+vn(x/22,y/22,41)*1.5,.9+vn(x/22,y/22,41)*.9),a=sm(t+1,t-.6,Math.abs(e));c=mix3(c,pick([72,46,34],[44,48,66]),a*.92);const e2=Math.abs(e+9+vn(x/30,y/30,42)*3);if(vn(x/34,y/34,43)>.38)c=mix3(c,[84,96,96],sm(1.7,.4,e2)*.5)}
 }
 d[k]=c[0];d[k+1]=c[1];d[k+2]=c[2];d[k+3]=255}
g.putImageData(im,0,0);
g.scale(Z,Z);g.lineJoin=g.lineCap='round';
const line=(pts,w=1.6,c=INK,a=1)=>{g.globalAlpha=a;g.strokeStyle=c;g.lineWidth=w;g.beginPath();pts.forEach((p,i)=>i?g.lineTo(p[0],p[1]):g.moveTo(p[0],p[1]));g.stroke();g.globalAlpha=1};
const poly=(pts,f,w=1.6,c=INK)=>{g.beginPath();pts.forEach((p,i)=>i?g.lineTo(p[0],p[1]):g.moveTo(p[0],p[1]));g.closePath();if(f){g.fillStyle=f;g.fill()}if(w){g.strokeStyle=c;g.lineWidth=w;g.stroke()}};
const rgb=(r,q,b,a=1)=>`rgba(${r|0},${q|0},${b|0},${a})`;
g.save();g.beginPath();g.rect(X0,Y0,MW,MH);g.clip();
// ---- 2 町の場所（絵の部品がよける所） ----
const TW=JOB.towns.map(t=>{const p=P(t.x,t.y);return{n:t.name,castle:t.castle,x:p[0],y:p[1]}});
const near=(x,y,r)=>TW.some(t=>Math.hypot(t.x-x,(t.y-y)*1.2)<r);
// ---- 3 道と川 ----
const RP=new Set(),rk=(x,y)=>(x/16|0)*1000+(y/16|0);const onRoad=(x,y)=>{for(let i=-1;i<2;i++)for(let j=-1;j<2;j++)if(RP.has(rk(x+i*16,y+j*16)))return true;return false};
for(const q of JOB.roads){const s=[];for(let i=1;i<q.length;i++)for(let t=0;t<1;t+=.02){const a=P(...q[i-1]),b=P(...q[i]);s.push([mix(a[0],b[0],t),mix(a[1],b[1],t)])}
 const wob=s.map((p,i)=>{const e=Math.sin(Math.PI*i/s.length);return[p[0]+(fb(p[0]/70,p[1]/70,51)-.5)*90*e,p[1]+(fb(p[0]/70,p[1]/70,57)-.5)*90*e]});
 if(wob.filter(p=>at(land,p[0],p[1])<.5).length>wob.length*.04)continue;
 wob.forEach(p=>RP.add(rk(p[0],p[1])));
 if(WORLD)for(let i=0;i+3<wob.length;i+=6)line(wob.slice(i,i+4),2.2,'#8c3b30',.9);else{line(wob,8.5,INK,.75);line(wob,5.6,'#e9d58e',1)}}
for(const r of JOB.rivers){const q=[];for(let i=1;i<r.length;i++)for(let t=0;t<1;t+=.05)q.push(P(mix(r[i-1][0],r[i][0],t),mix(r[i-1][1],r[i][1],t)));const s=q.filter(p=>at(land,p[0],p[1])>.5).map(p=>[p[0]+(vn(p[1]/30,2,53)-.5)*16,p[1]]);if(s.length<2)continue;if(WORLD)line(s,3.2,'#4d86a6',.95);else{line(s,9,INK,.8);line(s,5.5,'#7fb0b6')}}
// ---- 4 草・砂・森・山 ----
for(let y=Y0;y<H-B1;y+=9)for(let x=X0;x<W-B1;x+=9){const a=x+J(5),b=y+J(5);if(at(sa,a,b)>.5&&!near(a,b,38)){g.fillStyle=rgb(120,72,34,.62);g.beginPath();g.arc(a,b,.9+R()*.9,0,7);g.fill();if(R()<.05)line([[a-7,b],[a-2,b-3],[a+4,b-1],[a+9,b-3]],1.1,INK,.55)}}
for(let y=Y0;y<H-B1;y+=34)for(let x=X0;x<W-B1;x+=34){const a=x+J(15),b=y+J(15);if(at(land,a,b)>.8&&at(snow,a,b)<.1&&at(mt,a,b)<.2&&at(fo,a,b)<.2&&at(sa,a,b)<.3&&!near(a,b,46)&&R()<.55){for(let i=-1;i<2;i++)line([[a+i*3,b],[a+i*5,b-5-R()*3]],1.2,pick('#5e6a34','#7d8f5a'),pick(.8,.6))}}
const items=[],NT=pick(40,17),NM=pick(50,19),E1=pick(26,15),E2=pick(26,17);
for(let y=Y0-6;y<H-B1+12;y+=pick(13,9))for(let x=X0;x<W-B1;x+=pick(17,12)){const a=x+J(6),b=y+J(5);if(at(fo,a,b)>.52&&at(mt,a,b)<.45&&at(land,a,b)>.7&&!near(a,b,NT)&&!onRoad(a,b-4))items.push([b,0,a])}
for(let y=Y0-6;y<H-B1+30;y+=pick(23,15))for(let x=X0-10;x<W-B1+10;x+=pick(32,21)){const a=x+J(11),b=y+J(8),m=at(mt,a,b),h=at(hi,a,b);if(m>.5&&at(land,a,b)>.7&&!near(a,b,NM)&&!onRoad(a,b-pick(14,7))&&(WORLD||!onRoad(a,b-2))){const e=at(mt,a,b+E1)<.55||at(mt,a+E2,b)<.55||at(mt,a-E2,b)<.55||at(mt,a,b-E1)<.55;if(h>.45||e||R()<.72)items.push([b,h>.45?2:1,a,e])}}
items.sort((p,q)=>p[0]-q[0]);
function tree(x,y){const r=pick(6,4)+R()*pick(3,2),q=R()*16;g.fillStyle=pick(rgb(118+q,126+q,58+q*.6),rgb(122+q,152+q,92+q*.6));g.beginPath();g.arc(x-r*.7,y-r*.5,r*.8,0,7);g.arc(x+r*.7,y-r*.5,r*.8,0,7);g.arc(x,y-r*1.2,r,0,7);g.fill();g.strokeStyle=INK;g.lineWidth=pick(1.25,.9);g.globalAlpha=pick(.8,.75);g.beginPath();g.arc(x-r*.7,y-r*.5,r*.8,2.2,4.6);g.stroke();g.beginPath();g.arc(x,y-r*1.2,r,3.5,6);g.stroke();g.beginPath();g.arc(x+r*.7,y-r*.5,r*.8,4.9,7.4);g.stroke();g.globalAlpha=.4;g.fillStyle=pick('#4f5a26','#587a48');g.beginPath();g.ellipse(x+r*.3,y-r*.2,r*1.2,r*.45,0,0,7);g.fill();g.globalAlpha=1}
// 岩山：ごつごつした塊。頂から割れ目を下ろし、右側に影の線を重ねる
function crag(x,y,big){const S=pick([25,20,9,44,25,20,12,3.4,2.5],[16,13,5,27,15,12,7,2,1.5]),w=(big?S[0]:S[1])+R()*S[2],h=(big?S[3]:S[4])+R()*(big?S[5]:S[6]),n=big?4:3,Lp=[],Rp=[];
 for(let i=0;i<=n;i++){const t=i/n;Lp.push([x-w*(1-t*.86)+J(S[7]),y-h*Math.pow(t,.8)+J(S[8])]);Rp.push([x+w*(1-t*.86)+J(S[7]),y-h*Math.pow(t,.88)+J(S[8])])}
 const top=[x+J(5),y-h-3-R()*4],all=[...Lp,top,...Rp.slice().reverse()],q=J(12);
 const G=g.createLinearGradient(x-w,0,x+w,0);pick([[219,178,146],[188,138,116],[134,88,80]],[[240,230,212],[214,196,174],[150,132,124]]).forEach((c,i)=>G.addColorStop(i/2,rgb(c[0]+q,c[1]+q,c[2]+q)));
 g.beginPath();all.forEach((p,i)=>i?g.lineTo(...p):g.moveTo(...p));g.closePath();g.fillStyle=G;g.fill();
 line([...Lp,top],pick(1.9,1.2));line([top,...Rp.slice().reverse()],pick(2.1,1.4));
 let c=top.slice();const rid=[c];for(let i=0;i<4;i++){c=[c[0]+J(6)+1.5,c[1]+h/4.6];rid.push(c)}line(rid,pick(1.5,1),INK,pick(.9,.8));
 for(let i=0;i<(big?pick(9,6):pick(6,4));i++){const t=.12+R()*.8,yy=y-h*(1-t),xr=x+w*t*.9;line([[xr-2+J(2),yy],[xr-5-R()*6,yy+pick(7,4)+R()*pick(9,5)]],pick(1.15,.9),INK,.7)}
 for(let i=0;i<(big?4:2);i++){const t=.35+R()*.55,yy=y-h*(1-t),xl=x-w*t*.7;line([[xl,yy],[xl+3+J(2),yy+pick(6,4)+R()*pick(6,3)]],pick(1.1,.8),INK,.5)}}
for(const i of items)i[1]===0?tree(i[2],i[0]):crag(i[2],i[0],i[1]===2);
// ---- 5 波（世界地図は、羅針盤から海へ伸びる線も。陸には引かない） ----
if(WORLD){const cx=X0+.155*MW,cy=Y0+.815*MH;for(let i=0;i<32;i++){const a=i*Math.PI/16,put=()=>{if(q.length>1)line(q,i%4?1:1.5,'#55718a',i%4?.32:.5);q=[]};let q=[];for(let t=70;t<2600;t+=7){const x=cx+Math.sin(a)*t,y=cy-Math.cos(a)*t;if(x>X0&&x<W-B1&&y>Y0&&y<H-B1&&at(land,x,y)<.1)q.push([x,y]);else put()}put()}}
for(let i=0;i<pick(260,330);i++){const x=X0+R()*MW,y=Y0+R()*MH;if(at(wide,x,y)<pick(.05,.04)){const s=pick(.7,.5)+R()*pick(.5,.35);g.globalAlpha=pick(.42,.45);g.strokeStyle=pick('#2f5f6c','#3d6f8c');g.lineWidth=pick(1.5,1.2);g.beginPath();g.moveTo(x-14*s,y);g.quadraticCurveTo(x-7*s,y-7*s,x,y);g.quadraticCurveTo(x+7*s,y-7*s,x+14*s,y);g.stroke();g.globalAlpha=1}}
// ---- 6 雲：縁から海へ、うろこのように重なってふくらむ（世界地図は四隅だけ） ----
const pf=[];
const dep=(p,s)=>14+Math.pow(fb(p/165,s*7,61+s,3),2.2)*300;
const put=(x,y,o)=>{if(at(land,x,y)<.22&&at(land,x+20,y)<.4&&at(land,x-20,y)<.4&&at(land,x,y-20)<.4&&at(land,x,y+20)<.4)pf.push([x,y,o])};
if(WORLD)for(const q of[[0,0,1.5],[1,0,1.2],[0,1,1.6],[1,1,.75]]){for(let i=0;i<34;i++){const a=R()*1.57,r=Math.pow(R(),.7),x=X0+q[0]*MW+(q[0]?-1:1)*Math.cos(a)*r*120*q[2],y=Y0+q[1]*MH+(q[1]?-1:1)*Math.sin(a)*r*78*q[2];if(at(land,clamp(x,X0+1,W-B1-1),clamp(y,Y0+1,H-B1-1))<.1)pf.push([x,y,200-r*150])}}
else{for(let y=Y0;y<H-B1;y+=29){const a=dep(y,1),b=dep(y,2);for(let o=0;o<a;o+=25)put(X0+o+J(8),y+J(11),o);for(let o=0;o<b;o+=25)put(W-B1-o+J(8),y+J(11),o)}
for(let x=X0;x<W-B1;x+=31){const a=dep(x,3)*.72;for(let o=0;o<a;o+=24)put(x+J(11),H-B1-o+J(8),o)}
for(const q of[[.06,.2,1.1],[.945,.42,1],[.075,.36,.9],[.93,.62,.85]]){const cx=X0+q[0]*MW,cy=Y0+q[1]*MH;for(let i=0;i<13;i++){const a=R()*6.3,r=Math.sqrt(R());put(cx+Math.cos(a)*r*62*q[2],cy+Math.sin(a)*r*22*q[2],200-r*30)}}}
pf.sort((a,b)=>b[2]-a[2]);
for(const[x,y]of pf){const r=17+R()*12,q=J(5);g.beginPath();g.arc(x,y,r,0,7);g.fillStyle=pick(rgb(238+q,224+q,178+q),rgb(236+q,238+q,236+q));g.fill();g.strokeStyle=pick('#8a6a48','#6a7690');g.lineWidth=1.7;g.stroke();g.beginPath();g.arc(x-r*.12,y-r*.14,r*.72,0,7);g.fillStyle=pick(rgb(248,240,208,.85),rgb(255,255,252,.9));g.fill();g.strokeStyle=pick('#a98a5c','#8d98ac');g.lineWidth=1.4;g.beginPath();g.arc(x-r*.1,y+r*.05,r*.55,2.6,5.2);g.stroke();if(r>23){g.beginPath();g.arc(x+r*.18,y+r*.12,r*.28,3.4,7.4);g.stroke()}}
g.restore();
// ---- 7 町の絵と札（世界地図は、小さな絵と、札の無い文字） ----
function house(x,y,s,roof){poly([[x-9*s,y],[x-9*s,y-9*s],[x+9*s,y-9*s],[x+9*s,y]],'#f0e0b8',1.7);poly([[x-12*s,y-8*s],[x-5*s,y-18*s],[x+7*s,y-18*s],[x+12*s,y-8*s]],roof,1.7);line([[x-2*s,y],[x-2*s,y-5*s],[x+2*s,y-5*s],[x+2*s,y]],1.4)}
function castle(x,y,s){const t=(a,w,h)=>{poly([[x+(a-w)*s,y],[x+(a-w)*s,y-h*s],[x+(a+w)*s,y-h*s],[x+(a+w)*s,y]],'#ecdcb6',1.8);poly([[x+(a-w-3)*s,y-h*s],[x+a*s,y-(h+16)*s],[x+(a+w+3)*s,y-h*s]],'#a5503c',1.8)};poly([[x-24*s,y],[x-24*s,y-14*s],[x+24*s,y-14*s],[x+24*s,y]],'#e4d0a4',1.8);t(-22,6,22);t(22,6,22);t(0,9,31);for(let i=-16;i<18;i+=8)line([[x+i*s,y-14*s],[x+i*s,y-18*s]],2.4);line([[x-4*s,y],[x-4*s,y-8*s],[x,y-11*s],[x+4*s,y-8*s],[x+4*s,y]],1.6);line([[x,y-47*s],[x,y-58*s]],1.6);poly([[x,y-58*s],[x+11*s,y-55*s],[x,y-51*s]],'#a5503c',1.2)}
// 世界地図の字は、題の帯もよける
const boxes=pick([],[[X0+.733*MW-330,H-B1-112,X0+.733*MW+330,H],[X0+.47*MW-330,0,X0+.47*MW+330,Y0+110]]);const hit=(a)=>boxes.reduce((n,b)=>n+Math.max(0,Math.min(a[2],b[2])-Math.max(a[0],b[0]))*Math.max(0,Math.min(a[3],b[3])-Math.max(a[1],b[1])),0);
for(const t of TW){const q=t.castle?pick([34,48,10],[15,26,6]):pick([26,24,10],[14,9,6]);boxes.push([t.x-q[0],t.y-q[1],t.x+q[0],t.y+q[2]])}
TW.sort((a,b)=>a.y-b.y);
for(const t of TW){if(t.castle)castle(t.x,t.y+pick(8,4),pick(1.12,.52));else if(WORLD){house(t.x-6,t.y+2,.55,'#b9503c');house(t.x+6,t.y+4,.6,'#c4663f')}else{house(t.x-13,t.y+1,.95,'#a5503c');house(t.x+13,t.y+2,.9,'#8d6a4a');house(t.x,t.y+9,1.05,'#b5653f')}}
if(WORLD)for(const t of TW){g.font='28px Y';const w=g.measureText(t.n).width,h=28;let best=null;for(const[a,b]of[[0,20],[0,t.castle?-39:-23],[w/2+18,-2],[-w/2-18,-2],[w/2+8,17],[-w/2-8,17],[w/2+10,-21],[-w/2-10,-21],[w/2+26,28],[-w/2-26,28]]){const x=clamp(t.x+a,X0+w/2+8,W-B1-w/2-8),y=t.y+b,bx=[x-w/2-3,y-h/2,x+w/2+3,y+h/2],fold=[W/3,W*2/3].some(f=>bx[0]<f+4&&bx[2]>f-4)||[H/3,H*2/3].some(f=>bx[1]<f+4&&bx[3]>f-4),c=hit(bx)+Math.hypot(a,b)*.2+(fold?40:0);if(!best||c<best.c)best={c,x,y,bx}}
 boxes.push(best.bx);t.lx=best.x;t.ly=best.y;g.textAlign='center';g.textBaseline='middle';g.lineWidth=6;g.strokeStyle='rgba(250,246,232,.93)';g.strokeText(t.n,best.x,best.y);g.fillStyle='#1d1c2a';g.fillText(t.n,best.x,best.y)}
else for(const t of TW){g.font='29px Y';const w=g.measureText(t.n).width+26,h=38;let best=null;for(const[a,b]of[[0,32],[0,t.castle?-74:-46],[w/2+34,-4],[-w/2-34,-4],[w/2+10,28],[-w/2-10,28],[w/2+16,-40],[-w/2-16,-40]]){const x=clamp(t.x+a,X0+w/2+14,W-B1-w/2-14),y=t.y+b,bx=[x-w/2-8,y-h/2,x+w/2+8,y+h/2],fold=[W*.25,W*.5,W*.75].some(f=>bx[0]<f+6&&bx[2]>f-6)||(bx[1]<H/2+8&&bx[3]>H/2-8),c=hit(bx)+Math.hypot(a,b)*.2+(fold?150:0);if(!best||c<best.c)best={c,x,y,bx}}
 boxes.push(best.bx);t.lx=best.x;t.ly=best.y;g.save();g.translate(best.x,best.y);g.rotate(J(.045));const l=-w/2,r=w/2,e=J(2);
 poly([[l+5,-h/2+7],[l-11,-h/2+9],[l-5,3],[l-11,h/2+3],[l+7,h/2]],'#d3b985',1.5);poly([[r-5,-h/2+7],[r+11,-h/2+9],[r+5,3],[r+11,h/2+3],[r-7,h/2]],'#d3b985',1.5);
 g.beginPath();g.moveTo(l,-h/2+e);g.quadraticCurveTo(0,-h/2-3,r,-h/2-e);g.lineTo(r,h/2-e);g.quadraticCurveTo(0,h/2-3,l,h/2+e);g.closePath();g.fillStyle='#f6ebca';g.fill();g.strokeStyle=INK;g.lineWidth=1.8;g.stroke();
 g.fillStyle='#2e1c14';g.textAlign='center';g.textBaseline='middle';g.fillText(t.n,0,0);g.restore()}
// ---- 8 羅針盤（中に帆船） ----
function ship(x,y,s){const S=a=>a.map(p=>[x+p[0]*s,y+p[1]*s]);line(S([[-20,0],[-20,-46]]),2.4);line(S([[4,0],[4,-62]]),2.6);line(S([[26,0],[26,-42]]),2.2);const sail=(X,a,b,w)=>{g.beginPath();g.moveTo(x+(X-w)*s,y+a*s);g.lineTo(x+(X+w)*s,y+a*s);g.quadraticCurveTo(x+(X+w+9)*s,y+(a+b)/2*s,x+(X+w+1)*s,y+b*s);g.quadraticCurveTo(x+X*s,y+(b-5)*s,x+(X-w-1)*s,y+b*s);g.quadraticCurveTo(x+(X-w+7)*s,y+(a+b)/2*s,x+(X-w)*s,y+a*s);g.fillStyle='#f3e4bd';g.fill();g.strokeStyle=INK;g.lineWidth=1.8;g.stroke()};sail(-20,-43,-27,8);sail(-20,-25,-8,11);sail(4,-59,-42,9);sail(4,-40,-23,12);sail(4,-21,-7,14);sail(26,-39,-24,7);sail(26,-22,-7,10);poly(S([[-38,-9],[-28,-6],[30,-3],[44,-10],[36,14],[-26,14]]),'#96613c',2);line(S([[-33,2],[38,2]]),1.4);line(S([[-30,8],[37,8]]),1.2);poly(S([[4,-62],[-9,-65],[4,-69]]),'#a5503c',1.4)}
{const x=X0+pick(.335,.155)*MW,y=Y0+pick(.835,.815)*MH,r=pick(104,92);const tip=(a,l,b,f1,f2)=>{const p=(q,t)=>[x+Math.sin(t)*q,y-Math.cos(t)*q];poly([p(l,a),p(b,a+.16),p(b*.9,a)],f1,1.8);poly([p(l,a),p(b,a-.16),p(b*.9,a)],f2,1.8)};
 g.beginPath();g.arc(x,y,r,0,7);g.fillStyle=pick('#dfc58a','#e8e2cc');g.fill();for(let i=0;i<8;i++)i%2?tip(i*Math.PI/4,r*1.16,r*.9,pick('#7f8d6a','#4d6f8c'),CREAM):tip(i*Math.PI/4,r*1.42,r*.9,'#a5503c',CREAM);
 for(const[q,w,f]of[[r,2.6,pick('#e2c98f','#efe8d2')],[r*.86,1.8,pick('#f0dfb2','#fbf7ea')],[r*.8,1.8,pick('#8db6b4','#a9cbd8')]]){g.beginPath();g.arc(x,y,q,0,7);g.fillStyle=f;g.fill();g.strokeStyle=INK;g.lineWidth=w;g.stroke()}
 for(let i=0;i<72;i++){const a=i*Math.PI/36,q=i%6?.92:.87;line([[x+Math.sin(a)*r*q,y-Math.cos(a)*r*q],[x+Math.sin(a)*r*.985,y-Math.cos(a)*r*.985]],1.3)}
 ship(x-4,y+pick(26,24),pick(1.12,1));for(let i=0;i<3;i++){const b=y+44+i*11,w=58-i*15;g.beginPath();for(let q=-w;q<w-4;q+=14){g.moveTo(x+q,b);g.quadraticCurveTo(x+q+7,b-8,x+q+14,b)}g.strokeStyle='#2f5f6c';g.lineWidth=1.7;g.stroke()}
 g.font='34px Y';g.textAlign='center';g.textBaseline='middle';g.lineWidth=7;g.strokeStyle=pick('#dfe0b8','#eef4f4');g.strokeText('北',x,y-r*1.62);g.fillStyle='#2e1c14';g.fillText('北',x,y-r*1.62)}
// ---- 9 外の四角い線（世界地図は、白黒の目盛り） ----
{g.save();g.beginPath();g.rect(B0,B0,W-2*B0,H-2*B0);g.rect(B1-12,B1-12,W-2*(B1-12),H-2*(B1-12));g.fillStyle=pick('rgba(112,94,80,.72)','#efe9d6');g.fill('evenodd');
 if(WORLD){const u0=B0+9,u1=B1-14,nx=36,ny=26;g.fillStyle='#39405a';for(let i=0;i<nx;i++)for(const y of[u0,H-u1]){const L=(W-2*u1)/nx;g.fillRect(u1+i*L,y+(i%2?0:(u1-u0)/2),L,(u1-u0)/2)}for(let i=0;i<ny;i++)for(const x of[u0,W-u1]){const L=(H-2*u1)/ny;g.fillRect(x+(i%2?0:(u1-u0)/2),u1+i*L,(u1-u0)/2,L)}}
 g.restore();
 const wob=(a,w)=>{for(const[p,q]of[[[a,a],[W-a,a]],[[W-a,a],[W-a,H-a]],[[W-a,H-a],[a,H-a]],[[a,H-a],[a,a]]]){const s=[];for(let t=0;t<=1.0001;t+=.01)s.push([mix(p[0],q[0],t)+(vn(t*30,a,71)-.5)*2.4,mix(p[1],q[1],t)+(vn(t*30,a,72)-.5)*2.4]);line(s,w)}};for(const[a,w]of pick([[B0,3.6],[B0+7,1.5],[B1-12,2.2],[B1,3.4]],[[B0,2.6],[B0+8,1.4],[B1-13,1.4],[B1,2.8]]))wob(a,w)}
// ---- 10 題：世界地図は、地方の名の帯を上下に。南は、巻物（後ろに剣と斧と旗） ----
if(WORLD)for(const[txt,fx,y,w]of[['北オフェーリア',.47,Y0+58,520],['南オフェーリア',.733,H-B1-58,520]]){const x=X0+fx*MW,h=84,l=x-w/2,r=x+w/2,t=y-h/2,b=y+h/2;
 for(const q of[-1,1]){const X=q<0?l:r;poly([[X-q*18,t+14],[X+q*58,t+18],[X+q*40,y+16],[X+q*62,b+16],[X-q*18,b+12]],'#b9c6cf',2);poly([[X-q*18,b+12],[X-q*18,b-2],[X,b-2]],'#7f8fa0',1.6)}
 g.beginPath();g.moveTo(l,t+3);g.quadraticCurveTo(x,t-9,r,t+3);g.lineTo(r,b+1);g.quadraticCurveTo(x,b-11,l,b+1);g.closePath();g.fillStyle='#fbf8ec';g.fill();g.strokeStyle=INK;g.lineWidth=2.4;g.stroke();
 g.beginPath();g.moveTo(l+8,t+9);g.quadraticCurveTo(x,t-2,r-8,t+9);g.moveTo(l+8,b-6);g.quadraticCurveTo(x,b-17,r-8,b-6);g.lineWidth=1;g.stroke();
 g.font='56px Y';g.textAlign='center';g.textBaseline='middle';g.fillStyle='#1d1c2a';g.fillText(txt,x,y-3)}
else{const x=X0+.565*MW,y=H-B1-88,w=780,h=126;
 const sword=(q)=>{g.save();g.translate(x,y-48);g.rotate(q*.86);poly([[-8,-20],[-8,-176],[0,-200],[8,-176],[8,-20]],'#cfd2c4',2.2);line([[0,-24],[0,-178]],1.3);poly([[-30,-20],[-26,-29],[26,-29],[30,-20],[0,-13]],'#c29a4c',2.2);g.restore()};
 g.save();g.translate(x-w/2+36,y+20);g.rotate(-.22);g.scale(.82,.82);poly([[-5,40],[-5,-185],[5,-185],[5,40]],'#94673f',2);g.beginPath();g.moveTo(3,-172);g.quadraticCurveTo(38,-196,62,-190);g.quadraticCurveTo(44,-140,60,-96);g.quadraticCurveTo(34,-106,3,-122);g.closePath();g.fillStyle='#bfc2b4';g.fill();g.strokeStyle=INK;g.lineWidth=2.2;g.stroke();g.restore();
 g.save();g.translate(x+w/2-70,y+20);g.rotate(.14);g.scale(.72,.72);poly([[-4,40],[-4,-210],[4,-210],[4,40]],'#94673f',2);g.beginPath();g.moveTo(4,-204);g.quadraticCurveTo(40,-222,72,-200);g.quadraticCurveTo(98,-184,120,-196);g.lineTo(102,-160);g.lineTo(118,-124);g.quadraticCurveTo(90,-116,64,-130);g.quadraticCurveTo(36,-146,4,-130);g.closePath();g.fillStyle='#a5503c';g.fill();g.strokeStyle=INK;g.lineWidth=2.2;g.stroke();g.restore();
 sword(-1);sword(1);
 g.beginPath();g.moveTo(x-52,y-168);g.quadraticCurveTo(x,y-186,x+52,y-168);g.quadraticCurveTo(x+60,y-88,x,y-46);g.quadraticCurveTo(x-60,y-88,x-52,y-168);g.fillStyle='#9d4a38';g.fill();g.strokeStyle=INK;g.lineWidth=2.8;g.stroke();for(let i=0;i<8;i++){const a=i*Math.PI/4,q=i%2?17:34;poly([[x+Math.sin(a)*q,y-118-Math.cos(a)*q],[x+Math.sin(a+.4)*8,y-118-Math.cos(a+.4)*8],[x+Math.sin(a-.4)*8,y-118-Math.cos(a-.4)*8]],'#e3c069',1.4)}
 const l=x-w/2,r=x+w/2,t=y-h/2,b=y+h/2;for(const q of[-1,1]){const X=q<0?l:r;poly([[X-q*26,t+20],[X+q*52,t+26],[X+q*34,y+22],[X+q*56,b+22],[X-q*26,b+16]],'#c9a970',2.4)}
 g.beginPath();g.moveTo(l,t+6);g.bezierCurveTo(l+w*.25,t-15,l+w*.7,t+13,r,t-4);g.lineTo(r,b-6);g.bezierCurveTo(l+w*.7,b+12,l+w*.25,b-17,l,b+4);g.closePath();const G=g.createLinearGradient(0,t,0,b);G.addColorStop(0,'#f8edcb');G.addColorStop(.75,'#f1e0b2');G.addColorStop(1,'#dcc48d');g.fillStyle=G;g.fill();g.strokeStyle=INK;g.lineWidth=3;g.stroke();
 for(const q of[-1,1]){const X=q<0?l:r;for(const Y of[t+(q<0?6:-4),b+(q<0?4:-6)]){g.beginPath();g.ellipse(X,Y,17,12,0,0,7);g.fillStyle='#dcc48d';g.fill();g.stroke();g.beginPath();g.arc(X,Y,5,0,5);g.lineWidth=1.8;g.stroke();g.lineWidth=3}}
 g.font='80px Y';g.textAlign='center';g.textBaseline='middle';g.fillStyle='#24150e';g.fillText(JOB.title,x,y+1,w-50)}
return{g,towns:TW}}
// ---- 11 紙：絵には触らず、しみ（Stain）と、でこぼこ（Relief）の 2 枚を作る ----
// 決まり（材質 M_PaperMap と同じ。EvsPaperMapMaterial.cpp）：
//  Stain  RGB＝重ねる色、A＝濃さ。Relief R・G＝紙の面の向き（0.5 が平ら。右と下が正）、B＝明るさ÷1.1、A＝紙がある所
const LIGHT=[-.6,-.6,1],GAIN=1.1;                 // 見本の光（左上から）。でこぼこは、この光で見本の明暗になる向きにする
const FX=pick([W*.25,W*.5,W*.75],[W/3,W*2/3]),FY=pick([H*.5],[H/3,H*2/3]);
const LAY=pick([[232,214,174],[78,54,36],[244,232,202]],[[250,246,234],[255,252,242]]); // 重ねる順：はげ・汚れの線・破れの縁
// 1 画素の紙。返す物：m＝明るさ、n＝紙の目（足し算）、sx・sy＝横と縦の傾きの明暗、al＝紙がある所、w＝LAY の濃さ
const paper=pick((x,y)=>{
 // 茶色く古い厚い紙。折り目は縦 3・横 1 で、破れている
 const st=fb(x/260,y/260,81,4),fi=vn(x/1.6,y/5,83)-.5,ed=Math.min(x,y,W-x,H-y),m=1-.2*sm(.5,.78,st)-.24*sm(110,0,ed)*(.5+vn(x/60,y/60,84));
 const row=y<FY[0]?0:1,sh=[0,0];let al=1,wear=0,dark=0,rim=0;
 // 折り目からの距離（線はすこし揺れる）
 const cr=(dd,sg,along,id,len,cross,ax)=>{const a=Math.abs(dd),q=dd<0?-1:1;
  sh[ax]+=-sg*q*(.15*Math.exp(-a/15)+.085*Math.exp(-a/95));                // 折れた面の明暗
  const n=fb(along/13,dd/7+id*9,91+id,3),n2=vn(along/47,id*5,97);
  wear=Math.max(wear,sm(5.5+n2*9,0,a)*sm(.40,.62,n)*.95,sm(2.2,.4,a)*(.45+n2*.4)); // 色がはげて紙の地が出る
  dark=Math.max(dark,sm(1.5,.2,Math.abs(dd-1.2*sg))*(.35+.5*vn(along/20,id,99)));
  // 破れ：紙の端から入る裂け目、交わる所の穴、途中の小さな切れ目
  const e0=along,e1=len-along,T0=26+hs(id,1,5)*62,T1=22+hs(id,2,5)*70;
  let o=Math.max(6*(1-e0/T0),6*(1-e1/T1))*(.7+vn(along/9,id,101)*.7);
  for(const z of cross){const u=Math.abs(along-z);o=Math.max(o,(4.5+hs(id,z|0,8)*4)*(1-u/(13+hs(id,z|0,9)*18)))}
  const sl=vn(along/38,id*3,103);if(sl>.88)o=Math.max(o,(sl-.88)*26);
  const f=o+(vn(along/4,dd/4,105)-.5)*3.4-a;if(o>.4){if(f>0)al=Math.min(al,1-sm(0,1.4,f));rim=Math.max(rim,sm(-6,-.3,f)*.9)}};
 const col=clamp(Math.floor(x/(W/4)),0,3);
 for(let i=0;i<3;i++){const dd=x-FX[i]-(fb(y/60,i*3,87)-.5)*7;if(Math.abs(dd)<420)cr(dd,[1,-1,1][i]*(row?-1:1)*(i===1?1:.85),y,i,H,FY,0)}
 {const dd=y-FY[0]-(fb(x/70,5,88)-.5)*8;cr(dd,(col%2?-1:1)*.55+.6,x,4,W,FX,1)}
 // ゆるいしわ
 const cx=(fb((x+4)/150,y/150,111)-fb((x-4)/150,y/150,111))*2.2+(fb((x+1.5)/26,y/30,113,2)-fb((x-1.5)/26,y/30,113,2))*.75,cy=(fb(x/150,(y+4)/150,111)-fb(x/150,(y-4)/150,111))*2.2+(fb(x/26,(y+1.5)/30,113,2)-fb(x/26,(y-1.5)/30,113,2))*.75;
 const cs=(cx+cy)*.9,cl=Math.abs(cs)>.12?.12/Math.abs(cs)*.9:.9;sh[0]+=cx*cl;sh[1]+=cy*cl;
 // 縁：わずかに波打ち、折り目ごとに紙の端がずれる
 const eg=(p,q)=>3+hs(p,q,121)*7+(vn((q<2?y:x)/40,p+q*9,123)-.5)*7+(vn((q<2?y:x)/7,p+q*9,124)-.5)*2.5;
 const ex=Math.min(x-eg(row,0),W-1-x-eg(row,1)),ey=Math.min(y-eg(col,2),H-1-y-eg(col,3)),e=Math.min(ex,ey);al*=sm(-.7,.7,e);rim=Math.max(rim,sm(5,0,e)*.55);
 return{m,n:fi*11,sx:sh[0],sy:sh[1],al,w:[clamp(wear)*.82,dark*.62,rim*.8]}
},(x,y)=>{
 // 白っぽい、すき目のある紙。折り目は縦 2・横 2 で、鋭く、破れない
 const st=fb(x/420,y/420,181,3),ed=Math.min(x,y,W-x,H-y),laid=Math.sin(y*1.26+vn(x/90,y/60,190)*1.2)*2.1,chain=Math.exp(-Math.pow(((x+vn(y/200,1,191)*4)%74)-37,2)/2.4)*-5,fl=(vn(x/2,y/2,183)-.5)*5+(hs(Math.round(x),Math.round(y),184)>.9993?-26:0);
 const m=1-.05*sm(.5,.85,st)-.075*sm(70,0,ed),sh=[0,0],px=x<FX[0]?0:x<FX[1]?1:2,py=y<FY[0]?0:y<FY[1]?1:2;let wear=0;
 const cr=(dd,sg,al,id,ax)=>{const a=Math.abs(dd),q=dd<0?-1:1;sh[ax]+=-sg*q*(.115*Math.exp(-a/5)+.05*Math.exp(-a/120));wear=Math.max(wear,sm(1.5,.2,a)*(.3+.4*vn(al/30,id,197)),sm(3.6,0,a)*sm(.6,.8,fb(al/16,id*9,199,2))*.55)};
 for(let i=0;i<2;i++){const dd=x-FX[i]-(vn(y/300,i,185)-.5)*2;if(Math.abs(dd)<500)cr(dd,(i?-1:1)*(py===1?-1:1),y,i,0)}
 for(let i=0;i<2;i++){const dd=y-FY[i]-(vn(x/300,i,186)-.5)*2;if(Math.abs(dd)<500)cr(dd,(i?-.8:.8)*(px===1?-1:1),x,i+4,1)}
 for(const X of FX)for(const Y of FY){const q=Math.hypot(x-X,y-Y);if(q<16)wear=Math.max(wear,sm(9+vn(x/3,y/3,201)*6,2,q)*.75)}
 sh[0]+=clamp((fb((x+4)/330,y/330,211)-fb((x-4)/330,y/330,211))*2.2,-.05,.05);
 // 縁：まっすぐ切った紙。角はすこし丸い。右下の角に小さな折れ
 const R0=9,ax=Math.max(0,R0-Math.min(x,W-1-x)),ay=Math.max(0,R0-Math.min(y,H-1-y)),e=Math.min(ed,ax&&ay?R0-Math.hypot(ax,ay):99)-1-vn((x+y)/50,3,203)*1.2;
 const dog=(W-x)+(H-y)*1.15-96,dg=(dog<0?.07:0)-.13*Math.exp(-Math.abs(dog)/3);sh[0]+=dg*.47;sh[1]+=dg*.53;
 return{m,n:laid+chain+fl,sx:sh[0],sy:sh[1],al:sm(-.7,.7,e),w:[clamp(wear)*.85,sm(3.5,0,e)*.5]}
});
// 材質と同じ式：3 枚から、紙の上の色を作る（色は 0〜255 の見た目の値のまま計算する）
const T=clamp((JOB.age-.34)/.66),TINT=[1-.015*JOB.age,1-.035*JOB.age,1-.13*JOB.age];
function compose(c,st,re,o,k){
 const gy=c[k]*.35+c[k+1]*.5+c[k+2]*.15,m=re[k+2]/255*GAIN,a=st[k+3]/255,nx=re[k]/127.5-1,ny=re[k+1]/127.5-1;
 const z=Math.max(0,1+(nx*LIGHT[0]+ny*LIGHT[1])/LIGHT[2]/Math.sqrt(Math.max(.05,1-nx*nx-ny*ny)));
 const f=[mix(1,m,.7+.05*T),m,mix(1,m,1.35-.35*T)],q=[1.03,.95,.78];
 for(let i=0;i<3;i++)o[k+i]=mix(mix(c[k+i],gy*q[i],.2*T)*f[i]*TINT[i],st[k+i],a)*z;
 o[k+3]=re[k+3]}
function layers(c){
 const st=new Uint8ClampedArray(PW*PH*4),re=new Uint8ClampedArray(PW*PH*4),all=new Uint8ClampedArray(PW*PH*4);
 for(let j=0;j<PH;j++)for(let i=0;i<PW;i++){const k=(j*PW+i)*4,p=paper(LX(i),LX(j));
  // 重ねる色を 1 枚にまとめる。色が無い所にも、はげの色を入れておく（縮めたときに縁が黒くならない）
  let q=[0,0,0],t=1;LAY.forEach((L,n)=>{const a=p.w[n];q=q.map((v,h)=>v*(1-a)+L[h]*a);t*=1-a});const a=1-t;
  for(let h=0;h<3;h++)st[k+h]=a>.004?q[h]/a:LAY[0][h];st[k+3]=a*255;
  // 傾き → 面の向き。紙の目は、明るさの掛け算に直す
  const gx=p.sx*LIGHT[2]/LIGHT[0],gy=p.sy*LIGHT[2]/LIGHT[1],l=Math.sqrt(1+gx*gx+gy*gy);
  re[k]=(gx/l+1)*127.5;re[k+1]=(gy/l+1)*127.5;re[k+2]=(p.m+p.n/Math.max(110,c[k+1]*p.m))/GAIN*255;re[k+3]=p.al*255;
  compose(c,st,re,all,k)}
 return{clean:c,stain:st,relief:re,print:all}}
// ---- 12 出す：PNG の中身（列ごとの差を詰めた物）を、文字にしてページへ書く。make.py が取り出す ----
// 画像として保存させると、透けた所の色が消えるので、数のまま渡す
async function emit(name,data,ch){
 const n=PW*ch,out=new Uint8Array((n+1)*PH);let cur=new Uint8Array(n),up=new Uint8Array(n);const tr=[1,2,4].map(()=>new Uint8Array(n));
 for(let j=0;j<PH;j++){
  if(ch===4)cur.set(data.subarray(j*n,j*n+n));else for(let i=0,k=j*PW*4,q=0;i<PW;i++,k+=4){cur[q++]=data[k];cur[q++]=data[k+1];cur[q++]=data[k+2]}
  const S=[0,0,0];
  for(let i=0;i<n;i++){const v=cur[i],a=i<ch?0:cur[i-ch],b=up[i],c=i<ch?0:up[i-ch],pa=Math.abs(b-c),pb=Math.abs(a-c),pc=Math.abs(a+b-2*c),e=pa<=pb&&pa<=pc?a:pb<=pc?b:c;
   tr[0][i]=v-a;tr[1][i]=v-b;tr[2][i]=v-e;for(let h=0;h<3;h++){const t=tr[h][i];S[h]+=t<128?t:256-t}}
  const best=S.indexOf(Math.min(...S));out[j*(n+1)]=[1,2,4][best];out.set(tr[best],j*(n+1)+1);[cur,up]=[up,cur]}
 const z=new Uint8Array(await new Response(new Blob([out]).stream().pipeThrough(new CompressionStream('deflate'))).arrayBuffer());
 const parts=[];for(let i=0;i<z.length;i+=30000)parts.push(btoa(String.fromCharCode.apply(null,z.subarray(i,i+30000))));
 put(name,parts.join(''))}
function put(id,text){const p=document.createElement('pre');p.id=id;p.textContent=text;document.body.appendChild(p)}
document.fonts.load('40px Y','南').then(async f=>{
 if(!f.length)throw new Error('字体を読めない');
 const{g,towns}=paint(),L=layers(g.getImageData(0,0,PW,PH).data);
 for(const n of JOB.layers)await emit(n,L[n],n==='clean'?3:4);
 const h=PH/Z;                                    // 画素の数を整えた分、H とわずかに違う
 put('info',JSON.stringify({mapRect:[X0/W,Y0/h,(W-B1)/W,(H-B1)/h],foldsV:FX.map(v=>v/W),foldsH:FY.map(v=>v/h),towns:towns.map(t=>({name:t.n,x:t.x/W,y:t.y/h,labelX:t.lx/W,labelY:t.ly/h}))}));
 put('done','1')
}).catch(e=>put('error',String(e.stack||e)));
