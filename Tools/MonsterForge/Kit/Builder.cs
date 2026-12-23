using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>質感の式へ渡す、面の上の 1 点。Height を呼ぶ時は P・N・Part だけが決まっている。</summary>
public sealed class Spot
{
    /// <summary>基準の姿勢での位置と、細かい凹凸の前の面の向き。</summary>
    public Vector3 P, N;
    /// <summary>くぼみ具合・とがり具合（0〜1）。形の溝と、細かい凹凸の両方から出す。</summary>
    public float Cav, Edge;
    /// <summary>1 が開けた所、0 が奥まった所。</summary>
    public float Ao = 1;
    /// <summary>Height が返した高さ（m）。</summary>
    public float H;
    /// <summary>画像 1 点の大きさ（m）。部品の中でいちばん粗い所の値で、部品の中では変わらない（変わると、模様の太さが境目で切れる）。これの 2 倍より細い模様は、ぎざぎざになる。</summary>
    public float Px = .001f;
    public string Part; internal Shape S;
    /// <summary>上向き具合（-1〜1）。</summary>
    public float Up => N.Y;
    /// <summary>名札の付いた部品までの距離（負は内側）。無ければ大きな値。</summary>
    public float Dist(string tag) => S.Tags.TryGetValue(tag, out var f) ? f(P) : 1e3f;
    /// <summary>名札の部品に近いほど 1。soft だけ離れると 0。</summary>
    public float Near(string tag, float soft) => 1 - Sdf.Smooth(0, soft, Dist(tag));
    /// <summary>なめらかな乱数（およそ -1〜1）。size はむらの大きさ（m）。</summary>
    public float Noise(float size, float seed = 0) => Sdf.Noise(P / size + new Vector3(seed * 7.3f, seed * 3.1f, seed * 5.7f));
    public float Fbm(float size, int oct = 3, float seed = 0) => Sdf.Fbm(P / size + new Vector3(seed * 7.3f, seed * 3.1f, seed * 5.7f), oct);
}

/// <summary>質感。細かい高さ（m）と色の式の組。</summary>
public sealed class Stuff { public Func<Spot, float> Height = _ => 0; public Func<Spot, Texel> Paint; }

/// <summary>写しの置き場所。Q で回し、Scale 倍して At へ置く。Mirror は先に左右を裏返す。Bone は付いていく骨（空なら自動）。</summary>
public sealed class Copy { public Vector3 At; public Quaternion Q = Quaternion.Identity; public float Scale = 1; public bool Mirror; public string Bone; public Vector3 Do(Vector3 p) => At + Vector3.Transform((Mirror ? p with { X = -p.X } : p) * Scale, Q); public Vector3 Dir(Vector3 d) => Vector3.Transform(Mirror ? d with { X = -d.X } : d, Q); public Vector3 Undo(Vector3 p) { p = Vector3.Transform(p - At, Quaternion.Conjugate(Q)) / Scale; return Mirror ? p with { X = -p.X } : p; } }

/// <summary>別々に面にする部品。固い物・薄い物・細かい物は、体と分けると欠けない。</summary>
public sealed class Piece
{
    /// <summary>続けて細かい指定をする。</summary>
    public Piece With(Action<Piece> f) { f(this); return this; }
    public string Name; public Shape Shape; public Stuff Stuff;
    /// <summary>使ってよい骨。空白で区切り、* を使える（例「arm_* hand_l」）。1 本だけなら固く付く。</summary>
    public string Bones = "*";
    /// <summary>面にする格子の大きさ（m）。0 なら自動。</summary>
    public float Cell;
    /// <summary>大事さ。大きいほど、面も画像も細かくなる。</summary>
    public float Detail = 1;
    /// <summary>これより急な折れ目（度）を、角として残す。</summary>
    public float Hard = 60;
    /// <summary>同じ物をたくさん置く（歯・爪・うろこ・毛の房）。画像も共有する。</summary>
    public List<Copy> Copies;
    /// <summary>割り当てを自分で決める時だけ使う。Copies がある時は、付け根の割り当てを 1 つ分の全体に使う（皮から離れず、形も崩れない）。</summary>
    public Func<Vector3, List<(int bone, float w)>> Weight;
    /// <summary>長い衣の裾。腰から下を、脚でなく裾の骨へ付ける。</summary>
    public Hem Hem;
    /// <summary>まわりを暗くする影の元に入れるか。</summary>
    public bool Shade = true;
    /// <summary>くぼみの影を、自分の形だけで計算する。ふだん体の中に隠れていて、後から外へ出る物に使う。</summary>
    public bool Alone;
    /// <summary>画像を焼く時、元の式の面へ寄せず、張った面をそのまま使う。薄い膜は、縁や骨との境で式の向きが乱れ、黒い点や線になるため。</summary>
    public bool AsIs;
    /// <summary>布や粘る塊のように、折り重なるのが自然な部品。check は裏返りの数字を出すだけで、× にしない。黒い三角が出ていないかは、倒れた絵で確かめる。</summary>
    public bool Folds;
    /// <summary>これより減らさない面の数。0 なら大きさから決める。</summary>
    public int Min;
    /// <summary>1 つ分の面の上限。0 なら決めない。たくさん置く物（毛の房など）が、体の面を食うのを防ぐ。</summary>
    public int Max;
    internal Solid Low; internal List<Chart> Charts; internal float Share; internal float Size => (Shape.Hi - Shape.Lo).Length() * (Copies == null ? 1 : Copies.Max(c => c.Scale)); internal int Count => Copies?.Count ?? 1;
    internal float Area() { float a = 0; for (int t = 0; t < Low.I.Count; t += 3) { var x = Low.V[Low.I[t]]; a += Vector3.Cross(Low.V[Low.I[t + 1]] - x, Low.V[Low.I[t + 2]] - x).Length() * .5f; } return a; }
}

