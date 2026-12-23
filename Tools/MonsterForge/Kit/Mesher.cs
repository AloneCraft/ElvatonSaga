using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>面だけの形。点は共有し、穴が無い。</summary>
public sealed class Solid { public List<Vector3> V = new(); public List<int> I = new(); public bool[] Pin; /// <summary>使った升目（m）。</summary>
    public float Cell; }

/// <summary>距離の式を格子で面にし（角を残す）、変化の少ない所を減らす。</summary>
public static class Mesher
{
    static ParallelOptions Par => new() { MaxDegreeOfParallelism = Tracer.Threads };
    static readonly (int a, int b)[] Edge = Enumerable.Range(0, 3).SelectMany(ax => Enumerable.Range(0, 8).Where(c => (c >> ax & 1) == 0).Select(c => (c, c | 1 << ax))).ToArray();
    static int EdgeId(int corner, int ax) { for (int i = ax * 4; i < ax * 4 + 4; i++) if (Edge[i].a == corner) return i; return -1; }
    // 8 つの角の内外ごとに、12 本の辺が何番目の点に属するか。斜めに向かい合う内側どうしは切り離すので、面が枝分かれしない
    static readonly sbyte[][] Group = Enumerable.Range(0, 256).Select(Table).ToArray();
    static sbyte[] Table(int mask)
    {
        var p = Enumerable.Range(0, 12).ToArray(); int Find(int x) => p[x] == x ? x : p[x] = Find(p[x]); bool In(int c) => (mask >> c & 1) != 0; bool Cross(int e) => In(Edge[e].a) != In(Edge[e].b);
        for (int ax = 0; ax < 3; ax++) for (int s = 0; s < 2; s++)
        {
            int u = (ax + 1) % 3, v = (ax + 2) % 3, o = s << ax; int[] c = { o, o | 1 << u, o | 1 << u | 1 << v, o | 1 << v }; var e = new int[4]; for (int i = 0; i < 4; i++) { int a = c[i], b = c[(i + 1) % 4], d = a ^ b, k = d == 1 ? 0 : d == 2 ? 1 : 2; e[i] = EdgeId(Math.Min(a, b), k); }
            var x = Enumerable.Range(0, 4).Where(i => Cross(e[i])).ToArray(); if (x.Length == 2) p[Find(e[x[0]])] = Find(e[x[1]]); else if (x.Length == 4) for (int i = 0; i < 4; i++) if (In(c[i])) p[Find(e[i])] = Find(e[(i + 3) % 4]);
        }
        var r = new sbyte[12]; var ids = new List<int>(); for (int e = 0; e < 12; e++) { if (!Cross(e)) { r[e] = -1; continue; } int f = Find(e); if (!ids.Contains(f)) ids.Add(f); r[e] = (sbyte)ids.IndexOf(f); } return r;
    }

    static readonly int[] EdgeAt = Enumerable.Range(0, 32).Select(i => (i & 3) == 3 ? -1 : EdgeId(i >> 2, i & 3)).ToArray();
    const int B = 8, Big = 4, MaxBlocks = 60000;

    /// <summary>距離の式を面にする。升目が粗くて面がちぎれたら、細かくして作り直す。升目を変えた時や小さな塊を捨てた時は、notes に書く。</summary>
    public static Solid Surface(Shape s, float cell, string name, List<string> notes)
    {
        if (s.Net != null) { var inner = new List<string>(); var n = s.Net(cell, inner); notes?.AddRange(inner.Select(x => x.Replace("注意: :", $"注意: {name}:"))); n.Cell = Max(n.Cell, cell); Pin(n, s); return n; }
        if (s.Grid is Quaternion g && Abs(g.W) < .99999f) { var o = s.Spin(Quaternion.Conjugate(g)); o.Grid = null; var n = Surface(o, cell, name, notes); for (int i = 0; i < n.V.Count; i++) n.V[i] = Vector3.Transform(n.V[i], g); return n; } // 作った時の向きで張ってから、回して戻す
        float want = cell, used = 0; Solid r = null; var said = new List<string>(); int bad = 0; if (s.Keen) want = cell = Min(cell, Max(.0012f, s.Thin * .2f));
        for (int k = 0; k < 4; k++)
        {
            used = cell; r = Raw(s, ref used); int torn = 1, left = 1; if (r.I.Count > 0) (torn, left) = Split(r); bad = left > 0 || torn > Math.Max(8, r.V.Count / 2000) ? Math.Max(1, torn) : 0; if (bad == 0 || used > cell * 1.01f) break; cell = used * .7f; // 1 マスに表と裏が通ると、面が枝分かれしてちぎれる
        }
        if (bad > 0) throw new Exception($"部品「{name}」: 升目 {used * 1000:0.0} mm では面がちぎれます（厚み {s.Thin * 1000:0.0} mm、枝分かれ {bad} か所）。厚くするか、部品を分けて小さくしてください");
        Stubs(r, s, used); Crumbs(r, used, said); if (used > want * 1.01f) said.Add($"升目を {want * 1000:0.0} → {used * 1000:0.0} mm に粗くした（形が大きすぎる）"); if (used > s.Thin * .5f + 1e-6f) said.Add($"升目 {used * 1000:0.0} mm が厚み {s.Thin * 1000:0.0} mm の半分より粗い");
        r.Cell = used; if (r.I.Count > 750000) Thin(r); if (s.Keen) Hone(r, s, used); Sharpen(r, s, used); if (s.Tips.Count > 0) Split(r); Compact(r, _ => true); Pin(r, s); foreach (var t in s.Tips.Distinct()) if (s.F(t) < used) { float d = r.V.Min(v => Vector3.Distance(v, t)); if (d > .012f) said.Add($"とがった先 {t.X:0.00},{t.Y:0.00},{t.Z:0.00} が {d * 1000:0} mm 欠けた。別の部品にするか、溶け合う幅を 12 mm 以下にする"); }
        notes?.AddRange(said.Select(x => $"注意: {name}: {x}")); return r;
    }
    /// <summary>とがった先の点に、動かさない印を付ける。</summary>
    static void Pin(Solid r, Shape s) { r.Pin = new bool[r.V.Count]; foreach (var t in s.Tips.Distinct()) { int b = -1; float d = .004f; for (int i = 0; i < r.V.Count; i++) { float q = Vector3.Distance(r.V[i], t); if (q < d) { d = q; b = i; } } if (b >= 0) { r.Pin[b] = true; r.V[b] = t; } } }

