using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>画像の上で 1 続きになる面のまとまり。</summary>
public sealed class Chart
{
    public List<int> F = new();          // 元の面の番号
    public List<int> C = new();          // 面の角（3 つずつ）→ まとまりの中の点
    public List<int> G = new();          // まとまりの中の点 → 元の点
    public Vector2[] Uv; public float Area, Dense = 1; public int Label; public int Ver;
    public Vector2 At; public int Turn;  // 詰めた後の置き場所
}

/// <summary>面を切り分けて平らに開き、1 枚の画像へ詰める。</summary>
public static class Unwrap
{
    static (int, int) Key(int a, int b) => a < b ? (a, b) : (b, a);

    /// <summary>面をまとまりに分けて開く。label が違う面と、角（hard 度より急な折れ目）はまたがない。maxSide はまとまりの差し渡しの上限で、大きすぎて詰められなくなるのを防ぐ。</summary>
    public static List<Chart> Cut(List<Vector3> V, List<int> I, Func<int, int> label, float hard = 50, float maxSide = 1e9f)
    {
        int nf = I.Count / 3; var N = new Vector3[nf]; var ar = new float[nf]; var lab = new int[nf];
        for (int t = 0; t < nf; t++) { var n = Vector3.Cross(V[I[t * 3 + 1]] - V[I[t * 3]], V[I[t * 3 + 2]] - V[I[t * 3]]); float l = n.Length(); ar[t] = Max(l * .5f, 1e-12f); N[t] = l > 1e-14f ? n / l : Vector3.UnitY; lab[t] = label(t); }
        var edges = new Dictionary<(int, int), List<int>>(); for (int t = 0; t < nf; t++) for (int e = 0; e < 3; e++) { var k = Key(I[t * 3 + e], I[t * 3 + (e + 1) % 3]); if (!edges.TryGetValue(k, out var l)) edges[k] = l = new(2); l.Add(t); }
        float ch = Cos(hard * PI / 180); var sharp = new HashSet<(int, int)>(); foreach (var (k, l) in edges) if (l.Count != 2 || lab[l[0]] != lab[l[1]] || Vector3.Dot(N[l[0]], N[l[1]]) < ch) sharp.Add(k);

        // 1. 向きの近い面を、丸い形になるようにまとめる
        var own = new int[nf]; var set = new List<int>[nf]; var sum = new Vector3[nf]; var A = new float[nf]; var per = new float[nf]; var ver = new int[nf]; var bl = new Vector3[nf]; var bh = new Vector3[nf]; for (int t = 0; t < nf; t++) { own[t] = t; bl[t] = Vector3.Min(V[I[t * 3]], Vector3.Min(V[I[t * 3 + 1]], V[I[t * 3 + 2]])); bh[t] = Vector3.Max(V[I[t * 3]], Vector3.Max(V[I[t * 3 + 1]], V[I[t * 3 + 2]])); set[t] = new() { t }; sum[t] = N[t] * ar[t]; A[t] = ar[t]; for (int e = 0; e < 3; e++) per[t] += Vector3.Distance(V[I[t * 3 + e]], V[I[t * 3 + (e + 1) % 3]]); }
        var heap = new PriorityQueue<(int a, int b, int va, int vb), float>();
        // 2 つのまとまりの境の長さ。境が 1 本の線でないか、角を含むなら負
        float Border(int a, int b) { if (set[a].Count > set[b].Count) (a, b) = (b, a); float len = 0; int ne = 0; var vs = new HashSet<int>(); foreach (int t in set[a]) for (int e = 0; e < 3; e++) { int p = I[t * 3 + e], q = I[t * 3 + (e + 1) % 3]; var k = Key(p, q); var l = edges[k]; if (l.Count != 2) continue; int o = l[0] == t ? l[1] : l[0]; if (own[o] != b) continue; if (sharp.Contains(k)) return -1; ne++; vs.Add(p); vs.Add(q); len += Vector3.Distance(V[p], V[q]); } return vs.Count - ne == 1 ? len : -1; }
        void Try(int a, int b) { if ((Vector3.Max(bh[a], bh[b]) - Vector3.Min(bl[a], bl[b])).Length() > maxSide) return; float s = Border(a, b); if (s < 0) return; float all = A[a] + A[b], p = per[a] + per[b] - 2 * s, bend = 1 - (sum[a] + sum[b]).Length() / all; heap.Enqueue((a, b, ver[a], ver[b]), bend * 4 + .02f * p * p / (4 * PI * all)); }
        foreach (var (k, l) in edges) if (l.Count == 2 && !sharp.Contains(k)) Try(l[0], l[1]);
        float cone = Cos(52 * PI / 180);
        while (heap.TryDequeue(out var h, out _))
        {
            var (a, b, xa, xb) = h; if (own[a] != a || own[b] != b || ver[a] != xa || ver[b] != xb) continue; var ax = Vector3.Normalize(sum[a] + sum[b]); bool ok = true; foreach (int t in set[a]) if (Vector3.Dot(N[t], ax) < cone) { ok = false; break; } if (ok) foreach (int t in set[b]) if (Vector3.Dot(N[t], ax) < cone) { ok = false; break; } if (!ok) continue;
            float s = Border(a, b); if (set[a].Count < set[b].Count) (a, b) = (b, a); foreach (int t in set[b]) own[t] = a; set[a].AddRange(set[b]); set[b] = null; sum[a] += sum[b]; A[a] += A[b]; per[a] += per[b] - 2 * s; bl[a] = Vector3.Min(bl[a], bl[b]); bh[a] = Vector3.Max(bh[a], bh[b]); ver[a]++;
            var near = new HashSet<int>(); foreach (int t in set[a]) for (int e = 0; e < 3; e++) { var l = edges[Key(I[t * 3 + e], I[t * 3 + (e + 1) % 3])]; if (l.Count == 2) foreach (int o in l) if (own[o] != a) near.Add(own[o]); } foreach (int o in near) Try(a, o);
        }

        // 2. それぞれを平らに開く
        var charts = new Dictionary<int, Chart>(); var list = Enumerable.Range(0, nf).Where(t => own[t] == t).ToList(); var done = new List<Chart>[list.Count];
        List<Chart> Open(List<int> fs, int depth)
        {
            var c = new Chart { F = fs, Area = fs.Sum(t => ar[t]), Label = lab[fs[0]] }; var ax = Vector3.Normalize(fs.Aggregate(Vector3.Zero, (q, t) => q + N[t] * ar[t])); var x = Vector3.Normalize(Vector3.Cross(Abs(ax.Y) < .9f ? Vector3.UnitY : Vector3.UnitX, ax)); var y = Vector3.Cross(ax, x);
            // 点は、まとまりの内側の辺でつながる角どうしだけを共有する
            var idx = new Dictionary<int, int>(); for (int k = 0; k < c.F.Count; k++) idx[c.F[k]] = k; var p = Enumerable.Range(0, c.F.Count * 3).ToArray(); int Find(int q) { while (p[q] != q) q = p[q] = p[p[q]]; return q; }
            for (int k = 0; k < c.F.Count; k++) for (int e = 0; e < 3; e++) { int t = c.F[k], u = I[t * 3 + e], w = I[t * 3 + (e + 1) % 3]; var ek = Key(u, w); if (sharp.Contains(ek)) continue; var l = edges[ek]; int o = l[0] == t ? l[1] : l[0]; if (!idx.TryGetValue(o, out int ko)) continue; for (int e2 = 0; e2 < 3; e2++) { if (I[o * 3 + e2] == u) p[Find(k * 3 + e)] = Find(ko * 3 + e2); if (I[o * 3 + e2] == w) p[Find(k * 3 + (e + 1) % 3)] = Find(ko * 3 + e2); } }
            var id = new Dictionary<int, int>(); for (int k = 0; k < p.Length; k++) { int r = Find(k); if (!id.TryGetValue(r, out int n)) { id[r] = n = c.G.Count; c.G.Add(I[c.F[k / 3] * 3 + k % 3]); } c.C.Add(n); }
            c.Uv = c.G.Select(g => new Vector2(Vector3.Dot(V[g], x), Vector3.Dot(V[g], y))).ToArray(); var flat = c.Uv; c.Uv = Relax(c, V, flat, 14); if (Valid(c, V, 9)) return new() { c }; c.Uv = flat; if (depth == 0 || fs.Count < 2 || Valid(c, V, 9)) return new() { c };
            // 開くと自分に重なる物（中を抜いた兜の縁など）は、長い向きの真ん中で割り、つながった組ごとに開き直す
            var size = flat.Aggregate(Vector2.Max) - flat.Aggregate(Vector2.Min); var way = size.X > size.Y ? x : y; float Mid(int t) => Vector3.Dot(V[I[t * 3]] + V[I[t * 3 + 1]] + V[I[t * 3 + 2]], way); var order = fs.OrderBy(Mid).ToList(); var low = order.Take(order.Count / 2).ToHashSet(); var left = fs.ToHashSet(); var res = new List<Chart>();
            while (left.Count > 0) { int t0 = left.First(); bool lo = low.Contains(t0); var grp = new List<int> { t0 }; left.Remove(t0); for (int k = 0; k < grp.Count; k++) for (int e = 0; e < 3; e++) { var ek = Key(I[grp[k] * 3 + e], I[grp[k] * 3 + (e + 1) % 3]); if (sharp.Contains(ek)) continue; foreach (int o in edges[ek]) if (low.Contains(o) == lo && left.Remove(o)) grp.Add(o); } res.AddRange(Open(grp, depth - 1)); } return res;
        }
        Parallel.For(0, list.Count, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => done[i] = Open(set[list[i]], 5));
        foreach (var l in done) foreach (var c in l) charts[c.F[0]] = c;

        // 3. 隣どうしを、ひずみと重なりが出ない範囲でつなぐ。継ぎ目が減る
        var at = new int[nf]; foreach (var (k, c) in charts) foreach (int t in c.F) at[t] = k; var queue = new PriorityQueue<(int a, int b, int va, int vb), float>();
        List<List<(int p, int q)>> Chains(Chart a, int ka, int kb)
        {
            var es = new List<(int, int)>(); foreach (int t in a.F) for (int e = 0; e < 3; e++) { int p = I[t * 3 + e], q = I[t * 3 + (e + 1) % 3]; var k = Key(p, q); if (sharp.Contains(k)) continue; var l = edges[k]; int o = l[0] == t ? l[1] : l[0]; if (at[o] == kb) es.Add((p, q)); }
            var r = new List<List<(int, int)>>(); while (es.Count > 0) { var ch = new List<(int, int)> { es[^1] }; es.RemoveAt(es.Count - 1); bool more = true; while (more) { more = false; for (int i = es.Count - 1; i >= 0; i--) if (es[i].Item1 == ch[^1].Item2) { ch.Add(es[i]); es.RemoveAt(i); more = true; } else if (es[i].Item2 == ch[0].Item1) { ch.Insert(0, es[i]); es.RemoveAt(i); more = true; } } r.Add(ch); } return r;
        }
        float Len(List<(int p, int q)> c) => c.Sum(e => Vector3.Distance(V[e.p], V[e.q]));
        void Offer(int a, int b) { if (a == b) return; var ca = charts[a]; var cb = charts[b]; if (ca.Label != cb.Label) return; var c = Chains(ca, a, b); if (c.Count == 0) return; float s = c.Max(Len); queue.Enqueue((a, b, ca.Ver, cb.Ver), -s / Sqrt(Min(ca.Area, cb.Area)) - (Min(ca.F.Count, cb.F.Count) < 4 ? 5 : 0)); }
        IEnumerable<int> Near(int a) => charts[a].F.SelectMany(t => Enumerable.Range(0, 3).SelectMany(e => edges[Key(I[t * 3 + e], I[t * 3 + (e + 1) % 3])]).Select(o => at[o])).Where(o => o != a).Distinct().ToList();
        foreach (int a in charts.Keys.ToList()) foreach (int b in Near(a)) if (a < b) Offer(a, b);
        while (queue.TryDequeue(out var h, out _))
        {
            var (a, b, xa, xb) = h; if (!charts.TryGetValue(a, out var ca) || !charts.TryGetValue(b, out var cb) || ca.Ver != xa || cb.Ver != xb) continue; if (ca.F.Count < cb.F.Count) { (a, b) = (b, a); (ca, cb) = (cb, ca); }
            foreach (var chain in Chains(ca, a, b).OrderByDescending(Len))
            {
                var m = Glue(ca, cb, chain, I, V); if (m == null) continue; { var ext = m.Uv.Aggregate(Vector2.Max) - m.Uv.Aggregate(Vector2.Min); if (Max(ext.X, ext.Y) > maxSide) continue; } m.Uv = Relax(m, V, m.Uv, 9); if (!Valid(m, V, .012f)) continue; m.Ver = Math.Max(ca.Ver, cb.Ver) + 1; charts[a] = m; charts.Remove(b); foreach (int t in cb.F) at[t] = a; foreach (int o in Near(a)) Offer(a, o); break;
            }
        }
        return charts.Values.ToList();
    }

