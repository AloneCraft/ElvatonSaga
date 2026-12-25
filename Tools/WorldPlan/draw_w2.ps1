# W2 の分類・川・街道・町から、確かめ用の地図の絵を描く（UE を使わない。ゲームで開く紙の地図は Tools/PaperMap が描く）
param([string]$Out,[int]$S=4096)
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging; using System.IO; using System.Runtime.InteropServices; using System.Threading.Tasks;
public class PaperMap {
  const int N=2048; static byte[] M; static float[][] F=new float[7][];
  static float R(int x,int y,int s){ unchecked{ uint h=(uint)(x*374761393+y*668265263+s*1442695040); h=(h^(h>>13))*1274126177u; h^=h>>16; return (h&0xFFFFFF)/16777215f; } }
  static float V(float x,float y,int s){ int a=(int)Math.Floor(x),b=(int)Math.Floor(y); float u=x-a,v=y-b; u=u*u*(3-2*u); v=v*v*(3-2*v); float p=R(a,b,s),q=R(a+1,b,s),r=R(a,b+1,s),t=R(a+1,b+1,s); return (p+(q-p)*u)+((r+(t-r)*u)-(p+(q-p)*u))*v; }
  static float Fb(float x,float y,int s){ return V(x,y,s)*0.5f+V(x*2,y*2,s+1)*0.3f+V(x*4,y*4,s+2)*0.2f; }
  static float[] Blur(float[] a,int r){ var b=new float[N*N]; var c=new float[N*N]; for(int k=0;k<2;k++){ var s=k==0?a:c;
      Parallel.For(0,N,y=>{ float t=0; for(int x=-r;x<=r;x++) t+=s[y*N+Math.Min(N-1,Math.Max(0,x))]; for(int x=0;x<N;x++){ b[y*N+x]=t/(2*r+1); t+=s[y*N+Math.Min(N-1,x+r+1)]-s[y*N+Math.Max(0,x-r)]; } });
      Parallel.For(0,N,x=>{ float t=0; for(int y=-r;y<=r;y++) t+=b[Math.Min(N-1,Math.Max(0,y))*N+x]; for(int y=0;y<N;y++){ c[y*N+x]=t/(2*r+1); t+=b[Math.Min(N-1,y+r+1)*N+x]-b[Math.Max(0,y-r)*N+x]; } }); } return c; }
  static float[] Of(Func<byte,bool> f,int r){ var a=new float[N*N]; for(int i=0;i<a.Length;i++) a[i]=f(M[i])?1f:0f; return Blur(a,r); }
  static float S1(float[] a,float x,float y){ x=Math.Min(N-1.001f,Math.Max(0,x)); y=Math.Min(N-1.001f,Math.Max(0,y)); int i=(int)x,j=(int)y; float u=x-i,v=y-j; return (a[j*N+i]*(1-u)+a[j*N+i+1]*u)*(1-v)+(a[j*N+N+i]*(1-u)+a[j*N+N+i+1]*u)*v; }
  static float St(float a,float b,float x){ x=Math.Min(1,Math.Max(0,(x-a)/(b-a))); return x*x*(3-2*x); }
  static void Mix(ref float r,ref float g,ref float b,int R0,int G0,int B0,float t){ r+=(R0-r)*t; g+=(G0-g)*t; b+=(B0-b)*t; }
  public static void Run(string raw,string outp,int S,float[][] rivers,float[][] roads,string[] tn,float[] tu,float[] tv){
    M=File.ReadAllBytes(raw); float[] land=Of(c=>c!=1&&c!=2,2), wide=Of(c=>c!=1&&c!=2,22), forest=Of(c=>c==4,2), sand=Of(c=>c==7,3), snow=Of(c=>c==10,2);
    var hs=new float[N*N]; for(int i=0;i<hs.Length;i++) hs[i]=M[i]==5?0.55f:M[i]==6?1f:0f; var hill=Blur(hs,9); int mg=(int)(S*0.05); float A=S*0.9f; var px=new byte[S*S*4];
    Func<float,float,float> Ht=(x,y)=>{ float h=S1(hill,x,y); float rd=1-Math.Abs(2*Fb(x/26f,y/26f,40)-1); return h*(0.55f+0.75f*rd*rd); };
    Parallel.For(0,S,y=>{ for(int x=0;x<S;x++){ float r=236,g=222,b=190; float mx=(x-mg)/A*N, my=(y-mg)/A*N; bool inn=mx>=0&&my>=0&&mx<N&&my<N;
      if(!inn){ r=224;g=207;b=170; } else { float wx=mx+(Fb(mx/9f,my/9f,3)-0.5f)*5f, wy=my+(Fb(mx/9f,my/9f,9)-0.5f)*5f; float l=S1(land,wx,wy);
        if(l<0.5f){ r=168;g=196;b=206; float d=St(0.45f,0.02f,S1(wide,mx,my)); Mix(ref r,ref g,ref b,120,160,180,d); float cl=l; for(int k=1;k<=3;k++){ float w=S1(wide,mx,my); float e=Math.Abs(w-(0.40f-0.11f*k)); if(e<0.010f) Mix(ref r,ref g,ref b,84,120,140,0.35f/k); } }
        else { float sn=S1(snow,wx,wy), f=S1(forest,wx,wy), sd=S1(sand,wx,wy); Mix(ref r,ref g,ref b,206,206,150,0.45f*(1-sn)); Mix(ref r,ref g,ref b,232,208,146,St(0.3f,0.7f,sd)); Mix(ref r,ref g,ref b,246,246,242,St(0.35f,0.6f,sn));
          float h=Ht(wx,wy); if(sn<0.5f){ Mix(ref r,ref g,ref b,176,140,98,Math.Min(0.8f,h*1.25f)); } float sh=(Ht(wx+1.2f,wy+1.2f)-Ht(wx-1.2f,wy-1.2f))*5.2f; if(sh>0) Mix(ref r,ref g,ref b,84,60,40,Math.Min(0.55f,sh)); else Mix(ref r,ref g,ref b,255,246,222,Math.Min(0.5f,-sh));
          if(f>0.5f){ Mix(ref r,ref g,ref b,118,148,92,0.8f); }
        }
        float edge=Math.Abs(l-0.5f); if(edge<0.10f) Mix(ref r,ref g,ref b,74,56,40,0.9f*(1-edge/0.10f)); }
      float st=St(0.56f,0.8f,Fb(x*7f/S,y*7f/S,70)); Mix(ref r,ref g,ref b,150,108,58,0.20f*st); float gr=(R(x,y,5)-0.5f)*7f+(Fb(x/6f,y/6f,33)-0.5f)*9f; r+=gr;g+=gr;b+=gr*0.9f;
      float ed=Math.Min(Math.Min(x,S-1-x),Math.Min(y,S-1-y))/(float)S; Mix(ref r,ref g,ref b,96,66,38,0.55f*St(0.035f+0.02f*Fb(x*14f/S,y*14f/S,90),0f,ed)); int o=(y*S+x)*4; px[o]=(byte)Math.Max(0,Math.Min(255,b)); px[o+1]=(byte)Math.Max(0,Math.Min(255,g)); px[o+2]=(byte)Math.Max(0,Math.Min(255,r)); px[o+3]=255; } });
    using(var bmp=new Bitmap(S,S,PixelFormat.Format32bppArgb)){ var bd=bmp.LockBits(new Rectangle(0,0,S,S),ImageLockMode.WriteOnly,PixelFormat.Format32bppArgb); Marshal.Copy(px,0,bd.Scan0,px.Length); bmp.UnlockBits(bd);
      using(var g=Graphics.FromImage(bmp)){ g.SmoothingMode=SmoothingMode.AntiAlias; Color ink=Color.FromArgb(74,56,40); Func<float,float> T=q=>mg+A*q; float u=S/4096f;
        // 山と木の印
        using(var pk=new Pen(Color.FromArgb(200,74,56,40),2.4f*u)) using(var pw=new SolidBrush(Color.FromArgb(150,244,232,204))) for(int j=0;j<N;j+=19) for(int i=0;i<N;i+=23){ int xi=i+(int)(R(i,j,1)*17),yj=j+(int)(R(i,j,2)*13); if(xi>=N||yj>=N) continue; byte c=M[yj*N+xi]; float cx=mg+A*xi/N, cy=mg+A*yj/N;
            if(c==5||c==6){ if(R(i,j,4)>(c==6?0.95f:0.42f)) continue; float w=(c==6?15:10)*u*(0.8f+0.5f*R(i,j,3)), h=w*(c==6?1.5f:1.1f); var q=new[]{new PointF(cx-w,cy+h*0.5f),new PointF(cx,cy-h*0.5f),new PointF(cx+w,cy+h*0.5f)}; g.FillPolygon(pw,q); g.DrawLines(pk,q); g.DrawLine(pk,cx,cy-h*0.5f,cx+w*0.25f,cy+h*0.2f); } }
        using(var pt=new Pen(Color.FromArgb(210,58,84,44),2.2f*u)) using(var bt=new SolidBrush(Color.FromArgb(230,104,138,80))) for(int j=0;j<N;j+=9) for(int i=0;i<N;i+=10){ int xi=i+(int)(R(i,j,6)*8),yj=j+(int)(R(i,j,7)*7); if(xi>=N||yj>=N||M[yj*N+xi]!=4) continue; float cx=mg+A*xi/N, cy=mg+A*yj/N, w=6.2f*u; g.FillEllipse(bt,cx-w,cy-w,2*w,2*w); g.DrawArc(pt,cx-w,cy-w,2*w,2*w,-20,210); }
        Action<float[],Color,float,bool> Ln=(q,c,w,dash)=>{ var p=new PointF[q.Length/2]; for(int k=0;k<p.Length;k++) p[k]=new PointF(T(q[2*k]),T(q[2*k+1])); if(p.Length<2) return; using(var pn=new Pen(c,w){LineJoin=LineJoin.Round,StartCap=LineCap.Round,EndCap=LineCap.Round}){ if(dash) pn.DashPattern=new float[]{2.6f,1.8f}; g.DrawLines(pn,p);} };
        foreach(var q in rivers) Ln(q,Color.FromArgb(70,110,160),5*u,false); foreach(var q in roads) Ln(q,Color.FromArgb(150,70,50),5*u,true);
        for(int k=0;k<tn.Length;k++){ float cx=T(tu[k]),cy=T(tv[k]),w=13*u; using(var b=new SolidBrush(Color.FromArgb(196,70,58))) using(var p=new Pen(ink,4*u)){ g.FillEllipse(b,cx-w,cy-w,2*w,2*w); g.DrawEllipse(p,cx-w,cy-w,2*w,2*w);} }
        using(var p=new Pen(ink,7*u)) g.DrawRectangle(p,mg,mg,A,A); using(var p=new Pen(ink,2.5f*u)) g.DrawRectangle(p,mg-16*u,mg-16*u,A+32*u,A+32*u);
        // 方位
        float X=mg+A*0.065f,Y=mg+A*0.53f,Q=120*u; using(var b=new SolidBrush(ink)) using(var b2=new SolidBrush(Color.FromArgb(240,228,200))) using(var p=new Pen(ink,4*u)){ g.DrawEllipse(p,X-Q*0.62f,Y-Q*0.62f,Q*1.24f,Q*1.24f); for(int k=0;k<4;k++){ double t=k*Math.PI/2; Func<double,float,PointF> P=(a,r)=>new PointF(X+(float)Math.Sin(a)*r,Y-(float)Math.Cos(a)*r); g.FillPolygon(b,new[]{P(t,Q),P(t+Math.PI/4,Q*0.24f),new PointF(X,Y)}); g.FillPolygon(b2,new[]{P(t,Q),P(t-Math.PI/4,Q*0.24f),new PointF(X,Y)}); g.DrawPolygon(p,new[]{P(t,Q),P(t+Math.PI/4,Q*0.24f),new PointF(X,Y),P(t-Math.PI/4,Q*0.24f)}); } using(var f=new Font("Yu Gothic UI",46*u,FontStyle.Bold,GraphicsUnit.Pixel)) g.DrawString("北",f,b,X-30*u,Y-Q-66*u); }
      } bmp.Save(outp,ImageFormat.Png); } } }
'@
$root=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path; function Read-Json($p){ Get-Content -Raw -Encoding UTF8 $p | ConvertFrom-Json }
$geo=Read-Json "$root\Work\WorldPlan\w2_lines.json"; $t=@((Read-Json "$PSScriptRoot\data\w2_places.json") | Where-Object { $_.kind -eq 't' })
$riv=[single[][]]@($geo.rivers | ForEach-Object { ,[single[]]$_ }); $rd=[single[][]]@($geo.roads | ForEach-Object { ,[single[]]$_ })
[PaperMap]::Run("$root\Work\WorldPlan\world_plan_mask.raw",$Out,$S,$riv,$rd,[string[]]($t|%{$_.name}),[single[]]($t|%{$_.u}),[single[]]($t|%{$_.v})); 'done'
