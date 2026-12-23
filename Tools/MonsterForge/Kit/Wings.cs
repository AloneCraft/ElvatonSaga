using System.Numerics;
using static System.MathF;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>
/// 片方の翼。骨（肩・ひじ・手首・指）の位置を書くと、膜の面・骨の管・割り当て・色の位置決めをまとめて作る。
/// コウモリ・悪魔・竜は Elbow と Wrist を書く。虫の羽は書かず、Fingers に付け根から広がる脈を書く。鳥は Wings.Feathers を重ねる。
/// 座標は体と同じで、いつも左（X が正）を書く。右は Other() で作る。図面は XY の面に広げ、奥行きは Z に少しだけ付ける。
/// </summary>
public sealed class Wing
{
    /// <summary>肩、ひじ、手首、膜の下の端が体に付く所。</summary>
    public Vector3 Shoulder, Low; public Vector3? Elbow, Wrist;
    /// <summary>指ごとの点。手首（虫は付け根）の次から先まで。前の縁の指が先頭で、体に近い指が最後。</summary>
    public Vector3[][] Fingers;
    /// <summary>腕と指の太さの半径、膜の厚みと、縁の厚み（m）。</summary>
    public float ArmR = .026f, FingerR = .010f, Lead = 1.1f, Thick = .0040f, Edge = .0018f;
    /// <summary>膜のたるみと、縁の弧の深さ。どちらも指の間の幅との比。弧を負にすると外へふくらむ（虫の羽）。</summary>
    public float Sag = .10f, Scallop = .26f;
    /// <summary>縁の裂け目と、膜の穴の数。Seed を変えると場所が変わる。</summary>
    public int Tears = 5, Holes = 1, Seed = 1;
    /// <summary>膜を張る長さ（1 で指の先まで）。鳥は .5 ほどにして、羽の下地にする。</summary>
    public float Reach = 1;
    /// <summary>図面の面の向き。肩を中心に回す。前から見て広げない翼（獣の背の翼など）に使う。</summary>
    public Quaternion Turn = Quaternion.Identity;
    /// <summary>肩の側と、膜の下の端が付いていく体の骨。</summary>
    public string Body = "body", Hip = "body";
    /// <summary>骨の名前の途中。4 枚羽なら、前を wing、後ろを wingb のように分ける。</summary>
    public string Name = "wing";
    /// <summary>指 1 本の節の数（1 か 2）。骨の数を減らしたい時は、体に近い指だけ 1 にする。</summary>
    public int[] Joints;
    /// <summary>網の細かさ（指と指の間・指に沿った向き）。</summary>
    public int Nu = 6, Nt = 9;
    public bool Right { get; private set; }

    public Wing Other(int seed) { var w = (Wing)MemberwiseClone(); w.Right = true; w.Seed = seed; w.fg = null; w.shape = null; return w; }

    // ───── 図面 ─────
    /// <summary>虫の羽のように、付け根から扇に広がる形か。</summary>
    public bool Fan => Wrist == null; Vector3 Hand => Wrist ?? Shoulder; int N => Fingers.Length; int Panels => Fan ? N - 1 : N;
    string S => Name + (Right ? "_r" : "_l"); int Segs(int i) => Joints != null && i < Joints.Length ? Joints[i] : 2;
    Func<float, Vector3>[] rail; Func<float, Vector3> arm, side; float elbowAt = .5f;
    List<(float u, float w, float d)>[] cuts;

