using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>形・画像・骨・動きの問題を数字で出す。「×」が付いた行は直す。</summary>
public static class Check
{
    static int bad;
    static void Say(bool ok, string s) { if (!ok) bad++; Console.WriteLine((ok ? "○ " : "× ") + s); }

    public static int Run(Creature c)
    {
        bad = 0; var m = c.Parts[0]; if (c.Parts.Count > 1) { m = new Mesh { Mat = c.Parts[0].Mat }; foreach (var p in c.Parts) { int o = m.V.Count; m.V.AddRange(p.V); m.N.AddRange(p.N); m.T.AddRange(p.T); m.Tan.AddRange(p.Tan); m.J.AddRange(p.J); m.Wt.AddRange(p.Wt); m.I.AddRange(p.I.Select(i => i + o)); } }
        int nt = m.I.Count / 3, nb = c.Rig.B.Count; var (lo, hi) = m.Bounds(); if (c.Log != "") Console.WriteLine(c.Log);
        Say(nt <= 25000, $"三角形 {nt}（上限 25000）・点 {m.V.Count}"); Say(nb is >= 2 and <= 30, $"骨 {nb} 本"); Say(Abs(lo.Y) < .012f, $"大きさ 幅{hi.X - lo.X:0.00} 高さ{hi.Y - lo.Y:0.00} 奥行{hi.Z - lo.Z:0.00} m、いちばん低い点 y={lo.Y:0.000}"); Say(c.Rig.B[0].Pos == Vector3.Zero, "root の骨が原点");
        Say(c.Rig.B.All(b => b.Name.All(ch => ch is >= 'a' and <= 'z' or >= '0' and <= '9' or '_')) && c.Rig.B.Select(b => b.Name).Distinct().Count() == nb, "骨の名前は英小文字で重なり無し");
        int lost = 0; for (int i = 0; i < m.V.Count; i++) { var w = m.Wt[i]; var j = m.J[i]; if (Abs(w.X + w.Y + w.Z + w.W - 1) > .01f || Math.Max(Math.Max(j.a, j.b), Math.Max(j.c, j.d)) >= nb) lost++; } Say(lost == 0, $"割り当てがおかしい点 {lost}");
        // 穴：同じ位置の点をまとめて、面が 1 枚しか無い辺を数える
        var id = new Dictionary<Vector3, int>(); var w1 = m.V.Select(v => { if (!id.TryGetValue(v, out int k)) id[v] = k = id.Count; return k; }).ToArray(); var ed = new Dictionary<(int, int), int>(); for (int k = 0; k < m.I.Count; k++) { int a = w1[m.I[k]], b = w1[m.I[k / 3 * 3 + (k + 1) % 3]]; if (a == b) continue; var q = a < b ? (a, b) : (b, a); ed[q] = ed.GetValueOrDefault(q) + 1; } int open = ed.Values.Count(x => x == 1), multi = ed.Values.Count(x => x > 2); var vof = new int[id.Count]; for (int i = 0; i < w1.Length; i++) vof[w1[i]] = i; string Where(Func<int, bool> q) { var l = ed.Where(x => q(x.Value)).Take(400).Select(x => vof[x.Key.Item1]).GroupBy(Part).Select(g => $"{g.Key} {string.Join(" ", g.Take(3).Select(v => $"{m.V[v].X:0.00},{m.V[v].Y:0.00},{m.V[v].Z:0.00}"))}"); return string.Join("／", l); }
        string Part(int v) => v < c.Of.Count ? c.Of[v] : "体"; Say(open + multi == 0 || m.Tan.Count == 0, $"穴のふちの辺 {open}・3枚以上が集まる辺 {multi}{(open + multi > 0 && m.Tan.Count > 0 ? $"（場所 {Where(x => x != 2)}）" : "")}"); Pieces(c);
        if (m.Tan.Count > 0) { int flip = 0; for (int t = 0; t < nt; t++) { int a = m.I[t * 3], b = m.I[t * 3 + 1], d = m.I[t * 3 + 2]; var u1 = m.T[b] - m.T[a]; var u2 = m.T[d] - m.T[a]; float det = u1.X * u2.Y - u2.X * u1.Y; if (Abs(det) > 1e-9f && det < 0 != m.Tan[a].W < 0) flip++; } Say(flip <= nt / 500, $"画像の向きが裏返った面 {flip}"); }
        Uv(m, nt, c.Of); int white = c.Base.P.Count(p => p.X > .985f && p.Y > .985f && p.Z > .985f), black = c.Base.P.Count(p => p.X + p.Y + p.Z < .03f); Say(white + black < c.Base.P.Length / 100, $"真っ白 {white * 100f / c.Base.P.Length:0.0}%・真っ黒 {black * 100f / c.Base.P.Length:0.0}%");

        // 動き
        var clips = new[] { "Idle", "Walk", "Attack", "Hurt", "Death" }.Select(n => (n, k: c.Clips.FirstOrDefault(x => x.Name == $"AS_{c.Name}_{n}"))).ToArray(); (float lo, float hi)[] span = { (2, 4), (.5f, 1), (.9f, 1.1f), (.45f, .55f), (1.2f, 1.6f) };
        var idle = clips[0].k == null ? null : Skin(m, c.Rig, clips[0].k.Frames[0]); var edges = ed.Keys.ToArray(); var rest = edges.Select(e => Vector3.Distance(m.V[vof[e.Item1]], m.V[vof[e.Item2]])).ToArray();
        for (int k = 0; k < 5; k++)
        {
            var (n, clip) = clips[k]; if (clip == null) { Say(false, $"{n} の動きが無い"); continue; } float sec = (clip.Frames.Count - 1) / clip.Fps; var fr = clip.Frames.Select(f => Skin(m, c.Rig, f)).ToArray(); float low = 0; int at = 0, lowBone = 0; for (int f = 0; f < fr.Length; f++) for (int i = 0; i < m.V.Count; i++) if (fr[f][i].Y < low) { low = fr[f][i].Y; at = f; lowBone = m.J[i].a; }
            bool ok = sec >= span[k].lo - .001f && sec <= span[k].hi + .001f && low > -.02f; string s = $"{n} {sec:0.00} 秒、もぐり込み {-low * 100:0.0} cm（{at / clip.Fps:0.00} 秒目 {(low < -.005f ? c.Rig.B[lowBone].Name : "")}）"; float Far(Vector3[] a, Vector3[] b) { float d = 0; for (int i = 0; i < a.Length; i++) d = Max(d, Vector3.Distance(a[i], b[i])); return d * 100; }
            if (k < 2) { float seam = Far(fr[0], fr[^1]), step = 0, joint = 0; for (int f = 1; f < fr.Length - 1; f++) step = Max(step, Bend(fr[f - 1], fr[f], fr[f + 1])); joint = Bend(fr[^2], fr[0], fr[1]); ok &= seam < .1f && joint < step * 1.3f + .2f; s += $"、継ぎ目のずれ {seam:0.00} cm、継ぎ目の速さの変わり {joint:0.0}（ほかの最大 {step:0.0}）cm"; }
            if (k == 1) { double z = 0; int hits = 0; for (int f = 1; f < fr.Length; f++) for (int i = 0; i < m.V.Count; i += 2) if (fr[f][i].Y < .012f && fr[f - 1][i].Y < .012f) { z += (fr[f - 1][i].Z - fr[f][i].Z) * clip.Fps; hits++; } if (hits > 0) s += $"、床に付いた所が後ろへ流れる速さ {z / hits:0.0} m/秒"; }
            if (k is 2 or 3) { float a = Far(fr[0], idle), b = Far(fr[^1], idle); ok &= a < .1f && b < .1f; s += $"、待機とのずれ 始め {a:0.00}・終わり {b:0.00} cm"; if (k == 2) { float big = Max(hi.Y, .6f * (hi.Z - lo.Z)); var (hand, head) = Jump(c, clip, big); ok &= hand < .6f && head < .22f; s += $"、0.2秒目までの動き 手足 {hand * big * 100:0} cm・頭 {head * big * 100:0} cm（目安 {big * 60:0}・{big * 22:0} まで。武器の先など全体では {Far(fr[Math.Min(6, fr.Length - 1)], idle):0} cm）"; } }
            if (k == 4) { float a = Far(fr[0], idle), top = fr[^1].Max(v => v.Y), still = Far(fr[^2], fr[^1]); bool Hangs(int i) => c.Rig.B[m.J[i].a].Hang; var solid = Enumerable.Range(0, m.V.Count).Where(i => !Hangs(i)).ToArray(); float gap = solid.Length == 0 ? 0 : solid.Min(i => fr[^1][i].Y), hang = Enumerable.Range(0, m.V.Count).Where(Hangs).Select(i => fr[^1][i].Y).DefaultIfEmpty(0).Max(), body = solid.Length == 0 ? 0 : solid.Max(i => fr[^1][i].Y);
                ok &= a < .1f && still < .5f && gap < .03f; s += $"、待機とのずれ {a:0.00} cm、最後の高さ {top:0.00} m（元 {hi.Y:0.00}）・体のいちばん低い所 {gap * 100:0.0} cm・最後のこまの動き {still:0.0} cm{(hang > 0 ? $"・ぶら下がる物の高さ {hang:0.00} m（体 {body:0.00} m）" : "")}{(gap >= .03f ? "。体が宙に浮いている" : "")}"; }
            Say(ok, s);
            // 裏返り：関節の近くで面が折り重なると、表が裏を向いて黒く抜けて見える。面の向きと、骨で回した点の向きを比べる
            var turned = new Dictionary<string, (float area, int n, int v, int f)>(); var ends = new Dictionary<string, float>(); var skinArea = new Dictionary<string, float>(); for (int t = 0; t < m.I.Count; t += 3) { string q = Part(m.I[t]); skinArea[q] = skinArea.GetValueOrDefault(q) + Vector3.Cross(m.V[m.I[t + 1]] - m.V[m.I[t]], m.V[m.I[t + 2]] - m.V[m.I[t]]).Length() * .5e4f; }
            for (int f = 0; f < fr.Length; f++)
            {
                var nrm = Turned(m, clip.Frames[f]); var sum = new Dictionary<string, (float area, int n, int v)>();
                for (int t = 0; t < m.I.Count; t += 3) { int a = m.I[t], b = m.I[t + 1], d = m.I[t + 2]; var g = Vector3.Cross(fr[f][b] - fr[f][a], fr[f][d] - fr[f][a]); float area = g.Length() * .5e4f; if (f == fr.Length - 1 && Min(Vector3.Dot(g, nrm[a]), Min(Vector3.Dot(g, nrm[b]), Vector3.Dot(g, nrm[d]))) < 0) ends[Part(a)] = ends.GetValueOrDefault(Part(a)) + area; /* 止まった姿は長く見えるので、角だけ裏返る所も数える */ if (Vector3.Dot(g, nrm[a] + nrm[b] + nrm[d]) >= 0) continue; if (area < .02f) continue; var x = sum.GetValueOrDefault(Part(a)); sum[Part(a)] = (x.area + area, x.n + 1, x.n == 0 ? a : x.v); }
                foreach (var (part, x) in sum) if (x.area > turned.GetValueOrDefault(part).area) turned[part] = (x.area, x.n, x.v, f);
            }
            foreach (var (part, x) in turned.OrderByDescending(q => q.Value.area)) { float share = x.area / skinArea[part], end = k == 4 ? ends.GetValueOrDefault(part) / skinArea[part] : 0; if (share > .002f || end > .0005f) Say(share < .02f && end < .003f || c.Pieces.Any(q => q.Name == part && q.Folds), $"　 裏返り {part}：{x.area:0} cm2＝部品の {share:P1}（{x.f / clip.Fps:0.00} 秒目、基準の位置 {m.V[x.v].X:0.00},{m.V[x.v].Y:0.00},{m.V[x.v].Z:0.00}）{(k == 4 ? $"・倒れた最後 {end:P1}" : "")}"); }
            // 伸びすぎは部品ごとに数える。体全体の割合だけ見ると、1 つの部品の大きな崩れを見のがす
            var far = new Dictionary<string, (int all, int two, int three, float worst, int v, int f)>();
            for (int e = 0; e < edges.Length; e++)
            {
                int a = vof[edges[e].Item1], b = vof[edges[e].Item2]; float mx = 0; int mf = 0; for (int f = 0; f < fr.Length; f++) { float d = Vector3.Distance(fr[f][a], fr[f][b]); if (d > mx) { mx = d; mf = f; } } string part = Part(a); var x = far.GetValueOrDefault(part); x.all++;
                float r = mx - rest[e] < .012f * Max(.6f, hi.Y) ? 1 : mx / Max(rest[e], .003f), wide = c.Rig.B[m.J[a].a].Name.StartsWith("hem") ? 2.5f : 1; /* 裾は広がる物なので、大目に見る */ if (r > 2 * wide) x.two++; if (r > 3 * wide) x.three++; if (r > x.worst) { x.worst = r; x.v = a; x.f = mf; } far[part] = x;
            }
            foreach (var (part, x) in far.OrderByDescending(q => q.Value.worst)) if (x.two > 0) Say(x.two < x.all / 100 + 3 && x.three < 4, $"　 伸びすぎ {part}：2倍を超える辺 {x.two}・3倍を超える辺 {x.three}（全部で {x.all}）、最大 {x.worst:0.0} 倍（{x.f / clip.Fps:0.00} 秒目、{c.Rig.B[m.J[x.v].a].Name}・{c.Rig.B[m.J[x.v].b].Name}、基準の位置 {m.V[x.v].X:0.00},{m.V[x.v].Y:0.00},{m.V[x.v].Z:0.00}）");
        }
        Console.WriteLine(bad == 0 ? "すべて合格" : $"直す所 {bad} 件"); return bad;
    }
    /// <summary>攻撃の 0.2 秒目に、骨の位置が待機からどれだけ動いたか（高さとの比）。武器の先は、骨ではないので入らない。</summary>
    static (float hand, float head) Jump(Creature c, Clip k, float h) { var a = k.Frames[0].World(); var b = k.Frames[Math.Min(6, k.Frames.Count - 1)].World(); float x = 0, y = 0; for (int i = 1; i < a.Length; i++) { float d = Vector3.Distance(a[i].p, b[i].p) / h; x = Max(x, d); if (c.Rig.B[i].Name == "head") y = d; } return (x, y); }
    static float Bend(Vector3[] a, Vector3[] b, Vector3[] c) { float d = 0; for (int i = 0; i < a.Length; i += 3) d = Max(d, (a[i] + c[i] - 2 * b[i]).Length()); return d * 100; }
    /// <summary>部品ごとの面の数・塊の数・切り分けの枚数と、元の式の面からのずれ。消えた所やちぎれた所は、ずれの大きい割合に出る。</summary>
    static void Pieces(Creature c)
    {
        foreach (var g in c.Pieces.GroupBy(p => p.Name)) { var p = g.First(); int tris = p.Low.I.Count / 3, charts = p.Charts.Count, n = g.Sum(q => q.Count); var (mid, max, lost) = Miss(p, Max(p.Low.Cell * 1.5f, c.Err * 5)); var (jag, rim) = Jag(p.Low); Say(lost < .01f && charts <= 300 && (jag < 8 || jag < rim / 10 || !p.Shape.Keen && p.Shape.Grid == null), $"　 部品 {p.Name}{(n > 1 ? $"×{n}" : "")}：{tris} 面・塊 {Mesher.Lumps(p.Low)}・切り分け {charts} 枚・画像 {g.Sum(q => q.Share):P0}・元の形とのずれ ふつう {mid * 1000:0.0} 最大 {max * 1000:0.0} mm・欠けた所 {lost:P1}{(jag > 0 ? $"・縁のぎざぎざ {jag}（角の点 {rim}）" : "")}"); }
    }
    /// <summary>角の線がのこぎりのように折れている所を数える。となり合う 2 点が、逆の向きへ 30 度を超えて曲がっていれば 1 つ。</summary>
    internal static (int jag, int rim) Jag(Solid s)
    {
        var fn = new Dictionary<(int, int), Vector3>(); var next = new Dictionary<int, List<int>>(); Vector3 N(int t) { var n = Vector3.Cross(s.V[s.I[t + 1]] - s.V[s.I[t]], s.V[s.I[t + 2]] - s.V[s.I[t]]); return n.LengthSquared() > 1e-20f ? Vector3.Normalize(n) : Vector3.Zero; }
        for (int k = 0; k < s.I.Count; k++) { int a = s.I[k], b = s.I[k / 3 * 3 + (k + 1) % 3]; var n = N(k / 3 * 3); if (!fn.Remove((b, a), out var o)) { fn[(a, b)] = n; continue; } if (n == Vector3.Zero || o == Vector3.Zero || Vector3.Dot(n, o) > .17f) continue; void Add(int x, int y) { if (!next.TryGetValue(x, out var l)) next[x] = l = new(); l.Add(y); } Add(a, b); Add(b, a); }
        Vector3 Turn(int v, int from, int to) { var x = Vector3.Normalize(s.V[v] - s.V[from]); var y = Vector3.Normalize(s.V[to] - s.V[v]); return Vector3.Dot(x, y) < .87f ? Vector3.Cross(x, y) : default; }
        int jag = 0; foreach (var (v, l) in next) { if (l.Count != 2) continue; foreach (int u in l) { if (u < v || !next.TryGetValue(u, out var m) || m.Count != 2) continue; int a = l[0] == u ? l[1] : l[0], b = m[0] == v ? m[1] : m[0]; if (Vector3.Dot(Turn(v, a, u), Turn(u, v, b)) < 0) jag++; } } return (jag, next.Count);
    }
    static (float mid, float max, float lost) Miss(Piece p, float limit)
    {
        var rnd = new Random(5); var s = p.Shape; var on = new List<Vector3>(); for (int i = 0; i < 40000 && on.Count < 1500; i++) { var q = s.Lo + (s.Hi - s.Lo) * new Vector3(rnd.NextSingle(), rnd.NextSingle(), rnd.NextSingle()); for (int k = 0; k < 8 && Abs(s.F(q)) > 2e-4f; k++) q -= Sdf.Grad(s.F, q, .0005f) * s.F(q); if (Abs(s.F(q)) > 3e-4f) continue; var n = Sdf.Grad(s.F, q, .0005f) * .0006f; if (s.F(q + n) > 0 && s.F(q - n) < 0) on.Add(q); } if (on.Count == 0) return default;
        var V = p.Low.V; var I = p.Low.I; var d = new float[on.Count]; Parallel.For(0, d.Length, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => { float b = 9; for (int t = 0; t < I.Count; t += 3) b = Min(b, Tri(on[i], V[I[t]], V[I[t + 1]], V[I[t + 2]], b)); d[i] = b; }); Array.Sort(d); return (d[d.Length / 2], d[^1], d.Count(x => x > limit) / (float)d.Length);
    }
    static float Tri(Vector3 p, Vector3 a, Vector3 b, Vector3 c, float best)
    {
        var lo = Vector3.Min(a, Vector3.Min(b, c)); var hi = Vector3.Max(a, Vector3.Max(b, c)); if (Vector3.Max(Vector3.Max(lo - p, p - hi), Vector3.Zero).LengthSquared() > best * best) return best; var n = Vector3.Cross(b - a, c - a); if (Vector3.Dot(Vector3.Cross(b - a, p - a), n) >= 0 && Vector3.Dot(Vector3.Cross(c - b, p - b), n) >= 0 && Vector3.Dot(Vector3.Cross(a - c, p - c), n) >= 0) return Abs(Vector3.Dot(p - a, n)) / Max(1e-12f, n.Length());
        static float E(Vector3 p, Vector3 a, Vector3 b) { var ab = b - a; return Vector3.Distance(p, a + ab * Math.Clamp(Vector3.Dot(p - a, ab) / Max(1e-12f, ab.LengthSquared()), 0, 1)); } return Min(E(p, a, b), Min(E(p, b, c), E(p, c, a)));
    }
    static void Uv(Mesh m, int nt, List<string> of)
    {
        const int S = 1024; var n = new int[S * S]; var who = new Dictionary<string, int>(); var seen = new HashSet<(Vector2, Vector2, Vector2)>(); int over = 0, used = 0;
        for (int t = 0; t < nt; t++) { Vector2 a = m.T[m.I[t * 3]], b = m.T[m.I[t * 3 + 1]], c = m.T[m.I[t * 3 + 2]]; if (a.Y < b.Y || a.Y == b.Y && a.X < b.X) { } var k = new[] { a, b, c }.OrderBy(p => p.X).ThenBy(p => p.Y).ToArray(); if (!seen.Add((k[0], k[1], k[2]))) continue; a *= S; b *= S; c *= S; float X(Vector2 p, Vector2 q, float x, float y) => (q.X - p.X) * (y - p.Y) - (q.Y - p.Y) * (x - p.X); for (int y = Math.Max(0, (int)Min(a.Y, Min(b.Y, c.Y))); y <= Math.Min(S - 1, (int)Max(a.Y, Max(b.Y, c.Y))); y++) for (int x = Math.Max(0, (int)Min(a.X, Min(b.X, c.X))); x <= Math.Min(S - 1, (int)Max(a.X, Max(b.X, c.X))); x++) { float p = x + .513f, q = y + .487f, e0 = X(a, b, p, q), e1 = X(b, c, p, q), e2 = X(c, a, p, q); if (e0 > .01f && e1 > .01f && e2 > .01f || e0 < -.01f && e1 < -.01f && e2 < -.01f) { ref int o = ref n[y * S + x]; if (o == 0) { used++; o = t + 1; } else { over++; if (of.Count > 0) { string a0 = of[m.I[(o - 1) * 3]], b0 = of[m.I[t * 3]], key = a0 == b0 ? a0 : a0 + "と" + b0; who[key] = who.GetValueOrDefault(key) + 1; } } } } }
        Say(over <= 50 || m.Tan.Count == 0, $"画像の重なり {over} 点・使用率 {used * 100f / (S * S):0}%{(over > 0 && who.Count > 0 ? "（" + string.Join("・", who.OrderByDescending(x => x.Value).Take(4).Select(x => $"{x.Key} {x.Value}")) + "）" : "")}");
    }
    static Vector3[] Turned(Mesh m, Pose pose) { var w = pose.World(); return m.N.Select((n, i) => { var (a, b, c, d) = m.J[i]; var k = m.Wt[i]; return Vector3.Transform(n, w[a].q) * k.X + Vector3.Transform(n, w[b].q) * k.Y + Vector3.Transform(n, w[c].q) * k.Z + Vector3.Transform(n, w[d].q) * k.W; }).ToArray(); }
    /// <summary>姿勢を当てた点の位置。</summary>
    public static Vector3[] Skin(Mesh m, Rig rig, Pose pose)
    {
        var w = pose.World(); var r = new Vector3[m.V.Count]; var M = w.Select((x, i) => Matrix4x4.CreateTranslation(-rig.B[i].Pos) * Matrix4x4.CreateFromQuaternion(x.q) * Matrix4x4.CreateTranslation(x.p)).ToArray();
        for (int i = 0; i < r.Length; i++) { var (a, b, c, d) = m.J[i]; var k = m.Wt[i]; var v = m.V[i]; var s = Vector3.Transform(v, M[a]) * k.X; if (k.Y > 0) s += Vector3.Transform(v, M[b]) * k.Y; if (k.Z > 0) s += Vector3.Transform(v, M[c]) * k.Z; if (k.W > 0) s += Vector3.Transform(v, M[d]) * k.W; r[i] = s; } return r;
    }
}