/// <summary>部品を並べて、骨付きの 1 体にする。</summary>
public sealed class Builder
{
    /// <summary>折り重なるのが自然な部品（布・粘る塊）に印を付ける。名前は空白で区切る。</summary>
    public void Folds(string names) { foreach (var n in names.Split(' ')) { var l = Pieces.Where(p => p.Name == n).ToList(); if (l.Count == 0) throw new ArgumentException($"部品 {n} が無い"); foreach (var p in l) p.Folds = true; } }
    public readonly string Name; public readonly Rig Rig; public int Tris = 13000; public readonly List<Piece> Pieces = new();
    readonly List<(Vector3 c, float r, float k)> focus = new(); public float AoSize = .16f, AoPower = 1.15f, CavSize = .012f;
    public Builder(string name, Rig rig, int tris = 13000) { Name = name; Rig = rig; Tris = tris; }

    public Piece Add(string name, Shape shape, Stuff stuff, string bones = "*", float cell = 0, float detail = 1) { var p = new Piece { Name = name, Shape = shape, Stuff = stuff, Bones = bones, Cell = cell, Detail = detail }; Pieces.Add(p); return p; }
    /// <summary>顔などの大事な所。半径 r の中を k 倍細かくする。</summary>
    public void Focus(Vector3 c, float r, float k = 1.8f) => focus.Add((c, r, k));
    int FocusAt(Vector3 p) { for (int i = 0; i < focus.Count; i++) if (Vector3.Distance(p, focus[i].c) < focus[i].r) return i + 1; return 0; }
    static ParallelOptions Par => new() { MaxDegreeOfParallelism = Tracer.Threads };

