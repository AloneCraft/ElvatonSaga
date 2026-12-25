using System.Numerics;
using static System.MathF;

namespace MonsterForge;

public static partial class Edda
{
    public sealed class Model { public List<Mesh> Parts = new(); public Rig Rig = new(); public int Body, Head; public int[] Spine; public int[][] Hang; public Vector3[] HangOut; }
    /// <summary>宙に浮く高さ。形は首の付け根を y=0.27 に置いて作り、最後にこの分だけ持ち上げる。</summary>
    const float Lift = .02f;
    const int Chains = 8;                               // 髪を揺らす骨の列（頭のまわりに 8 列、1 列 3 本）
    static readonly float[] HangY = { .47f, .32f, .19f }, SpineY = { .245f, .185f, .125f, .068f };

    /// <summary>元のドット絵（桃紫の長い髪・白い顔・細めた目・大きな笑い・首の下の骨）に合わせて組み立てる。顔だけ Tripo の形を使う。</summary>
    public static Model Build(Mesh src, int hairTexture = 2048)
    {
        var md = new Model(); var rig = md.Rig; int root = rig.Add("root", -1, Vector3.Zero), body = md.Body = rig.Add("body", root, new(Cx, .27f, 0)), head = md.Head = rig.Add("head", body, new(Cx, .31f, .02f));
        md.Spine = new int[4]; for (int i = 0; i < 4; i++) md.Spine[i] = rig.Add($"spine_{"abcd"[i]}", i == 0 ? body : md.Spine[i - 1], SpineAt(SpineY[i]));
        md.HangOut = Enumerable.Range(0, Chains).Select(i => { float a = (i + .5f) / Chains * 2 * PI; return new Vector3(Sin(a), 0, Cos(a)); }).ToArray();
        md.Hang = md.HangOut.Select((o, i) => { var b = new int[3]; for (int k = 0; k < 3; k++) b[k] = rig.Add($"hair{i + 1}_{"abc"[k]}", k == 0 ? head : b[k - 1], new Vector3(Cx, HangY[k], -.03f) + o * (.17f + .03f * k)); return b; }).ToArray();

        // 顔。目を細め、まぶたの色を付け、首をぎざぎざに切る
        var cls = Classify(src); static float Cut(Vector3 p) => .272f + .020f * Sdf.Fbm(new(p.X * 38, 3, p.Z * 38), 3) + .010f * Sin(Atan2(p.X - Cx, p.Z) * 9);
        var skin = Extract(src, i => cls[i] == Part.Skin && src.V[src.I[i * 3]].Y < .672f && Enumerable.Range(0, 3).All(e => { var v = src.V[src.I[i * 3 + e]]; return v.Y > Cut(v) - .012f && (v.Y > .33f || Abs(v.X - Cx) < .066f + .7f * Max(0, v.Y - .285f)); }), 900); skin.Name = "Skin"; var eyes = new[] { FromImage(452, 430), FromImage(574, 430) };
        for (int i = 0; i < skin.V.Count; i++)
        {
            var v = skin.V[i]; float glow = 0, shade = 0; if (v.Z > .02f) foreach (var e in eyes)
            {
                float side = e.X > Cx ? 1 : -1, dx = (v.X - e.X) * side, dy = v.Y - e.Y; glow = Max(glow, Sdf.Smooth(.030f, .012f, new Vector2(dx, dy).Length())); float up = dy - .004f - dx * .22f; // 目尻へ向けてはね上がる色
                shade = Max(shade, Sdf.Smooth(-.012f, .008f, up) * Sdf.Smooth(.040f, .012f, up) * Sdf.Smooth(-.036f, -.012f, dx) * Sdf.Smooth(.060f, .030f, dx));
                float k = Exp(-dx * dx / (.036f * .036f)) * Exp(-dy * dy / (.021f * .021f)); v.Y += -dy * .62f * k + (dx * .10f + .002f) * k;
            }
            skin.V[i] = v; float h = Sdf.Smooth(.255f, .31f, v.Y); Put(skin, new() { (head, h), (body, 1 - h) }); skin.C.Add(new(glow, shade, v.Z > .02f ? Sdf.Smooth(.612f, .638f, v.Y) : 1, 1));
        }
        skin.Mat = new Mat { Name = "ElderSkin", Base = src.Mat.Base, Normal = src.Mat.Normal, Rough = src.Mat.Rough };

        // 首の下の骨と、ちぎれた肉
        var bones = Bones(); foreach (var v in bones.V) { int s = 3; while (s > 0 && v.Y > SpineY[s]) s--; float hi = s == 0 ? .275f : SpineY[s - 1]; float k = Sdf.Smooth(hi, SpineY[s], v.Y) * .5f + .5f; Put(bones, v.Y > .272f ? new() { (body, 1) } : new() { (md.Spine[s], k), (s == 0 ? body : md.Spine[s - 1], 1 - k) }); }

        // 髪。頭のまわりの角度と高さで、揺れる骨へ割り振る
        ((int, int, int, int), Vector4) HairSkin(Vector3 p)
        {
            float f1 = Sdf.Smooth(.55f, .40f, p.Y), f2 = Sdf.Smooth(.38f, .26f, p.Y), f3 = Sdf.Smooth(.25f, .12f, p.Y); var o = new Vector2(p.X - Cx, p.Z + .03f); f1 *= Sdf.Smooth(.02f, .12f, o.Length());
            float a = Atan2(o.X, o.Y) / (2 * PI) * Chains - .5f; a -= Floor(a / Chains) * Chains; int i0 = (int)a % Chains, i1 = (i0 + 1) % Chains; float fr = Sdf.Smooth(0, 1, a - Floor(a)); var w = new List<(int, float)> { (head, 1 - f1) };
            foreach (var (c, s) in new[] { (i0, 1 - fr), (i1, fr) }) { w.Add((md.Hang[c][0], s * f1 * (1 - f2))); w.Add((md.Hang[c][1], s * f1 * f2 * (1 - f3))); w.Add((md.Hang[c][2], s * f1 * f2 * f3)); }
            return Four(w);
        }
        var under = UnderHair(); foreach (var v in under.V) { var (j, w) = HairSkin(v); under.J.Add(j); under.Wt.Add(w); }
        var cards = Cards(Locks(), new Mat { Name = "ElderHair", Base = StrandTexture(hairTexture), AlphaTest = true, TwoSided = true, Roughness = .45f }, HairSkin);
        md.Parts.AddRange(new[] { skin, bones, under, cards }); var up1 = Vector3.UnitY * Lift; foreach (var m in md.Parts) for (int i = 0; i < m.V.Count; i++) m.V[i] += up1; foreach (var b in rig.B.Skip(1)) b.Pos += up1; foreach (var m in md.Parts) for (int i = 0; i < m.V.Count; i++) if (m.V[i].Y < .006f) m.V[i] = m.V[i] with { Y = .006f + m.V[i].Y * .03f }; return md;   // 地面より下になる髪は、地面に沿って広げる
    }

