param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path)
$src = @'
using System; using System.IO; using System.Drawing; using System.Drawing.Imaging; using System.Drawing.Drawing2D; using System.Runtime.InteropServices;
public static class WorldPlan {
  const int S = 2048; // 出来上がりの分類の画像。1 画素 = 7.875m
  static double Sm(double t){ t=Math.Max(0,Math.Min(1,t)); return t*t*(3-2*t); }
  static double H(int x,int y,int s){ unchecked{ uint h=(uint)(x*374761393+y*668265263+s*974711); h=(h^(h>>13))*1274126177u; return ((h^(h>>16))&0xffff)/65535.0; } }
  static double N(double x,double y,int s){ int a=(int)Math.Floor(x),b=(int)Math.Floor(y); double u=Sm(x-a),v=Sm(y-b);
    return (H(a,b,s)*(1-u)+H(a+1,b,s)*u)*(1-v)+(H(a,b+1,s)*(1-u)+H(a+1,b+1,s)*u)*v; }
  static double F(double x,double y,int s){ return (N(x/90,y/90,s)*0.6+N(x/35,y/35,s+1)*0.3+N(x/14,y/14,s+2)*0.1)*2-1; }
  static double Mid(double v){ return 452+(565-452)*Sm(v/0.5); }
  static double Div(double u){ return 621+(765-621)*Sm(u/0.5); }
  // 左上は、元の地図を縦横同じ割合（A）で縮めて置く。歪ませない。南へ伸ばすのは、輪の島々より下だけ（G）。
  const double A=468.0/1024.0, Y0=790, Yb=250, S1=(288.0-(0.0)-A*Yb/2+0.97)/(Yb/2+1008);
  static double G(double y){ if(y<=Y0) return 297+A*y; double g=297+A*Y0,t=y-Y0; if(t<Yb) return g+A*t+(S1-A)*t*t/(2*Yb); return g+(A+S1)*Yb/2+S1*(t-Yb); }
  static double Lp(double a,double b,double t){ return a+(b-a)*t; }
  static void Src(double u,double v,out double x,out double y){
    double m=v<0.5?Lp(565,Mid(v),Sm((v-0.15)/0.13)):565; double d=765; double yo=v<0.5 ? 297+(d-297)*(v/0.5) : d+(946-d)*((v-0.5)/0.5);
    if(u>=0.5){ x=m+(766-m)*((u-0.5)/0.5); y=yo; return; }
    // 左下の三日月の小島と大きな島も、同じ割合のまま置く（まわりは海）
    if((u*S-262)*(u*S-262)+(v*S-1438)*(v*S-1438)<115*115){ x=217+A*(u*S-262); y=822+A*(v*S-1438); return; }
    if(u*S>=700&&v*S>=1620){ if(u*S>=980){ x=0; y=0; return; } x=515+A*(u*S-870); y=903+A*(v*S-1800); return; }
    double px=u*S, py=v*S, w=Sm((px-760)/264); x=565-A*(1024-px)+(m-565)*w; y=Lp(G(py),yo,w); }
  static int Cls(int r,int g,int b){
    int[,] c={{40,50,140,1},{30,85,165,1},{100,195,225,1},{70,140,200,1},{110,190,60,3},{55,155,55,4},{95,65,30,5},{70,50,25,5},{130,105,60,5},{200,200,125,7},{240,245,248,10},{190,205,220,10}};
    int best=0; double bd=1e9; for(int i=0;i<c.GetLength(0);i++){ double dr=r-c[i,0],dg=g-c[i,1],db=b-c[i,2],d=dr*dr+dg*dg+db*db; if(d<bd){bd=d;best=c[i,3];} } return best; }
  public static string Run(string jpg,string mask,string outMask,string outPng){
    int W,Ht; int[] sc; double k;
    using(var im=new Bitmap(jpg)){ W=im.Width;Ht=im.Height;k=W/1200.0; sc=new int[W*Ht];
      var bd=im.LockBits(new Rectangle(0,0,W,Ht),ImageLockMode.ReadOnly,PixelFormat.Format24bppRgb); byte[] p=new byte[bd.Stride*Ht]; Marshal.Copy(bd.Scan0,p,0,p.Length); im.UnlockBits(bd);
      for(int y=0;y<Ht;y++)for(int x=0;x<W;x++){int i=y*bd.Stride+x*3; int cc=Cls(p[i+2],p[i+1],p[i]); if(cc==10&&y>470*k) cc=5; if(cc==7&&p[i+2]<182) cc=3; sc[y*W+x]=cc;} }
    double[,] pins={{645,750},{680,740},{725,702},{730,650},{700,595},{643,838}};
    for(int q=0;q<6;q++){int cx=(int)(pins[q,0]*k),cy=(int)(pins[q,1]*k),r=(int)(12*k); for(int y=cy-r;y<=cy+r;y++)for(int x=cx-r;x<=cx+r;x++) if((x-cx)*(x-cx)+(y-cy)*(y-cy)<=r*r) sc[y*W+x]=0;}
    // 多数決でならす
    int R0=(int)Math.Round(4*k); int[] sm=new int[W*Ht]; int x0=(int)(127*k),x1=(int)(772*k),y0=(int)(290*k),y1=(int)(953*k);
    for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){ int rr=((x<440*k&&y<662*k)||(x<260*k&&y>790*k))?2:R0,best=0; while(best==0&&rr<60*k){ int[] c=new int[11]; for(int j=-rr;j<=rr;j++)for(int i=-rr;i<=rr;i++){int X=x+i,Y=y+j; if(X<x0||X>=x1||Y<y0||Y>=y1)continue; c[sc[Y*W+X]]++;} int bv=0; for(int q=1;q<11;q++) if(c[q]>bv){bv=c[q];best=q;} rr+=6; } sm[y*W+x]=best; }
    byte[] mb=File.ReadAllBytes(mask); int off=mb.Length-1024*1024; byte[] o=new byte[S*S];
    for(int y=0;y<S;y++)for(int x=0;x<S;x++){
      if(x>=1024&&y>=1024){ o[y*S+x]=mb[off+(y-1024)*1024+(x-1024)]; continue; }
      // つなぎ目：南の縁の地形を、ゆらぎを付けて外へ延ばす
      int ex=Math.Max(0,x-1024),ey=Math.Max(0,y-1024); double dx=Math.Max(0,1024-x),dy=Math.Max(0,1024-y); double dist=Math.Sqrt(dx*dx+dy*dy);
      double reach=55+45*F(x,y,7);
      if(dist<reach){ int jx=(int)(F(x,y,21)*18),jy=(int)(F(x,y,31)*18); int gx=Math.Max(0,Math.Min(1023,ex+(dy>0?jx:0))),gy=Math.Max(0,Math.Min(1023,ey+(dx>0?jy:0))); o[y*S+x]=mb[off+gy*1024+gx]; continue; }
      double am=Lp(2,16,Math.Max(Sm((x-700)/324.0),Sm((y-800)/300.0))); double wx=x+F(x,y,1)*am, wy=y+F(x,y,11)*am; double sx,sy; Src(Math.Max(0,Math.Min(1,wx/S)),Math.Max(0,Math.Min(1,wy/S)),out sx,out sy);
      if(sx<130||sy<300||sy>938){ o[y*S+x]=1; continue; } int X=Math.Max(x0,Math.Min(x1-1,(int)(sx*k))),Y=Math.Max(y0,Math.Min(y1-1,(int)(sy*k))); o[y*S+x]=(byte)sm[Y*W+X]; }
    File.WriteAllBytes(outMask,o);
    Color[] pal={Color.Black,Color.FromArgb(52,92,150),Color.FromArgb(92,150,196),Color.FromArgb(146,182,98),Color.FromArgb(74,122,64),Color.FromArgb(142,118,88),Color.FromArgb(112,100,92),Color.FromArgb(218,198,132),Color.FromArgb(190,160,110),Color.Gray,Color.FromArgb(236,241,246)};
    int P=1200; using(var bm=new Bitmap(P,P,PixelFormat.Format24bppRgb)){ for(int y=0;y<P;y++)for(int x=0;x<P;x++) bm.SetPixel(x,y,pal[Math.Min((int)o[(y*S/P)*S+(x*S/P)],10)]);
      using(var g=Graphics.FromImage(bm)){ g.SmoothingMode=SmoothingMode.AntiAlias; g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAlias;
        using(var pen=new Pen(Color.FromArgb(230,255,255,255),3)){pen.DashStyle=DashStyle.Dash; g.DrawRectangle(pen,P/2,P/2,P/2-2,P/2-2);} Labels(g,P); }
      bm.Save(outPng,ImageFormat.Png); }
    int[] cn=new int[11]; foreach(byte c in o) cn[Math.Min((int)c,10)]++; return W+"x"+Ht+" / "+string.Join(",",cn); }
  public static double[,] Pins=new double[0,0]; public static string[] Names=new string[0]; public static bool[] Area=new bool[0];
  static void Labels(Graphics g,int P){ using(var f=new Font("Yu Gothic UI",19,FontStyle.Bold,GraphicsUnit.Pixel)) using(var fa=new Font("Yu Gothic UI",27,FontStyle.Bold,GraphicsUnit.Pixel))
    for(int i=0;i<Names.Length;i++){ float x=(float)(Pins[i,0]*P),y=(float)(Pins[i,1]*P); var ft=Area[i]?fa:f; var sz=g.MeasureString(Names[i],ft); float tx=Area[i]?x-sz.Width/2:x+10,ty=y-sz.Height/2; if(tx+sz.Width>P-4) tx=x-sz.Width-10;
      using(var b=new SolidBrush(Color.FromArgb(Area[i]?120:190,20,24,30))) g.FillRectangle(b,tx,ty,sz.Width,sz.Height); g.DrawString(Names[i],ft,Brushes.White,tx,ty);
      if(!Area[i]){ g.FillEllipse(Brushes.White,x-8,y-8,16,16); g.FillEllipse(Brushes.Firebrick,x-6,y-6,12,12);} } }
}
'@
Add-Type -TypeDefinition $src -ReferencedAssemblies System.Drawing
$pts = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot 'data\labels.json') | ConvertFrom-Json
$n=$pts.Count; $a = New-Object 'double[,]' $n,2; $names=New-Object 'string[]' $n; $ar=New-Object 'bool[]' $n
for($i=0;$i -lt $n;$i++){ $a[$i,0]=$pts[$i].u; $a[$i,1]=$pts[$i].v; $names[$i]=$pts[$i].name; $ar[$i]=[bool]$pts[$i].area }
[WorldPlan]::Pins=$a; [WorldPlan]::Names=$names; [WorldPlan]::Area=$ar
$jpg = Get-Item (Join-Path $Root '仕様書\Webからダウンロード\北オフェーリア.jpg')
[WorldPlan]::Run($jpg.FullName, "$Root\WorldData\W1\terrain_mask.evsmask", "$Root\Work\WorldPlan\world_plan_mask.raw", "$Root\Work\WorldPlan\world_plan.png")