    /// <summary>点をなめらかに結ぶ線。引数 0〜1 が、線に沿った長さの割合になる。</summary>
    static Func<float, Vector3> Curve(params Vector3[] k)
    {
        var q = new List<Vector3> { k[0] }; for (int s = 0; s + 1 < k.Length; s++) for (int i = 1; i <= 20; i++) { Vector3 b = k[s], c = k[s + 1], a = s > 0 ? k[s - 1] : 2 * b - c, d = s + 2 < k.Length ? k[s + 2] : 2 * c - b; float t = i / 20f; q.Add(.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t)); }
        var at = new float[q.Count]; for (int i = 1; i < q.Count; i++) at[i] = at[i - 1] + Vector3.Distance(q[i - 1], q[i]);
        return t => { float x = t * at[^1]; int i = 1; while (i < q.Count - 1 && at[i] < x) i++; return Vector3.Lerp(q[i - 1], q[i], (x - at[i - 1]) / Max(1e-6f, at[i] - at[i - 1])); };
    }

    void Draw()
    {
        if (rail != null && fg != null) return; var W = Hand; rail = Fingers.Select(f => Curve(f.Prepend(W).ToArray())).ToArray();
        if (!Fan) { var E = Elbow ?? (Shoulder + W) / 2; arm = Curve(W, Vector3.Lerp(E, W, .25f), E, Vector3.Lerp(E, Shoulder, .25f), Shoulder); side = Curve(Shoulder, Low); float a = Vector3.Distance(W, E); elbowAt = a / (a + Vector3.Distance(E, Shoulder)); }
        var rnd = new Random(Seed * 97); cuts = Enumerable.Range(0, Panels).Select(_ => new List<(float, float, float)>()).ToArray();
        for (int i = 0; i < Tears; i++) { float r = rnd.NextSingle(), d = .035f + .19f * r * r * r; cuts[i % Panels].Add((.18f + .64f * rnd.NextSingle(), .018f + .030f * rnd.NextSingle() + .22f * d, d)); } // 深い裂け目ほど広くする。細く深いと、曲がった指に沿う網が裏返る
        Weave();
    }
    /// <summary>k 番の膜の、u（前の指 0〜次の指 1）、t（手首 0〜縁 1）の位置。</summary>
    Vector3 At(int k, float u, float t)
    {
        bool last = k == N - 1; var C = rail[k]; var D = last ? side : rail[k + 1]; Vector3 A(float x) => last ? arm(x) : Hand; Vector3 b0 = C(1), b1 = D(1), mid = (b0 + b1) / 2, up = A(.5f) - mid; float gap = Vector3.Distance(b0, b1);
        Vector3 B(float x) => Vector3.Lerp(b0, b1, x) + Vector3.Normalize(up) * gap * Scallop * 4 * x * (1 - x);
        var p = (1 - t) * A(u) + t * B(u) + (1 - u) * C(t) + u * D(t) - (1 - u) * (1 - t) * A(0) - u * (1 - t) * A(1) - (1 - u) * t * b0 - u * t * b1;
        p.Z -= Sag * Vector3.Distance(C(t), D(t)) * 4 * u * (1 - u) * Sin(PI * .75f * Min(1, t + .08f)); return p;
    }
    float End(int k, float u) => Reach - cuts[k].Sum(c => c.d * Max(0, 1 - Abs(u - c.u) / c.w));

    /// <summary>線に沿う骨の管。1 区間の折れが 7 度を超えないように輪を増やす。粗いと、翼の輪郭が折れ線に見える。</summary>
    static Shape Rod(Func<float, Vector3> f, params (float t, float r)[] k)
    {
        float R(float t) { int i = 0; while (i < k.Length - 2 && t > k[i + 1].t) i++; return k[i].r + (k[i + 1].r - k[i].r) * Sdf.Smooth(k[i].t, k[i + 1].t, t); } const int M = 120; float a = k[0].t, span = k[^1].t - a, turn = 0; var q = new List<(Vector3, float)> { (f(a), k[0].r) }; int last = 0;
        for (int i = 1; i < M; i++) { float t = a + span * i / M, h = span / M; var d0 = Vector3.Normalize(f(t) - f(t - h)); var d1 = Vector3.Normalize(f(t + h) - f(t)); turn += Acos(Math.Clamp(Vector3.Dot(d0, d1), -1, 1)) * 180 / PI; if (i - last > 1 && turn > 7 || i - last >= 14) { q.Add((f(t), R(t))); turn = 0; last = i; } }
        q.Add((f(a + span), k[^1].r)); return MonsterForge.Shape.Tube(1, q.ToArray());
    }

    // ───── 膜の網と、位置から指の間の場所を引く表 ─────
    Solid sheet; Dictionary<(int, int, int), Vector3> twin; float[] fg, ft, fz, fd, fl; int nx, ny; float cell; Vector2 org; Shape shape, armRod, fingRod; public int SheetTris => sheet.I.Count / 3;

    void Weave()
    {
        var V = new List<Vector3>(); var I = new List<int>(); var id = new Dictionary<(int, int), int>(); int Put(Vector3 p) { var key = ((int)Round(p.X * 5e3f), (int)Round(p.Y * 5e3f)); if (!id.TryGetValue(key, out int i)) { id[key] = i = V.Count; V.Add(p); } return i; }
        var rnd = new Random(Seed * 31 + 5); int holes = Holes;
        for (int k = 0; k < Panels; k++)
        {
            var us = Enumerable.Range(0, Nu * (k == N - 1 ? 3 : 2) / 2 + 1).Select(i => i / (Nu * (k == N - 1 ? 3 : 2) / 2f)).ToList(); foreach (var (u, w, _) in cuts[k]) { us.RemoveAll(x => x > 0 && x < 1 && Abs(x - u) < w * 1.3f); us.AddRange(new[] { u - w, u, u + w }); } us = us.Select(x => Math.Clamp(x, 0, 1)).Distinct().OrderBy(x => x).ToList();
            var g = new int[us.Count, Nt + 1]; for (int i = 0; i < us.Count; i++) for (int j = 0; j <= Nt; j++) g[i, j] = Put(At(k, us[i], j / (float)Nt * End(k, us[i])));
            int hi = -1, hj = -1; if (holes > 0 && us.Count > 6 && (k + Seed) % 2 == 0) { hi = 2 + rnd.Next(us.Count - 6); hj = Nt / 2 - 1 + rnd.Next(Math.Max(1, Nt / 2 - 2)); holes--; }
            if (hi >= 0) { /* 指に沿って裂けた、細長くいびつな穴。点を 1 つおきに外へ引いて、縁に小さな裂け目を付ける */ var ring = new[] { (0, 0), (1, 0), (2, 0), (2, 1), (2, 2), (1, 2), (0, 2), (0, 1) }.Select(q => g[hi + q.Item1, hj + q.Item2]).ToArray(); var c = ring.Aggregate(Vector3.Zero, (a, i) => a + V[i]) / 8; float r = .17f * Vector3.Distance(rail[k](.6f), k == N - 1 ? side(.6f) : rail[k + 1](.6f)); var along = Vector3.Normalize(V[g[hi + 1, hj + 2]] - V[g[hi + 1, hj]]); for (int i = 0; i < 8; i++) { var d = Vector3.Normalize(V[ring[i]] - c); float y = Vector3.Dot(d, along); V[ring[i]] = c + ((d - along * y) * (.45f + .7f * rnd.NextSingle()) + along * y * 1.6f) * r * (i % 2 == 0 ? 1.12f : .70f) * (.8f + .4f * rnd.NextSingle()); } }
            for (int i = 0; i + 1 < us.Count; i++) for (int j = 0; j < Nt; j++)
            {
                if (hi >= 0 && (j == hj || j == hj + 1) && (i == hi || i == hi + 1)) continue; int a = g[i, j], b = g[i + 1, j], c = g[i, j + 1], d = g[i + 1, j + 1]; void T(int x, int y, int z) { if (x != y && y != z && z != x) I.AddRange(new[] { x, z, y }); } // 前の縁から体へ、手首から先へ進むと左回りになるので、逆に並べて表を +Z に向ける
                if ((i + j) % 2 == 0) { T(a, b, d); T(a, d, c); } else { T(a, b, c); T(b, d, c); } // 斜めの線の向きを交互にして、折れ目がそろわないようにする
            }
        }
        Table(V, I);
        // 表と裏の 2 枚にして、縁をつなぐ
        var n = new Vector3[V.Count]; var rim = new HashSet<(int, int)>(); for (int i = 0; i < I.Count; i += 3) { var c = Vector3.Cross(V[I[i + 1]] - V[I[i]], V[I[i + 2]] - V[I[i]]); for (int e = 0; e < 3; e++) { n[I[i + e]] += c; if (!rim.Remove((I[i + (e + 1) % 3], I[i + e]))) rim.Add((I[i + e], I[i + (e + 1) % 3])); } }
        var thin = rim.SelectMany(e => new[] { e.Item1, e.Item2 }).ToHashSet(); sheet = new Solid { Cell = .004f }; int m = V.Count; foreach (float s in new[] { .5f, -.5f }) for (int i = 0; i < m; i++) sheet.V.Add(V[i] + (n[i].LengthSquared() > 0 ? Vector3.Normalize(n[i]) : Vector3.UnitZ) * s * (thin.Contains(i) ? Edge : Thick));
        for (int i = 0; i < I.Count; i += 3) { sheet.I.AddRange(new[] { I[i], I[i + 1], I[i + 2], I[i] + m, I[i + 2] + m, I[i + 1] + m }); } foreach (var (a, b) in rim) sheet.I.AddRange(new[] { a, a + m, b + m, a, b + m, b });
        twin = new(); for (int i = 0; i < sheet.V.Count; i++) twin.TryAdd(Cube(sheet.V[i]), V[i % m]);
    }

    static (int, int, int) Cube(Vector3 p) => ((int)Floor(p.X * 1e3f), (int)Floor(p.Y * 1e3f), (int)Floor(p.Z * 1e3f));
    /// <summary>膜の表と裏の点を、間の同じ点へ寄せる。割り当てが少しでも違うと、曲げた時に表と裏がすれ違い、黒い面が出る。</summary>
    Vector3 Middle(Vector3 p) { for (int i = 0; i < 27; i++) if (twin.TryGetValue(Cube(p + new Vector3(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1) * 2e-5f), out var q)) return q; return p; }

    void Table(List<Vector3> V, List<int> I)
    {
        var pts = V.Concat(rail.SelectMany(r => new[] { .25f, .5f, .75f, 1 }.Select(r))).Append(Shoulder).Append(Hand).Select(v => new Vector2(v.X, v.Y)).ToArray(); var lo = pts.Aggregate(Vector2.Min) - new Vector2(.05f); var hi = pts.Aggregate(Vector2.Max) + new Vector2(.05f); cell = Max(.0022f, Max(hi.X - lo.X, hi.Y - lo.Y) / 520); org = lo; nx = (int)((hi.X - lo.X) / cell) + 2; ny = (int)((hi.Y - lo.Y) / cell) + 2;
        fg = new float[nx * ny]; Array.Fill(fg, -1); ft = new float[nx * ny]; fz = new float[nx * ny]; fd = new float[nx * ny]; fl = new float[nx * ny]; var inside = new bool[nx * ny];
        void Tri(Vector2 a, Vector2 b, Vector2 c, Action<int, float, float, float> put)
        {
            a = (a - org) / cell; b = (b - org) / cell; c = (c - org) / cell; float det = (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X); if (Abs(det) < 1e-9f) return; const float e = -.002f;
            for (int y = Math.Max(0, (int)Min(a.Y, Min(b.Y, c.Y))); y <= Math.Min(ny - 1, (int)Max(a.Y, Max(b.Y, c.Y)) + 1); y++) for (int x = Math.Max(0, (int)Min(a.X, Min(b.X, c.X))); x <= Math.Min(nx - 1, (int)Max(a.X, Max(b.X, c.X)) + 1); x++) { float u = ((x - a.X) * (c.Y - a.Y) - (y - a.Y) * (c.X - a.X)) / det, v = ((b.X - a.X) * (y - a.Y) - (b.Y - a.Y) * (x - a.X)) / det; if (u >= e && v >= e && u + v <= 1 - e) put(y * nx + x, 1 - u - v, u, v); }
        }
        Vector2 F(Vector3 v) => new(v.X, v.Y); const int M = 48; for (int k = 0; k < Panels; k++) { var g = new Vector3[M + 1, M + 1]; for (int i = 0; i <= M; i++) for (int j = 0; j <= M; j++) g[i, j] = At(k, i / (float)M, j / (float)M); for (int i = 0; i < M; i++) for (int j = 0; j < M; j++) { void Q(int i0, int j0, int i1, int j1, int i2, int j2) { var (a, b, c) = (g[i0, j0], g[i1, j1], g[i2, j2]); Tri(F(a), F(b), F(c), (o, x, y, z) => { fg[o] = k + (i0 * x + i1 * y + i2 * z) / M; ft[o] = (j0 * x + j1 * y + j2 * z) / M; fz[o] = a.Z * x + b.Z * y + c.Z * z; }); } Q(i, j, i + 1, j, i + 1, j + 1); Q(i, j, i + 1, j + 1, i, j + 1); } }
        for (int i = 0; i < I.Count; i += 3) Tri(F(V[I[i]]), F(V[I[i + 1]]), F(V[I[i + 2]]), (o, _, _, _) => inside[o] = true);
        var q = new Queue<int>(Enumerable.Range(0, fg.Length).Where(o => fg[o] >= 0)); while (q.Count > 0) { int o = q.Dequeue(), x = o % nx, y = o / nx; foreach (var (dx, dy) in new[] { (1, 0), (-1, 0), (0, 1), (0, -1) }) { int X = x + dx, Y = y + dy; if (X < 0 || Y < 0 || X >= nx || Y >= ny || fg[Y * nx + X] >= 0) continue; int p = Y * nx + X; fg[p] = fg[o]; ft[p] = ft[o]; fz[p] = fz[o]; q.Enqueue(p); } }
        var rim = new HashSet<(int, int)>(); for (int k = 0; k < I.Count; k++) { int a = I[k], b = I[k / 3 * 3 + (k + 1) % 3]; if (!rim.Remove((b, a))) rim.Add((a, b)); } var edge = rim.Select(e => (F(V[e.Item1]), F(V[e.Item2]))).ToArray(); var bone = rail.Append(arm).Where(r => r != null).SelectMany(r => Enumerable.Range(0, 32).Select(i => (F(r(i / 32f)), F(r((i + 1) / 32f))))).ToArray();
        static float D(Vector2 p, (Vector2 a, Vector2 b)[] l) { float d = 9; foreach (var (a, b) in l) { var e = b - a; var w = p - a; d = Min(d, (w - e * Math.Clamp(Vector2.Dot(w, e) / Max(1e-12f, e.LengthSquared()), 0, 1)).LengthSquared()); } return Sqrt(d); }
        Parallel.For(0, ny, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, y => { for (int x = 0; x < nx; x++) { int o = y * nx + x; var p = org + new Vector2(x, y) * cell; fd[o] = D(p, edge) * (inside[o] ? -1 : 1); fl[o] = D(p, bone); } });
    }
    (float g, float t, float z, float d, float l) Read(float px, float py)
    {
        float x = Math.Clamp((px - org.X) / cell, 0, nx - 1.001f), y = Math.Clamp((py - org.Y) / cell, 0, ny - 1.001f); int i = (int)x, j = (int)y, o = j * nx + i; x -= i; y -= j; float L(float[] f) => (f[o] * (1 - x) + f[o + 1] * x) * (1 - y) + (f[o + nx] * (1 - x) + f[o + nx + 1] * x) * y; return (L(fg), L(ft), L(fz), L(fd), L(fl));
    }

    /// <summary>体の座標を、図面の座標へ戻す。</summary>
    public Vector3 Local(Vector3 p) { if (Right) p.X = -p.X; return Shoulder + Vector3.Transform(p - Shoulder, Quaternion.Conjugate(Turn)); }
    /// <summary>図面の座標を、体の座標へ直す。</summary>
    public Vector3 World(Vector3 p) { p = Shoulder + Vector3.Transform(p - Shoulder, Turn); if (Right) p.X = -p.X; return p; }
    /// <summary>色の式で使う場所。span は 0 が前の縁の指で、1 ふえるごとに次の指（最後が体）。along は手首 0〜先 1。edge は縁までの長さ、bone は近い骨の芯までの長さ（m）。</summary>
    public (float span, float along, float edge, float bone) Where(Vector3 p) { Draw(); p = Local(p); var r = Read(p.X, p.Y); return (r.g, r.t, -r.d, r.l); }

    /// <summary>骨の管の面までの距離（m。負は中）。腕と指を分けて返す。上から見た距離で塗ると、管の横や裏で色が途切れる。</summary>
    public (float arm, float finger) Bones(Vector3 p) { _ = Shape; p = Local(p); return (armRod?.F(p) ?? 1, fingRod?.F(p) ?? 1); }

    /// <summary>Where の逆。指の間の場所から、体の座標の位置を出す。羽や飾りを並べる時に使う。</summary>
    public Vector3 On(float span, float along) { Draw(); int k = Math.Clamp((int)span, 0, Panels - 1); return World(At(k, Math.Clamp(span - k, 0, 1), along)); }

    /// <summary>膜と骨の管をまとめた形。</summary>
    public Shape Shape
    {
        get
        {
            if (shape != null) return shape; Draw(); var tubes = new List<Shape>(); Vector3 P(Func<float, Vector3> f, float t) => f(t);
            if (!Fan) tubes.Add(armRod = Rod(x => arm(1 - x), (0, ArmR * 1.25f), ((1 - elbowAt) * .45f, ArmR), (.97f - elbowAt, ArmR * .82f), (1.02f - elbowAt, ArmR * .86f), (1 - elbowAt * .72f, ArmR * .72f), (1 - elbowAt * .25f, ArmR * .55f), (1, ArmR * .74f)));
            if (Reach >= .9f) for (int i = 0; i < N; i++) { float r = FingerR * (i == 0 ? Lead : 1); tubes.Add(Fan ? MonsterForge.Shape.Tube(3, (P(rail[i], .01f), r), (P(rail[i], .35f), r * .72f), (P(rail[i], .7f), r * .45f), (P(rail[i], .985f), r * .22f)) : Rod(rail[i], (0, r * 1.15f), (.12f, r * .92f), (.40f, r * .78f), (.49f, r * (i == 0 ? .92f : 1.06f)), (.58f, r * .74f), (.82f, r * .52f), (1, r * .24f))); } if (tubes.Count > (Fan ? 0 : 1)) fingRod = MonsterForge.Shape.Join(0, tubes.Skip(Fan ? 0 : 1).ToArray());
            var lo = new Vector3(1e9f); var hi = -lo; foreach (var v in sheet.V) { lo = Vector3.Min(lo, v); hi = Vector3.Max(hi, v); }
            float Sheet(Vector3 p, out float l) { var r = Read(p.X, p.Y); l = r.l; float ox = Max(0, Max(lo.X - .04f - p.X, p.X - hi.X - .04f)), oy = Max(0, Max(lo.Y - .04f - p.Y, p.Y - hi.Y - .04f)), e = r.d + Sqrt(ox * ox + oy * oy), w = Abs(p.Z - r.z) * .92f - .5f * (Edge + (Thick - Edge) * Math.Clamp(-e / .025f, 0, 1)); return Sqrt(Max(e, 0) * Max(e, 0) + Max(w, 0) * Max(w, 0)) + Min(Max(e, w), 0); }
            Shape all; if (tubes.Count == 0) all = new Shape(p => Sheet(p, out _), lo, hi, Thick); else { var bone = MonsterForge.Shape.Join(0, tubes.ToArray()); float fat = Max(Fan ? 0 : ArmR * 1.3f, FingerR * Lead * 1.2f); all = new Shape(p => { float s = Sheet(p, out float l); return l - fat > Abs(s) + .008f ? s : Sdf.SMin(s, bone.F(p), .006f); }, Vector3.Min(lo, bone.Lo), Vector3.Max(hi, bone.Hi), Thick); }
            if (Turn != Quaternion.Identity) all = all.Spin(Turn, Shoulder); if (Right) all = all.Flip(); all.Need = 1e3f;
            all.Net = (c, said) => { var all = tubes.Select(t => t.Net == null ? Mesher.Surface(t, .004f, S, said) : t.Net(c, said)).Prepend(sheet).ToList(); int lead = Fan ? 1 : 2, from = all.Take(lead).Sum(x => x.V.Count), to = from + (all.Count > lead ? all[lead].V.Count : 0); var r = Nets.Moved(Nets.Merge(all), World, Right); r.Pin = Enumerable.Range(0, r.V.Count).Select(i => i < sheet.V.Count || i >= from && i < to).ToArray(); return r; }; // 膜の網は曲げるための並び、前の縁の指は翼の輪郭なので、減らさない
            return shape = all;
        }
    }

    // ───── 骨 ─────
    Rig rig; int body, hip, up, fore; int[][] fing;
    /// <summary>翼の骨を足す。名前は wing_l1（腕）・wing_l2（前腕）・wing_la1 と wing_la2（前の縁の指）・wing_lb1 …。右は wing_r。</summary>
    public void Bones(Rig r)
    {
        Draw(); rig = r; body = r[Body]; hip = r[Hip]; int Put(string n, string parent, Vector3 at, float rad, Vector3 tip) => r.Add(n, parent, World(at), rad, World(tip));
        if (Fan) { var mid = rail[N / 2]; up = Put(S + "1", Body, Shoulder, FingerR, mid(.5f)); fore = Put(S + "2", S + "1", mid(.5f), FingerR, mid(1)); fing = Array.Empty<int[]>(); return; }
        up = Put(S + "1", Body, Shoulder, ArmR, Elbow.Value); fore = Put(S + "2", S + "1", Elbow.Value, ArmR * .8f, Hand);
        fing = new int[N][]; for (int i = 0; i < N; i++) { string n = S + (char)('a' + i); bool two = Segs(i) > 1; int a = Put(n + "1", S + "2", Hand, FingerR, rail[i](two ? .49f : 1)); fing[i] = two ? new[] { a, Put(n + "2", n + "1", rail[i](.49f), FingerR, rail[i](1)) } : new[] { a }; }
    }
    /// <summary>体の座標の点を、翼の骨へ割り当てる。羽や爪など、翼に付ける部品の Piece.Weight にも使える。</summary>
    public List<(int bone, float w)> Weight(Vector3 p)
    {
        var l = new List<(int, float)>(); p = Middle(Local(p)); var (g, t, _, _, _) = Read(p.X, p.Y); void Finger(int i, float k) { if (k <= 0) return; float f = Step(.10f, 0, t); l.Add((fore, k * f)); float s = fing[i].Length > 1 ? Step(.36f, .62f, t) : 0; l.Add((fing[i][0], k * (1 - f) * (1 - s))); if (s > 0) l.Add((fing[i][1], k * (1 - f) * s)); }
        if (Fan) { float s = Step(.30f, .70f, t), root = .5f * Step(.06f, 0, t); l.Add((body, root)); l.Add((up, (1 - root) * (1 - s))); l.Add((fore, (1 - root) * s)); return l; }
        int k0 = Math.Clamp((int)g, 0, N - 1); float u = Math.Clamp(g - k0, 0, 1); if (k0 < N - 1) { Finger(k0, 1 - u); Finger(k0 + 1, u); return l; }
        // 腕と体の間の膜：上は腕に、外の下は最後の指に、内の下は体に付く
        float at = 1 - u, low = Max(Step(.05f, .85f, t), Step(.05f, .95f, t / (t + .7f * u + 1e-4f))), bend = 1 - elbowAt, near = .75f * Step(.16f, 0, at), sup = Step(bend + .13f, bend - .13f, at), top = 1 - low; l.Add((body, top * near)); l.Add((up, top * (1 - near) * sup)); l.Add((fore, top * (1 - near) * (1 - sup)));
        float o = Step(.0f, 1, at), mid = .8f * at * (1 - at); Finger(N - 1, low * o * (1 - mid)); l.Add((up, low * mid)); float inn = low * (1 - o) * (1 - mid), h = Step(.2f, .9f, t); l.Add((body, inn * (1 - h))); l.Add((hip, inn * h)); return l;
    }
    /// <summary>形・割り当てをまとめて Builder へ足す。</summary>
    public Piece Add(Builder b, string name, Stuff stuff, float detail = 1) { if (rig == null) throw new Exception($"{name}: 先に wing.Bones(rig) を呼んでください"); var p = b.Add(name, Shape, stuff, S + "*", detail: detail); p.Weight = Weight; p.AsIs = true; p.Min = (int)(SheetTris * 1.05f); return p; }

    // ───── 動き（Flyer が使う） ─────
    internal int Arm => up; internal IEnumerable<(int bone, int parent, Vector3 from, Vector3 to, int step)> Links() // 肩から先へ、図面の座標で
    {
        if (Fan) { yield return (up, body, Shoulder, rail[N / 2](.5f), 0); yield return (fore, up, rail[N / 2](.5f), rail[N / 2](1), 2); yield break; }
        yield return (up, body, Shoulder, Elbow.Value, 0); yield return (fore, up, Elbow.Value, Hand, 1); for (int i = 0; i < N; i++) { bool two = fing[i].Length > 1; yield return (fing[i][0], fore, Hand, rail[i](two ? .49f : 1), 2); if (two) yield return (fing[i][1], fing[i][0], rail[i](.49f), rail[i](1), 3); }
    }
    /// <summary>たたむ時の、面の中での角度（度）。腕を下げ、前腕を起こし、指を最後の指へ寄せる。</summary>
    internal float FoldOf(int bone)
    {
        if (Fan) return bone == up ? -70 : 0; if (bone == up) return -38; if (bone == fore) return 74; static float A(Vector3 v) { float a = Atan2(v.Y, v.X) * 180 / PI; return a > 100 ? a - 360 : a; }
        // 最後の指は、前腕との間を半分までしか詰めない。追い越すと、わきの膜が裏返る
        float gap = A(rail[^1](1) - Hand) - A(Elbow.Value - Hand), lead = -Min(36, Max(0, gap) * .5f); for (int i = 0; i < N; i++) if (fing[i][0] == bone) return lead + (A(rail[^1](1) - Hand) - A(rail[i](1) - Hand)) * .82f; return 0;
    }
    internal Vector3 Normal => Vector3.Transform(Vector3.UnitZ, Turn); internal Vector3 Span => Vector3.Transform(Vector3.Normalize((Fan ? rail[N / 2](1) : Hand) - Shoulder), Turn); internal Vector3 Dir(Vector3 v) => Vector3.Transform(v, Turn);
}

