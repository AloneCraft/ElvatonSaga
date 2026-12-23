using System.Numerics;

namespace MonsterForge;

/// <summary>確認用の小さな CPU レイトレーサー（GPU 不要）。主光・逆光・環境の遮蔽だけの簡単な光で描く。</summary>
public sealed class Tracer
{
    struct Tri { public Vector3 A, E1, E2; public int M, I; }
    struct Node { public Vector3 Lo, Hi; public int L, R, S, C; }
    readonly Tri[] tris; readonly List<Node> nodes = new(); readonly List<Mesh> ms;
    public static int Threads = 10;
    public Tracer(List<Mesh> meshes)
    {
        ms = meshes; var l = new List<Tri>();
        for (int m = 0; m < ms.Count; m++) { var k = ms[m]; for (int i = 0; i < k.I.Count; i += 3) { var a = k.V[k.I[i]]; l.Add(new Tri { A = a, E1 = k.V[k.I[i + 1]] - a, E2 = k.V[k.I[i + 2]] - a, M = m, I = i }); } }
        tris = l.ToArray(); var cen = new Vector3[tris.Length]; for (int i = 0; i < cen.Length; i++) cen[i] = tris[i].A + (tris[i].E1 + tris[i].E2) / 3;
        var idx = new int[tris.Length]; for (int i = 0; i < idx.Length; i++) idx[i] = i;
        Build(idx, cen, 0, idx.Length); var t2 = new Tri[tris.Length]; for (int i = 0; i < idx.Length; i++) t2[i] = tris[idx[i]]; tris = t2;
    }
    int Build(int[] idx, Vector3[] cen, int s, int c)
    {
        var lo = new Vector3(1e9f); var hi = -lo; var cl = lo; var ch = hi;
        for (int i = s; i < s + c; i++) { ref var t = ref tris[idx[i]]; var b = t.A + t.E1; var d = t.A + t.E2; lo = Vector3.Min(lo, Vector3.Min(t.A, Vector3.Min(b, d))); hi = Vector3.Max(hi, Vector3.Max(t.A, Vector3.Max(b, d))); cl = Vector3.Min(cl, cen[idx[i]]); ch = Vector3.Max(ch, cen[idx[i]]); }
        int me = nodes.Count; nodes.Add(new Node { Lo = lo, Hi = hi, S = s, C = c }); if (c <= 4) return me;
        var e = ch - cl; int ax = e.X > e.Y && e.X > e.Z ? 0 : e.Y > e.Z ? 1 : 2; float mid = (cl[ax] + ch[ax]) / 2; int p = s;
        for (int i = s; i < s + c; i++) if (cen[idx[i]][ax] < mid) { (idx[i], idx[p]) = (idx[p], idx[i]); p++; }
        if (p == s || p == s + c) { Array.Sort(idx, s, c, Comparer<int>.Create((x, y) => cen[x][ax].CompareTo(cen[y][ax]))); p = s + c / 2; }
        int L = Build(idx, cen, s, p - s), R = Build(idx, cen, p, s + c - p); nodes[me] = new Node { Lo = lo, Hi = hi, L = L, R = R, C = 0, S = -1 }; return me;
    }
    public struct Hit { public float T, U, V; public int M, I; }
    public bool Cast(Vector3 o, Vector3 d, float max, out Hit h, bool any = false)
    {
        h = new Hit { T = max, M = -1 }; var inv = new Vector3(1 / d.X, 1 / d.Y, 1 / d.Z); Span<int> st = stackalloc int[96]; int sp = 0; st[sp++] = 0; var ns = System.Runtime.InteropServices.CollectionsMarshal.AsSpan(nodes);
        while (sp > 0)
        {
            ref var n = ref ns[st[--sp]]; var a = (n.Lo - o) * inv; var b = (n.Hi - o) * inv; var mn = Vector3.Min(a, b); var mx = Vector3.Max(a, b);
            float t0 = MathF.Max(mn.X, MathF.Max(mn.Y, MathF.Max(mn.Z, 0))), t1 = MathF.Min(mx.X, MathF.Min(mx.Y, MathF.Min(mx.Z, h.T))); if (t0 > t1) continue;
            if (n.S < 0) { st[sp++] = n.L; st[sp++] = n.R; continue; }
            for (int i = n.S; i < n.S + n.C; i++)
            {
                ref var t = ref tris[i]; var p = Vector3.Cross(d, t.E2); float det = Vector3.Dot(t.E1, p); if (MathF.Abs(det) < 1e-14f) continue; float id = 1 / det; var s = o - t.A; float u = Vector3.Dot(s, p) * id; if (u < 0 || u > 1) continue;
                var q = Vector3.Cross(s, t.E1); float v = Vector3.Dot(d, q) * id; if (v < 0 || u + v > 1) continue; float tt = Vector3.Dot(t.E2, q) * id; if (tt <= 1e-5f || tt >= h.T) continue;
                var k = ms[t.M]; if (any && k.Mat.Fn != null) continue; if (k.Mat.AlphaTest && k.Mat.Base != null) { var uv = Uv(k, t.I, u, v); if (k.Mat.Base.Sample(uv.X, uv.Y).W < .35f) continue; }
                h = new Hit { T = tt, U = u, V = v, M = t.M, I = t.I }; if (any) return true;
            }
        }
        return h.M >= 0;
    }
    static Vector2 Uv(Mesh k, int i, float u, float v) => k.T.Count == 0 ? default : k.T[k.I[i]] * (1 - u - v) + k.T[k.I[i + 1]] * u + k.T[k.I[i + 2]] * v;
    static Vector3 Lin(Vector4 c) => new(MathF.Pow(c.X, 2.2f), MathF.Pow(c.Y, 2.2f), MathF.Pow(c.Z, 2.2f));