    /// <summary>まとまり b を回して動かし、境の線 chain で a とつなぐ。</summary>
    static Chart Glue(Chart a, Chart b, List<(int p, int q)> chain, List<int> I, List<Vector3> V)
    {
        var ea = new Dictionary<(int, int), (int, int)>(); for (int k = 0; k < a.C.Count; k++) { int n = k / 3 * 3 + (k + 1) % 3; ea[(a.G[a.C[k]], a.G[a.C[n]])] = (a.C[k], a.C[n]); } var eb = new Dictionary<(int, int), (int, int)>(); for (int k = 0; k < b.C.Count; k++) { int n = k / 3 * 3 + (k + 1) % 3; eb[(b.G[b.C[k]], b.G[b.C[n]])] = (b.C[k], b.C[n]); }
        var map = new Dictionary<int, int>(); foreach (var (p, q) in chain) { if (!ea.TryGetValue((p, q), out var x) || !eb.TryGetValue((q, p), out var y)) return null; if (map.TryGetValue(y.Item2, out int o1) && o1 != x.Item1 || map.TryGetValue(y.Item1, out int o2) && o2 != x.Item2) return null; map[y.Item2] = x.Item1; map[y.Item1] = x.Item2; }
        if (map.Values.Distinct().Count() != map.Count) return null; Vector2 ma = default, mb = default; foreach (var (k, j) in map) { ma += a.Uv[j]; mb += b.Uv[k]; } ma /= map.Count; mb /= map.Count; float re = 0, im = 0; foreach (var (k, j) in map) { var u = b.Uv[k] - mb; var w = a.Uv[j] - ma; re += u.X * w.X + u.Y * w.Y; im += u.X * w.Y - u.Y * w.X; } float l = Sqrt(re * re + im * im); if (l < 1e-20f) return null; re /= l; im /= l;
        var c = new Chart { F = new(a.F), C = new(a.C), G = new(a.G), Area = a.Area + b.Area, Label = a.Label }; c.F.AddRange(b.F); var uv = a.Uv.ToList(); var id = new int[b.G.Count]; for (int k = 0; k < id.Length; k++) { var u = b.Uv[k] - mb; var r = ma + new Vector2(u.X * re - u.Y * im, u.X * im + u.Y * re); if (map.TryGetValue(k, out int j)) { id[k] = j; uv[j] = (uv[j] + r) / 2; } else { id[k] = c.G.Count; c.G.Add(b.G[k]); uv.Add(r); } }
        foreach (int k in b.C) c.C.Add(id[k]); c.Uv = uv.ToArray(); return c;
    }