/// <summary>翼の質感と、鳥の羽。</summary>
public static class Wings
{
    /// <summary>コウモリや悪魔の膜。指に沿うひだ、枝分かれする血管、縁の擦れ。lit は光を透かす所の色、bone は骨の上の色。</summary>
    public static Stuff Hide(this Wing w, Vector3 color, Vector3 dark, Vector3 lit, Vector3 bone, float vein = 1, float unit = 1)
    {
        // 血管：指の間の真ん中を縁へ下る太い筋と、そこから分かれる細い網
        float Vein(Spot s, float g, float t) { float f = g - Floor(g) + .07f * s.Noise(.10f * unit, 3) + .03f * s.Noise(.03f * unit, 4), a = Step(.030f, .006f, Abs(f - .5f)) * Step(.05f, .3f, t), b = Veins(s.P, .13f * unit, 11, w.Seed) * .75f, c = Veins(s.P, .05f * unit, 9, w.Seed + 3) * .35f; return Max(a, Max(b, c)); }
        float Pleat(float g, float t) => Sdf.Noise(new(g * 15, t * 2.2f, w.Seed)) + .6f * Sdf.Noise(new(g * 34, t * 3.5f, w.Seed + 9)); // 指に沿って走るひだ
        return new()
        {
            Height = s => { var (g, t, e, b) = w.Where(s.P); float open = Step(.010f, .035f, b); return unit * (open * (.0017f * Pleat(g, t) + .0010f * Sdf.Noise(new(g * 5, t * 60, w.Seed)) * Step(.2f, .8f, t) + .0013f * vein * Vein(s, g, t)) + .0005f * s.Noise(.006f * unit, 5) - (1 - open) * .0007f * Step(.2f, .7f, Abs(s.Noise(.010f * unit, 6)))); },
            Paint = s =>
            {
                var (g, t, e, b) = w.Where(s.P); float f = g - Floor(g), mid = 4 * f * (1 - f), big = s.Fbm(.22f * unit, 3, w.Seed), fine = s.Fbm(.035f * unit, 3, w.Seed + 1), v = Vein(s, g, t) * vein, lead = w.Fan ? 0 : Step(.30f, .10f, g), pl = Pleat(g, t); var (ra, rf) = w.Bones(s.P); float arm = Step(.004f, .0005f, ra), on = Max(arm, Step(.0035f, .0005f, rf)); arm *= Step(.0f, .006f, rf); var rod = Mix(bone * (1 + .22f * lead), Mix(bone, color, .35f), arm);
                var c = Mix(color, dark, .34f + 1.0f * big + .55f * fine - .20f * pl); c = Mix(c, lit, Math.Clamp(mid * Step(.12f, .6f, t) * (.42f + .9f * big + .16f * pl), 0, .75f)); c = Mix(c, dark, Step(.045f, .014f, b) * (1 - on) * .55f); // 骨のきわは厚くて暗い
                c = Mix(c, dark * new Vector3(.95f, .55f, .75f), v * .62f); c = Mix(c, dark, Math.Clamp(.55f * Step(.30f, .02f, t) + .60f * Step(w.Fingers.Length - .45f, w.Fingers.Length, g), 0, .75f)); // 手首のまわりと、体に近い所は厚く暗い
                c = Mix(c, new Vector3(Vector3.Dot(c, new(.3f, .5f, .2f))) + new Vector3(.05f, .045f, .05f), Step(.028f, .004f, e + .016f * s.Noise(.025f, 6)) * (1 - on) * .55f); // 裂け目と穴のまわりは、乾いて灰色
                c = Mix(c, Mix(rod, dark, Math.Clamp(.16f + .7f * fine + .4f * big, 0, .55f) * (1 - .5f * lead)), on); c = Mix(c, Mix(bone, Vector3.One, .18f), s.Edge * .30f);
                c = Mix(c, dark * .55f, Step(.016f, .003f, e + .012f * s.Noise(.02f, 8)) * (1 - on) * .6f); var (d1, _, _, id) = Cells(s.P / (.028f * unit)); c = Mix(c, id > .5f ? lit : dark * .6f, Step(.86f, .95f, Abs(id * 2 - 1)) * Step(.30f, .12f, d1) * .45f * (1 - .8f * on)); // しみと古い傷
                c = Mix(c, dark * .5f, s.Cav * .55f * Step(.014f, .030f, b) + (1 - s.Ao) * .40f); /* 骨のきわは上で暗くした。溝の暗さまで足すと、黒い線になる */ return new(c * (.95f + .10f * s.Noise(.004f)), Math.Clamp(.60f + .16f * fine - .10f * v - .08f * on, .4f, .85f), 1, .35f + .5f * mid * (1 - on));
            }
        };
    }
    /// <summary>虫の薄い羽。脈の網と、角度で変わって見える油膜の色。pattern で上から模様を塗れる（span・along は Wing.Where と同じ）。</summary>
    public static Stuff Gauze(this Wing w, Vector3 color, Vector3 vein, Vector3 sheen, Func<Spot, float, float, Vector3, Vector3> pattern = null) => new()
    {
        Height = s => { var (g, t, e, b) = w.Where(s.P); return .0010f * Net(w, g, t) - .0004f * s.Noise(.02f) + .0006f * Step(.006f, .001f, b); },
        Paint = s => { var (g, t, e, b) = w.Where(s.P); float big = s.Fbm(.12f, 3, w.Seed), n = Net(w, g, t); var c = Mix(color, color * .72f, .3f + big); c = Mix(c, sheen, Math.Clamp(.25f + .5f * Sin(big * 14 + t * 5), 0, .5f)); if (pattern != null) c = pattern(s, g, t, c); c = Mix(c, vein, Max(n * .75f, Step(.009f, .003f, b) * .9f)); c = Mix(c, vein, Step(.006f, .001f, e) * .6f); return new(c, .30f + .15f * big + .2f * n, 1, .9f); }
    };
    static float Net(Wing w, float g, float t) { var (a, b, _, _) = Cells(new(g * 5.5f, t * 11, w.Seed), .75f); return Step(.10f, .02f, b - a) * Step(.10f, .22f, t); }

