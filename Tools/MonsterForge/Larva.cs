using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ルーバ（017）。細い 2 本足で立つ、白くふくれた幼虫。前の 2 本の茶色い弧の間が縦に裂けて口になる。</summary>
public static class Larva
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 milk = new(.90f, .87f, .77f), shade = new(.42f, .36f, .33f), brown = new(.62f, .29f, .02f), dark = new(.09f, .025f, .012f);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .92f, 0), .42f); rig.Add("mid", "body", V(0, 1.25f, 0), .40f); rig.Add("top", "mid", V(0, 1.62f, 0), .28f, V(0, 1.98f, 0)); rig.Add("lip_l", "mid", V(.24f, 1.27f, .40f), .05f, V(.02f, 1.27f, .52f)); rig.Add("lip_r", "mid", V(-.24f, 1.27f, .40f), .05f, V(-.02f, 1.27f, .52f));
        var c = new Critter { Attack = Hit.Bite, Fall = Drop.Belly, Weight = .8f, Cycle = .7f, Lift = .08f, Reach = .4f }; Vector3 H = V(.27f, .66f, .03f), K = V(.41f, .42f, .10f), A = V(.38f, .10f, .0f), T = V(.40f, .035f, .15f); c.Legs(rig, "a", "body", H, K, A, T, .035f, 0);
        c.Extra = (p, n, u, t) => { float w = n is "Idle" or "Walk" ? 2 * PI * u : 0, beat = 1, open = n == "Attack" ? Props.Bell(t, .10f, .30f, .40f, .80f) : n == "Death" ? .35f * Sdf.Smooth(.3f, .8f, t) : 0, hit = n == "Hurt" ? Props.Bell(t, 0, .07f, .10f, .48f) : 0; void R(string b, Quaternion q) => p.R[rig[b]] = q * p.R[rig[b]]; float m = n == "Walk" ? 2.2f : 1; R("mid", Props.Rx(beat * 1.5f * m * Sin(w) + 12 * open - 12 * hit) * Props.Rz(beat * 1.6f * m * Sin(w + 1))); R("top", Props.Rx(beat * 2.5f * m * Sin(w - 1) + 16 * open - 18 * hit) * Props.Rz(beat * 2.2f * m * Sin(w) + 10 * hit * Sin(t * 40))); R("lip_l", Props.Ry(64 * open)); R("lip_r", Props.Ry(-64 * open)); };
        var b = new Builder("Larva", rig, 17500) { AoSize = .20f }; var plain = Join(.18f, Egg(V(0, 1.02f, 0), V(.60f, .44f, .50f)), Egg(V(0, 1.35f, 0), V(.50f, .42f, .44f)), Egg(V(0, 1.68f, 0), V(.32f, .31f, .30f))); float Rings(Vector3 p) => Abs(Sin((p.Y + .05f * p.Z) * PI / .175f)); var o = V(0, 1.27f, .36f); var hole = V(.235f, .375f, .40f);
        var sack = plain.Bump(.030f, p => .028f * Sqrt(Rings(p)) - .014f); // 下の縁の垂れたひだと、いぼ足
        sack = sack.Add(Join(0, Enumerable.Range(0, 14).Select(i => { float a = i * 2 * PI / 14; float l = .07f + .05f * Abs(Sin(i * 2.3f)); return Rod((V(.43f * Sin(a), .80f, .36f * Cos(a)), .10f), (V(.47f * Sin(a), .68f, .39f * Cos(a)), .075f), (V(.46f * Sin(a), .68f - l, .38f * Cos(a)), .030f)); }).ToArray()), .05f).Cut(Egg(o, hole), .02f);
        var leg = Join(.02f, Rod((H + V(-.03f, .05f, 0), .075f), (Vector3.Lerp(H, K, .5f), .036f), (K, .044f)), Rod((K, .042f), (Vector3.Lerp(K, A, .5f), .027f), (A, .036f)), Egg(V(.39f, .055f, .06f), V(.072f, .055f, .115f))); var skin = Slime(milk, shade, .12f).Also(s => .002f * s.Fbm(.03f, 3), (s, t) => { float organ = Step(.10f, .5f, s.Fbm(.20f, 4, 7)) * Step(.6f, .9f, s.P.Y); t.Color = Mix(milk, shade, .32f * organ + .5f * (1 - s.Ao) + .45f * Step(.45f, .1f, Rings(s.P)) * Step(.72f, .85f, s.P.Y)); t.Color = Mix(t.Color, new(.55f, .20f, .20f), .35f * Veins(s.P, .13f, 14, 2)); t.Color = Mix(t.Color, new(1, .98f, .92f), .5f * Step(.4f, .9f, s.Up)); t.Rough = .26f; t.Glow = 0; return t; });
        b.Add("body", sack.Add(leg.Both(), .035f), skin, "* !lip*"); b.Add("maw", plain.Grow(-.12f).And(Egg(o + V(0, 0, -.03f), hole * 1.25f)), Flat(new(.05f, .006f, .012f), .4f), "mid").Max = 400;
        // 弧：殻のように硬い、盛り上がった 2 本の線
        Vector3 P(float a, float k = 1, float lift = 0) => plain.Front(hole.X * k * Sin(a), o.Y + hole.Y * k * Cos(a), -lift); foreach (int s in new[] { 1, -1 }) { b.Add("arc", Rod(Enumerable.Range(0, 11).Select(i => (P(s * (.38f + 2.35f * i / 10), 1.06f, .012f), .014f + .026f * Sin(PI * (i + .5f) / 11))).ToArray()), Chitin(brown, dark, .25f), "mid lip_" + (s > 0 ? "l" : "r")).Weight = _ => new() { (rig["mid"], 1) }; b.Add("lip", plain.Grow(.004f).Shell(.035f).And(Egg(o, hole * 1.05f)).And(Box(V(.25f * s + .0015f * s, 1.27f, .3f), V(.25f, .6f, .5f))).Bump(.008f, p => .007f * Sin(p.X * 95 + 3 * Sin(p.Y * 9))), skin.Also(null, (q, t) => { t.Color = Mix(t.Color, new(.55f, .28f, .20f), .6f * Step(.05f, .0f, Abs(q.P.X)) + .25f * Step(.0f, -.7f, Sin(q.P.X * 95 + 3 * Sin(q.P.Y * 9)))); return t; }), "lip_" + (s > 0 ? "l" : "r")).Max = 900; }
        for (int i = 0; i < 22; i++) { float a = i * 2 * PI / 22 + .1f; var at = P(a, .86f, -.08f); b.Add("tooth", Horn(at, at + V(-.03f * Sin(a), -.05f * Cos(a), -.005f), at + V(-.085f * Sin(a), -.13f * Cos(a), -.02f), .013f), Fang(new(.93f, .88f, .72f), new(.45f, .28f, .15f), .12f), "mid").Max = 40; }
        return b.Make(size, (r, m) => c.Clips("Larva", r, m));
    }
}