    /// <summary>各三角形の形をできるだけ保つように、開いた点を動かす。</summary>
    static Vector2[] Relax(Chart c, List<Vector3> V, Vector2[] start, int rounds)
    {
        int nt = c.C.Count / 3, n = c.G.Count; var rest = new Vector2[nt * 3]; var cot = new float[nt * 3]; var diag = new float[n];
        for (int t = 0; t < nt; t++)
        {
            Vector3 a = V[c.G[c.C[t * 3]]], b = V[c.G[c.C[t * 3 + 1]]], d = V[c.G[c.C[t * 3 + 2]]]; var x = b - a; float l = Max(x.Length(), 1e-7f); x /= l; float dx = Vector3.Dot(d - a, x), dy = Max((d - a - x * dx).Length(), 1e-7f); rest[t * 3 + 1] = new(l, 0); rest[t * 3 + 2] = new(dx, dy);
            for (int e = 0; e < 3; e++) { var o = rest[t * 3 + (e + 2) % 3]; var u = rest[t * 3 + e] - o; var w = rest[t * 3 + (e + 1) % 3] - o; cot[t * 3 + e] = Math.Clamp(Vector2.Dot(u, w) / Max(1e-12f, Abs(u.X * w.Y - u.Y * w.X)), .08f, 6); diag[c.C[t * 3 + e]] += cot[t * 3 + e]; diag[c.C[t * 3 + (e + 1) % 3]] += cot[t * 3 + e]; }
        }
        var uv = (Vector2[])start.Clone(); var rhs = new Vector2[n]; var r = new Vector2[n]; var z = new Vector2[n]; var p = new Vector2[n]; var ap = new Vector2[n];
        void Mul(Vector2[] x, Vector2[] y) { for (int i = 0; i < n; i++) y[i] = 1e-5f * diag[i] * x[i]; for (int k = 0; k < c.C.Count; k++) { int i = c.C[k], j = c.C[k / 3 * 3 + (k + 1) % 3]; var d = (x[i] - x[j]) * cot[k]; y[i] += d; y[j] -= d; } }
        for (int it = 0; it < rounds; it++)
        {
            for (int i = 0; i < n; i++) rhs[i] = 1e-5f * diag[i] * uv[i];
            for (int t = 0; t < nt; t++) { float re = 0, im = 0; for (int e = 0; e < 3; e++) { int k = t * 3 + e, m = t * 3 + (e + 1) % 3; var u = rest[k] - rest[m]; var w = uv[c.C[k]] - uv[c.C[m]]; re += cot[k] * (u.X * w.X + u.Y * w.Y); im += cot[k] * (u.X * w.Y - u.Y * w.X); } float l = Max(Sqrt(re * re + im * im), 1e-20f); re /= l; im /= l; for (int e = 0; e < 3; e++) { int k = t * 3 + e, m = t * 3 + (e + 1) % 3; var u = rest[k] - rest[m]; var q = new Vector2(u.X * re - u.Y * im, u.X * im + u.Y * re) * cot[k]; rhs[c.C[k]] += q; rhs[c.C[m]] -= q; } }
            Mul(uv, ap); double rz = 0; for (int i = 0; i < n; i++) { r[i] = rhs[i] - ap[i]; z[i] = r[i] / diag[i]; p[i] = z[i]; rz += Vector2.Dot(r[i], z[i]); } double rz0 = rz;
            for (int k = 0; k < 16 && rz > rz0 * 1e-5 && rz > 1e-18; k++) { Mul(p, ap); double pq = 0; for (int i = 0; i < n; i++) pq += Vector2.Dot(p[i], ap[i]); float al = (float)(rz / pq); double nz = 0; for (int i = 0; i < n; i++) { uv[i] += p[i] * al; r[i] -= ap[i] * al; z[i] = r[i] / diag[i]; nz += Vector2.Dot(r[i], z[i]); } float be = (float)(nz / rz); rz = nz; for (int i = 0; i < n; i++) p[i] = z[i] + p[i] * be; }
        }
        return uv;
    }