    /// <summary>鳥の羽 1 枚。根元が原点、+Y が先、表が +Z。cut は先の丸み（0 で丸い、1 でとがる）。</summary>
    public static Shape Feather(float len, float width, float cut = .3f, float curve = .10f)
    {
        float Half(float y) { float k = y / len; return width * .5f * Min(1, .22f + 2.4f * k) * Pow(Max(0, 1 - Pow(k, 5 - 2.5f * cut)), .5f + .4f * cut) + .0008f; } float Bow(float x, float y) => curve * len * (-.55f * (y / len) * (y / len)) - .30f * Abs(x); float th = Max(.0012f, width * .020f);
        const int R = 6; var net = new Solid { Cell = .002f }; for (int j = 0; j <= R; j++) { float y = len * (j == R ? .995f : j / (float)R), h = Half(y); foreach (var (x, z) in new[] { (-h, 0f), (0f, 1f), (h, 0f), (0f, -1f) }) net.V.Add(new(x * (x < 0 ? .72f : 1.15f), y, Bow(x, y) + z * th)); } // 芯の片側を狭くすると、風切り羽らしい
        for (int j = 0; j < R; j++) for (int i = 0; i < 4; i++) { int a = j * 4 + i, b = j * 4 + (i + 1) % 4; net.I.AddRange(new[] { a, a + 4, b, b, a + 4, b + 4 }); } net.I.AddRange(new[] { 0, 1, 2, 0, 2, 3 }); int o = R * 4; net.I.AddRange(new[] { o, o + 2, o + 1, o, o + 3, o + 2 });
        return new Shape(p => { float y = Math.Clamp(p.Y, 0, len), x = p.X < 0 ? p.X / .72f : p.X / 1.15f, h = Half(y), e = Max(Abs(x) - h, Max(-p.Y, p.Y - len)), w = Abs(p.Z - Bow(x, y)) - th * Max(0, 1 - Abs(x) / h); return (Max(e, 0) + Max(w, 0) + Min(Max(e, w), 0)) * .9f; }, new(-width * .4f, 0, -curve * len - width * .4f), new(width * .62f, len, th * 2), th) { Need = 1e3f, Net = (_, _) => new Solid { V = new(net.V), I = new(net.I), Cell = net.Cell } };
    }
    /// <summary>羽の色。芯、斜めに走る細い枝、先の帯、割れ目。</summary>
    public static Stuff Plume(Vector3 color, Vector3 root, Vector3 tip, float len, float width) => new()
    {
        Height = s => { float x = s.P.X, y = s.P.Y + Abs(x) * -1.1f; return .0010f * Step(width * .035f, 0, Abs(x)) + width * .010f * Sdf.Noise(new(y / (width * .055f), x / width * 2, x < 0 ? 5 : 1)) - .0012f * Split(s, len, width); },
        Paint = s => { float x = s.P.X, k = s.P.Y / len, y = s.P.Y - Abs(x) * 1.1f, br = Sdf.Noise(new(y / (width * .06f), x / width * 2, x < 0 ? 5 : 1)); var c = Mix(root, color, Step(.0f, .4f, k)); c = Mix(c, tip, Step(.70f, .92f, k + .10f * s.Noise(width * .4f))); c *= 1 + .16f * br + .25f * s.Fbm(len * .3f, 2, 3); c = Mix(c, Mix(root, Vector3.One, .25f), Step(width * .05f, width * .02f, Abs(x)) * .55f); c = Mix(c, root * .4f, Split(s, len, width) * .7f); return new(c, .62f - .10f * br, Mix(.6f, 1, k * 1.6f), .3f); }
    };
    static float Split(Spot s, float len, float width) { float y = s.P.Y - Abs(s.P.X) * 1.1f, n = Sdf.Noise(new(y / (width * .5f), s.P.X < 0 ? 3 : 8, 1)); return Step(.05f, .01f, Abs(n)) * Step(width * .12f, width * .3f, Abs(s.P.X)); }