    // 面の近くのかたまり（8×8×8 マス）だけを計算する。大きくて薄い板でも、升目を細かくできる
    static Solid Raw(Shape s, ref float cell)
    {
        Vector3 lo; int bx, by, bz; float[] mid; List<int> live;
        while (true)
        {
            float c = cell; lo = s.Lo - new Vector3(c * 2.3f); var size = s.Hi - lo + new Vector3(c * 2.3f); int N(float x) => (int)(x / (c * B)) + 3; (bx, by, bz) = (N(size.X), N(size.Y), N(size.Z)); if ((long)bx * by * bz > 30_000_000) { cell *= 1.2f; continue; }
            var m = mid = new float[bx * by * bz]; var o = lo; int X = bx, Y = by, Z = bz; float half = Sqrt(3) * B * .5f * c * 1.7f; // 真ん中の 1 点が面からこれより遠ければ、かたまりは丸ごと内か外
            Parallel.For(0, (bz + Big - 1) / Big, Par, k => { for (int j = 0; j < Y; j += Big) for (int i = 0; i < X; i += Big) { float d = s.F(o + new Vector3(i + Big * .5f, j + Big * .5f, k * Big + Big * .5f) * (c * B)); bool far = Abs(d) > half * Big; for (int z = k * Big; z < Math.Min(Z, k * Big + Big); z++) for (int y = j; y < Math.Min(Y, j + Big); y++) for (int x = i; x < Math.Min(X, i + Big); x++) m[(z * Y + y) * X + x] = far ? d : s.F(o + new Vector3(x + .5f, y + .5f, z + .5f) * (c * B)); } });
            live = new(); for (int i = 0; i < m.Length; i++) if (Abs(m[i]) <= half) live.Add(i); if (live.Count <= MaxBlocks) break; cell *= Sqrt(live.Count / (float)MaxBlocks) * 1.03f;
        }
        float h = cell; int nx = bx, ny = by, nz = bz; var center = mid; var act = live; var slot = new int[mid.Length]; Array.Fill(slot, -1); for (int i = 0; i < act.Count; i++) slot[act[i]] = i; var data = new float[act.Count * 512]; Vector3 At(int x, int y, int z) => lo + new Vector3(x, y, z) * h;
        Parallel.For(0, act.Count, Par, i => { int b = act[i], x0 = b % nx * B, y0 = b / nx % ny * B, z0 = b / (nx * ny) * B; for (int k = 0; k < 512; k++) data[i * 512 + k] = s.F(At(x0 + (k & 7), y0 + (k >> 3 & 7), z0 + (k >> 6))); });
        float D(int x, int y, int z) { if (x >= nx * B || y >= ny * B || z >= nz * B) return 1; int b = ((z >> 3) * ny + (y >> 3)) * nx + (x >> 3), k = slot[b]; return k < 0 ? center[b] : data[k * 512 + ((z & 7) << 6 | (y & 7) << 3 | x & 7)]; }
        // となりのかたまりへまたがるマスもあるので、1 つ手前のかたまりも見る
        var cs = new int[mid.Length]; Array.Fill(cs, -1); var it = new List<int>(); foreach (int b in act) { int x = b % nx, y = b / nx % ny, z = b / (nx * ny); for (int e = 0; e < 8; e++) { int X = x - (e & 1), Y = y - (e >> 1 & 1), Z = z - (e >> 2); if (X < 0 || Y < 0 || Z < 0) continue; int q = (Z * ny + Y) * nx + X; if (cs[q] < 0) { cs[q] = it.Count; it.Add(q); } } }
        var first = new int[it.Count * 512]; var mask = new byte[it.Count * 512]; var verts = new List<Vector3>[it.Count];
        Parallel.For(0, it.Count, Par, i =>
        {
            int b = it[i], x0 = b % nx * B, y0 = b / nx % ny * B, z0 = b / (nx * ny) * B; Span<float> L = stackalloc float[729]; bool neg = false, pos = false; for (int z = 0; z < 9; z++) for (int y = 0; y < 9; y++) for (int x = 0; x < 9; x++) { float d = D(x0 + x, y0 + y, z0 + z); L[(z * 9 + y) * 9 + x] = d; if (d < 0) neg = true; else pos = true; }
            if (!neg || !pos) { if (neg) for (int k = 0; k < 512; k++) mask[i * 512 + k] = 255; return; } var vs = verts[i] = new(); Span<Vector3> P = stackalloc Vector3[12]; Span<Vector3> N = stackalloc Vector3[12]; Span<float> A = stackalloc float[6];
            for (int k = 0; k < 512; k++)
            {
                int x = k & 7, y = k >> 3 & 7, z = k >> 6, m = 0; for (int c = 0; c < 8; c++) if (L[((z + (c >> 2)) * 9 + y + (c >> 1 & 1)) * 9 + x + (c & 1)] < 0) m |= 1 << c; mask[i * 512 + k] = (byte)m; if (m == 0 || m == 255) continue; var g = Group[m]; first[i * 512 + k] = vs.Count; int groups = 0; var o = At(x0 + x, y0 + y, z0 + z);
                for (int e = 0; e < 12; e++)
                {
                    if (g[e] < 0) continue; groups = Math.Max(groups, g[e] + 1); var (a, q) = Edge[e]; float da = L[((z + (a >> 2)) * 9 + y + (a >> 1 & 1)) * 9 + x + (a & 1)], db = L[((z + (q >> 2)) * 9 + y + (q >> 1 & 1)) * 9 + x + (q & 1)]; var pa = o + new Vector3(a & 1, a >> 1 & 1, a >> 2) * h; var pb = o + new Vector3(q & 1, q >> 1 & 1, q >> 2) * h; float ta = 0, tb = 1, t = .5f;
                    for (int n = 0; n < 3; n++) { t = ta + (tb - ta) * Math.Clamp(da / (da - db), .05f, .95f); float dm = s.F(Vector3.Lerp(pa, pb, t)); if (Abs(dm) < h * .002f) break; if (dm < 0 == da < 0) { ta = t; da = dm; } else { tb = t; db = dm; } }
                    P[e] = Vector3.Lerp(pa, pb, t); N[e] = Sdf.Grad(s.F, P[e], h * .04f);
                }
                for (int u = 0; u < groups; u++)
                {
                    // 面の向きが急に変わるマスでは、各面の延長が交わる所へ点を置く（角が残る）
                    var c = Vector3.Zero; int n = 0; for (int e = 0; e < 12; e++) if (g[e] == u) { c += P[e]; n++; } c /= n; A.Clear(); var r = Vector3.Zero;
                    for (int e = 0; e < 12; e++) if (g[e] == u) { var q = N[e]; float w = Vector3.Dot(q, P[e] - c); A[0] += q.X * q.X; A[1] += q.X * q.Y; A[2] += q.X * q.Z; A[3] += q.Y * q.Y; A[4] += q.Y * q.Z; A[5] += q.Z * q.Z; r += q * w; }
                    float reg = .03f * n; A[0] += reg; A[3] += reg; A[5] += reg; vs.Add(groups > 1 ? c : Vector3.Clamp(c + Solve(A, r), o - new Vector3(.1f * h), o + new Vector3(1.1f * h)));
                }
            }
        });
        var res = new Solid(); var off = new int[it.Count]; for (int i = 0; i < off.Length; i++) { off[i] = res.V.Count; if (verts[i] != null) res.V.AddRange(verts[i]); } var tris = new List<int>[it.Count];
        Parallel.For(0, it.Count, Par, i =>
        {
            if (verts[i] == null) return; var l = tris[i] = new(); int b = it[i], x0 = b % nx * B, y0 = b / nx % ny * B, z0 = b / (nx * ny) * B; Span<int> v = stackalloc int[4];
            for (int k = 0; k < 512; k++)
            {
                int m = mask[i * 512 + k]; if (m == 0 || m == 255) continue; int x = x0 + (k & 7), y = y0 + (k >> 3 & 7), z = z0 + (k >> 6); bool a = (m & 1) != 0;
                for (int ax = 0; ax < 3; ax++) // 辺のまわりの 4 マスの点をつなぐ
                {
                    if (a == ((m >> (1 << ax) & 1) != 0)) continue; int u = (ax + 1) % 3, w = (ax + 2) % 3;
                    for (int e = 0; e < 4; e++) { int du = e is 0 or 3 ? 1 : 0, dw = e < 2 ? 1 : 0, corner = du << u | dw << w, X = x - (corner & 1), Y = y - (corner >> 1 & 1), Z = z - (corner >> 2), c = cs[((Z >> 3) * ny + (Y >> 3)) * nx + (X >> 3)], j = c * 512 + ((Z & 7) << 6 | (Y & 7) << 3 | X & 7); v[e] = off[c] + first[j] + Group[mask[j]][EdgeAt[corner << 2 | ax]]; }
                    int i0 = v[0], i1 = v[1], i2 = v[2], i3 = v[3]; if (!a) (i1, i3) = (i3, i1); void T(int p, int q, int r) { if (p != q && q != r && p != r) { l.Add(p); l.Add(q); l.Add(r); } }
                    if (Vector3.DistanceSquared(res.V[i0], res.V[i2]) > Vector3.DistanceSquared(res.V[i1], res.V[i3])) { T(i0, i1, i3); T(i1, i2, i3); } else { T(i0, i1, i2); T(i0, i2, i3); }
                }
            }
        });
        foreach (var l in tris) if (l != null) res.I.AddRange(l); return res;
    }

