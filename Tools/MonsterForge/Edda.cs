using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>エッダ（ゲーム内の名前はエルダ）。原作のドット絵に合わせ、桃紫の長い髪を持つ、背骨の先が地面に着き、髪が地面に広がる生首にする。顔だけ Tripo の形を使う。</summary>
public static partial class Edda
{
    public enum Part { Skin, Chitin, Hair }

    /// <summary>三角形ごとに、色と位置で「肌・脚・髪」に分ける。</summary>
    public static Part[] Classify(Mesh m)
    {
        int n = m.I.Count / 3; var r = new Part[n];
        for (int i = 0; i < n; i++)
        {
            int a = m.I[i * 3], b = m.I[i * 3 + 1], c = m.I[i * 3 + 2]; var p = (m.V[a] + m.V[b] + m.V[c]) / 3; var uv = (m.T[a] + m.T[b] + m.T[c]) / 3;
            var k = m.Mat.Base.Sample(uv.X, uv.Y) * .4f; foreach (var q in new[] { a, b, c }) { var t = Vector2.Lerp(m.T[q], uv, .3f); k += m.Mat.Base.Sample(t.X, t.Y) * .2f; }
            float mx = Max(k.X, Max(k.Y, k.Z)), mn = Min(k.X, Min(k.Y, k.Z)), sat = mx > .02f ? (mx - mn) / mx : 0; bool red = k.X > .22f && sat > .72f;
            bool face = p.Z > .02f && p.Y > .21f && p.Y < .76f && Abs(p.X + .02f) < .17f;
            if (face && !red) r[i] = Part.Skin; else if (p.Y < .335f && !red) r[i] = Part.Chitin; else r[i] = Part.Hair;
        }
        // 隣り合う三角形の多数決で、ばらつきをならす（位置が同じ頂点は 1 つとみなす）
        var key = new Dictionary<(int, int, int), int>(); var id = m.V.Select(v => { var q = ((int)Round(v.X * 20000), (int)Round(v.Y * 20000), (int)Round(v.Z * 20000)); if (!key.TryGetValue(q, out int e)) key[q] = e = key.Count; return e; }).ToArray();
        for (int pass = 0; pass < 6; pass++)
        {
            var vote = new int[key.Count, 3]; for (int i = 0; i < n; i++) for (int e = 0; e < 3; e++) vote[id[m.I[i * 3 + e]], (int)r[i]]++;
            var nr = new Part[n]; for (int i = 0; i < n; i++) { var s = new int[3]; for (int e = 0; e < 3; e++) for (int q = 0; q < 3; q++) s[q] += vote[id[m.I[i * 3 + e]], q]; int best = (int)r[i]; for (int q = 0; q < 3; q++) if (s[q] > s[best]) best = q; nr[i] = (Part)best; }
            r = nr;
        }
        return r;
    }
    /// <summary>選んだ三角形だけの新しいメッシュ。小さな切れ端は捨てる。</summary>
    public static Mesh Extract(Mesh m, Func<int, bool> pick, int minTris = 0)
    {
        int n = m.I.Count / 3; var par = new Dictionary<(int, int, int), (int, int, int)>(); (int, int, int) K(int v) { var q = m.V[v]; return ((int)Round(q.X * 20000), (int)Round(q.Y * 20000), (int)Round(q.Z * 20000)); }
        (int, int, int) Find((int, int, int) x) { if (!par.TryGetValue(x, out var p)) { par[x] = x; return x; } while (!p.Equals(x)) { var g = par[p]; par[x] = g; x = g; p = par[x]; } return x; }
        var sel = new List<int>(); for (int i = 0; i < n; i++) if (pick(i)) { sel.Add(i); var a = Find(K(m.I[i * 3])); var b = Find(K(m.I[i * 3 + 1])); par[a] = b; a = Find(K(m.I[i * 3 + 2])); b = Find(b); par[a] = b; }
        var size = new Dictionary<(int, int, int), int>(); foreach (var i in sel) { var a = Find(K(m.I[i * 3])); size[a] = size.GetValueOrDefault(a) + 1; }
        var o = new Mesh { Name = m.Name, Mat = m.Mat }; var map = new Dictionary<int, int>();
        foreach (var i in sel) { if (size[Find(K(m.I[i * 3]))] < minTris) continue; for (int e = 0; e < 3; e++) { int v = m.I[i * 3 + e]; if (!map.TryGetValue(v, out int w)) { map[v] = w = o.V.Count; o.V.Add(m.V[v]); o.N.Add(m.N[v]); o.T.Add(m.T[v]); } o.I.Add(w); } }
        return o;
    }
}
