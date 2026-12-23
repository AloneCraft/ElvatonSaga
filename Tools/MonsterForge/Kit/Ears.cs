using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>
/// 獣やコウモリの大きな耳。付け根は巻いた筒で、先へ向けて開く薄い葉。表と裏の面を式で直接張る（角をくり抜いて作ると、継ぎ目が黒い筋になり、付け根が板に見える）。
/// 原点が付け根、+Y が先、+Z が開いた側。Place で頭へ置き、付け根は 3〜5cm 埋める。
/// </summary>
public sealed class Ear
{
    /// <summary>長さと、いちばん広い所の半分の幅、真ん中の厚み（m）。</summary>
    public float Len = .40f, Half = .11f, Thick = .010f;
    /// <summary>先が +X（外）と +Z（前）へ曲がる量。長さとの比。</summary>
    public float Out = .10f, Fore = -.10f;
    /// <summary>縁の欠け。u は -1（内の縁）か 1（外の縁）、v は付け根 0〜先 1、深さは幅との比。</summary>
    public (float u, float v, float deep)[] Nicks = { (1, .60f, .20f), (-1, .78f, .16f) };
    public Vector3 At; public Quaternion Q = Quaternion.Identity;

    const int Nu = 12, Nv = 17; static float Along(float v, params float[] k) { float x = Math.Clamp(v, 0, 1) * (k.Length - 1); int i = Math.Min((int)x, k.Length - 2); x -= i; float P(int j) => k[Math.Clamp(j, 0, k.Length - 1)]; return .5f * (2 * P(i) + (P(i + 1) - P(i - 1)) * x + (2 * P(i - 1) - 5 * P(i) + 4 * P(i + 1) - P(i + 2)) * x * x + (3 * P(i) - P(i - 1) - 3 * P(i + 1) + P(i + 2)) * x * x * x); }
    /// <summary>厚みの真ん中の面。u は内の縁 -1〜外の縁 1、v は付け根 0〜先 1。</summary>
    (Vector3 p, Vector3 n) Mid(float u, float v)
    {
        float w = Half * Max(.02f, Along(v, .46f, .74f, .96f, 1.0f, .88f, .62f, .30f, .02f)), a = Along(v, 150, 118, 88, 70, 60, 54, 50, 46) * PI / 180, r = a > PI / 2 ? w : w / Sin(a), k = 1; foreach (var (nu, nv, d) in Nicks) k -= d * Max(0, 1 - Abs(v - nv) / .035f) * Max(0, u * nu); a *= k; float s = Sin(u * a), c = Cos(u * a);
        return (new(Out * Len * v * v + r * s, v * Len, Fore * Len * v * v + r * (1 - c)), new(-s, 0, c));
    }
    static float Row(int j) => j / (float)Nv; float Fat(float u, float v) => Thick * .5f * (1 - .72f * Pow(Abs(u), 4)) * (1.25f - .6f * v);