    public Img Render(Vector3 eye, Vector3 target, float fov, int w, int h, int spp = 4, bool clay = false, float exposure = 1.15f)
    {
        var im = new Img(w, h); var f = Vector3.Normalize(target - eye); var r = Vector3.Normalize(Vector3.Cross(f, Vector3.UnitY)); var up = Vector3.Cross(r, f); float tf = MathF.Tan(fov * MathF.PI / 360);
        var L1 = Vector3.Normalize(r * -.55f + up * .65f - f * .75f); var L2 = Vector3.Normalize(r * .8f + up * .45f + f * .7f);
        Parallel.For(0, h, new ParallelOptions { MaxDegreeOfParallelism = Threads }, y =>
        {
            var rnd = new Random(y * 7919);
            for (int x = 0; x < w; x++)
            {
                var acc = Vector3.Zero;
                for (int s = 0; s < spp; s++)
                {
                    float px = (x + rnd.NextSingle()) / w * 2 - 1, py = 1 - (y + rnd.NextSingle()) / h * 2; var d = Vector3.Normalize(f + r * (px * tf * w / h) + up * (py * tf)); acc += Shade(eye, d, rnd, L1, L2, clay);
                }
                acc *= exposure / spp; acc = acc * (acc * 2.51f + new Vector3(.03f)) / (acc * (acc * 2.43f + new Vector3(.59f)) + new Vector3(.14f));
                im[x, y] = new Vector4(MathF.Pow(Math.Clamp(acc.X, 0, 1), 1 / 2.2f), MathF.Pow(Math.Clamp(acc.Y, 0, 1), 1 / 2.2f), MathF.Pow(Math.Clamp(acc.Z, 0, 1), 1 / 2.2f), 1);
            }
        });
        return im;
    }
    Vector3 Shade(Vector3 o, Vector3 d, Random rnd, Vector3 L1, Vector3 L2, bool clay)
    {
        var sum = Vector3.Zero; float through = 1;
        for (int layer = 0; layer < 40; layer++)
        {
            if (!Cast(o, d, 1e9f, out var h)) return sum + Background * through;
            var k = ms[h.M]; if (k.Mat.Fn == null || clay) return sum + Solid(o, d, h, rnd, L1, L2, clay) * through;
            int a = k.I[h.I], b = k.I[h.I + 1], c = k.I[h.I + 2]; float q = 1 - h.U - h.V; var p = o + d * h.T; var n = Vector3.Normalize(k.N[a] * q + k.N[b] * h.U + k.N[c] * h.V);
            if (Vector3.Dot(Vector3.Cross(k.V[b] - k.V[a], k.V[c] - k.V[a]), d) > 0 && !k.Mat.TwoSided) { o = p + d * 1e-4f; continue; }
            var r = k.Mat.Fn(new Point { P = p, N = n, D = d, Uv = Uv(k, h.I, h.U, h.V), Uv1 = k.T1.Count > 0 ? k.T1[a] * q + k.T1[b] * h.U + k.T1[c] * h.V : default, C = k.C.Count > 0 ? k.C[a] * q + k.C[b] * h.U + k.C[c] * h.V : Vector4.One });
            var lit = r.Emissive; if (r.Color != Vector3.Zero) { var res = new Vector3(.16f, .17f, .19f); foreach (var (l, lc) in new[] { (L1, new Vector3(1.0f, .97f, .9f)), (L2, new Vector3(.35f, .42f, .55f)) }) { float nl = Math.Clamp(Vector3.Dot(n, l) * .7f + .3f, 0, 1); res += lc * nl; } lit += r.Color * res; }
            sum += lit * (r.Additive ? 1 : r.Alpha) * through; if (!r.Additive) through *= 1 - r.Alpha; if (through < .01f) return sum; o = p + d * 1e-4f;
        }
        return sum;
    }
    public static Vector3 Background = new(.045f, .05f, .06f);
    Vector3 Solid(Vector3 o, Vector3 d, Hit h, Random rnd, Vector3 L1, Vector3 L2, bool clay)
    {
        var k = ms[h.M]; int a = k.I[h.I], b = k.I[h.I + 1], c = k.I[h.I + 2]; float q = 1 - h.U - h.V; var p = o + d * h.T; var n = Vector3.Normalize(k.N[a] * q + k.N[b] * h.U + k.N[c] * h.V); var uv = Uv(k, h.I, h.U, h.V);
        var face = Vector3.Cross(k.V[b] - k.V[a], k.V[c] - k.V[a]); if (Vector3.Dot(face, n) < 0) face = -face;
        var col = k.Mat.Base != null ? Lin(k.Mat.Base.Sample(uv.X, uv.Y)) : new Vector3(k.Mat.Color.X, k.Mat.Color.Y, k.Mat.Color.Z); if (k.C.Count > 0 && k.Mat.Base == null) { var vc = k.C[a] * q + k.C[b] * h.U + k.C[c] * h.V; col = new(vc.X, vc.Y, vc.Z); }
        float ro = k.Mat.Roughness, metal = 0, glow = 0; if (k.Mat.Rough != null) { var rm = k.Mat.Rough.Sample(uv.X, uv.Y); ro = rm.Y; metal = 1 - rm.W; } if (k.Mat.Base != null && !k.Mat.AlphaTest) glow = 1 - k.Mat.Base.Sample(uv.X, uv.Y).W;
        if (clay) { col = new(.45f); ro = .7f; metal = glow = 0; }
        if (k.Mat.Normal != null && k.T.Count > 0)
        {
            var e1 = k.V[b] - k.V[a]; var e2 = k.V[c] - k.V[a]; var u1 = k.T[b] - k.T[a]; var u2 = k.T[c] - k.T[a]; float det = u1.X * u2.Y - u2.X * u1.Y;
            if (k.Tan.Count == k.V.Count) { var t4 = k.Tan[a] * q + k.Tan[b] * h.U + k.Tan[c] * h.V; var tg = new Vector3(t4.X, t4.Y, t4.Z); tg = Vector3.Normalize(tg - n * Vector3.Dot(n, tg)); var bt = Vector3.Cross(n, tg) * k.Tan[a].W; var nm = k.Mat.Normal.Sample(uv.X, uv.Y) * 2 - Vector4.One; n = Vector3.Normalize(tg * nm.X - bt * nm.Y + n * nm.Z); }
            else if (MathF.Abs(det) > 1e-12f) { var tg = (e1 * u2.Y - e2 * u1.Y) / det; tg = Vector3.Normalize(tg - n * Vector3.Dot(n, tg)); var bt = Vector3.Cross(n, tg); if (Vector3.Dot(bt, (e2 * u1.X - e1 * u2.X) / det) < 0) bt = -bt; var nm = k.Mat.Normal.Sample(uv.X, uv.Y) * 2 - Vector4.One; n = Vector3.Normalize(tg * nm.X - bt * nm.Y + n * nm.Z); }
        }
        // 裏の面なら裏返す。表の面なのに凹凸で向こうを向いた所は、手前へ起こすだけにする（輪郭に黒い点が出るため）
        if (Vector3.Dot(face, d) > 0) n = -n; float away = Vector3.Dot(n, d); if (away > -.02f) n = Vector3.Normalize(n - d * (away + .02f));
        if (k.Mat.Emissive > 0) return col * k.Mat.Emissive;
        var pp = p + n * 1e-4f; var res = col * glow * 3.5f; var f0 = Vector3.Lerp(new(.04f), col, metal); var albedo = col; col *= 1 - metal;
        foreach (var (l, lc) in new[] { (L1, new Vector3(2.5f, 2.4f, 2.25f)), (L2, new Vector3(1.1f, 1.35f, 1.7f)) })
        {
            float nl = Vector3.Dot(n, l); if (nl <= 0) continue; var jl = Vector3.Normalize(l + new Vector3(rnd.NextSingle() - .5f, rnd.NextSingle() - .5f, rnd.NextSingle() - .5f) * .12f); if (Cast(pp, jl, 1e9f, out _, true)) continue;
            var hv = Vector3.Normalize(l - d); float nh = MathF.Max(0, Vector3.Dot(n, hv)), al = MathF.Max(.02f, ro * ro), dd = nh * nh * (al * al - 1) + 1; var sp = f0 * (al * al / (dd * dd) * .25f); res += lc * nl * (col + sp);
        }
        var rd = Vector3.Normalize(n + Rnd(rnd)); if (!Cast(pp, rd, .5f, out _, true)) res += col * Vector3.Lerp(new(.25f, .22f, .2f), new(.55f, .62f, .75f), rd.Y * .5f + .5f);
        if (metal > .02f) { var rf = Vector3.Normalize(Vector3.Reflect(d, n) + Rnd(rnd) * (ro * ro * .8f)); if (Vector3.Dot(rf, n) > 0 && !Cast(pp, rf, 1.5f, out _, true)) { float key = MathF.Max(0, Vector3.Dot(rf, L1)), rim = MathF.Max(0, Vector3.Dot(rf, L2)); res += albedo * metal * (Vector3.Lerp(new(.16f, .14f, .12f), new(.75f, .82f, .95f), MathF.Pow(rf.Y * .5f + .5f, 2)) + new Vector3(2.2f) * MathF.Pow(key, 8) + new Vector3(.8f, .95f, 1.2f) * MathF.Pow(rim, 8)); } else res += albedo * metal * .06f; }
        return res;
    }
    static Vector3 Rnd(Random r) { while (true) { var v = new Vector3(r.NextSingle(), r.NextSingle(), r.NextSingle()) * 2 - Vector3.One; float l = v.LengthSquared(); if (l < 1 && l > .001f) return v / MathF.Sqrt(l); } }
}
