using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>刃・角・管の面を、断面の輪を並べて直接張る。格子で拾うと、薄い刃はのこぎりのように欠け、細い先は短くなるため。</summary>
public static class Nets
{
    /// <summary>点を面へ寄せる。limit より遠い点（ほかの部品の中に隠れた所）は動かさない。</summary>
    public static Solid Snap(Solid s, Func<Vector3, float> f, float limit, int rounds = 5)
    {
        Parallel.For(0, s.V.Count, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i =>
        {
            var p = s.V[i]; for (int k = 0; k < rounds; k++) { float d = f(p); if (Abs(d) > limit * 1.5f || Abs(d) < 1e-5f) break; p -= Sdf.Grad(f, p, .0004f) * d; } if (Vector3.Distance(p, s.V[i]) <= limit * 1.5f) s.V[i] = p;
        }); return s;
    }
    public static Solid Moved(Solid s, Func<Vector3, Vector3> fwd, bool flip) { var r = new Solid { V = s.V.Select(fwd).ToList(), I = new(s.I), Cell = s.Cell, Pin = s.Pin?.ToArray() }; if (flip) for (int i = 0; i < r.I.Count; i += 3) (r.I[i + 1], r.I[i + 2]) = (r.I[i + 2], r.I[i + 1]); return r; }
    /// <summary>別々に張った面を 1 つにまとめる。重なった所は、互いの中に隠れる。</summary>
    public static Solid Merge(IEnumerable<Solid> parts) { var all = parts.ToList(); var r = new Solid(); if (all.Any(s => s.Pin != null)) r.Pin = all.SelectMany(s => s.Pin ?? new bool[s.V.Count]).ToArray(); foreach (var s in all) { int o = r.V.Count; r.V.AddRange(s.V); r.I.AddRange(s.I.Select(i => i + o)); r.Cell = Max(r.Cell, s.Cell); } return r; }

    /// <summary>輪を順につなぎ、両端をふさぐ。start・end は端の 1 点（無ければ平らにふさぐ）。</summary>
    static Solid Loft(List<Vector3[]> rings, Vector3? start, Vector3? end)
    {
        var s = new Solid(); int n = rings[0].Length; foreach (var r in rings) s.V.AddRange(r); void T(int a, int b, int c) { s.I.Add(a); s.I.Add(b); s.I.Add(c); }
        for (int j = 0; j + 1 < rings.Count; j++) for (int i = 0; i < n; i++) { int a = j * n + i, b = j * n + (i + 1) % n; T(a, a + n, b); T(b, a + n, b + n); }
        void Cap(int o, Vector3? tip, bool up) { if (tip is Vector3 t) { int k = s.V.Count; s.V.Add(t); for (int i = 0; i < n; i++) { int a = o + i, b = o + (i + 1) % n; if (up) T(a, k, b); else T(b, k, a); } } else for (int i = 1; i + 1 < n; i++) if (up) T(o, o + i + 1, o + i); else T(o, o + i, o + i + 1); }
        Cap(0, start, false); Cap((rings.Count - 1) * n, end, true);
        double vol = 0; for (int i = 0; i < s.I.Count; i += 3) vol += Vector3.Dot(s.V[s.I[i]], Vector3.Cross(s.V[s.I[i + 1]], s.V[s.I[i + 2]])); if (vol < 0) for (int i = 0; i < s.I.Count; i += 3) (s.I[i + 1], s.I[i + 2]) = (s.I[i + 2], s.I[i + 1]); return s;
    }

