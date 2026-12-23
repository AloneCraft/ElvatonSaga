using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>よく使う部品：目玉・歯の列・爪・角・毛の房。Builder へ部品を足す。</summary>
public static class Parts
{
    /// <summary>目玉。look の向きに黒目を描く。slit は縦長の瞳、glow は光る強さ。</summary>
    public static Piece Eye(this Builder b, string name, Vector3 c, float r, Vector3 look, Vector3 iris, string bone, float irisSize = .55f, bool slit = false, float glow = 0, Vector3? white = null)
    {
        look = Vector3.Normalize(look); var x = Vector3.Normalize(Vector3.Cross(Vector3.UnitY, look)); var y = Vector3.Cross(look, x); var w = white ?? new(.80f, .76f, .66f);
        var p = b.Add(name, Shape.Ball(c, r), new Stuff { Paint = s => { var d = Vector3.Normalize(s.P - c); float u = Vector3.Dot(d, x), v = Vector3.Dot(d, y), f = Vector3.Dot(d, look), a = f > 0 ? Sqrt(u * u + v * v) : 1, pu = slit ? Sqrt(u * u * 9 + v * v * .7f) : a, k = a / irisSize; float ray = Sdf.Noise(new(Atan2(v, u) * 5, k * 2, 3)); var col = Stuffs.Mix(w, w * new Vector3(.75f, .35f, .3f), Stuffs.Step(.75f, 1, a) * .6f + Stuffs.Veins(d, .5f, 6) * .4f * a); float inI = Stuffs.Step(1.06f, .97f, k), inP = Stuffs.Step(1.05f, .90f, pu / (irisSize * .48f)); col = Stuffs.Mix(col, Stuffs.Mix(iris * 1.3f, iris * .45f, Stuffs.Step(.45f, 1, k) + .5f * ray), inI); col = Stuffs.Mix(col, new(.02f, .018f, .02f), inP); return new(col, .10f, 1, .5f, glow * inI * (1 - inP)); } }, bone, r * .12f, 1.5f); p.Min = 200; return p;
    }
    /// <summary>歯の列。line は 0〜1 の位置（端から端）、dir は歯の伸びる向き、face は歯の表の向き。size は 0〜1 の位置から長さの倍率。</summary>
    public static Piece Teeth(this Builder b, string name, int n, Func<float, Vector3> line, Func<float, Vector3> dir, Func<float, Vector3> face, float len, float radius, string bone, Func<float, float> size = null, Vector3? color = null, float curve = .15f)
    {
        var col = color ?? new(.84f, .78f, .62f); var p = b.Add(name, Shape.Horn(new(0, -len * .25f, 0), new(0, len * .5f, len * curve), new(0, len, 0), radius, .6f), Stuffs.Fang(col, col * new Vector3(.55f, .42f, .32f), len), bone, Min(radius * .30f, len * .05f)); p.Copies = new();
        for (int i = 0; i < n; i++) { float t = n == 1 ? .5f : i / (n - 1f), k = size?.Invoke(t) ?? 1; p.Copies.Add(new Copy { At = line(t), Q = Shape.Frame(dir(t) + new Vector3(Sin(i * 12.9f), Sin(i * 7.7f), Sin(i * 4.1f)) * .10f, face(t)), Scale = k * (.9f + .2f * Abs(Sin(i * 5.3f))), Bone = bone.Contains('*') ? null : bone }); } return p;
    }
    /// <summary>爪を何本も置く。それぞれ付け根・先・骨。curl は背の側（up）へのふくらみ。</summary>
    public static Piece Claws(this Builder b, string name, float len, float radius, Vector3 color, params (Vector3 at, Vector3 dir, Vector3 up, float size, string bone)[] each) => b.Claws(name, len, radius, color, .05f, each);
    /// <summary>hook は、先が腹の側へ戻る量（長さとの比）。つかむ爪は .35 ほど。</summary>
    public static Piece Claws(this Builder b, string name, float len, float radius, Vector3 color, float hook, params (Vector3 at, Vector3 dir, Vector3 up, float size, string bone)[] each)
    {
        var p = b.Add(name, Shape.Horn(new(0, -len * .2f, 0), new(0, len * .55f, len * .30f), new(0, len, -len * hook), radius, .75f), Stuffs.Fang(color, color * .55f, len), "*", Min(radius * .28f, len * .05f)); p.Copies = each.Select(e => new Copy { At = e.at, Q = Shape.Frame(e.dir, e.up), Scale = e.size, Bone = e.bone }).ToList(); return p;
    }
    /// <summary>体の面に小さな物をまく（毛の房・とげ・石）。mask が 0.5 を超える所へ、gap の間隔で置く。flow の向きへ寝かせ、lift（0〜1）だけ起こす。</summary>
    public static List<Copy> Scatter(Shape on, float gap, Func<Vector3, float> mask, Func<Vector3, Vector3> flow, float lift = .35f, float sink = 0, Func<Vector3, float> size = null, int seed = 1, int max = 400)
    {
        var rnd = new Random(seed); var r = new List<Copy>(); var box = on.Hi - on.Lo;
        for (int i = 0; i < 60000 && r.Count < max; i++)
        {
            var p = on.Lo + box * new Vector3(rnd.NextSingle(), rnd.NextSingle(), rnd.NextSingle()); float d = on.F(p); if (Abs(d) > gap) continue; for (int k = 0; k < 4; k++) p -= Sdf.Grad(on.F, p) * on.F(p); if (Abs(on.F(p)) > gap * .05f || mask(p) < .5f || r.Any(c => Vector3.DistanceSquared(c.At, p) < gap * gap)) continue;
            var n = Sdf.Grad(on.F, p); var f = flow(p); f -= n * Vector3.Dot(f, n); if (f.LengthSquared() < 1e-6f) continue; f = Vector3.Normalize(f) + .25f * new Vector3(rnd.NextSingle() - .5f, rnd.NextSingle() - .5f, rnd.NextSingle() - .5f); r.Add(new Copy { At = p - n * sink, Q = Shape.Frame(Vector3.Normalize(f) * (1 - lift) + n * lift, n), Scale = (size?.Invoke(p) ?? 1) * (.75f + .5f * rnd.NextSingle()), Mirror = rnd.Next(2) == 0 });
        }
        return r;
    }
    // 毛束の 3 本の毛：根元・中ほど・先。根元は体の中へ沈める（出ていると指のように見える）
    static (Vector3 a, Vector3 b, Vector3 c)[] Hairs(float len, float width) => new[] { (0f, 1f, .050f), (-1f, .74f, .030f), (1f, .87f, .005f) }.Select(h => { var (x, k, z) = h; return (new Vector3(x * width * .16f, -len * .10f, -len * .09f), new Vector3(x * width * .25f, len * .52f * k, len * z), new Vector3(x * width * .38f, len * k, len * z * .8f)); }).ToArray();
    /// <summary>先が 3 つに割れた毛束 1 つ。根元が原点、+Y が先、+Z が外。束ごとに 30 面。</summary>
    public static Shape Lock(float len, float width)
    {
        var net = new Solid { Cell = .002f }; var rods = new List<Shape>(); float r = width * .27f; /* 半ばまでは 1 つの束で、先だけ割れる。早くから割れると、藁やつららに見える */ foreach (var (a, b, c) in Hairs(len, width))
        {
            int o = net.V.Count; rods.Add(Shape.Limb(Vector3.Lerp(a, b, .12f), b, r * .7f, r * .7f)); rods.Add(Shape.Limb(b, c, r * .7f, .0004f)); foreach (var (p, q) in new[] { (a, r), (b, r * .82f) }) net.V.AddRange(new[] { p + new Vector3(-q, 0, -q * .4f), p + new Vector3(q, 0, -q * .4f), p + new Vector3(0, 0, q * .8f) }); net.V.Add(c);
            for (int i = 0; i < 3; i++) { int p = o + i, q = o + (i + 1) % 3; net.I.AddRange(new[] { p, q, p + 3, q, q + 3, p + 3, p + 3, q + 3, o + 6 }); }
            net.I.AddRange(new[] { o, o + 2, o + 1 });
        }
        var all = Shape.Join(width * .08f, rods.ToArray()); return new Shape(all.F, all.Lo, all.Hi, width * .2f) { Need = 1e3f, Net = (_, _) => new Solid { V = new(net.V), I = new(net.I), Cell = net.Cell } };
    }
    /// <summary>毛束を体にまく。Tufts より細かく割れ、筋と色の移り変わりが見える。胸のえりやたてがみなど、近くで見える毛に使う。1 束 30 面なので、80 束で 2400 面。</summary>
    public static Piece Locks(this Builder b, string name, Shape on, Func<Vector3, float> mask, Func<Vector3, Vector3> flow, Vector3 tip, Vector3 root, float len = .10f, float width = .030f, float gap = .028f, float lift = .18f, string bones = "*", Func<Vector3, float> size = null, int max = 90)
    {
        // 筋は、いちばん近い毛の芯に沿わせる。まっすぐ下ろすと、斜めの毛を横切って竹の節のように見える
        var hairs = Hairs(len, width); float Line(Vector3 p, float thin, float seed) { float best = 9, at = 0; for (int i = 0; i < 3; i++) { var (a, m, c) = hairs[i]; float x = p.Y < m.Y ? a.X + (m.X - a.X) * (p.Y - a.Y) / (m.Y - a.Y) : m.X + (c.X - m.X) * (p.Y - m.Y) / (c.Y - m.Y), d = p.X - x; if (Abs(d) < Abs(best)) { best = d; at = i; } } return Sdf.Noise(new(best / thin, p.Y / .06f, at * 5.3f + seed)); }
        var p = b.Add(name, Lock(len, width), new Stuff
        {
            Height = s => .0009f * Line(s.P, .0020f, 1) + .0004f * Line(s.P, .0010f, 9),
            Paint = s => { float k = s.P.Y / len, a = Line(s.P, .0020f, 1), c = Line(s.P, .0010f, 9); var col = Stuffs.Mix(root, tip, 1.25f * k + .08f + .50f * a + .25f * c); col = Stuffs.Mix(col, tip * 1.15f + new Vector3(.03f), Stuffs.Step(.55f, 1, k) * Stuffs.Step(-.1f, .5f, a + c * .5f) * .5f); return new(col, .70f - .08f * a, Stuffs.Mix(.75f, 1.25f, k * 1.6f), .35f); }
        }, bones, 0, 2.6f);
        p.Copies = Scatter(on, gap, mask, flow, lift, 0, size, name.Length * 7 + 1, max); p.Shade = false; p.AsIs = true; p.Hard = 180; p.Min = 30; return p; // 式の面へ寄せて焼くと、毛が重なる所に白い点や黒い節が付く
    }
    /// <summary>輪郭に出る毛の房。体と同じ色の Fur と一緒に使う。1 房は 20 面までなので、数は 60〜200 を目安にする。strands を 3 にすると、細い毛 3 本を束ねた房になり、板に見えにくい（1 房 18〜21 面）。</summary>
    public static Piece Tufts(this Builder b, string name, Shape on, Func<Vector3, float> mask, Func<Vector3, Vector3> flow, Vector3 color, Vector3 root, float len = .10f, float width = .035f, float gap = .05f, float lift = .35f, string bones = "*", Func<Vector3, float> size = null, int max = 200, int strands = 1)
    {
        var one = Shape.Horn(new(0, -len * .15f, 0), new(0, len * .5f, len * .22f), new(0, len, 0), width * .5f, .7f).Stretch(new(1, 1, .45f)); if (strands > 1) one = Shape.Join(0, Enumerable.Range(0, strands).Select(i => { float a = i - (strands - 1) * .5f; return one.Size(1 - .16f * Abs(a) - .08f * (i % 2)).Turn(Vector3.UnitZ, a * 17).Turn(Vector3.UnitX, 9 * (i % 2)).Move(-a * width * .55f, 0, 0); }).ToArray()); var p = b.Add(name, one, new Stuff { Height = s => .0016f * Stuffs.Streak(s.P, Vector3.UnitY, width * .20f, len), Paint = s => { float k = s.P.Y / len, a = Stuffs.Streak(s.P, Vector3.UnitY, width * .20f, len); return new(Stuffs.Mix(root, color * (1.05f + .15f * k), k * .9f + .35f + .6f * a), .74f, Stuffs.Mix(strands > 1 ? .82f : .55f, 1, k * 2), .35f); } }, bones, width * .065f, .6f);
        p.Copies = Scatter(on, gap, mask, flow, lift, len * .02f, size, name.Length * 7 + 1, max); p.Shade = false; p.Max = strands > 1 ? 7 * strands : 20; if (strands > 1) p.Min = 6 * strands; return p;
    }
}