    /// <summary>1 点だけ・1 辺だけで触れている面どうしを切り離す。戻り値は、見つけた枝分かれの数と、切り離せずに残った数。</summary>
    static (int found, int left) Split(Solid s)
    {
        int left = 0, found = 0;
        for (int pass = 0; pass < 2; pass++)
        {
            int nv = s.V.Count, nt = s.I.Count / 3; var st = new int[nv + 1]; foreach (int i in s.I) st[i + 1]++; for (int i = 0; i < nv; i++) st[i + 1] += st[i]; var fill = (int[])st.Clone(); var f = new int[s.I.Count]; for (int k = 0; k < f.Length; k++) f[fill[s.I[k]]++] = k; var todo = new System.Collections.Concurrent.ConcurrentBag<(int v, int[] group, int n)>(); left = 0; int multi = 0;
            Parallel.For(0, nv, Par, v =>
            {
                int a = st[v], n = st[v + 1] - a; if (n == 0) return; Span<int> x = stackalloc int[n]; Span<int> y = stackalloc int[n]; Span<int> g = stackalloc int[n]; for (int i = 0; i < n; i++) { int k = f[a + i], t = k / 3 * 3; x[i] = s.I[t + (k + 1) % 3]; y[i] = s.I[t + (k + 2) % 3]; g[i] = i; } int more = 0;
                for (int i = 0; i < n; i++) foreach (int o in stackalloc[] { x[i], y[i] }) { int cnt = 0, mate = -1; for (int j = 0; j < n; j++) if (x[j] == o || y[j] == o) { cnt++; if (j != i) mate = j; } if (cnt > 2) { more++; continue; } if (mate < 0) continue; int p = g[i], q = g[mate]; if (p != q) for (int j = 0; j < n; j++) if (g[j] == q) g[j] = p; }
                if (more > 0) Interlocked.Add(ref multi, 1); int c = 0; var id = new Dictionary<int, int>(); for (int i = 0; i < n; i++) if (!id.ContainsKey(g[i])) id[g[i]] = c++; if (c > 1) { var r = new int[n]; for (int i = 0; i < n; i++) r[i] = id[g[i]]; todo.Add((v, r, c)); }
            });
            left = (multi + 1) / 2; if (pass == 0) found = left; if (todo.IsEmpty) return (found, left);
            foreach (var (v, g, n) in todo.OrderBy(q => q.v))
            {
                var at = new Vector3[n]; var c = new int[n]; for (int i = 0; i < g.Length; i++) { int t = f[st[v] + i] / 3 * 3; at[g[i]] += (s.V[s.I[t]] + s.V[s.I[t + 1]] + s.V[s.I[t + 2]]) / 3; c[g[i]]++; } var p = s.V[v]; var idx = new int[n]; for (int k = 0; k < n; k++) { var q = Vector3.Lerp(p, at[k] / c[k], .15f); if (k == 0) { idx[0] = v; s.V[v] = q; } else { idx[k] = s.V.Count; s.V.Add(q); } } for (int i = 0; i < g.Length; i++) s.I[f[st[v] + i]] = idx[g[i]];
            }
        }
        return (found, left);
    }