    /// <summary>裏返り・ひずみ・重なりが無いか。</summary>
    static bool Valid(Chart c, List<Vector3> V, float limit)
    {
        double e = 0, all = 0;
        for (int t = 0; t < c.C.Count; t += 3)
        {
            Vector3 a = V[c.G[c.C[t]]], x = V[c.G[c.C[t + 1]]] - a, d = V[c.G[c.C[t + 2]]] - a; float l = Max(x.Length(), 1e-7f), dx = Vector3.Dot(d, x) / l, dy = Max(Sqrt(Max(0, d.LengthSquared() - dx * dx)), 1e-7f); var u = c.Uv[c.C[t + 1]] - c.Uv[c.C[t]]; var w = c.Uv[c.C[t + 2]] - c.Uv[c.C[t]]; float ar = l * dy * .5f;
            var ju = u / l; var jv = (w - ju * dx) / dy; float det = ju.X * jv.Y - ju.Y * jv.X, s = ju.LengthSquared() + jv.LengthSquared(), r = Sqrt(Max(0, s * s - 4 * det * det)), s1 = Sqrt((s + r) / 2), s2 = Sqrt(Max(0, (s - r) / 2)); if (det <= .02f) return false; if (limit < 1 && (s1 > 1.9f || s2 < .5f) && ar > c.Area * .002f) return false; e += ar * ((s1 - 1) * (s1 - 1) + (s2 - 1) * (s2 - 1)); all += ar;
        }
        if (e / all > limit) return false;
        // 境の線どうしが交わらなければ、重なりは無い
        var cnt = new Dictionary<(int, int), int>(); for (int k = 0; k < c.C.Count; k++) { var q = Key(c.C[k], c.C[k / 3 * 3 + (k + 1) % 3]); cnt[q] = cnt.GetValueOrDefault(q) + 1; } var b = cnt.Where(k => k.Value == 1).Select(k => k.Key).ToArray(); static float X(Vector2 p, Vector2 q, Vector2 r) => (q.X - p.X) * (r.Y - p.Y) - (q.Y - p.Y) * (r.X - p.X);
        for (int i = 0; i < b.Length; i++) { Vector2 p = c.Uv[b[i].Item1], q = c.Uv[b[i].Item2]; var lo = Vector2.Min(p, q); var hi = Vector2.Max(p, q); for (int j = i + 1; j < b.Length; j++) { if (b[i].Item1 == b[j].Item1 || b[i].Item1 == b[j].Item2 || b[i].Item2 == b[j].Item1 || b[i].Item2 == b[j].Item2) continue; Vector2 r = c.Uv[b[j].Item1], s = c.Uv[b[j].Item2]; if (Max(r.X, s.X) < lo.X || Min(r.X, s.X) > hi.X || Max(r.Y, s.Y) < lo.Y || Min(r.Y, s.Y) > hi.Y) continue; if (X(p, q, r) > 0 != X(p, q, s) > 0 && X(r, s, p) > 0 != X(r, s, q) > 0) return false; } }
        return true;
    }

