using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>何体もの敵で使い回す、小さな道具。</summary>
public static class Quick
{
    /// <summary>できた 1 体をまるごと拡大する。動きの速さは変わらないので、先に型の Speed を 1/k にしておく。</summary>
    public static Creature Scaled(this Creature c, float k)
    {
        foreach (var m in c.Parts) for (int i = 0; i < m.V.Count; i++) m.V[i] *= k; foreach (var b in c.Rig.B) { b.Pos *= k; b.Radius *= k; if (b.Tip is Vector3 t) b.Tip = t * k; }
        foreach (var q in c.Clips) foreach (var p in q.Frames) for (int i = 0; i < p.T.Length; i++) p.T[i] *= k; return c;
    }
    /// <summary>+Y へ伸びる脚の節。長さ、付け根・ふくらみ・先の太さ。</summary>
    public static Shape Joint(float len, float a, float mid, float b, float bow = 0) => Join(mid * .5f, Limb(default, new(0, len * .3f, bow), a, mid), Limb(new(0, len * .3f, bow), new(0, len, 0), mid, b));
    /// <summary>細かい目が集まった虫の目。</summary>
    public static Stuff Facets(Vector3 color, float cell, float glow = 0) => new() { Height = s => -.12f * cell * Step(.12f, .02f, Cells(s.P / cell).d2 - Cells(s.P / cell).d1), Paint = s => { var c = Cells(s.P / cell); return new(color * (.55f + .5f * Step(.02f, .2f, c.d2 - c.d1)) * (.75f + .4f * s.Up), .12f, 1, .4f, glow); } };
    /// <summary>+Z へまっすぐ伸びる体。前から後ろへ z と太さを並べ、なめらかにつなぐ。両端は、太さ 0 の点を書くと丸く閉じる。</summary>
    public static Shape Bar(float y, params (float z, float r)[] k)
    {
        // 太さの 2 乗をつなぐと、端が玉にならず卵の先のように丸まる
        int n = k.Length; float Q(int i) => k[i].r * k[i].r; float Slope(int i) => i == 0 ? (Q(1) - Q(0)) / (k[1].z - k[0].z) : i == n - 1 ? (Q(i) - Q(i - 1)) / (k[i].z - k[i - 1].z) : (Q(i + 1) - Q(i - 1)) / (k[i + 1].z - k[i - 1].z); float big = k.Max(q => q.r);
        return Custom(p =>
        {
            float z = p.Z, q, s; if (z >= k[0].z) { s = Slope(0); q = Q(0) + s * (z - k[0].z); } else if (z <= k[n - 1].z) { s = Slope(n - 1); q = Q(n - 1) + s * (z - k[n - 1].z); }
            else { int i = 0; while (z < k[i + 1].z) i++; float h = k[i + 1].z - k[i].z, t = (z - k[i].z) / h, a = Q(i), b = Q(i + 1), u = Slope(i) * h, v = Slope(i + 1) * h; q = a + t * (u + t * (3 * (b - a) - 2 * u - v + t * (2 * (a - b) + u + v))); s = (u + t * (2 * (3 * (b - a) - 2 * u - v) + 3 * t * (2 * (a - b) + u + v))) / h; }
            float x = p.X, w = p.Y - y, r2 = x * x + w * w; return (r2 - q) / Sqrt(4 * Max(r2, .02f * big * big) + s * s);
        }, new(-big * 1.2f, y - big * 1.2f, k[n - 1].z - .02f), new(big * 1.2f, y + big * 1.2f, k[0].z + .02f));
    }
    /// <summary>並べた点から、z での太さを読む。</summary>
    public static float At(float z, params (float z, float r)[] k) { if (z >= k[0].z) return k[0].r; for (int i = 0; i + 1 < k.Length; i++) if (z >= k[i + 1].z) { float t = (k[i].z - z) / (k[i].z - k[i + 1].z); return k[i].r + (k[i + 1].r - k[i].r) * t * t * (3 - 2 * t); } return k[^1].r; }
    /// <summary>とかげ・蛙のように広く開いた足先を、足の骨 1 本へまとめる。型の割り当てのままだと、離れた指が体に引かれて伸びる。r は足先の広がり（m）。</summary>
    public static Func<Vector3, List<(int bone, float w)>> Feet(this Func<Vector3, List<(int bone, float w)>> skin, Rig rig, Quadruped q, float r) => p =>
    {
        foreach (var (l, name) in new[] { (q.Fore, "paw"), (q.Hind, "foot") }) { var c = l.Ball with { X = l.Ball.X * (p.X < 0 ? -1 : 1) }; float k = Step(l.Ankle.Y * 1.15f, l.Ankle.Y * .55f, p.Y) * Step(r * 1.5f, r, new Vector2(p.X - c.X, p.Z - c.Z).Length()); if (k <= 0) continue; var o = skin(p).Select(x => (x.bone, x.w * (1 - k))).ToList(); o.Add((rig[name + (p.X < 0 ? "_r" : "_l")], k)); return o; }
        return skin(p);
    };
    /// <summary>太った体の横腹が脚の骨に引かれないよう、脚を除いた体 hull の面の上では、脚の割り当てを背骨へ戻す。soft は移り変わる幅（m）。</summary>
    public static Func<Vector3, List<(int bone, float w)>> Hull(this Func<Vector3, List<(int bone, float w)>> skin, Rig rig, Quadruped q, Shape hull, float soft)
    {
        var leg = rig.B.Select((x, i) => (x.Name, i)).Where(x => new[] { "arm", "fore", "paw", "claw", "thigh", "shin", "foot", "toe" }.Any(n => x.Name == n + "_l" || x.Name == n + "_r")).Select(x => x.i).ToHashSet(); int a = rig["pelvis"], b = rig["chest"];
        return p => { var o = skin(p); float on = Step(soft, soft * .1f, hull.F(p)); if (on <= 0) return o; float back = o.Where(x => leg.Contains(x.bone)).Sum(x => x.w) * on; if (back <= 0) return o; var l = o.Select(x => leg.Contains(x.bone) ? (x.bone, x.w * (1 - on)) : x).ToList(); float k = Step(q.Pelvis.Z, q.Chest.Z, p.Z); l.Add((a, back * (1 - k))); l.Add((b, back * k)); return l; };
    }
    /// <summary>輪切りの溝からの近さ（1 が溝の底）。</summary>
    /// <summary>前（＋Z）から見て、形の表面に最初に当たる点。顔の目・口・模様を置くのに使う。</summary>
    public static Vector3 Front(this Shape s, float x, float y, float sink = 0) { float z = s.Hi.Z + .05f; for (int i = 0; i < 90 && z > s.Lo.Z; i++) { float d = s.F(new(x, y, z)); if (d < .0005f) break; z -= Max(d * .7f, .0005f); } return new(x, y, z - sink); }
    public static float Groove(float z, float half, params float[] at) { float k = 0; foreach (float a in at) k = Max(k, Step(half, 0, Abs(z - a))); return k; }
}