    /// <summary>
    /// 鳥の翼の羽を並べる。Reach を .5 ほどにした Wing（腕と下地）に重ねる。long は初列と次列の風切り、mid と small は上に重なる雨おおい。
    /// 色は（主・根元・先）。count は風切りの枚数。表と裏の両方に出る。
    /// </summary>
    public static void Feathers(this Builder b, Wing w, string name, (Vector3 c, Vector3 r, Vector3 t) big, (Vector3 c, Vector3 r, Vector3 t) small, int count = 17, float width = .10f)
    {
        void Row(string tag, int n, float from, float len, float wide, float z, float lift, (Vector3 c, Vector3 r, Vector3 t) col, float cut)
        {
            float mean = 0; var set = new List<Copy>(); for (int i = 0; i < n; i++)
            {
                // span は、前の縁の指 0 から体の側へ。先の羽ほど長く、体の近くで短い
                float k = i / (n - 1f), span = w.Fingers.Length * Pow(k, .85f) * .985f; Vector3 a = w.On(span, from), e = w.On(span, 1); float l = Vector3.Distance(w.On(span, 0), e) * len; mean += l / n; var dir = Vector3.Normalize(e - a); var up = w.Normal; if (w.Right) up.X = -up.X; set.Add(new Copy { At = a + up * (z + .0016f * (i % 2) + .0022f * k), Q = MonsterForge.Shape.Frame(dir + up * lift, up), Scale = l, Mirror = !w.Right });
            }
            foreach (var c in set) c.Scale /= mean; var p = b.Add(name + tag, Feather(mean, wide, cut), Plume(col.c, col.r, col.t, mean, wide), "*", detail: .8f); p.Copies = set; p.Weight = w.Weight; p.Shade = false; p.Max = 52;
        }
        Row("_long", count, .22f, .84f, width, 0, 0, big, .35f); foreach (float s in new[] { 1f, -1f }) { Row("_mid" + (s > 0 ? "f" : "b"), count - 2, .10f, .48f, width * .95f, s * .010f, s * .02f, small, .15f); Row("_top" + (s > 0 ? "f" : "b"), count - 3, .01f, .30f, width * .8f, s * .018f, s * .03f, small, .1f); }
    }
}