    /// <summary>形を作り、画像を焼き、骨に付ける。動きは後から（できた形を使って）作る。</summary>
    public Creature Make(int size, Func<Rig, Mesh, List<Clip>> clips)
    {
        var sw = System.Diagnostics.Stopwatch.StartNew(); var log = new List<string>(); void Lap(string s) { log.Add($"{s} {sw.Elapsed.TotalSeconds:0.0}"); sw.Restart(); }
        var joints = Rig.B.Skip(1).Select(b => (b.Pos, b.Radius)).ToArray();
        float Loose(Vector3 p) { float k = 0; foreach (var (c, r) in joints) { float q = r > 0 ? r : .08f; k = Max(k, 1 - Vector3.Distance(p, c) / (q * 1.6f)); } return .0015f + .02f * Max(0, k); }
        var notes = new List<string>(); foreach (var p in Pieces) { var e = p.Shape.Hi - p.Shape.Lo; float big = Max(e.X, Max(e.Y, e.Z)), c = p.Cell > 0 ? p.Cell : Min(p.Shape.Need * .4f, big / 70); p.Low = Mesher.Surface(p.Shape, c, p.Name, notes); }
        foreach (var p in Pieces) if (p.Max > 0 && p.Low.I.Count / 3 > p.Max) Mesher.Reduce(new() { new Mesher.Job { S = p.Low } }, p.Max); Lap("面張り"); int raw = Pieces.Sum(p => p.Low.I.Count / 3);
        // 小さい部品は、同じずれでも角ばりが目立つので大事にする。1 つの部品が減らない時に他が消えないよう、最低の面数も決める
        float whole = Pieces.Max(p => p.Size), areas = Pieces.Sum(p => p.Area() * p.Count); var least = Pieces.Select(p => p.Min > 0 ? p.Min : Math.Max(p.Copies == null ? 60 : 8, (int)(.2f * Tris * p.Area() / areas))).ToArray(); float over = Pieces.Select((p, i) => least[i] * p.Count).Sum() / (.7f * Tris); if (over > 1) least = least.Select(x => Math.Max(4, (int)(x / over))).ToArray();
        float err = Mesher.Reduce(Pieces.Select((p, i) => { float rel = Math.Clamp(Sqrt(whole / p.Size), 1, p.Copies == null ? 3.5f : 1.5f); return new Mesher.Job { S = p.Low, Copies = p.Count, Min = least[i], Weight = q => { int f = p.Copies == null ? FocusAt(q) : 0; return rel * p.Detail * (p.Copies?[0].Scale ?? 1) * (f > 0 ? focus[f - 1].k : 1); }, Loose = p.Copies != null ? null : p.Bones.IndexOfAny(new[] { '*', ' ', '!' }) >= 0 || p.Weight != null ? Loose : _ => .0002f }; }).ToList(), Tris);
        int got = Pieces.Sum(p => p.Low.I.Count / 3 * p.Count); if (got > Tris * 1.05f) notes.Add($"注意: 面が目標 {Tris} まで減らず {got}。多い部品は " + string.Join("、", Pieces.OrderByDescending(p => p.Low.I.Count * p.Count).Take(3).Select(p => $"{p.Name} {p.Low.I.Count / 3 * p.Count}"))); Lap($"減らす {raw}→{Pieces.Sum(p => p.Low.I.Count / 3 * (p.Copies?.Count ?? 1))} 面（ずれ {err * 1000:0.0} mm）");
        float side = .46f * Sqrt(Pieces.Sum(p => { float a = p.Area(), d = p.Detail * (p.Copies?.Max(q => q.Scale) ?? 1); return a * d * d; }));
        Parallel.ForEach(Pieces, Par, p =>
        {
            Vector3 Mid(int t) => (p.Low.V[p.Low.I[t * 3]] + p.Low.V[p.Low.I[t * 3 + 1]] + p.Low.V[p.Low.I[t * 3 + 2]]) / 3; p.Charts = Unwrap.Cut(p.Low.V, p.Low.I, t => p.Copies == null ? FocusAt(Mid(t)) : 0, p.Hard, side / (p.Detail * (p.Copies?.Max(q => q.Scale) ?? 1))); foreach (var c in p.Charts) c.Dense = p.Detail * (p.Copies?.Max(q => q.Scale) ?? 1) * (c.Label > 0 ? focus[c.Label - 1].k : 1);
        });
        Lap($"切り分け {Pieces.Sum(p => p.Charts.Count)} 枚"); float scale = Unwrap.Pack(Pieces.SelectMany(p => p.Charts).ToList()); Lap("詰める"); float ink = Pieces.Sum(p => p.Charts.Sum(c => c.Area * c.Dense * c.Dense)); foreach (var p in Pieces) p.Share = p.Charts.Sum(c => c.Area * c.Dense * c.Dense) / ink;

        var mesh = new Mesh { Name = "body" }; var jobs = new List<(Piece p, int first, int count)>(); var all = new List<Mesh>();
        foreach (var p in Pieces) { var m = Lay(p); jobs.Add((p, mesh.I.Count / 3, m.I.Count / 3)); all.Add(m); Append(mesh, m); }
        var (c0, n0, r0, used) = Bake(jobs, mesh, size, err, scale); Lap("焼く"); var mat = new Mat { Name = "Body", Base = c0, Normal = n0, Rough = r0 };
        var body = new Mesh { Name = "body", Mat = mat }; var of = new List<string>(); for (int i = 0; i < Pieces.Count; i++) foreach (var c in Pieces[i].Copies ?? new() { null }) { Append(body, Place(Pieces[i], all[i], c)); of.AddRange(Enumerable.Repeat(Pieces[i].Name, body.V.Count - of.Count)); } foreach (var p in Pieces) foreach (var bad in Lost(p.Bones)) notes.Add($"注意: {p.Name}: 骨「{bad}」に当たる名前が無い"); Lap("骨");
        float low = body.V.Min(v => v.Y); if (Abs(low) > .012f) notes.Add($"注意: いちばん低い点が y={low:0.000}"); var k = clips(Rig, body); Lap("動き");
        log.Add($"画像の使用率 {used:P0}"); var table = Pieces.GroupBy(p => p.Name).Select(g => $"{g.Key} {g.Sum(p => p.Low.I.Count / 3 * p.Count)} 面・画像 {g.Sum(p => p.Share):P0}・升目 {g.Max(p => p.Low.Cell) * 1000:0.0} mm"); return new Creature { Of = of, Pieces = Pieces, Err = err, Name = Name, Rig = Rig, Clips = k, Base = c0, Normal = n0, Rm = r0, Parts = new() { body }, Log = string.Join(" / ", log) + "\n部品: " + string.Join(" ｜ ", table) + string.Concat(notes.Distinct().Select(x => "\n" + x)) };
    }

