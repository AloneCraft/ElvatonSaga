using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>骨がばらけて崩れ落ちる倒れ方（Fall.Crumble）。途中までは決めの姿勢で、Start 秒からは、骨 1 本ずつを固い物として床へ落とす。1 点を 2 本以上の骨へ混ぜた部品は、骨が離れると伸びるので使わない。</summary>
public sealed class Crumble
{
    /// <summary>ばらけ始める秒と、つながった骨どうしが離れてよい長さ（m）。Slack を大きくすると、散らかった山になる。</summary>
    public float Start = .24f, Slack = .035f;
    /// <summary>この数より離れた骨どうしは、ぶつかって押し合う。root の下に並ぶ岩のように、つながっていない物は 1 にする。</summary>
    public int Near = 2;
    /// <summary>つながりが切れる骨。Bones は名前（空白区切り、* 可）、At は切れる秒、Kick はその時に受ける速さ（m/秒。+X が体の左、+Z が前）。Lean は倒れる向きで、正なら上の端が Kick の向きへ、負なら下の端が先に出る（盾を表向きに落とす）。</summary>
    public sealed record Fly(string Bones, float At, Vector3 Kick, float Lean = .8f);
    public List<Fly> Drop = new() { new("head", .52f, new(-.40f, .25f, .50f)), new("held_r", .42f, new(-.7f, .2f, .2f)), new("held_l", .34f, new(1.3f, .5f, .3f), -2) };
    /// <summary>落ちる速さの倍率と、跳ね返り。</summary>
    public float Gravity = 1.25f, Bounce = .22f;

    sealed class Lump { public int Bone; public Vector3[] R, P, Old, V; public float Mass; public Vector3 C; public Quaternion Q = Quaternion.Identity; public List<int> All = new(); public Vector3 Com; public float Ball; public Vector3 BallAt; public bool Free; }
    sealed class Joint { public Lump A, B; public int Ia, Ib; public float Slack, Cut = 99; public Fly Fly; public bool Gone; }

