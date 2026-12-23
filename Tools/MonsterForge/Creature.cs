using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>表面の 1 点の見た目。Color は sRGB。Soft は光がにじむ強さ（薄い所・ぬれた所を大きく）。</summary>
public struct Texel { public Vector3 Color; public float Rough, Ao, Soft; /// <summary>光る強さと金属らしさ（0〜1）。</summary>
    public float Glow, Metal; public Texel(Vector3 color, float rough = .5f, float ao = 1, float soft = .5f, float glow = 0, float metal = 0) { Color = color; Rough = rough; Ao = ao; Soft = soft; Glow = glow; Metal = metal; } }

/// <summary>u・v（0〜1）で表す 1 枚の面。形・細かい凹凸・色・骨の割り当てを、同じ u・v の式で書く。単位は m、Y が上、+Z が正面。</summary>
public sealed class Patch
{
    public string Name = "patch"; public Vector2 Lo, Hi = Vector2.One;    // 画像の中の置き場所（0〜1。面どうしで重ねない）
    public int Nu = 32, Nv = 32; public bool Wrap = true;                 // Wrap：u がひと回りしてつながる（筒）
    public Func<float, float, Vector3> Pos;                               // 形。面の表は u 方向 × v 方向の外積の側。裏返しなら Flip
    public Func<float, float, float> Height = (_, _) => 0;                // 画像の凹凸だけで表す細かい高さ（m）
    public Func<float, float, Texel> Paint;
    public Func<float, float, Vector3, List<(int bone, float w)>> Weight;
    public bool Flip;
}

public static class Skin
{
    public static ((int, int, int, int), Vector4) Four(List<(int bone, float w)> l)
    {
        var g = l.Where(x => x.w > 1e-4f).GroupBy(x => x.bone).Select(x => (b: x.Key, w: x.Sum(y => y.w))).OrderByDescending(x => x.w).Take(4).ToList(); if (g.Count == 0) throw new Exception("骨の割り当てが空です"); float s = g.Sum(x => x.w); while (g.Count < 4) g.Add((g[0].b, 0));
        return ((g[0].b, g[1].b, g[2].b, g[3].b), new Vector4(g[0].w, g[1].w, g[2].w, g[3].w) / s);
    }
    /// <summary>面を三角形にする。同じ位置の点は法線をそろえるので、筒の継ぎ目や先端に線が出ない。</summary>
    public static Mesh Grid(Patch p, Mat mat)
    {
        var m = new Mesh { Name = p.Name, Mat = mat };
        for (int j = 0; j <= p.Nv; j++) for (int i = 0; i <= p.Nu; i++)
        {
            float u = i / (float)p.Nu, v = j / (float)p.Nv; var x = p.Pos(p.Wrap && i == p.Nu ? 0 : u, v); m.V.Add(x); m.T.Add(new(p.Lo.X + (p.Hi.X - p.Lo.X) * u, p.Lo.Y + (p.Hi.Y - p.Lo.Y) * v)); var (b, w) = Four(p.Weight(u, v, x)); m.J.Add(b); m.Wt.Add(w);
        }
        for (int j = 0; j < p.Nv; j++) for (int i = 0; i < p.Nu; i++)
        {
            int a = j * (p.Nu + 1) + i, b = a + 1, c = a + p.Nu + 1, d = c + 1; void T(int x, int y, int z) { if (Vector3.Cross(m.V[y] - m.V[x], m.V[z] - m.V[x]).LengthSquared() < 1e-18f) return; if (p.Flip) m.Tri(x, z, y); else m.Tri(x, y, z); } T(a, b, d); T(a, d, c);
        }
        var sum = new Dictionary<(int, int, int), Vector3>(); (int, int, int) K(Vector3 v) => ((int)Round(v.X * 2e4f), (int)Round(v.Y * 2e4f), (int)Round(v.Z * 2e4f));
        for (int i = 0; i < m.I.Count; i += 3) { var n = Vector3.Cross(m.V[m.I[i + 1]] - m.V[m.I[i]], m.V[m.I[i + 2]] - m.V[m.I[i]]); for (int e = 0; e < 3; e++) { var k = K(m.V[m.I[i + e]]); sum[k] = sum.GetValueOrDefault(k) + n; } }
        m.N = m.V.Select(v => { var n = sum.GetValueOrDefault(K(v)); return n.LengthSquared() > 1e-24f ? Vector3.Normalize(n) : Vector3.UnitY; }).ToList(); return m;
    }
    /// <summary>色・凹凸・荒さの画像を焼く。凹凸は glTF の向き（緑が上）。荒さの画像は R=くぼみの暗さ、G=荒さ、B=光のにじみ。</summary>
    public static (Img color, Img normal, Img rm) Bake(IEnumerable<Patch> patches, int size)
    {
        Img c = new(size, size), n = new(size, size), r = new(size, size); Array.Fill(c.P, new Vector4(0, 0, 0, 1)); Array.Fill(n.P, new Vector4(.5f, .5f, 1, 1)); Array.Fill(r.P, new Vector4(1, .5f, 0, 1)); const int pad = 6;
        foreach (var p in patches)
        {
            int x0 = (int)Floor(p.Lo.X * size) - pad, x1 = (int)Ceiling(p.Hi.X * size) + pad, y0 = (int)Floor(p.Lo.Y * size) - pad, y1 = (int)Ceiling(p.Hi.Y * size) + pad; float du = 1 / ((p.Hi.X - p.Lo.X) * size), dv = 1 / ((p.Hi.Y - p.Lo.Y) * size); float Cu(float u) => p.Wrap ? u - Floor(u) : Math.Clamp(u, 0, 1);
            Parallel.For(Math.Max(0, y0), Math.Min(size, y1), new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, y =>
            {
                for (int x = Math.Max(0, x0); x < Math.Min(size, x1); x++)
                {
                    float u = Cu(((x + .5f) / size - p.Lo.X) / (p.Hi.X - p.Lo.X)), v = Math.Clamp(((y + .5f) / size - p.Lo.Y) / (p.Hi.Y - p.Lo.Y), 0, 1), va = Math.Max(0, v - dv), vb = Math.Min(1, v + dv), ua = Cu(u - du), ub = Cu(u + du);
                    float lu = Max(Vector3.Distance(p.Pos(ua, v), p.Pos(ub, v)), 1e-5f), lv = Max(Vector3.Distance(p.Pos(u, va), p.Pos(u, vb)), 1e-5f); var t = p.Paint(u, v);
                    float su = Math.Clamp((p.Height(ub, v) - p.Height(ua, v)) / lu, -3, 3), sv = Math.Clamp((p.Height(u, vb) - p.Height(u, va)) / lv, -3, 3); var k = Vector3.Normalize(new Vector3(-su, sv, 1)) * .5f + new Vector3(.5f);
                    c[x, y] = new(t.Color, 1 - t.Glow); n[x, y] = new(k, 1); r[x, y] = new(t.Ao, t.Rough, t.Soft, 1 - t.Metal);
                }
            });
        }
        return (c, n, r);
    }
}