    /// <summary>太さの変わる管。太さが急に変わる所や、きつく曲がって輪どうしが重なる所があれば null（格子で張る）。</summary>
    public static Func<float, List<string>, Solid> Tube(Vector4[] k, Func<Vector3, float> f)
    {
        Vector3 P(int i) => new(k[i].X, k[i].Y, k[i].Z); int n = k.Length; var d = Enumerable.Range(0, n - 1).Select(i => P(i + 1) - P(i)).ToArray(); if (d.Any(v => v.Length() < 1e-6f)) return null;
        for (int i = 0; i < n - 1; i++) { if (Abs(k[i + 1].W - k[i].W) > .75f * d[i].Length()) return null; if (i == 0) continue; float c = Vector3.Dot(Vector3.Normalize(d[i - 1]), Vector3.Normalize(d[i])), t = Tan(Acos(Math.Clamp(c, -1, 1)) / 2); if (k[i].W * t > .8f * Min(d[i - 1].Length(), d[i].Length())) return null; }
        return (cell, _) =>
        {
            float big = k.Max(q => q.W); int m = Math.Clamp((int)(2 * PI * big / Max(cell, big * .2f)), 10, 26); var rings = new List<Vector3[]>(); var t = Vector3.Normalize(d[0]); var x = Vector3.Normalize(Vector3.Cross(Abs(t.Y) < .9f ? Vector3.UnitY : Vector3.UnitX, t)); bool sharp0 = k[0].W < .0015f, sharp1 = k[^1].W < .0015f;
            void Ring(Vector3 c, Vector3 u, float r) { x = Vector3.Normalize(x - u * Vector3.Dot(x, u)); var y = Vector3.Cross(u, x); rings.Add(Enumerable.Range(0, m).Select(i => c + (x * Cos(2 * PI * i / m) + y * Sin(2 * PI * i / m)) * r).ToArray()); }
            var a0 = P(0); var a1 = P(n - 1); var t1 = Vector3.Normalize(d[^1]); if (!sharp0) foreach (float a in new[] { 66f, 42, 20 }) Ring(a0 - t * Sin(a * PI / 180) * k[0].W, t, Cos(a * PI / 180) * k[0].W);
            for (int i = sharp0 ? 1 : 0; i < (sharp1 ? n - 1 : n); i++) Ring(P(i), Vector3.Normalize(i == 0 ? d[0] : i == n - 1 ? d[^1] : Vector3.Normalize(d[i - 1]) + Vector3.Normalize(d[i])), k[i].W);
            if (sharp1) Ring(Vector3.Lerp(P(n - 2), a1, .6f), t1, k[n - 2].W * .4f + k[^1].W * .6f); else foreach (float a in new[] { 20f, 42, 66 }) Ring(a1 + t1 * Sin(a * PI / 180) * k[^1].W, t1, Cos(a * PI / 180) * k[^1].W);
            var s = Loft(rings, a0 - t * (sharp0 ? 0 : k[0].W), a1 + t1 * (sharp1 ? 0 : k[^1].W)); int body = s.V.Count - 2; var v = s.V.ToArray(); Snap(s, f, big * .35f); s.V[body] = v[body]; s.V[body + 1] = v[body + 1]; return s;
        };
    }

    /// <summary>剣の刃。half は根元からの長さ → 幅の半分、bend は曲がり。断面は、両刃なら平たい六角、片刃なら背に厚みのあるくさび。</summary>
    public static Func<float, List<string>, Solid> Blade(float len, float tipLen, float t, Func<float, float> half, Func<float, float> bend, bool single, bool curved) => (_, _) =>
    {
        var ys = new List<float>(); float body = len - tipLen; int n = Math.Clamp((int)(body / (half(0) * (curved ? 1.5f : 3.5f))), curved ? 6 : 2, 26); for (int i = 0; i < n; i++) ys.Add(body * i / n); for (int i = 0; i < 9; i++) { float q = 1 - i / 9f; ys.Add(len - tipLen * Pow(q, 1.35f)); }
        var rings = ys.Select(y =>
        {
            float h = half(y), th = Min(t, h), b = bend(y); if (single) { float z = th * .8f, a = h - 1.3f * h * .8f; return new Vector3[] { new(b + h, y, 0), new(b + a, y, z), new(b - h, y, z), new(b - h, y, -z), new(b + a, y, -z) }; }
            { float z = Min(t * .8f, th * .98f), a = h * (1 - z / th); return new Vector3[] { new(b + h, y, 0), new(b + a, y, z), new(b - a, y, z), new(b - h, y, 0), new(b - a, y, -z), new(b + a, y, -z) }; }
        }).ToList(); return Loft(rings, null, new Vector3(bend(len), len, 0));
    };
}