    public void Run(Rig rig, Mesh m, Clip clip)
    {
        int nb = rig.B.Count, f0 = Math.Clamp((int)Round(Start * 30), 1, clip.Frames.Count - 2); const int Sub = 10; float dt = 1f / 30 / Sub; var use = Biped.Extremes(rig, m, Enumerable.Repeat(true, m.V.Count).ToArray()); var of = new Lump[nb];
        for (int b = 0; b < nb; b++)
        {
            if (use[b] == null) continue; var all = Enumerable.Range(0, m.V.Count).Where(v => m.J[v].a == b).ToList(); var lo = all.Select(v => m.V[v]).Aggregate(Vector3.Min); var hi = all.Select(v => m.V[v]).Aggregate(Vector3.Max); var e = hi - lo;
            // 外側の点を、散らばるように 22 個まで選ぶ
            var pick = new List<Vector3> { m.V[use[b][0]] }; while (pick.Count < Math.Min(22, use[b].Length)) pick.Add(use[b].Select(v => m.V[v]).MaxBy(v => pick.Min(q => Vector3.DistanceSquared(q, v)))); float small = Min(e.X, Min(e.Y, e.Z));
            of[b] = new Lump { Bone = b, All = all, R = pick.ToArray(), Mass = Math.Clamp(e.X * e.Y * e.Z * 60, .25f, 4), Ball = small > .11f ? small * .46f : 0, BallAt = (lo + hi) / 2 };
        }
        var joints = new List<Joint>(); int Up(int b) { int p = rig.B[b].Parent; while (p >= 0 && of[p] == null) p = rig.B[p].Parent; return p; }
        for (int b = 0; b < nb; b++)
        {
            int p = Up(b); if (of[b] == null || p < 0) continue; string n = rig.B[b].Name; bool core = n is "spine" or "chest" or "neck" || n.StartsWith("clav") || n.StartsWith("toe") || n.StartsWith("jaw") || n.StartsWith("tass"), tight = rig.B[b].Hang || n.StartsWith("jaw") || n.StartsWith("toe") || n.StartsWith("tass"); var d = Drop.Where(x => Builder.Match(x.Bones, n)).ToArray();
            // 胴の骨は 3 点でつなぎ、折れ曲がりすぎないようにする。手足は 1 点で、自由に回る
            foreach (var o in core ? new Vector3[] { new(.05f, 0, 0), new(-.03f, .02f, .05f), new(-.03f, -.02f, -.05f) } : new Vector3[] { default }) { var at = rig.B[b].Pos + o; int Put(Lump l) { l.R = l.R.Append(at).ToArray(); return l.R.Length - 1; } joints.Add(new Joint { A = of[p], B = of[b], Ia = Put(of[p]), Ib = Put(of[b]), Slack = tight ? .004f : Slack, Cut = d.Length > 0 ? d[0].At : 99, Fly = d.FirstOrDefault() }); }
        }
        var ls = of.Where(l => l != null).ToArray(); var w0 = clip.Frames[f0 - 1].World(); var w1 = clip.Frames[f0].World(); Vector3 Do((Vector3 p, Quaternion q)[] w, int b, Vector3 v) => w[b].p + Vector3.Transform(v - rig.B[b].Pos, w[b].q);
        foreach (var l in ls) { l.Com = l.R.Aggregate((a, b) => a + b) / l.R.Length; l.P = l.R.Select(v => Do(w1, l.Bone, v)).ToArray(); l.V = l.R.Select(v => (Do(w1, l.Bone, v) - Do(w0, l.Bone, v)) * 30 * .8f).ToArray(); l.R = l.R.Select(v => v - l.Com).ToArray(); l.Q = w1[l.Bone].q; l.Old = new Vector3[l.P.Length]; Fit(l); }
        int Hops(int a, int b) { int h = 0; var up = new Dictionary<int, int>(); for (int x = a; x >= 0; x = rig.B[x].Parent) up[x] = h++; h = 0; for (int x = b; x >= 0; x = rig.B[x].Parent, h++) if (up.TryGetValue(x, out int k)) return h + k; return 99; }
        var pairs = (from a in ls where a.Ball > 0 from b in ls where a != b && Hops(a.Bone, b.Bone) > Near select (a, b, far: Min(a.Ball, b.P.Min(v => Vector3.Distance(v, a.C + Vector3.Transform(a.BallAt - a.Com, a.Q)))))).ToArray(); // はじめから重なっている組は、その重なりのまま許す。押し合うと弾け飛ぶ

        for (int f = f0 + 1; f < clip.Frames.Count; f++)
        {
            for (int s = 0; s < Sub; s++)
            {
                float t = (f - 1 + (s + 1f) / Sub) / 30, end = (clip.Frames.Count - 1) / 30f, calm = Sdf.Smooth(end - .60f, end - .18f, t), keep = Exp(-dt * (.6f + 110 * calm * calm * calm));
                foreach (var j in joints) if (!j.Gone && t >= j.Cut) { j.Gone = j.B.Free = true; for (int i = 0; i < j.B.V.Length; i++) j.B.V[i] += j.Fly.Kick * (1 + j.Fly.Lean * (j.B.P[i].Y - j.B.C.Y)); foreach (var o in joints.Where(o => o.A == j.B && !o.Gone)) for (int i = 0; i < o.B.V.Length; i++) o.B.V[i] += j.Fly.Kick; }
                // 細長い骨や盾、切れて転がる頭は、立ったまま釣り合って止まりやすい。高い所ほど強く引いて寝かせる。胴だけは引かない
                float lay = 5 * Sdf.Smooth(Start + .2f, Start + .5f, t); foreach (var l in ls) { float low = l.P.Min(v => v.Y); foreach (int i in Enumerable.Range(0, l.P.Length)) l.V[i].Y -= l.Ball > 0 && !l.Free ? 0 : 9.8f * lay * (l.P[i].Y - low) * dt; }
                foreach (var l in ls) for (int i = 0; i < l.P.Length; i++) { l.Old[i] = l.P[i]; l.V[i] = l.V[i] * keep + new Vector3(0, -9.8f * Gravity * dt, 0); l.P[i] += l.V[i] * dt; }
                float open = Sdf.Smooth(Start, Start + .15f, t);
                for (int it = 0; it < 4; it++)
                {
                    foreach (var j in joints) { if (j.Gone) continue; var d = j.B.P[j.Ib] - j.A.P[j.Ia]; float len = d.Length(), over = len - j.Slack * open; if (over <= 0 || len < 1e-6f) continue; d *= over / len; float ma = j.A.Mass, mb = j.B.Mass; Shift(j.A, j.Ia, d * mb / (ma + mb)); Shift(j.B, j.Ib, -d * ma / (ma + mb)); }
                    foreach (var (a, b, far) in pairs) { var c = a.C + Vector3.Transform(a.BallAt - a.Com, a.Q); for (int i = 0; i < b.P.Length; i++) { var d = b.P[i] - c; float len = d.Length(); if (len >= far || len < 1e-5f) continue; d *= (far - len) / len * .35f; for (int k = 0; k < b.P.Length; k++) b.P[k] += d * (k == i ? 1 : .25f) * a.Mass / (a.Mass + b.Mass); for (int k = 0; k < a.P.Length; k++) a.P[k] -= d * .3f * b.Mass / (a.Mass + b.Mass); } }
                    foreach (var l in ls) { for (int i = 0; i < l.P.Length; i++) if (l.P[i].Y < 0) { var o = l.Old[i]; l.P[i] = new(l.P[i].X + (o.X - l.P[i].X) * .45f, 0, l.P[i].Z + (o.Z - l.P[i].Z) * .45f); } Fit(l); for (int i = 0; i < l.P.Length; i++) l.P[i] = l.C + Vector3.Transform(l.R[i], l.Q); }
                }
                foreach (var l in ls) for (int i = 0; i < l.P.Length; i++) { var v = (l.P[i] - l.Old[i]) / dt; if (l.P[i].Y < .004f && l.V[i].Y < -1 && calm < .1f) v.Y = Max(v.Y, -Bounce * l.V[i].Y); l.V[i] = v; }
            }
            // 骨の向きと位置へ戻す。残った床へのめり込みは、骨ごとに持ち上げる
            var pose = clip.Frames[f]; var w = pose.World(); for (int b = 0; b < nb; b++)
            {
                var par = rig.B[b].Parent; if (of[b] is not Lump l) { if (par >= 0) w[b] = (w[par].p + Vector3.Transform(rig.B[b].Pos - rig.B[par].Pos + pose.T[b], w[par].q), Quaternion.Normalize(w[par].q * pose.R[b])); continue; }
                var at = l.C + Vector3.Transform(rig.B[b].Pos - l.Com, l.Q); float low = l.All.Min(v => at.Y + Vector3.Transform(m.V[v] - rig.B[b].Pos, l.Q).Y); if (low < 0) at.Y -= low; w[b] = (at, l.Q); var (pp, pq) = par < 0 ? (Vector3.Zero, Quaternion.Identity) : w[par]; var back = Quaternion.Conjugate(pq); pose.R[b] = Quaternion.Normalize(back * l.Q); pose.T[b] = Vector3.Transform(at - pp, back) - (rig.B[b].Pos - (par < 0 ? Vector3.Zero : rig.B[par].Pos));
            }
        }
    }
    static void Shift(Lump l, int k, Vector3 d) { l.P[k] += d; for (int i = 0; i < l.P.Length; i++) if (i != k) l.P[i] += d * .3f; }
    /// <summary>ばらけた点から、形を保った時の中心と向きを求める。</summary>
    static void Fit(Lump l)
    {
        l.C = l.P.Aggregate((a, b) => a + b) / l.P.Length; Vector3 a0 = default, a1 = default, a2 = default; for (int i = 0; i < l.P.Length; i++) { var d = l.P[i] - l.C; a0 += d * l.R[i].X; a1 += d * l.R[i].Y; a2 += d * l.R[i].Z; }
        for (int it = 0; it < 6; it++) { var x = Vector3.Transform(Vector3.UnitX, l.Q); var y = Vector3.Transform(Vector3.UnitY, l.Q); var z = Vector3.Transform(Vector3.UnitZ, l.Q); var o = (Vector3.Cross(x, a0) + Vector3.Cross(y, a1) + Vector3.Cross(z, a2)) / (Abs(Vector3.Dot(x, a0) + Vector3.Dot(y, a1) + Vector3.Dot(z, a2)) + 1e-9f); float w = o.Length(); if (w < 1e-7f) break; l.Q = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(o / w, w) * l.Q); }
    }
}