    const int G = 320, W = G / 64;
    /// <summary>全部のまとまりを 0〜1 の四角へ詰める。いちばん大きく入る倍率を探す。戻り値は倍率（1 m が画像の何割か）。</summary>
    public static float Pack(List<Chart> cs)
    {
        // いちばん小さい四角に収まる向きへ回してから、大きい順に、上の行から置く
        foreach (var c in cs) { float best = 1e30f; var o = c.Uv; Vector2[] pick = o; for (int k = 0; k < 24; k++) { float a = k * PI / 48, x = Cos(a), y = Sin(a); var u = o.Select(p => new Vector2(p.X * x - p.Y * y, p.X * y + p.Y * x)).ToArray(); var lo = u.Aggregate(Vector2.Min); var s = u.Aggregate(Vector2.Max) - lo; if (s.X * s.Y < best) { best = s.X * s.Y; pick = u.Select(p => (p - lo) * c.Dense).ToArray(); } } c.Uv = pick; }
        var order = cs.OrderByDescending(c => { var s = c.Uv.Aggregate(Vector2.Max); return Max(s.X, s.Y) + .3f * Min(s.X, s.Y); }).ToList(); double area = cs.Sum(c => (double)c.Area * c.Dense * c.Dense); float hi = (float)Math.Sqrt(1 / area), lo2 = hi * .4f; (Vector2, int)[] keep = null; float scale = 0;
        for (int round = 0; round < 3; round++) { var tryS = Enumerable.Range(1, 5).Select(i => lo2 + (hi - lo2) * i / 6).ToArray(); var res = new (Vector2, int)[5][]; Parallel.For(0, 5, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => res[i] = Fit(order, tryS[i])); int ok = Array.FindLastIndex(res, r => r != null); if (ok >= 0) { keep = res[ok]; scale = tryS[ok]; lo2 = scale; if (ok < 4) hi = tryS[ok + 1]; } else hi = tryS[0]; }
        if (keep == null) { for (scale = lo2 * .9f; (keep = Fit(order, scale)) == null; scale *= .9f) ; }
        for (int i = 0; i < order.Count; i++) { var c = order[i]; var (at, turn) = keep[i]; var s = c.Uv.Aggregate(Vector2.Max); for (int k = 0; k < c.Uv.Length; k++) { var p = c.Uv[k]; p = turn == 1 ? new(c.Uv[k].Y, s.X - c.Uv[k].X) : c.Uv[k]; c.Uv[k] = at + p * scale; } }
        return scale;
    }
    static (Vector2, int)[] Fit(List<Chart> cs, float scale)
    {
        var used = new ulong[G * W]; var r = new (Vector2, int)[cs.Count]; float unit = scale * G; const float pad = .45f;
        for (int i = 0; i < cs.Count; i++)
        {
            var c = cs[i]; var size = c.Uv.Aggregate(Vector2.Max) * unit; int bw = (int)Ceiling(size.X + 2 * pad + .02f), bh = (int)Ceiling(size.Y + 2 * pad + .02f); if (bw > G || bh > G) return null; var bits = new bool[bw * bh]; var u = c.Uv.Select(p => p * unit + new Vector2(pad)).ToArray();
            for (int t = 0; t < c.C.Count; t += 3) { Vector2 a = u[c.C[t]], b = u[c.C[t + 1]], d = u[c.C[t + 2]]; int x0 = (int)Max(0, Min(a.X, Min(b.X, d.X)) - pad), x1 = Math.Min(bw - 1, (int)(Max(a.X, Max(b.X, d.X)) + pad)), y0 = (int)Max(0, Min(a.Y, Min(b.Y, d.Y)) - pad), y1 = Math.Min(bh - 1, (int)(Max(a.Y, Max(b.Y, d.Y)) + pad)); for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (!bits[y * bw + x] && Shape.Poly(new(x + .5f, y + .5f), new[] { a, b, d }) < .5f + pad) bits[y * bw + x] = true; }
            int bx = -1, by = G, bt = 0; int btop = int.MaxValue;
            for (int turn = 0; turn < 2; turn++)
            {
                int w = turn == 0 ? bw : bh, h = turn == 0 ? bh : bw; var rows = new ulong[h * W]; for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) if (bits[y * bw + x]) { int X = turn == 0 ? x : y, Y = turn == 0 ? y : bw - 1 - x; rows[Y * W + X / 64] |= 1ul << X % 64; }
                for (int y = 0; y + h <= G && y + h < btop; y++) for (int x = 0; x + w <= G; x++)
                {
                    int s = x / 64, k = x % 64; bool hit = false; for (int j = 0; j < h && !hit; j++) for (int q = 0; q * 64 < w; q++) { ulong v = rows[j * W + q]; if (v == 0) continue; int o = (y + j) * W + s + q; if ((used[o] & v << k) != 0 || k > 0 && s + q + 1 < W && (used[o + 1] & v >> 64 - k) != 0) { hit = true; break; } }
                    if (!hit) { btop = y + h; bx = x; by = y; bt = turn; y = G; break; }
                }
            }
            if (bx < 0) return null; { int h = bt == 0 ? bh : bw; for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) if (bits[y * bw + x]) { int X = bx + (bt == 0 ? x : y), Y = by + (bt == 0 ? y : bw - 1 - x); used[Y * W + X / 64] |= 1ul << X % 64; } }
            r[i] = bt == 0 ? ((new Vector2(bx, by) + new Vector2(pad)) / G, 0) : ((new Vector2(bx, by) + new Vector2(pad, bw - pad - size.X)) / G, 1);
        }
        return r;
    }
}