    /// <summary>背骨の中心線。首から下へ、しっぽのようにゆるく曲がる。</summary>
    static Vector3 SpineAt(float y) { float t = (.28f - y) / .27f; return new(Cx, y, .008f - .020f * Sin(t * 2.6f) + .030f * t * t * t); }

    /// <summary>首の下に残った背骨 8 つ・折れた鎖骨・垂れた肋骨と、ちぎれた肉。</summary>
    static Mesh Bones()
    {
        const int n = 8; var vert = Enumerable.Range(0, n).Select(i => { float t = i / (n - 1f), y = .262f - .245f * (t * 1.18f - .18f * t * t); var c = SpineAt(y); var tg = Vector3.Normalize(SpineAt(y + .004f) - SpineAt(y - .004f)); return (c, tg, bk: Vector3.Normalize(-Vector3.UnitZ - tg * Vector3.Dot(-Vector3.UnitZ, tg)), r: .0240f - .0095f * t, h01: t); }).ToArray();
        var ribs = new List<(Vector3[] p, float r0, float r1)>(); foreach (float s in new[] { 1f, -1 })
        {
            Vector3 Q(float x, float y, float z) => new(Cx + s * x, y, z); float j = s > 0 ? 0 : .012f;               // 左右を少しずらして折れた感じにする
            ribs.Add((new[] { Q(.014f, .236f, .012f), Q(.046f, .222f, .040f), Q(.082f, .228f, .046f), Q(.112f - j, .250f, .030f) }, .0082f, .0058f)); ribs.Add((new[] { Q(.012f, .196f, -.004f), Q(.044f, .194f, .012f), Q(.064f, .165f, .030f), Q(.062f, .118f + j, .036f) }, .0068f, .0042f)); ribs.Add((new[] { Q(.010f, .150f, -.012f), Q(.034f, .146f, .000f), Q(.047f, .122f, .012f), Q(.044f, .092f - j, .016f) }, .0056f, .0034f));
        }
        static float Rib(Vector3 p, Vector3[] k, float a, float b) { float d = 1e9f; const int m = 10; var q0 = k[0]; for (int i = 1; i <= m; i++) { var q1 = Catmull(k, i / (float)m); d = Min(d, Sdf.Cap(p, q0, q1, a + (b - a) * (i - 1) / m, a + (b - a) * i / m)); q0 = q1; } return d; }
        float Bone(Vector3 p)
        {
            float d = 1e9f; foreach (var (c, tg, bk, r, h01) in vert)
            {
                var q = p - c; if (q.LengthSquared() > .0064f) continue; float h = Vector3.Dot(q, tg), z = Vector3.Dot(q, bk), x = Vector3.Dot(q, Vector3.Cross(tg, bk)); float hh = r * (.62f + .10f * h01), waist = r * (.84f + .16f * Min(1, h * h / (hh * hh))); float ring = Sqrt(x * x + z * z) - waist; float b = Sdf.SMax(ring, Abs(h) - hh, r * .30f);
                b = Sdf.SMin(b, Sdf.Cap(p, c + bk * r * .7f, c + bk * r * 2.15f - tg * r * .75f, r * .34f, r * .17f), r * .4f); foreach (float s in new[] { 1f, -1 }) { var sd = Vector3.Cross(tg, bk) * s; b = Sdf.SMin(b, Sdf.Cap(p, c + sd * r * .7f + bk * r * .4f, c + sd * r * 1.85f + bk * r * .55f - tg * r * .22f, r * .33f, r * .20f), r * .35f); }
                d = Min(d, b);
            }
            foreach (var (k, a, b) in ribs) d = Sdf.SMin(d, Rib(p, k, a, b), .006f); return d + .0014f * Sdf.Fbm(p * 210, 3) + .0030f * Max(0, Sdf.Noise(p * 90) - .1f);
        }
        var strips = new List<(Vector3 a, Vector3 b, float r)>(); var rnd = new Random(4); for (int i = 0; i < 13; i++) { float an = i * 2.399f, rr = .014f + .036f * rnd.NextSingle(), l = .025f + .060f * rnd.NextSingle(); var a = new Vector3(Cx + Sin(an) * rr, .288f, .020f + Cos(an) * rr); strips.Add((a, a + new Vector3(Sin(an) * .004f, -l, Cos(an) * .004f), .0070f)); }
        float Flesh(Vector3 p)
        {
            float d = Sdf.Ell(p, new(Cx, .300f, .022f), new(.056f, .034f, .056f)); foreach (var s in strips) d = Sdf.SMin(d, Sdf.Cap(p, s.a, s.b, s.r, .0016f), .012f);
            float disc = 1e9f; for (int i = 0; i + 1 < n; i++) disc = Min(disc, Sdf.Cap(p, vert[i].c, vert[i + 1].c, vert[i].r * .58f, vert[i + 1].r * .58f)); return Sdf.SMin(d, disc, .008f) + .0022f * Sdf.Fbm(p * 120, 3);
        }
        var m = Sdf.Surface(p => Min(Bone(p), Flesh(p)), new(Cx - .14f, -.02f, -.11f), new(Cx + .14f, .345f, .100f), .0031f); m.Name = "Bones"; m.Mat = new Mat { Name = "ElderBone", Roughness = .5f };
        for (int i = 0; i < m.V.Count; i++)
        {
            var p = m.V[i]; float b = Bone(p), f = Flesh(p), bone = Sdf.Smooth(-.0012f, .0022f, f - b), cav = Math.Clamp((Bone(p + m.N[i] * .007f) - b) / .007f, 0, 1), stain = Sdf.Smooth(-.1f, .45f, Sdf.Fbm(p * 34, 3) + Sdf.Smooth(.17f, .28f, p.Y) * .45f);
            var ivory = Vector3.Lerp(new(.80f, .73f, .66f), new(.42f, .22f, .27f), stain * .75f) * (.42f + .58f * cav); var meat = Vector3.Lerp(new(.15f, .014f, .040f), new(.30f, .035f, .075f), .5f + Sdf.Noise(p * 70)) * (.5f + .5f * cav); var c = Vector3.Lerp(meat, ivory, bone); m.C.Add(new(c, bone)); m.T.Add(new(p.X * 8 + p.Z * 8, p.Y * 8));
        }
        return m;
    }

    static ((int, int, int, int), Vector4) Four(List<(int b, float w)> w)
    {
        w = w.Where(x => x.w > .001f).OrderByDescending(x => x.w).Take(4).ToList(); float s = w.Sum(x => x.w); while (w.Count < 4) w.Add((0, 0)); return ((w[0].b, w[1].b, w[2].b, w[3].b), new Vector4(w[0].w, w[1].w, w[2].w, w[3].w) / s);
    }
    static void Put(Mesh m, List<(int b, float w)> w) { var (j, k) = Four(w); m.J.Add(j); m.Wt.Add(k); }
}