    /// <summary>細かすぎる面を、区画ごとに並列で先に減らす。区画の境の点は動かさない。</summary>
    static void Thin(Solid s)
    {
        float g = s.Cell * 80; var part = new Dictionary<(int, int, int), List<int>>(); for (int t = 0; t < s.I.Count; t += 3) { var c = (s.V[s.I[t]] + s.V[s.I[t + 1]] + s.V[s.I[t + 2]]) / (3 * g); var k = ((int)Floor(c.X), (int)Floor(c.Y), (int)Floor(c.Z)); if (!part.TryGetValue(k, out var l)) part[k] = l = new(); l.Add(t); }
        var own = new int[s.V.Count]; var shared = new bool[s.V.Count]; int id = 0; foreach (var l in part.Values) { id++; foreach (int t in l) for (int e = 0; e < 3; e++) { int v = s.I[t + e]; if (own[v] == 0) own[v] = id; else if (own[v] != id) shared[v] = true; } }
        var done = new Solid[part.Count]; var ps = part.Values.ToArray(); Parallel.For(0, ps.Length, Par, i => { var m = new Dictionary<int, int>(); var q = new Solid(); var pin = new List<bool>(); foreach (int t in ps[i]) for (int e = 0; e < 3; e++) { int v = s.I[t + e]; if (!m.TryGetValue(v, out int k)) { m[v] = k = q.V.Count; q.V.Add(s.V[v]); pin.Add(shared[v]); } q.I.Add(k); } q.Pin = pin.ToArray(); Reduce(new() { new Job { S = q } }, q.I.Count / 24); done[i] = q; });
        var at = new Dictionary<Vector3, int>(); s.V = new(); s.I = new(); foreach (var q in done) { var m = new int[q.V.Count]; for (int i = 0; i < m.Length; i++) { if (q.Pin[i] && at.TryGetValue(q.V[i], out int k)) { m[i] = k; continue; } m[i] = s.V.Count; s.V.Add(q.V[i]); if (q.Pin[i]) at[q.V[i]] = m[i]; } s.I.AddRange(q.I.Select(i => m[i])); }
    }
    // 細い先からちぎれた切れ端を捨てる。残すと、本体の先が伸びない
    static void Stubs(Solid r, Shape s, float cell)
    {
        if (s.Tips.Count == 0) return; var g = Groups(r); var n = new Dictionary<int, int>(); foreach (int k in g) n[k] = n.GetValueOrDefault(k) + 1; var drop = new HashSet<int>();
        foreach (var t in s.Tips.Distinct()) { var near = new Dictionary<int, int>(); for (int i = 0; i < g.Length; i++) if (Vector3.Distance(r.V[i], t) < cell * 14) near[g[i]] = near.GetValueOrDefault(g[i]) + 1; if (near.Count < 2) continue; int main = near.Keys.MaxBy(k => n[k]); foreach (var (k, c) in near) if (k != main && c == n[k]) drop.Add(k); }
        if (drop.Count > 0) Compact(r, t => !drop.Contains(g[r.I[t]]));
    }
    // とがった先は、升目より細くなった所でちぎれてしまう。切れた端の点をまとめて、本当の先まで伸ばす
    static void Sharpen(Solid r, Shape s, float cell)
    {
        foreach (var t in s.Tips.Distinct())
        {
            if (s.F(t) > cell) continue; float d0 = cell * 14; int b = -1; for (int i = 0; i < r.V.Count; i++) { float q = Vector3.Distance(r.V[i], t); if (q < d0) { d0 = q; b = i; } } if (b < 0) continue;
            var on = new HashSet<int> { b }; bool grew = true; var near = new List<int>(); for (int i = 0; i < r.I.Count; i += 3) if (Vector3.Distance(r.V[r.I[i]], t) < d0 + cell * 6) near.Add(i);
            while (grew) { grew = false; foreach (int i in near) for (int k = 0; k < 3; k++) { int p = r.I[i + k], q = r.I[i + (k + 1) % 3]; if (on.Contains(p) != on.Contains(q)) { int x = on.Contains(p) ? q : p; if (Vector3.Distance(r.V[x], t) < d0 + cell * 3.2f && Vector3.Distance(r.V[x], r.V[b]) < cell * 5) grew |= on.Add(x); } } }
            r.V[b] = t; var I = new List<int>(r.I.Count); for (int i = 0; i < r.I.Count; i += 3) { int M(int v) => on.Contains(v) ? b : v; int p = M(r.I[i]), q = M(r.I[i + 1]), w = M(r.I[i + 2]); if (p != q && q != w && w != p) { I.Add(p); I.Add(q); I.Add(w); } } r.I = I;
        }
    }
    // 削った刃は、升目より薄い縁が欠ける。縁の点を、厚みの真ん中を通って本当の縁まで伸ばす
    static void Hone(Solid r, Shape s, float cell)
    {
        var sum = new Vector3[r.V.Count]; var back = new bool[r.V.Count]; var fn = new Vector3[r.I.Count / 3]; for (int t = 0; t < fn.Length; t++) { fn[t] = Nz(Vector3.Cross(r.V[r.I[t * 3 + 1]] - r.V[r.I[t * 3]], r.V[r.I[t * 3 + 2]] - r.V[r.I[t * 3]])); for (int e = 0; e < 3; e++) sum[r.I[t * 3 + e]] += fn[t]; }
        var one = new Dictionary<int, Vector3>(); for (int k = 0; k < r.I.Count; k++) { int v = r.I[k]; if (!one.TryGetValue(v, out var n)) one[v] = fn[k / 3]; else if (Vector3.Dot(n, fn[k / 3]) < -.2f) back[v] = true; }
        Parallel.For(0, r.V.Count, Par, v =>
        {
            if (!back[v] || !one.TryGetValue(v, out var n)) return; var u = Nz(sum[v]); n = Nz(n - u * Vector3.Dot(n, u)); if (u == default || n == default) return; var p = r.V[v]; float half = Max(cell, s.Thin * .5f), step = cell * .25f; bool any = false;
            for (int i = 0; i < 80; i++) { var q = p + u * step; float a = -half, b = half; for (int k = 0; k < 14; k++) { float x = a + (b - a) / 3, y = b - (b - a) / 3; if (s.F(q + n * x) < s.F(q + n * y)) b = y; else a = x; } q += n * ((a + b) / 2); if (s.F(q) >= 0) break; p = q; any = true; } if (any) r.V[v] = p;
        });
    }
    static Vector3 Nz(Vector3 v) => v.LengthSquared() > 1e-16f ? Vector3.Normalize(v) : default;
    static Vector3 Solve(Span<float> A, Vector3 r)
    {
        float a = A[0], b = A[1], c = A[2], d = A[3], e = A[4], f = A[5], x = d * f - e * e, y = c * e - b * f, z = b * e - c * d, det = a * x + b * y + c * z; if (Abs(det) < 1e-20f) return Vector3.Zero;
        return new Vector3(x * r.X + y * r.Y + z * r.Z, y * r.X + (a * f - c * c) * r.Y + (b * c - a * e) * r.Z, z * r.X + (b * c - a * e) * r.Y + (a * d - b * b) * r.Z) / det;
    }
    /// <summary>つながった塊ごとの、点の番号の代表。</summary>
    static int[] Groups(Solid s) { var p = new int[s.V.Count]; for (int i = 0; i < p.Length; i++) p[i] = i; int Find(int x) { while (p[x] != x) x = p[x] = p[p[x]]; return x; } for (int i = 0; i < s.I.Count; i += 3) { p[Find(s.I[i])] = Find(s.I[i + 1]); p[Find(s.I[i + 1])] = Find(s.I[i + 2]); } for (int i = 0; i < p.Length; i++) p[i] = Find(i); return p; }
    public static int Lumps(Solid s) { var g = Groups(s); return s.I.Select(i => g[i]).Distinct().Count(); }
    /// <summary>升目の数個分しかない、浮いたごみを取る。目に見える大きさの塊を捨てた時は知らせる。</summary>
    static void Crumbs(Solid s, float cell, List<string> said)
    {
        var g = Groups(s); var box = new Dictionary<int, (Vector3 lo, Vector3 hi)>(); foreach (int i in s.I) { var v = s.V[i]; box[g[i]] = box.TryGetValue(g[i], out var b) ? (Vector3.Min(b.lo, v), Vector3.Max(b.hi, v)) : (v, v); }
        var drop = box.Where(k => { var e = k.Value.hi - k.Value.lo; return Max(e.X, Max(e.Y, e.Z)) < cell * 2.5f; }).ToDictionary(k => k.Key, k => k.Value); var seen = drop.Values.Where(b => { var e = b.hi - b.lo; return Max(e.X, Max(e.Y, e.Z)) > .008f; }).Select(b => (b.lo + b.hi) / 2).ToList(); if (seen.Count > 0) said.Add($"小さな塊を {seen.Count} 個捨てた（場所 {string.Join(" ", seen.Take(3).Select(c => $"{c.X:0.00},{c.Y:0.00},{c.Z:0.00}"))}）。残すなら cell を {cell * 400:0.0} mm に。要らない切れ端なら、そのままでよい");
        if (drop.Count > 0) Compact(s, t => !drop.ContainsKey(g[s.I[t]]));
    }
    // 別の面の点がぴったり重なると、面が枝分かれして見える。わずかにずらす
    static void Apart(Solid s) { var at = new HashSet<Vector3>(); List<int> twin = null; for (int i = 0; i < s.V.Count; i++) if (!at.Add(s.V[i])) (twin ??= new()).Add(i); if (twin == null) return; foreach (int v in twin) { int t = s.I.IndexOf(v) / 3 * 3; if (t >= 0) s.V[v] = Vector3.Lerp(s.V[v], (s.V[s.I[t]] + s.V[s.I[t + 1]] + s.V[s.I[t + 2]]) / 3, .02f); } }
    static void Compact(Solid s, Func<int, bool> keep)
    {
        var id = new int[s.V.Count]; Array.Fill(id, -1); var v = new List<Vector3>(); var l = new List<int>(); var pin = s.Pin == null ? null : new List<bool>();
        for (int t = 0; t < s.I.Count; t += 3) if (keep(t)) for (int e = 0; e < 3; e++) { int i = s.I[t + e]; if (id[i] < 0) { id[i] = v.Count; v.Add(s.V[i]); pin?.Add(s.Pin[i]); } l.Add(id[i]); }
        s.V = v; s.I = l; s.Pin = pin?.ToArray();
    }

