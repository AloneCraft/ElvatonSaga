using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>距離の式（負が内側）で書いた形。部品を作り、Add・Cut・Turn などをつないで組み立てる。単位は m、角度は度。+X が怪物の左、+Y が上、+Z が正面。</summary>
public sealed class Shape
{
    /// <summary>位置から面までの距離。</summary>
    public readonly Func<Vector3, float> F;
    public readonly Vector3 Lo, Hi;
    /// <summary>いちばん薄い所の厚み。面にする格子の細かさを決めるのに使う。</summary>
    public readonly float Thin;
    /// <summary>とがった先の位置。格子で丸まった先を、ここまで引き戻す。</summary>
    public List<Vector3> Tips = new();
    /// <summary>名札。色の式から、名札の付いた部品までの距離を読める。</summary>
    public Dictionary<string, Func<Vector3, float>> Tags = new();
    /// <summary>面を直接張る式（刃・角・管）。無ければ格子で張る。溶かす・削るなど、形が変わる操作をすると消える。</summary>
    internal Func<float, List<string>, Solid> Net;
    /// <summary>作った時の向き。斜めに置いた板や刃を、回す前の向きの格子で面にするために覚えておく。Need は、格子で張る所のいちばん薄い厚み。</summary>
    internal Quaternion? Grid; internal bool Keen; internal float Need;

    public Shape(Func<Vector3, float> f, Vector3 lo, Vector3 hi, float thin) { F = f; Lo = lo; Hi = hi; Thin = Need = thin; }

    Shape Free() { if (Net != null) Need = 1e3f; return this; } // 直接張る物は、升目を細かくしなくてよい
    static float BoxDist(Vector3 p, Vector3 lo, Vector3 hi) => Vector3.Max(Vector3.Max(lo - p, p - hi), Vector3.Zero).Length();
    static Vector3 V(float a) => new(a);