    static void Append(Mesh a, Mesh b) { int o = a.V.Count; a.V.AddRange(b.V); a.N.AddRange(b.N); a.T.AddRange(b.T); a.Tan.AddRange(b.Tan); a.J.AddRange(b.J); a.Wt.AddRange(b.Wt); a.I.AddRange(b.I.Select(i => i + o)); }

    /// <summary>開いた面を、画像の位置と向きを持つ形にする。</summary>
    static Mesh Lay(Piece p)
    {
        var V = p.Low.V; var I = p.Low.I; int nf = I.Count / 3; var fn = new Vector3[nf]; for (int t = 0; t < nf; t++) fn[t] = Vector3.Cross(V[I[t * 3 + 1]] - V[I[t * 3]], V[I[t * 3 + 2]] - V[I[t * 3]]);
        // 角をはさまない面どうしだけで、点の向きを平均する
        var u = Enumerable.Range(0, nf * 3).ToArray(); int Find(int x) { while (u[x] != x) x = u[x] = u[u[x]]; return x; } var edge = new Dictionary<(int, int), int>(); float hard = Cos(p.Hard * PI / 180);
        for (int k = 0; k < I.Count; k++) { int a = I[k], b = I[k / 3 * 3 + (k + 1) % 3]; if (!edge.TryGetValue((b, a), out int o)) { edge[(a, b)] = k; continue; } var x = fn[k / 3]; var y = fn[o / 3]; if (Vector3.Dot(x, y) < hard * x.Length() * y.Length()) continue; u[Find(k)] = Find(o / 3 * 3 + (o + 1) % 3); u[Find(k / 3 * 3 + (k + 1) % 3)] = Find(o); }
        var sum = new Vector3[nf * 3]; for (int k = 0; k < I.Count; k++) { int t = k / 3 * 3; var a = Vector3.Normalize(V[I[t + (k + 1) % 3]] - V[I[k]]); var b = Vector3.Normalize(V[I[t + (k + 2) % 3]] - V[I[k]]); float ang = Acos(Math.Clamp(Vector3.Dot(a, b), -1, 1)); if (fn[k / 3].LengthSquared() > 1e-24f && !float.IsNaN(ang)) sum[Find(k)] += Vector3.Normalize(fn[k / 3]) * ang; }
        var m = new Mesh { Name = p.Name }; var tan = new List<Vector3>(); var src = new List<int>();
        foreach (var c in p.Charts)
        {
            var id = new Dictionary<(int, int), int>();
            for (int t = 0; t < c.F.Count; t++)
            {
                var ix = new int[3]; for (int e = 0; e < 3; e++) { int k = c.F[t] * 3 + e, g = Find(k), l = c.C[t * 3 + e]; if (!id.TryGetValue((l, g), out int n)) { id[(l, g)] = n = m.V.Count; m.V.Add(V[I[k]]); src.Add(I[k]); var s = sum[g]; m.N.Add(s.LengthSquared() > 1e-16f ? Vector3.Normalize(s) : Vector3.UnitY); m.T.Add(new(c.Uv[l].X, 1 - c.Uv[l].Y)); tan.Add(default); } ix[e] = n; m.I.Add(n); }
                var e1 = m.V[ix[1]] - m.V[ix[0]]; var e2 = m.V[ix[2]] - m.V[ix[0]]; var u1 = m.T[ix[1]] - m.T[ix[0]]; var u2 = m.T[ix[2]] - m.T[ix[0]]; float det = u1.X * u2.Y - u2.X * u1.Y; if (Abs(det) < 1e-16f) continue; var tg = (e1 * u2.Y - e2 * u1.Y) / det; for (int e = 0; e < 3; e++) { var a = Vector3.Normalize(m.V[ix[(e + 1) % 3]] - m.V[ix[e]]); var b = Vector3.Normalize(m.V[ix[(e + 2) % 3]] - m.V[ix[e]]); var n = m.N[ix[e]]; var q = tg - n * Vector3.Dot(n, tg); if (q.LengthSquared() > 1e-16f) tan[ix[e]] += Vector3.Normalize(q) * Acos(Math.Clamp(Vector3.Dot(a, b), -1, 1)); }
            }
        }
        m.Src = src; for (int i = 0; i < tan.Count; i++) { var n = m.N[i]; var t = tan[i] - n * Vector3.Dot(n, tan[i]); if (!(t.LengthSquared() > 1e-16f)) t = Vector3.Cross(n, Abs(n.Y) < .9f ? Vector3.UnitY : Vector3.UnitX); t = Vector3.Normalize(t); m.Tan.Add(new(t, -1)); } // 画像の下向き＝-cross(向き, 右)
        return m;
    }