public static class Stones
{
    /// <summary>割れた岩 1 個。乱数の向きの平らな面で囲む。r は（横, 縦, 前後）の半径、seed で形が変わる。</summary>
    public static Shape Stone(Vector3 c, Vector3 r, int seed, float round = .012f, int faces = 15)
    {
        var rnd = new Random(seed * 977 + 13); var n = new Vector3[faces]; var h = new float[faces]; for (int i = 0; i < faces; i++) { float y = 1 - 2 * (i + .5f) / faces, a = i * 2.39996f + (float)rnd.NextDouble() * .7f, k = Sqrt(1 - y * y); n[i] = Vector3.Normalize(new Vector3(Cos(a) * k, y, Sin(a) * k) + .28f * new Vector3((float)rnd.NextDouble() - .5f, (float)rnd.NextDouble() - .5f, (float)rnd.NextDouble() - .5f)); h[i] = .80f + .22f * (float)rnd.NextDouble(); }
        float m = Min(r.X, Min(r.Y, r.Z)); return Custom(p => { var q = (p - c) / r; float d = -9; for (int i = 0; i < faces; i++) d = Sdf.SMax(d, Vector3.Dot(q, n[i]) - h[i], round / m); return d * m * .8f; }, c - r * 1.35f, c + r * 1.35f);
    }
}