    // ───── 部品 ─────
    public static Shape Ball(Vector3 c, float r) => new(p => Vector3.Distance(p, c) - r, c - V(r), c + V(r), 2 * r);
    /// <summary>だ円の玉。r は各軸の半径。</summary>
    public static Shape Egg(Vector3 c, Vector3 r) { float m = Min(r.X, Min(r.Y, r.Z)); return new(p => Max(Sdf.Ell(p, c, r), -m), c - r, c + r, 2 * m); }
    /// <summary>両端の太さが違う、先の丸い棒。</summary>
    public static Shape Limb(Vector3 a, Vector3 b, float ra, float rb) => new(p => Sdf.Cap(p, a, b, ra, rb), Vector3.Min(a - V(ra), b - V(rb)), Vector3.Max(a + V(ra), b + V(rb)), 2 * Min(ra, rb));
    /// <summary>点をなめらかに通る、太さの変わる筒。</summary>
    public static Shape Tube(params (Vector3 p, float r)[] k) => Tube(5, k);
    public static Shape Tube(int sub, params (Vector3 p, float r)[] k)
    {
        int n = (k.Length - 1) * sub; var q = new Vector4[n + 1];
        for (int i = 0; i <= n; i++)
        {
            int s = Math.Min(i / sub, k.Length - 2); float t = i / (float)sub - s; Vector4 P(int j) { j = Math.Clamp(j, 0, k.Length - 1); return new(k[j].p, k[j].r); }
            Vector4 a = P(s - 1), b = P(s), c = P(s + 1), d = P(s + 2); if (s == 0) a = 2 * b - c; if (s == k.Length - 2) d = 2 * c - b;
            q[i] = .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t); q[i].W = b.W + (c.W - b.W) * t;
        }
        var seg = Enumerable.Range(0, n).Select(i => Limb(new(q[i].X, q[i].Y, q[i].Z), new(q[i + 1].X, q[i + 1].Y, q[i + 1].Z), q[i].W, q[i + 1].W)).ToArray(); var j = Join(0, seg);
        return new Shape(j.F, j.Lo, j.Hi, 2 * k.Min(x => x.r)) { Net = Nets.Tube(q, j.F) }.Free();
    }
    /// <summary>溶かして使う太い角。Tube・Horn は棒のつなぎ目が輪の筋になって見えることがあるので、寄りで見る大きな角はこれで作る。いつも格子で張る。</summary>
    public static Shape Rod(params (Vector3 p, float r)[] k)
    {
        const int sub = 14; int n = (k.Length - 1) * sub; var q = new Vector4[n + 1];
        for (int i = 0; i <= n; i++) { int s = Math.Min(i / sub, k.Length - 2); float t = i / (float)sub - s; Vector4 P(int j) => new(k[j].p, k[j].r); Vector4 b = P(s), c = P(s + 1), a = s == 0 ? 2 * b - c : P(s - 1), d = s == k.Length - 2 ? 2 * c - b : P(s + 2); q[i] = .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t); q[i].W = Max(q[i].W, .0005f); }
        float m = k.Max(x => x.r); return new(p =>
        {
            float best = 1e9f, r = 0; for (int i = 0; i < n; i++) { Vector3 a = new(q[i].X, q[i].Y, q[i].Z), e = new Vector3(q[i + 1].X, q[i + 1].Y, q[i + 1].Z) - a; float t = Math.Clamp(Vector3.Dot(p - a, e) / Max(1e-12f, e.LengthSquared()), 0, 1), d = Vector3.DistanceSquared(p, a + e * t); if (d < best) { best = d; r = q[i].W + (q[i + 1].W - q[i].W) * t; } }
            return Sqrt(best) - r;
        }, k.Select(x => x.p).Aggregate(Vector3.Min) - V(m * 1.2f), k.Select(x => x.p).Aggregate(Vector3.Max) + V(m * 1.2f), m) { Tips = k[^1].r < .003f ? new() { k[^1].p } : new() };
    }
    /// <summary>角・爪・牙。付け根 a から mid の近くを通って先 tip へ。先はとがる。pow が大きいほど早く細くなる。</summary>
    public static Shape Horn(Vector3 a, Vector3 mid, Vector3 tip, float r, float pow = 1)
    {
        const int n = 12; Vector3 B(float t) => (a * (1 - t) + mid * t) * (1 - t) + (mid * (1 - t) + tip * t) * t; float R(float t) => Max(r * Pow(1 - t, pow), .0004f);
        var j = Join(0, Enumerable.Range(0, n).Select(i => Limb(B(i / (float)n), B((i + 1) / (float)n), R(i / (float)n), R((i + 1) / (float)n))).ToArray()); return new Shape(j.F, j.Lo, j.Hi, r * .6f) { Tips = { tip }, Net = Nets.Tube(Enumerable.Range(0, n + 1).Select(i => new Vector4(B(i / (float)n), R(i / (float)n))).ToArray(), j.F) }.Free();
    }
    /// <summary>角の丸い箱。half は半分の大きさ。</summary>
    public static Shape Box(Vector3 c, Vector3 half, float round = 0)
    {
        var h = half - V(round); return new(p => { var q = Vector3.Abs(p - c) - h; return Vector3.Max(q, Vector3.Zero).Length() + Min(Max(q.X, Max(q.Y, q.Z)), 0) - round; }, c - half, c + half, 2 * Min(half.X, Min(half.Y, half.Z))) { Grid = round < .3f * Min(half.X, Min(half.Y, half.Z)) ? Quaternion.Identity : null };
    }
    /// <summary>両端が平らな円柱・円すい台。rb を 0 にすると円すい。</summary>
    public static Shape Cone(Vector3 a, Vector3 b, float ra, float rb, float round = 0)
    {
        float len = Vector3.Distance(a, b); var up = (b - a) / len; ra -= round; rb = Max(0, rb - round); var pr = new[] { new Vector2(-ra, round), new Vector2(ra, round), new Vector2(rb, len - round), new Vector2(-rb, len - round) }; // 軸の反対側まで書く。軸を辺にすると、中を抜いた時に軸に芯が残る
        var s = new Shape(p => { var q = p - a; float y = Vector3.Dot(q, up); return Poly(new(Sqrt(Max(0, q.LengthSquared() - y * y)), y), pr) - round; }, Vector3.Min(a, b) - V(Max(ra, rb) + round), Vector3.Max(a, b) + V(Max(ra, rb) + round), rb + round < .002f ? ra : 2 * Min(ra, rb) + 2 * round);
        if (rb + round < .002f) s.Tips.Add(b); return s;
    }
    /// <summary>輪。axis は輪の軸の向き、big は輪の半径、r は太さの半径。</summary>
    public static Shape Ring(Vector3 c, Vector3 axis, float big, float r) { axis = Vector3.Normalize(axis); return new(p => { var q = p - c; float y = Vector3.Dot(q, axis), x = Sqrt(Max(0, q.LengthSquared() - y * y)) - big; return Sqrt(x * x + y * y) - r; }, c - V(big + r), c + V(big + r), 2 * r); }
    /// <summary>回転体。pts は（半径, 高さ）の折れ線で、軸（Y）の下から上へ書く。round で角を丸める。</summary>
    public static Shape Lathe(Vector3 c, float round, params Vector2[] pts)
    {
        var k = pts.Concat(pts.Reverse().Select(p => new Vector2(-p.X, p.Y))).ToArray(); float m = pts.Max(p => p.X) + round; float y0 = pts.Min(p => p.Y) - round, y1 = pts.Max(p => p.Y) + round;
        return new(p => { p -= c; return Poly(new(Sqrt(p.X * p.X + p.Z * p.Z), p.Y), k) - round; }, c + new Vector3(-m, y0, -m), c + new Vector3(m, y1, m), m);
    }
    /// <summary>平たい板。外形 outline は XY の平面に書き、厚みは Z。bow は板の反り（XY から Z のずれ）、edge は縁へ向けて薄くする幅。羽・衣・盾・耳に使う。</summary>
    public static Shape Plate(Vector2[] outline, float thick, float round = .002f, Func<Vector2, float> bow = null, float edge = 0)
    {
        var lo = outline.Aggregate(Vector2.Min); var hi = outline.Aggregate(Vector2.Max); float z0 = 0, z1 = 0, slope = 0; round = Min(round, thick * .49f);
        if (bow != null) for (int i = 0; i <= 24; i++) for (int j = 0; j <= 24; j++) { var q = new Vector2(lo.X + (hi.X - lo.X) * i / 24, lo.Y + (hi.Y - lo.Y) * j / 24); float b = bow(q); z0 = Min(z0, b); z1 = Max(z1, b); slope = Max(slope, Max(Abs(bow(q + new Vector2(.01f, 0)) - b), Abs(bow(q + new Vector2(0, .01f)) - b)) / .01f); }
        float k = 1 / Sqrt(1 + slope * slope * 2);
        return new(p => { var q = new Vector2(p.X, p.Y); float e = Poly(q, outline), h = thick * .5f * (edge > 0 ? .25f + .75f * Math.Clamp(-e / edge, 0, 1) : 1), z = Abs(p.Z - (bow == null ? 0 : bow(Vector2.Clamp(q, lo, hi)))) * k - h + round; var w = new Vector2(e + round, z); return Vector2.Max(w, Vector2.Zero).Length() + Min(Max(w.X, w.Y), 0) - round; }, new(lo.X, lo.Y, z0 - thick), new(hi.X, hi.Y, z1 + thick), thick * (edge > 0 ? .6f : 1)) { Grid = Quaternion.Identity };
    }
    /// <summary>布。Plate と同じ書き方で、厚みは場所ごとに決める。ひだの傾きをその場で見込むので、深いひだでも厚みがそろう（Plate は全体のいちばん急な傾きで割るため、深いひだを付けると平らな所が厚い板になる）。</summary>
    public static Shape Sheet(Vector2[] outline, Func<Vector2, float> thick, Func<Vector2, float> bow)
    {
        var lo = outline.Aggregate(Vector2.Min); var hi = outline.Aggregate(Vector2.Max); float z0 = 1e9f, z1 = -1e9f, t0 = 1e9f, t1 = 0; for (int i = 0; i <= 40; i++) for (int j = 0; j <= 40; j++) { var q = lo + (hi - lo) * new Vector2(i, j) / 40; z0 = Min(z0, bow(q)); z1 = Max(z1, bow(q)); t0 = Min(t0, thick(q)); t1 = Max(t1, thick(q)); }
        return new(p =>
        {
            var q = Vector2.Clamp(new(p.X, p.Y), lo, hi); float b = bow(q), gx = (bow(q + new Vector2(.001f, 0)) - b) / .001f, gy = (bow(q + new Vector2(0, .001f)) - b) / .001f, h = thick(q) * .5f, r = h * .6f; var w = new Vector2(Poly(new(p.X, p.Y), outline) + r, Abs(p.Z - b) / Sqrt(1 + gx * gx + gy * gy) - h + r); return (Vector2.Max(w, Vector2.Zero).Length() + Min(Max(w.X, w.Y), 0) - r) * .8f;
        }, new(lo.X, lo.Y, z0 - t1), new(hi.X, hi.Y, z1 + t1), t0) { Grid = Quaternion.Identity };
    }
    /// <summary>剣の刃。根元が原点で +Y へ伸びる。平たい向きは Z、刃は ±X。width・thick は全体の幅と厚み。curve は先が +X へ曲がる量。single なら片刃で、+X が刃、-X が厚みのある背。</summary>
    public static Shape Blade(float len, float width, float thick, float tipLen, float curve = 0, bool single = false, float taper = .75f)
    {
        float w = width * .5f, t = thick * .5f; float Bend(float y) => curve * y * y / (len * len);
        float Half(float y) { float h = w * (1 - (1 - taper) * y / len); return Max(.0005f, y > len - tipLen ? h * Sqrt(Max(0, 1 - Pow((y - len + tipLen) / tipLen, 1.6f))) : h); }
        return new Shape(p =>
        {
            float y = Math.Clamp(p.Y, 0, len), half = Half(y), th = Min(t, half), end = Max(-p.Y, p.Y - len); p.X -= Bend(y); float steep = y > len - tipLen ? (Half(y - .002f) - Half(Min(len, y + .002f))) / .004f : 0, k = .85f / Sqrt(1 + steep * steep); /* 先は急に細るので、距離を控えめに言う。言いすぎると面を拾いそこねる */ if (single) { float run = 1.3f * half; return Max(Max(((p.X - half) * th + Abs(p.Z) * run) / Sqrt(run * run + th * th), Max(Abs(p.Z) - th * .8f, -half - p.X)) * k, end * .85f); }
            return Max(Max((Abs(p.X) * th + Abs(p.Z) * half - half * th) / Sqrt(half * half + th * th), Abs(p.Z) - t * .8f) * k, end * .85f);
        }, new(-w + Min(0, curve), 0, -t), new(w + Max(0, curve), len, t), thick) { Tips = { new(curve, len, 0) }, Grid = Quaternion.Identity, Keen = true, Net = Nets.Blade(len, tipLen, t, Half, Bend, single, curve != 0) }.Free();
    }
    /// <summary>自由な式。lo・hi は形が収まる箱。</summary>
    public static Shape Custom(Func<Vector3, float> f, Vector3 lo, Vector3 hi, float thin = 1) => new(f, lo, hi, thin);

    /// <summary>多角形までの距離（負が内側）。</summary>
    public static float Poly(Vector2 p, Vector2[] v)
    {
        float d = float.MaxValue; bool inside = false;
        for (int i = 0, j = v.Length - 1; i < v.Length; j = i++)
        {
            var e = v[j] - v[i]; var w = p - v[i]; float l = e.LengthSquared(); var b = w - e * (l < 1e-12f ? 0 : Math.Clamp(Vector2.Dot(w, e) / l, 0, 1)); d = Min(d, b.LengthSquared());
            if (v[i].Y > p.Y != v[j].Y > p.Y && p.X < (v[j].X - v[i].X) * (p.Y - v[i].Y) / (v[j].Y - v[i].Y) + v[i].X) inside = !inside;
        }
        return inside ? -Sqrt(d) : Sqrt(d);
    }
    /// <summary>点をなめらかに結んだ閉じた外形（Plate 用）。</summary>
    public static Vector2[] Smooth(params Vector2[] k) { int n = k.Length; var r = new List<Vector2>(); for (int i = 0; i < n; i++) for (int s = 0; s < 6; s++) { Vector2 a = k[(i + n - 1) % n], b = k[i], c = k[(i + 1) % n], d = k[(i + 2) % n]; float t = s / 6f; r.Add(.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t)); } return r.ToArray(); }

    // ───── 組み合わせ ─────
    /// <summary>まとめて合わせる。k は溶け合う幅（0 なら角が残る）。</summary>
    public static Shape Join(float k, params Shape[] s)
    {
        var lo = s.Select(x => x.Lo).Aggregate(Vector3.Min); var hi = s.Select(x => x.Hi).Aggregate(Vector3.Max); int n = s.Length; var f = s.Select(x => x.F).ToArray(); var l = s.Select(x => x.Lo).ToArray(); var h = s.Select(x => x.Hi).ToArray();
        // 箱までの距離で、効かない部品を飛ばす
        var r = new Shape(p => { float d = 1e9f; for (int i = 0; i < n; i++) { float far = BoxDist(p, l[i], h[i]); if (far > 0 && far >= d + k) continue; /* 箱の中では飛ばさない。飛ばすと、内側の距離が狂って継ぎ目に筋や裂け目が出る */ float e = f[i](p); d = k > 0 ? Sdf.SMin(d, e, k) : Min(d, e); } return d; }, lo - V(k * .25f), hi + V(k * .25f), s.Min(x => x.Thin)) { Tips = s.SelectMany(x => x.Tips).ToList(), Keen = s.Any(x => x.Keen), Grid = s.Where(x => x.Grid != null).MinBy(x => x.Thin)?.Grid, Need = s.Min(x => x.Net != null && k > .012f && !x.Keen ? x.Thin : x.Need) };
        // 刃はいつも、角と管はほとんど溶け合わない時（12mm まで）に、別々に張って重ねる。残りは、まとめて格子で張る
        bool Apart(Shape x) => x.Net != null && (k <= .012f || x.Keen); if (s.Any(Apart)) { var net = s.Where(Apart).ToArray(); var rest = s.Where(x => !Apart(x)).ToArray(); var one = rest.Length == 0 ? null : rest.Length == 1 ? rest[0] : Join(k, rest); r.Net = (c, said) => Nets.Merge((one == null ? Array.Empty<Solid>() : new[] { Mesher.Surface(one, c, "", said) }).Concat(net.Select(x => x.Net(c, said)))); }
        foreach (var x in s) foreach (var (a, b) in x.Tags) r.Put(a, b); return r;
    }
    void Put(string name, Func<Vector3, float> f) { if (Tags.TryGetValue(name, out var g)) Tags[name] = p => Min(g(p), f(p)); else Tags[name] = f; }
    Shape Keep(Shape a, Shape b) { foreach (var (n, f) in a.Tags) Put(n, f); if (b != null) foreach (var (n, f) in b.Tags) Put(n, f); Grid = a.Grid; Keen = a.Keen; return this; }
    public Shape Add(Shape b, float k = 0) => Join(k, this, b);
    /// <summary>くり抜く。k は縁の丸み。</summary>
    public Shape Cut(Shape b, float k = 0) { var f = F; var g = b.F; var lo = b.Lo; var hi = b.Hi; return new Shape(p => { float d = f(p), far = BoxDist(p, lo, hi); if (far > 0 && far > k - d && d > -k) return d; /* 箱の中では飛ばさない。飛ばすと、切り取った所の上にまだ物がある距離になり、影に四角い段差が出る */ float e = -g(p); return k > 0 ? Sdf.SMax(d, e, k) : Max(d, e); }, Lo, Hi, Thin) { Tips = Tips }.Keep(this, b); }
    /// <summary>重なった所だけを残す。</summary>
    public Shape And(Shape b, float k = 0) { var f = F; var g = b.F; return new Shape(p => k > 0 ? Sdf.SMax(f(p), g(p), k) : Max(f(p), g(p)), Vector3.Max(Lo, b.Lo) - V(.001f), Vector3.Min(Hi, b.Hi) + V(.001f), Min(Thin, b.Thin)).Keep(this, b); }
    /// <summary>r だけ太らせる（角は丸くなる）。</summary>
    public Shape Grow(float r) { var f = F; return new Shape(p => f(p) - r, Lo - V(r), Hi + V(r), Thin + 2 * r).Keep(this, null); }
    /// <summary>中を空にする。面の内側へ厚み t を残す。兜・鎧・衣は、これの後で Cut で口を開ける。</summary>
    public Shape Shell(float t) { var f = F; return new Shape(p => { float d = f(p); return Max(d, -d - t); }, Lo, Hi, t).Keep(this, null); }
    /// <summary>面を h(p) だけ外へ出す。輪郭まで変わる大きな凹凸に使う（細かい物は Stuff の Height）。amp は h の最大。</summary>
    public Shape Bump(float amp, Func<Vector3, float> h) { var f = F; return new Shape(p => { float d = f(p); return Abs(d) > amp * 4 ? d - Sign(d) * amp : d - h(p); }, Lo - V(amp), Hi + V(amp), Thin) { Tips = Tips }.Keep(this, null).Snapped(this, amp * 1.5f); }
    Shape Snapped(Shape a, float limit) { Need = a.Need; var g = F; if (a.Net != null) Net = (c, said) => Nets.Snap(a.Net(c * .6f, said), g, limit); return this; }

    // ───── 置き方 ─────
    Shape Map(Func<Vector3, Vector3> inv, Func<Vector3, Vector3> fwd, float scale, Quaternion? spin = null, bool flip = false)
    {
        var lo = V(1e9f); var hi = V(-1e9f); for (int i = 0; i < 8; i++) { var c = fwd(new((i & 1) == 0 ? Lo.X : Hi.X, (i & 2) == 0 ? Lo.Y : Hi.Y, (i & 4) == 0 ? Lo.Z : Hi.Z)); lo = Vector3.Min(lo, c); hi = Vector3.Max(hi, c); }
        Func<Vector3, float> W(Func<Vector3, float> g) => p => g(inv(p)) * scale; var net = Net; var r = new Shape(W(F), lo, hi, Thin * scale) { Tips = Tips.Select(fwd).ToList(), Need = Need * scale, Keen = Keen, Net = net == null ? null : (c, said) => Nets.Moved(net(c / scale, said), fwd, flip), Grid = Grid is not Quaternion g0 ? null : flip ? new(g0.X, -g0.Y, -g0.Z, g0.W) : spin is Quaternion q0 ? Quaternion.Normalize(q0 * g0) : g0 }; foreach (var (n, g) in Tags) r.Tags[n] = W(g); return r;
    }
    public Shape Move(float x, float y, float z) => Move(new Vector3(x, y, z));
    public Shape Move(Vector3 o) => Map(p => p - o, p => p + o, 1);
    /// <summary>pivot を中心に、axis のまわりへ deg 度回す（右ねじの向き）。</summary>
    public Shape Turn(Vector3 axis, float deg, Vector3 pivot = default) => Spin(Quaternion.CreateFromAxisAngle(Vector3.Normalize(axis), deg * PI / 180), pivot);
    public Shape Spin(Quaternion q, Vector3 pivot = default) { var i = Quaternion.Conjugate(q); return Map(p => Vector3.Transform(p - pivot, i) + pivot, p => Vector3.Transform(p - pivot, q) + pivot, 1, q); }
    /// <summary>原点で +Y 向きに作った物を、at へ置いて +Y を dir へ、+Z を face の側へ向ける。</summary>
    public Shape Place(Vector3 at, Vector3 dir, Vector3 face) => Spin(Frame(dir, face)).Move(at);
    public static Quaternion Frame(Vector3 dir, Vector3 face) { var y = Vector3.Normalize(dir); var x = Vector3.Normalize(Vector3.Cross(y, face)); var z = Vector3.Cross(x, y); return Quaternion.CreateFromRotationMatrix(new(x.X, x.Y, x.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1)); }
    public Shape Size(float s, Vector3 pivot = default) => Map(p => (p - pivot) / s + pivot, p => (p - pivot) * s + pivot, s);
    /// <summary>軸ごとの伸び縮み。2 倍までを目安にする（距離がずれて面が荒れるため）。</summary>
    public Shape Stretch(Vector3 s, Vector3 pivot = default) => Map(p => (p - pivot) / s + pivot, p => (p - pivot) * s + pivot, Min(s.X, Min(s.Y, s.Z)));
    /// <summary>左右を写した物（元は残らない）。</summary>
    public Shape Flip() => Map(p => p with { X = -p.X }, p => p with { X = -p.X }, 1, null, true);
    /// <summary>左右の両方に置く。k は真ん中で溶け合う幅。</summary>
    public Shape Both(float k = 0) => Join(k, this, Flip());
    /// <summary>空間をゆがめる。inv は「できあがりの位置→元の位置」。pad は箱を広げる量。</summary>
    public Shape Warp(Func<Vector3, Vector3> inv, float pad) { var f = F; var r = new Shape(p => f(inv(p)) * .8f, Lo - V(pad), Hi + V(pad), Thin); foreach (var (n, g) in Tags) r.Tags[n] = p => g(inv(p)); return r; }
    /// <summary>名札を付ける。色の式で s.Dist("名札") として、この部品までの距離を読む。</summary>
    public Shape Tag(string name) { var r = new Shape(F, Lo, Hi, Thin) { Tips = Tips, Net = Net, Need = Need }.Keep(this, null); r.Put(name, F); return r; }
}