    /// <summary>画素ごとに元の式の面へ寄せて、凹凸・暗さ・色を焼く。</summary>
    (Img, Img, Img, float) Bake(List<(Piece p, int first, int count)> jobs, Mesh m, int size, float err, float scale)
    {
        var own = new int[size * size]; Array.Fill(own, -1);
        for (int pass = 0; pass < 2; pass++) for (int t = 0; t < m.I.Count / 3; t++)
        {
            Vector2 a = m.T[m.I[t * 3]] * size, b = m.T[m.I[t * 3 + 1]] * size, c = m.T[m.I[t * 3 + 2]] * size; var lo = Vector2.Min(a, Vector2.Min(b, c)); var hi = Vector2.Max(a, Vector2.Max(b, c)); var tri = new[] { a, b, c };
            for (int y = Math.Max(0, (int)lo.Y - 1); y <= Math.Min(size - 1, (int)hi.Y + 1); y++) for (int x = Math.Max(0, (int)lo.X - 1); x <= Math.Min(size - 1, (int)hi.X + 1); x++) if (own[y * size + x] < 0 && Shape.Poly(new(x + .5f, y + .5f), tri) <= (pass == 0 ? 0 : 1.2f)) own[y * size + x] = t;
        }
        var which = new Piece[m.I.Count / 3]; foreach (var (p, f, n) in jobs) for (int i = 0; i < n; i++) which[f + i] = p; var fineness = new float[which.Length]; foreach (var (p, f, _) in jobs) { int i = f; foreach (var c in p.Charts) foreach (int _t in c.F) fineness[i++] = c.Dense; } var coarsest = Pieces.ToDictionary(p => p, p => p.Charts.Min(c => c.Dense)); // 顔だけ細かい部品では、切り分けごとに画像の細かさが違う
        // まわりの部品も含めた影：いちばん近い面までの距離
        var scene = Pieces.Where(p => p.Shade).SelectMany(p => (p.Copies ?? new() { null }).Select(c => { Vector3 lo = p.Shape.Lo, hi = p.Shape.Hi; if (c != null) { Vector3 l = new(1e9f), h = new(-1e9f); for (int i = 0; i < 8; i++) { var q = c.Do(new((i & 1) == 0 ? lo.X : hi.X, (i & 2) == 0 ? lo.Y : hi.Y, (i & 4) == 0 ? lo.Z : hi.Z)); l = Vector3.Min(l, q); h = Vector3.Max(h, q); } (lo, hi) = (l, h); } return (p.Shape, c, lo, hi); })).ToArray();
        float Scene(Vector3 p, float max) { float d = max; foreach (var (s, c, lo, hi) in scene) { float b = Vector3.Max(Vector3.Max(lo - p, p - hi), Vector3.Zero).Length(); if (b >= d) continue; d = Min(d, c == null ? s.F(p) : s.F(c.Undo(p)) * c.Scale); } return d; }
        Img col = new(size, size), nor = new(size, size), rm = new(size, size); int filled = 0;
        Parallel.For(0, size, Par, () => (new Spot(), 0), (y, _, st) =>
        {
            var (s, cnt) = st;
            for (int x = 0; x < size; x++)
            {
                int t = own[y * size + x]; if (t < 0) continue; cnt++; var p = which[t]; int i0 = m.I[t * 3], i1 = m.I[t * 3 + 1], i2 = m.I[t * 3 + 2]; Vector2 a = m.T[i0], ab = m.T[i1] - a, ac = m.T[i2] - a, q = new Vector2((x + .5f) / size, (y + .5f) / size) - a; float det = ab.X * ac.Y - ac.X * ab.Y; if (Abs(det) < 1e-16f) det = 1e-16f; float u = (q.X * ac.Y - ac.X * q.Y) / det, v = (ab.X * q.Y - q.X * ab.Y) / det; u = Math.Clamp(u, -.5f, 1.5f); v = Math.Clamp(v, -.5f, 1.5f); float w = 1 - u - v;
                var P = m.V[i0] * w + m.V[i1] * u + m.V[i2] * v; var n = Vector3.Normalize(m.N[i0] * w + m.N[i1] * u + m.N[i2] * v); var tg = m.Tan[i0] * w + m.Tan[i1] * u + m.Tan[i2] * v; var T = new Vector3(tg.X, tg.Y, tg.Z); T = Vector3.Normalize(T - n * Vector3.Dot(n, T)); var up = Vector3.Cross(n, T);
                var F = p.Shape.F; float dense = fineness[t], px = 1 / (scale * size * dense), limit = Max(.006f, err * 4 / Max(.3f, p.Detail)); var X = P; float d0 = F(X), at = 0, sl = 1; // 面へ寄せる
                for (int i = p.AsIs ? 4 : 0; i < 4 && Abs(d0) > px * .1f; i++) { float step = Math.Clamp(-d0 / sl, -limit, limit); float na = Math.Clamp(at + step, -limit, limit); if (Abs(na - at) < 1e-7f) break; float d1 = F(P + n * na); sl = Math.Clamp((d1 - d0) / (na - at), .35f, 1.3f); at = na; d0 = d1; } X = P + n * at;
                float e = Max(px, .0004f); var N = Sdf.Grad(F, X, Max(e, .0012f)); if (p.AsIs || Vector3.Dot(N, n) < .1f || Abs(d0) > limit) { X = P; N = n; }
                s.Part = p.Name; s.Px = 1 / (scale * size * coarsest[p]); s.S = p.Shape; s.N = N; s.P = X; float h0 = p.Stuff.Height(s); var t1 = Vector3.Normalize(Vector3.Cross(Abs(N.Y) < .8f ? Vector3.UnitY : Vector3.UnitX, N)); var t2 = Vector3.Cross(N, t1); float H(Vector3 o) { s.P = X + o; return p.Stuff.Height(s); }
                float a1 = H(t1 * e), a2 = H(t1 * -e), b1 = H(t2 * e), b2 = H(t2 * -e), g1 = Math.Clamp((a1 - a2) / (2 * e), -3, 3), g2 = Math.Clamp((b1 - b2) / (2 * e), -3, 3); s.P = X; s.H = h0; var fine = Vector3.Normalize(N - t1 * g1 - t2 * g2);
                // くぼみ：形の溝（大きい物）と、細かい凹凸の溝
                float r = CavSize, lap = (F(X + t1 * r) + F(X - t1 * r) + F(X + t2 * r) + F(X - t2 * r) - 4 * F(X)) / r, bump = (a1 + a2 + b1 + b2 - 4 * h0) / e; if (p.AsIs) lap = 0; float cv = -lap * .55f + bump * .30f; s.Cav = Math.Clamp(cv, 0, 1); s.Edge = Math.Clamp(-cv, 0, 1);
                float occ = 0; var pw = p.Copies == null ? X : p.Copies[0].Do(X); var nw = p.Copies == null ? N : p.Copies[0].Dir(N); float[] ks = { .08f, .25f, .55f, 1 }; float[] ws = { .24f, .28f, .27f, .21f }; for (int i = 0; i < 4; i++) { float h = AoSize * ks[i]; occ += ws[i] * Math.Clamp((h - (p.Alone ? p.Shape.F(X + N * h) : Scene(pw + nw * h, h))) / h, 0, 1); }
                s.Ao = Math.Clamp(1 - occ * AoPower, .08f, 1); if (d0 < -Max(.0015f, px)) { s.Ao = Max(s.Ao, .7f); s.Cav = 0; } if (p.Copies != null && !p.Shade) { s.Ao = Max(s.Ao, .85f); s.Cav = 0; } /* 毛や羽の写しは画像を共有する。最初の 1 つの場所の影や、細い毛どうしのすき間を溝として焼くと、どの毛にも染みや白い点が付く */ /* 重ねた管に埋まった所。見えないが、暗く塗ると、となりの点と混ざって黒い線が出る */ var k = p.Stuff.Paint(s); float ao = k.Ao * s.Ao * (1 - .45f * s.Cav); var c = Vector3.Clamp(k.Color, Vector3.Zero, Vector3.One); float dn = Max(.05f, Vector3.Dot(fine, n)); var tn = Vector3.Normalize(new Vector3(Vector3.Dot(fine, T), Vector3.Dot(fine, up), dn));
                col[x, y] = new(c, 1 - Math.Clamp(k.Glow, 0, 1)); nor[x, y] = new(tn * .5f + new Vector3(.5f), 1); rm[x, y] = new(Math.Clamp(ao, 0, 1), Math.Clamp(k.Rough, .04f, 1), Math.Clamp(k.Soft, 0, 1), 1 - Math.Clamp(k.Metal, 0, 1));
            }
            return (s, cnt);
        }, st => Interlocked.Add(ref filled, st.Item2));
        foreach (var im in new[] { col, nor, rm }) Fill(im, own); return (col, nor, rm, filled / (float)own.Length);
    }

