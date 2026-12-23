param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path)
# 分類の画像から見取り図だけを描き直す（compose.ps1 の描き方と同じ）
$src = @'
using System; using System.IO; using System.Drawing; using System.Drawing.Imaging; using System.Drawing.Drawing2D;
public static class Overview {
  const int S=2048;
  public static void Run(string raw,string outPng){ byte[] o=File.ReadAllBytes(raw);
    Color[] pal={Color.Black,Color.FromArgb(52,92,150),Color.FromArgb(92,150,196),Color.FromArgb(146,182,98),Color.FromArgb(74,122,64),Color.FromArgb(142,118,88),Color.FromArgb(112,100,92),Color.FromArgb(218,198,132),Color.FromArgb(190,160,110),Color.Gray,Color.FromArgb(236,241,246)};
    int P=1200; using(var bm=new Bitmap(P,P,PixelFormat.Format24bppRgb)){ for(int y=0;y<P;y++)for(int x=0;x<P;x++) bm.SetPixel(x,y,pal[Math.Min((int)o[(y*S/P)*S+(x*S/P)],10)]);
      using(var g=Graphics.FromImage(bm)){ g.SmoothingMode=SmoothingMode.AntiAlias; g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAlias;
        using(var pen=new Pen(Color.FromArgb(230,255,255,255),3)){pen.DashStyle=DashStyle.Dash; g.DrawRectangle(pen,P/2,P/2,P/2-2,P/2-2);} Labels(g,P); }
      bm.Save(outPng,ImageFormat.Png); }
  }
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
[Overview]::Pins=$a; [Overview]::Names=$names; [Overview]::Area=$ar
[Overview]::Run("$Root\Work\WorldPlan\world_plan_mask.raw", "$Root\Work\WorldPlan\world_plan.png")