/// <summary>できあがった 1 体。材質は 1 つ（Body）だけを使う。</summary>
public sealed class Creature
{
    public string Name; public List<Mesh> Parts = new(); public Rig Rig = new(); public List<Clip> Clips = new(); public Img Base, Normal, Rm; public string Log = ""; /// <summary>面ごとに平らな形。骨は移動だけなので、確認の絵では姿勢ごとに面の向きを求め直す。画像は使わず、材質は専用の台本で作る。</summary>
    public bool Flat; /// <summary>土台で作った時の部品と、面を減らした時のずれ（確かめ用）。</summary>
    public List<Piece> Pieces = new(); public float Err; /// <summary>点ごとの部品の名前（確かめ用）。</summary>
    public List<string> Of = new();
    /// <summary>作れる種類。Make(int 画像の大きさ) を持つ公開クラスを自動で集める。クラスの名前が UE の素材の名前（SK_名前）にもなる。</summary>
    public static readonly Dictionary<string, Func<int, Creature>> All = typeof(Creature).Assembly.GetExportedTypes().Select(t => (t.Name, m: t.GetMethod("Make", new[] { typeof(int) }))).Where(x => x.m != null && x.m.IsStatic && x.m.ReturnType == typeof(Creature)).ToDictionary(x => x.Name, x => x.m.CreateDelegate<Func<int, Creature>>());

    /// <summary>面をまとめて、画像を焼き、形にする。骨と動きは呼ぶ側で先に作る。</summary>
    public static Creature Build(string name, Rig rig, List<Patch> patches, List<Clip> clips, int size)
    {
        var (c, n, r) = Skin.Bake(patches, size); var mat = new Mat { Name = "Body", Base = c, Normal = n, Rough = r }; return new Creature { Name = name, Rig = rig, Clips = clips, Base = c, Normal = n, Rm = r, Parts = patches.Select(p => Skin.Grid(p, mat)).ToList() };
    }
    /// <summary>毎秒 30 こまの動き。loop なら最後のこまを最初と同じにする。f には 0〜1 の時刻が来る。</summary>
    public static Clip Clip(Rig rig, string name, float sec, bool loop, Action<Pose, float> f)
    {
        var c = new Clip { Name = name }; int n = (int)Round(sec * 30); for (int i = 0; i <= n; i++) { var p = new Pose(rig); f(p, loop && i == n ? 0 : i / (float)n); c.Frames.Add(p); } return c;
    }
}