    /// <summary>使っていない所を、近くの色で埋める。縮めた画像で継ぎ目に線が出ないようにする。</summary>
    static void Fill(Img im, int[] own)
    {
        int n = im.W; var ok = own.Select(o => o >= 0).ToArray();
        for (int it = 0; it < 4; it++) { var next = (bool[])ok.Clone(); Parallel.For(0, n, Par, y => { for (int x = 0; x < n; x++) { if (ok[y * n + x]) continue; var s = Vector4.Zero; int c = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int X = x + i, Y = y + j; if (X < 0 || Y < 0 || X >= n || Y >= n || !ok[Y * n + X]) continue; s += im.P[Y * n + X]; c++; } if (c > 0) { im.P[y * n + x] = s / c; next[y * n + x] = true; } } }); ok = next; }
        var lv = new List<(int n, Vector4[] c, float[] w)> { (n, im.P, ok.Select(o => o ? 1f : 0).ToArray()) }; while (lv[^1].n > 1) { var (m, c, w) = lv[^1]; int h = m / 2; var c2 = new Vector4[h * h]; var w2 = new float[h * h]; for (int y = 0; y < h; y++) for (int x = 0; x < h; x++) { var s = Vector4.Zero; float k = 0; for (int e = 0; e < 4; e++) { int i = (y * 2 + (e >> 1)) * m + x * 2 + (e & 1); s += c[i] * w[i]; k += w[i]; } c2[y * h + x] = k > 0 ? s / k : default; w2[y * h + x] = Min(1, k); } lv.Add((h, c2, w2)); }
        for (int l = lv.Count - 2; l >= 0; l--) { var (m, c, w) = lv[l]; var (h, c2, _) = lv[l + 1]; for (int y = 0; y < m; y++) for (int x = 0; x < m; x++) if (w[y * m + x] <= 0) c[y * m + x] = c2[Math.Min(h - 1, y / 2) * h + Math.Min(h - 1, x / 2)]; }
    }

    // ───── 骨 ─────
    static bool One(string p, string name) => System.Text.RegularExpressions.Regex.IsMatch(name, "^" + p.Replace("*", ".*") + "$");
    /// <summary>骨の名前が指定に当たるか。空白区切りで、* は何でも、先頭の ! は「除く」。除く物だけを書いた時は、残り全部。</summary>
    internal static bool Match(string pat, string name) { var l = pat.Split(' ', StringSplitOptions.RemoveEmptyEntries); if (l.Any(p => p[0] == '!' && One(p[1..], name))) return false; return l.All(p => p[0] == '!') || l.Any(p => p[0] != '!' && One(p, name)); }
    IEnumerable<string> Lost(string pat) => pat.Split(' ', StringSplitOptions.RemoveEmptyEntries).Where(p => !Rig.B.Any(b => One(p.TrimStart('!'), b.Name)));
    Mesh Place(Piece p, Mesh m, Copy c)
    {
        var V = c == null ? p.Low.V : p.Low.V.Select(c.Do).ToList(); var w = p.Hem != null ? Weights(V, p.Low.I, p.Bones, p.Name, false).Select((q, i) => Skin.Four(p.Hem.Share(Rig, V[i], new() { (q.Item1.Item1, q.Item2.X), (q.Item1.Item2, q.Item2.Y), (q.Item1.Item3, q.Item2.Z), (q.Item1.Item4, q.Item2.W) }))).ToList() : p.Weight != null && c?.Bone == null ? c != null ? Enumerable.Repeat(Skin.Four(p.Weight(c.At)), V.Count).ToList() : V.Select(v => Skin.Four(p.Weight(v))).ToList() : Weights(V, p.Low.I, c?.Bone ?? p.Bones, p.Name, c != null, p.Shape.Grid != null); // 膜は、骨の太さでなく膜の幅に合わせて、広くなだらかに混ぜる
        var r = new Mesh { Name = p.Name, T = m.T }; for (int i = 0; i < m.V.Count; i++) { r.V.Add(V[m.Src[i]]); r.N.Add(c?.Dir(m.N[i]) ?? m.N[i]); var t = new Vector3(m.Tan[i].X, m.Tan[i].Y, m.Tan[i].Z); r.Tan.Add(c == null ? m.Tan[i] : new(c.Dir(t), c.Mirror ? -m.Tan[i].W : m.Tan[i].W)); var (j, k) = w[m.Src[i]]; r.J.Add(j); r.Wt.Add(k); }
        r.I = c?.Mirror == true ? Enumerable.Range(0, m.I.Count).Select(i => m.I[i / 3 * 3 + (3 - i % 3) % 3]).ToList() : m.I; return r;
    }

    /// <summary>骨の線分からの近さで割り当て、面の上でならす。いちばん近い骨の近所だけを混ぜるので、左右の脚や腕と胴は引っ張り合わない。</summary>
    List<((int, int, int, int), Vector4)> Weights(List<Vector3> V, List<int> I, string pattern, string part, bool rigid, bool sheet = false)
    {
        var B = Rig.B; int nb = B.Count; var use = Enumerable.Range(0, nb).Where(i => Match(pattern, B[i].Name) && (!B[i].Own || !pattern.StartsWith('*') && !pattern.StartsWith('!')) && (i > 0 || nb == 1 || pattern == B[0].Name)).ToArray(); if (use.Length == 0) throw new Exception($"{part}: 骨「{pattern}」がありません");
        if (use.Length == 1) return V.Select(_ => Skin.Four(new() { (use[0], 1) })).ToList();
        var seg = use.Select(i => { var ch = Enumerable.Range(0, nb).Where(c => B[c].Parent == i).ToArray(); var l = ch.Where(c => !B[c].Loose).Select(c => (B[i].Pos, B[c].Pos)).ToList(); if (B[i].Tip is Vector3 t) l.Add((B[i].Pos, t)); if (l.Count == 0) { var par = B[i].Parent < 0 ? Vector3.UnitY : B[i].Pos - B[B[i].Parent].Pos; l.Add((B[i].Pos, B[i].Pos + par * .5f)); } return l; }).ToArray();
        static float D(Vector3 p, Vector3 a, Vector3 b) { var ab = b - a; float t = Math.Clamp(Vector3.Dot(p - a, ab) / Max(1e-9f, ab.LengthSquared()), 0, 1); return Vector3.Distance(p, a + ab * t); }
        int n = use.Length; var d = V.Select(v => seg.Select((s, i) => { float k = B[use[i]].Under; return s.Min(q => { var x = v; float y = Min(q.Item1.Y, q.Item2.Y); if (k != 1 && x.Y < y) x.Y = y - (y - x.Y) * k; return D(x, q.Item1, q.Item2); }); }).ToArray()).ToArray(); var rad = new float[n]; var near = Enumerable.Range(0, n).Select(_ => new List<float>()).ToArray();
        foreach (var q in d) { int k = 0; for (int i = 1; i < n; i++) if (q[i] - B[use[i]].Radius < q[k] - B[use[k]].Radius) k = i; near[k].Add(q[k]); } for (int i = 0; i < n; i++) { near[i].Sort(); rad[i] = B[use[i]].Radius > 0 ? Max(B[use[i]].Radius, sheet && near[i].Count > 5 ? near[i][near[i].Count * 2 / 3] : 0) : near[i].Count > 5 ? near[i][near[i].Count / 2] : .05f; }
        int Hops(int a, int b) { int h = 0; var up = new Dictionary<int, int>(); for (int x = a; x >= 0; x = B[x].Parent) up[x] = h++; h = 0; for (int x = b; x >= 0; x = B[x].Parent, h++) if (up.TryGetValue(x, out int k)) return h + k; return 99; }
        static int Side(string s) => s.EndsWith("_l") ? 1 : s.EndsWith("_r") ? 2 : 0; var link = new bool[n, n]; for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) link[i, j] = Hops(use[i], use[j]) <= 2 && Side(B[use[i]].Name) + Side(B[use[j]].Name) != 3;
        var w = new float[V.Count][]; for (int v = 0; v < V.Count; v++) { var q = d[v]; int k = 0; for (int i = 1; i < n; i++) if (q[i] - rad[i] < q[k] - rad[k]) k = i; var r = w[v] = new float[n]; float m0 = q[k] - rad[k], s = 0; for (int i = 0; i < n; i++) if (link[k, i]) { float x = Max(0, 1 - (q[i] - rad[i] - m0) / ((sheet ? 1.1f : .62f) * Max(rad[k], Min(rad[i], rad[k] * 2)))); r[i] = x * x; s += r[i]; } for (int i = 0; i < n; i++) r[i] /= s; }
        if (rigid) { var a = new float[n]; foreach (var r in w) for (int i = 0; i < n; i++) a[i] += r[i] / w.Length; for (int v = 0; v < w.Length; v++) w[v] = a; } // 小さな写しは、形が崩れないように全体で同じ割り当て
        else
        {
            var nbv = V.Select(_ => new HashSet<int>()).ToArray(); for (int k = 0; k < I.Count; k++) { int a = I[k], b = I[k / 3 * 3 + (k + 1) % 3]; nbv[a].Add(b); nbv[b].Add(a); }
            for (int it = 0; it < 9; it++) { var x = new float[V.Count][]; Parallel.For(0, V.Count, Par, v => { var r = new float[n]; float s = 1; for (int i = 0; i < n; i++) r[i] = w[v][i]; int k = Array.IndexOf(d[v], d[v].Min()); float sig = Max(.02f, rad[k] * .5f); foreach (int o in nbv[v]) { float l = Vector3.Distance(V[v], V[o]) / sig, g = .6f * Exp(-l * l); s += g; for (int i = 0; i < n; i++) r[i] += g * w[o][i]; } for (int i = 0; i < n; i++) r[i] /= s; x[v] = r; }); w = x; }
        }
        return w.Select(r => Skin.Four(Enumerable.Range(0, n).Where(i => r[i] > .01f).Select(i => (use[i], r[i])).ToList())).ToList();
    }
}