    /// <summary>減らす相手。Weight は大事さ（大きいほど形を守る）、Loose は点を動かしにくくする強さ（関節のまわりを大きくする）、Copies は同じ物を置く数、Min はこれより減らさない面の数。</summary>
    public sealed class Job { public Solid S; public Func<Vector3, float> Weight, Loose; public int Copies = 1, Min = 4; }

    /// <summary>全部の部品を一緒に、形のずれが小さい所から減らして、合計を target 枚にする。</summary>
    public static float Reduce(List<Job> jobs, int target)
    {
        var V = new List<Vector3>(); var F = new List<int>(); var part = new List<int>(); for (int k = 0; k < jobs.Count; k++) { int o = V.Count; V.AddRange(jobs[k].S.V); part.AddRange(Enumerable.Repeat(k, jobs[k].S.V.Count)); F.AddRange(jobs[k].S.I.Select(i => i + o)); }
        int nv = V.Count, nf = F.Count / 3; var v = V.ToArray(); var f = F.ToArray(); var q = new double[nv * 10]; var area = new double[nv]; var w = new float[nv]; var pin = new bool[nv]; var dead = new bool[nf]; var ver = new int[nv]; var vf = new List<int>[nv]; for (int i = 0; i < nv; i++) vf[i] = new(7);
        { int o = 0; foreach (var j in jobs) { var jj = j; int oo = o; void Set(int i) { w[oo + i] = jj.Weight?.Invoke(v[oo + i]) ?? 1; pin[oo + i] = jj.S.Pin != null && jj.S.Pin[i]; } if (jj.Weight == null) for (int i = 0; i < jj.S.V.Count; i++) Set(i); else Parallel.For(0, j.S.V.Count, Par, Set); o += j.S.V.Count; } }
        void Plane(int i, double a, double b, double c, double d, double k) { int o = i * 10; q[o] += k * a * a; q[o + 1] += k * a * b; q[o + 2] += k * a * c; q[o + 3] += k * a * d; q[o + 4] += k * b * b; q[o + 5] += k * b * c; q[o + 6] += k * b * d; q[o + 7] += k * c * c; q[o + 8] += k * c * d; q[o + 9] += k * d * d; }
        long tris = 0; var left = jobs.Select(j => j.S.I.Count / 3).ToArray();
        for (int t = 0; t < nf; t++)
        {
            int a = f[t * 3], b = f[t * 3 + 1], c = f[t * 3 + 2]; var n = Vector3.Cross(v[b] - v[a], v[c] - v[a]); double ar = n.Length() * .5; tris += jobs[part[a]].Copies; if (ar < 1e-14) ar = 1e-14; else n = Vector3.Normalize(n); double d = -Vector3.Dot(n, v[a]);
            foreach (int i in new[] { a, b, c }) { vf[i].Add(t); area[i] += ar; Plane(i, n.X, n.Y, n.Z, d, ar); }
        }
        for (int i = 0; i < nv; i++) { float l = jobs[part[i]].Loose?.Invoke(v[i]) ?? .0015f; double k = area[i] * l; var p = v[i]; Plane(i, 1, 0, 0, -p.X, k); Plane(i, 0, 1, 0, -p.Y, k); Plane(i, 0, 0, 1, -p.Z, k); }
        var heap = new PriorityQueue<(int a, int b, int va, int vb, Vector3 p), float>();
        (Vector3, float) Best(int a, int b)
        {
            Span<double> m = stackalloc double[10]; for (int i = 0; i < 10; i++) m[i] = q[a * 10 + i] + q[b * 10 + i]; double ar = area[a] + area[b];
            double x0 = m[4] * m[7] - m[5] * m[5], x1 = m[2] * m[5] - m[1] * m[7], x2 = m[1] * m[5] - m[2] * m[4], det = m[0] * x0 + m[1] * x1 + m[2] * x2; Vector3 r;
            if (pin[a]) r = v[a]; else if (pin[b]) r = v[b]; else if (Math.Abs(det) < 1e-30) r = (v[a] + v[b]) / 2;
            else { double bx = -m[3], by = -m[6], bz = -m[8], y1 = m[0] * m[7] - m[2] * m[2], y2 = m[1] * m[2] - m[0] * m[5], z2 = m[0] * m[4] - m[1] * m[1]; r = new((float)((x0 * bx + x1 * by + x2 * bz) / det), (float)((x1 * bx + y1 * by + y2 * bz) / det), (float)((x2 * bx + y2 * by + z2 * bz) / det)); }
            double X = r.X, Y = r.Y, Z = r.Z, e = m[0] * X * X + 2 * m[1] * X * Y + 2 * m[2] * X * Z + 2 * m[3] * X + m[4] * Y * Y + 2 * m[5] * Y * Z + 2 * m[6] * Y + m[7] * Z * Z + 2 * m[8] * Z + m[9]; float k = Max(w[a], w[b]);
            return (r, (float)(Math.Max(0, e) / ar) * k * k);
        }
        void Push(int a, int b) { if (pin[a] && pin[b]) return; var (p, c) = Best(a, b); heap.Enqueue((a, b, ver[a], ver[b], p), c); }
        for (int t = 0; t < nf; t++) for (int e = 0; e < 3; e++) { int a = f[t * 3 + e], b = f[t * 3 + (e + 1) % 3]; if (a < b) Push(a, b); }
        var na = new HashSet<int>(); var nb = new HashSet<int>(); float last = 0;
        void Around(int a, HashSet<int> s) { s.Clear(); foreach (int t in vf[a]) for (int e = 0; e < 3; e++) { int i = f[t * 3 + e]; if (i != a) s.Add(i); } }
        bool Bad(int a, int b, Vector3 p)
        {
            foreach (int t in vf[a])
            {
                int i0 = f[t * 3], i1 = f[t * 3 + 1], i2 = f[t * 3 + 2]; if (i0 == b || i1 == b || i2 == b) continue; Vector3 A = v[i0], B = v[i1], C = v[i2]; var n0 = Vector3.Cross(B - A, C - A); if (i0 == a) A = p; else if (i1 == a) B = p; else C = p; var n1 = Vector3.Cross(B - A, C - A); float l0 = n0.Length(), l1 = n1.Length();
                float m = Max((B - A).LengthSquared(), Max((C - B).LengthSquared(), (A - C).LengthSquared())); if (l1 < m * .035f && l1 < l0 / Max(1e-20f, Max((v[i1] - v[i0]).LengthSquared(), Max((v[i2] - v[i1]).LengthSquared(), (v[i0] - v[i2]).LengthSquared()))) * m) return true; if (l0 > 1e-14f && Vector3.Dot(n0, n1) < .25f * l0 * l1) return true;
            }
            return false;
        }
        // 動かさない点どうしを新しい辺で結ばない。区画ごとに減らす時、となりの区画と同じ辺ができて枝分かれする
        bool Tie(int a, int b) { if (!pin[a] && !pin[b]) return false; var (x, y) = pin[a] ? (na, nb) : (nb, na); foreach (int i in y) if (pin[i] && i != a && i != b && !x.Contains(i)) return true; return false; }
        while (tris > target && heap.TryDequeue(out var h, out float cost))
        {
            var (a, b, xa, xb, p) = h; if (ver[a] != xa || ver[b] != xb || vf[a].Count == 0 || vf[b].Count == 0 || left[part[a]] <= jobs[part[a]].Min) continue; Around(a, na); Around(b, nb); int common = 0; foreach (int i in na) if (nb.Contains(i)) common += vf[i].Count > 3 ? 1 : 9; if (common != 2 || na.Count + nb.Count - 4 < 3 || na.Count + nb.Count > 26 || Bad(a, b, p) || Bad(b, a, p) || Tie(a, b)) continue;
            last = Max(last, cost); v[a] = p; pin[a] |= pin[b]; w[a] = Max(w[a], w[b]); area[a] += area[b]; for (int i = 0; i < 10; i++) q[a * 10 + i] += q[b * 10 + i];
            foreach (int t in vf[b]) { bool gone = false; for (int e = 0; e < 3; e++) if (f[t * 3 + e] == a) gone = true; if (gone) { dead[t] = true; tris -= jobs[part[a]].Copies; left[part[a]]--; for (int e = 0; e < 3; e++) { int i = f[t * 3 + e]; if (i != b) vf[i].Remove(t); } } else { for (int e = 0; e < 3; e++) if (f[t * 3 + e] == b) f[t * 3 + e] = a; vf[a].Add(t); } }
            vf[b].Clear(); ver[a]++; Around(a, na); foreach (int i in na) { Push(Math.Min(a, i), Math.Max(a, i)); }
        }
        { int o = 0, t0 = 0; foreach (var j in jobs) { int n = j.S.V.Count, m = j.S.I.Count / 3, o1 = o, t1 = t0; j.S.V = v.AsSpan(o, n).ToArray().ToList(); j.S.Pin = pin.AsSpan(o, n).ToArray(); for (int i = 0; i < m * 3; i++) j.S.I[i] = dead[t0 + i / 3] ? 0 : f[t0 * 3 + i] - o; Compact(j.S, t => !dead[t1 + t / 3]); Apart(j.S); o += n; t0 += m; } }
        return Sqrt(last);
    }
}