    (int nx, int ny, int nz, Vector3 lo, float cell, float[] d, int[] near) map; const int Su = 32, Sv = 48; Vector3[] dots;
    void Draw()
    {
        if (dots != null) return; dots = new Vector3[(Su + 1) * (Sv + 1)]; for (int j = 0; j <= Sv; j++) for (int i = 0; i <= Su; i++) dots[j * (Su + 1) + i] = Mid(i * 2f / Su - 1, j / (float)Sv).p;
        const float cell = .009f; var lo = dots.Aggregate(Vector3.Min) - new Vector3(.03f); var hi = dots.Aggregate(Vector3.Max) + new Vector3(.03f); int nx = (int)((hi.X - lo.X) / cell) + 2, ny = (int)((hi.Y - lo.Y) / cell) + 2, nz = (int)((hi.Z - lo.Z) / cell) + 2; map = (nx, ny, nz, lo, cell, new float[nx * ny * nz], new int[nx * ny * nz]);
        Parallel.For(0, nz, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, z => { for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) { var p = lo + new Vector3(x, y, z) * cell; float b = 1e9f; int k = 0; for (int i = 0; i < dots.Length; i++) { float d = Vector3.DistanceSquared(p, dots[i]); if (d < b) { b = d; k = i; } } int o = (z * ny + y) * nx + x; map.d[o] = Sqrt(b); map.near[o] = k; } });
    }
    float Far(Vector3 p)
    {
        var (nx, ny, nz, lo, cell, d, _) = map; var q = (p - lo) / cell; var c = Vector3.Clamp(q, Vector3.Zero, new(nx - 1.001f, ny - 1.001f, nz - 1.001f)); int x = (int)c.X, y = (int)c.Y, z = (int)c.Z, o = (z * ny + y) * nx + x; float a = c.X - x, b = c.Y - y, e = c.Z - z; float L(int i) => (d[i] * (1 - a) + d[i + 1] * a) * (1 - b) + (d[i + nx] * (1 - a) + d[i + nx + 1] * a) * b; return L(o) * (1 - e) + L(o + nx * ny) * e + Vector3.Distance(q, c) * cell - Thick * .4f;
    }
    /// <summary>体の座標から、耳の上の場所を引く。u・v は Mid と同じ、front は表（内側）で 1・裏で 0。右の耳も左へ写して読む。</summary>
    public (float u, float v, float front) Where(Vector3 p)
    {
        Draw(); p.X = Abs(p.X); p = Vector3.Transform(p - At, Quaternion.Conjugate(Q)); var (nx, ny, nz, lo, cell, _, near) = map; var c = Vector3.Clamp((p - lo) / cell + new Vector3(.5f), Vector3.Zero, new(nx - 1, ny - 1, nz - 1)); int k = near[((int)c.Z * ny + (int)c.Y) * nx + (int)c.X]; float u = k % (Su + 1) * 2f / Su - 1, v = k / (Su + 1) / (float)Sv;
        for (int i = 0; i < 4; i++) { const float h = .01f; var m = Mid(u, v).p; var a = (Mid(u + h, v).p - m) / h; var b = (Mid(u, v + h).p - m) / h; var d = p - m; float aa = a.LengthSquared(), bb = b.LengthSquared(), ab = Vector3.Dot(a, b), da = Vector3.Dot(d, a), db = Vector3.Dot(d, b), det = aa * bb - ab * ab; if (Abs(det) < 1e-14f) break; u = Math.Clamp(u + Math.Clamp((da * bb - db * ab) / det, -.1f, .1f), -1, 1); v = Math.Clamp(v + Math.Clamp((db * aa - da * ab) / det, -.05f, .05f), 0, 1); }
        var (q, n) = Mid(u, v); return (u, v, Stuffs.Step(-.0006f, .0006f, Vector3.Dot(p - q, n)));
    }

    /// <summary>左の耳の形。右は Flip() する。</summary>
    public Shape Shape
    {
        get
        {
            Draw(); var s = new Solid { Cell = .004f }; foreach (float side in new[] { 1f, -1f }) for (int j = 0; j <= Nv; j++) for (int i = 0; i <= Nu; i++) { float u = Sin((i * 2f / Nu - 1) * PI / 2 * .8f) / Sin(PI / 2 * .8f), v = Row(j); foreach (var (_, nv, _) in Nicks) if (Abs(v - nv) < .5f / Nv) v = nv; var (p, n) = Mid(u, v); s.V.Add(p + n * side * Fat(u, v)); }
            int W = Nu + 1, M = W * (Nv + 1); void T(int a, int b, int c, bool f) => s.I.AddRange(f ? new[] { a, b, c } : new[] { a, c, b }); void Quad(int a, int b, int c, int d, bool f, bool x) { if (x) { T(a, b, d, f); T(a, d, c, f); } else { T(a, b, c, f); T(b, d, c, f); } }
            for (int j = 0; j < Nv; j++) for (int i = 0; i < Nu; i++) { int a = j * W + i; Quad(a, a + 1, a + W, a + W + 1, true, (i + j) % 2 == 0); Quad(a + M, a + 1 + M, a + W + M, a + W + 1 + M, false, (i + j) % 2 == 0); }
            for (int j = 0; j < Nv; j++) { int a = j * W, b = a + Nu; Quad(a, a + W, a + M, a + W + M, true, true); Quad(b, b + W, b + M, b + W + M, false, true); } for (int i = 0; i < Nu; i++) { int t = Nv * W + i; Quad(i, i + 1, i + M, i + 1 + M, false, true); Quad(t, t + 1, t + M, t + 1 + M, true, true); }
            return new Shape(Far, map.lo + new Vector3(.025f), map.lo + new Vector3(map.nx - 1, map.ny - 1, map.nz - 1) * map.cell - new Vector3(.025f), Thick) { Need = 1e3f, Net = (_, _) => new Solid { V = new(s.V), I = new(s.I), Cell = s.Cell } }.Spin(Q).Move(At);
        }
    }
    /// <summary>左右の耳を足す。skin は内側、fur は裏と縁の質感。骨の名前は name_l・name_r。</summary>
    public void Add(Builder b, string name, Stuff skin, Stuff fur)
    {
        var all = fur.Over(skin, s => { var (u, _, f) = Where(s.P); return f * Stuffs.Step(.95f, .84f, Abs(u) + .05f * s.Noise(.008f)); }); foreach (var (n, right) in new[] { (name + "_l", false), (name + "_r", true) }) { var p = b.Add(name, right ? Shape.Flip() : Shape, all, n); p.AsIs = true; p.Hard = 80; p.Min = (Nu * Nv * 4 + Nu * 4 + Nv * 4) * 21 / 20; }
    }
}
