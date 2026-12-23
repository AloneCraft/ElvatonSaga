param([string]$In,[string]$Out)
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Text;
public class Lab {
  static GraphicsPath Txt(string s,float px,float x,float y){ var p=new GraphicsPath(); p.AddString(s,new FontFamily("Yu Gothic UI"),(int)FontStyle.Bold,px,new PointF(x,y),StringFormat.GenericTypographic); return p; }
  static void Draw(Graphics g,string s,float px,float x,float y,Color c){ using(var p=Txt(s,px,x,y)) using(var h=new Pen(Color.FromArgb(240,240,228,200),px*0.28f){LineJoin=LineJoin.Round}) using(var b=new SolidBrush(c)){ g.DrawPath(h,p); g.FillPath(b,p);} }
  static void Dia(Graphics g,float x,float y,float r,Color c){ var q=new[]{new PointF(x,y-r),new PointF(x+r,y),new PointF(x,y+r),new PointF(x-r,y)}; using(var b=new SolidBrush(c)) using(var k=new Pen(Color.FromArgb(60,44,30),3)){ g.FillPolygon(b,q); g.DrawPolygon(k,q);} }
  static void Port(Graphics g,float x,float y,float r){ using(var b=new SolidBrush(Color.FromArgb(40,90,150))) using(var k=new Pen(Color.White,3)){ g.FillRectangle(b,x-r,y-r,2*r,2*r); g.DrawRectangle(k,x-r,y-r,2*r,2*r);} }
  public static string Run(string i,string o,string[] n,double[] u,double[] v,string[] k){
    Color cD=Color.FromArgb(104,58,130), cN=Color.FromArgb(176,38,30); int miss=0;
    using(var src=new Bitmap(i)) using(var b=new Bitmap(src.Width,src.Height)) using(var g=Graphics.FromImage(b)){
      g.SmoothingMode=SmoothingMode.AntiAlias; g.DrawImage(src,0,0,src.Width,src.Height); float S=src.Width; float px=S*0.0088f, r=S*0.0028f;
      var occ=new List<RectangleF>(); var town=new List<KeyValuePair<int,PointF>>(); Func<int,PointF> P=j=>new PointF((float)(S*(0.05+0.9*u[j])),(float)(S*(0.05+0.9*v[j])));
      var inner=new RectangleF(S*0.053f,S*0.053f,S*0.894f,S*0.894f); float tr=S*0.0036f;
      for(int j=0;j<n.Length;j++){ var p=P(j); if(k[j]=="p"){ occ.Add(new RectangleF(p.X-r*4.4f,p.Y-r*2.6f,2*r,2*r)); } else { float e=k[j]=="t"?tr:r*1.3f; occ.Add(new RectangleF(p.X-e,p.Y-e,2*e,2*e)); } }
      for(int j=0;j<n.Length;j++){ if(k[j]!="t") continue; var p=P(j); float tp=S*0.0098f; SizeF z; using(var t=Txt(n[j],tp,0,0)){ var q=t.GetBounds(); z=new SizeF(q.Right,q.Bottom);} float gt=tr*1.4f; var cs=new[]{new PointF(p.X-z.Width/2,p.Y+gt),new PointF(p.X-z.Width/2,p.Y-gt-z.Height),new PointF(p.X+gt,p.Y-z.Height/2),new PointF(p.X-gt-z.Width,p.Y-z.Height/2),new PointF(p.X+gt*0.7f,p.Y+gt*0.7f),new PointF(p.X-gt*0.7f-z.Width,p.Y+gt*0.7f),new PointF(p.X+gt*0.7f,p.Y-gt*0.7f-z.Height),new PointF(p.X-gt*0.7f-z.Width,p.Y-gt*0.7f-z.Height)}; int best=0; for(int a=0;a<cs.Length;a++){ var q=new RectangleF(cs[a].X,cs[a].Y,z.Width,z.Height); bool hit=!inner.Contains(q); foreach(var w in occ) if(w.IntersectsWith(q)) hit=true; if(!hit){best=a;break;} if(a==cs.Length-1) miss++; } occ.Add(new RectangleF(cs[best].X-3,cs[best].Y-3,z.Width+6,z.Height+6)); town.Add(new KeyValuePair<int,PointF>(j,cs[best])); }
      for(int j=0;j<n.Length;j++){ var p=P(j); if(k[j]=="p"){ Port(g,p.X-r*3.4f,p.Y-r*1.6f,r*0.9f); continue; } if(k[j]=="t") continue;
        Color c=k[j]=="n"?cN:cD; SizeF z; using(var t=Txt(n[j],px,0,0)){ var q=t.GetBounds(); z=new SizeF(q.Right,q.Bottom);} float gx=r*1.7f; bool ok=false;
        for(int ring=0;ring<9&&!ok;ring++){ float e=ring*px*0.9f; var cs=new[]{new PointF(p.X+gx+e,p.Y-z.Height/2),new PointF(p.X-gx-z.Width-e,p.Y-z.Height/2),new PointF(p.X-z.Width/2,p.Y-gx-z.Height-e),new PointF(p.X-z.Width/2,p.Y+gx+e),new PointF(p.X+gx,p.Y-gx-z.Height-e),new PointF(p.X+gx,p.Y+gx+e),new PointF(p.X-gx-z.Width,p.Y-gx-z.Height-e),new PointF(p.X-gx-z.Width,p.Y+gx+e)};
          foreach(var a in cs){ var q=new RectangleF(a.X-3,a.Y-3,z.Width+6,z.Height+6); bool hit=!inner.Contains(q); if(!hit) foreach(var w in occ) if(w.IntersectsWith(q)){hit=true;break;} if(hit) continue; occ.Add(q); if(ring>0) using(var l=new Pen(c,2.5f)) g.DrawLine(l,p,new PointF(a.X+z.Width/2,a.Y+z.Height/2)); Draw(g,n[j],px,a.X,a.Y,c); ok=true; break; } }
        if(!ok){miss++; Draw(g,n[j],px,p.X+gx,p.Y-z.Height/2,c);} Dia(g,p.X,p.Y,r*1.25f,c); }
      foreach(var t in town) Draw(g,n[t.Key],S*0.0098f,t.Value.X,t.Value.Y,Color.FromArgb(58,42,28)); float lx=S*0.075f, ly=S*0.855f, lh=S*0.0175f, lp=S*0.0115f; using(var bg=new SolidBrush(Color.FromArgb(225,240,228,200))) using(var kp=new Pen(Color.FromArgb(74,56,40),4)){ g.FillRectangle(bg,lx,ly,S*0.235f,lh*4.7f); g.DrawRectangle(kp,lx,ly,S*0.235f,lh*4.7f);} Color ink=Color.FromArgb(74,56,40);
      Dia(g,lx+lh,ly+lh*0.9f,r*1.6f,cN); Draw(g,"新しく足す洞窟",lp,lx+lh*2,ly+lh*0.45f,ink); Dia(g,lx+lh,ly+lh*1.9f,r*1.6f,cD); Draw(g,"いまある洞窟・塔・神殿",lp,lx+lh*2,ly+lh*1.45f,ink); Port(g,lx+lh,ly+lh*2.9f,r*1.3f); Draw(g,"桟橋のある町",lp,lx+lh*2,ly+lh*2.45f,ink);
      float m=S*0.9f/16128f*2000f; using(var kp=new Pen(ink,6)){ g.DrawLine(kp,lx+lh*0.6f,ly+lh*3.95f,lx+lh*0.6f+m,ly+lh*3.95f);} Draw(g,"2km",lp,lx+lh*1.1f+m,ly+lh*3.5f,ink);
      b.Save(o); } return "重なりを避けられなかった名前 "+miss; } }
'@
$p = Get-Content -Raw -Encoding UTF8 "$PSScriptRoot\data\w2_places.json" | ConvertFrom-Json
[Lab]::Run($In,$Out,[string[]]($p|%{$_.name}),[double[]]($p|%{$_.u}),[double[]]($p|%{$_.v}),[string[]]($p|%{$_.kind}))
