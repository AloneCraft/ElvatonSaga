using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ヒドラ（040）。黄土のうろこの樽の胴から、赤桃の蛇の首が 7 本、扇に開く。</summary>
public static class Hydra
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var k = new Kraken { Attack = Swat.Slam, Weight = .6f, Cycle = .9f, Wave = .7f, StepUp = .06f, FallTurn = V(16, 0, 0), Flatten = 1.6f, Breath = .02f }; var dn = -Vector3.UnitY; const float K = .27f; var necks = new List<Tentacle>();
        // 骨は 30 本まで。首は 2 本ずつ（先の 1 本が頭を兼ねる）、あごは 1 本ずつ、足は 1 本ずつ
        void Neck(string n, float phase, float late, params Vector3[] at) { var t = new Tentacle("head" + n, 2, .090f, .046f, V(0, -.3f, 1), 0, 1, at) { Role = Grip.Air, Cup = 0, Flat = 1, Phase = phase, Late = late, Flop = .8f }; k.Add(t); necks.Add(t); }
        Neck("c", 0, .30f, V(0, 1.02f, .05f), V(.01f, 1.24f, .15f), V(-.03f, 1.48f, .10f), V(.02f, 1.70f, .12f), V(.03f, 1.84f, .22f)); Neck("dl", .3f, .18f, V(.12f, 1.0f, .04f), V(.26f, 1.20f, .10f), V(.30f, 1.40f, .06f), V(.37f, 1.58f, .10f), V(.45f, 1.66f, .20f)); Neck("dr", .6f, .22f, V(-.12f, 1.0f, .04f), V(-.25f, 1.20f, .12f), V(-.27f, 1.42f, .06f), V(-.35f, 1.62f, .08f), V(-.46f, 1.71f, .16f)); Neck("el", .5f, .08f, V(.20f, .95f, .02f), V(.44f, 1.05f, .06f), V(.60f, 1.18f, .02f), V(.74f, 1.30f, .08f), V(.86f, 1.29f, .19f)); Neck("er", .1f, .12f, V(-.20f, .95f, .02f), V(-.44f, 1.02f, .08f), V(-.62f, 1.13f, .04f), V(-.77f, 1.21f, .10f), V(-.89f, 1.16f, .21f));
        Neck("gl", .8f, 0, V(.20f, .82f, .08f), V(.45f, .80f, .18f), V(.65f, .66f, .24f), V(.82f, .50f, .30f), V(.94f, .47f, .42f)); Neck("gr", .4f, .04f, V(-.20f, .82f, .08f), V(-.46f, .78f, .18f), V(-.66f, .62f, .22f), V(-.84f, .44f, .30f), V(-.96f, .41f, .42f));
        void Leg(string n, float r, float phase, params Vector3[] at) => k.Add(new Tentacle(n, 1, r, r * .62f, dn, 0, 1, at) { Role = Grip.Foot, Cup = 0, Flat = 1, Phase = phase, Flop = 0, Sole = .3f }); var feet = new[] { V(.46f, .070f, .44f), V(.50f, .078f, -.14f) };
        Leg("fore_l", .125f, 0, V(.22f, .42f, .14f), V(.40f, .38f, .28f), V(.45f, .20f, .36f), feet[0]); Leg("fore_r", .125f, .5f, V(-.22f, .42f, .14f), V(-.40f, .38f, .28f), V(-.45f, .20f, .36f), feet[0] with { X = -.46f }); Leg("hind_l", .14f, .5f, V(.20f, .40f, -.18f), V(.42f, .36f, -.24f), V(.48f, .18f, -.24f), feet[1]); Leg("hind_r", .14f, 0, V(-.20f, .40f, -.18f), V(-.42f, .36f, -.24f), V(-.48f, .18f, -.24f), feet[1] with { X = -.50f });
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .62f, 0), .3f); k.Bones(rig); int body = rig["body"]; var heads = new List<(string n, Vector3 at, Quaternion q)>(); foreach (var a in necks) { var tip = a.P[Tentacle.N]; float side = tip.X; var q = Quaternion.CreateFromAxisAngle(Vector3.UnitY, side * .55f) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, .16f); var d = Vector3.Transform(Vector3.UnitZ, q); var at = tip + d * .01f; heads.Add((a.Name[4..] + "1", at, q)); }
        foreach (var (n, at, q) in heads) rig.Add("jaw" + n, "head" + n, at + Vector3.Transform(V(0, -.05f * K, .04f * K), q), .02f, at + Vector3.Transform(V(0, -.16f * K, .8f * K), q));
        k.Extra = (p, clip, f, t) => { int i = 0; foreach (var (n, _, _) in heads) { int j = rig["jaw" + n]; i++; if (j < 0) continue; float o = clip switch { "Attack" => -16 * Step(0, .2f, f) - 14 * Step(.2f, .34f, f) + 30 * Step(.40f, .52f, f), "Hurt" => -20 * Sin(PI * Sqrt(f)), "Death" => 8 * Step(0, .5f, f), _ => 5 * Sin(2 * PI * f + i * 1.7f) - 5 * Sin(i * 1.7f) }; p.Rot(j, Vector3.UnitX, -o * PI / 180); } };
        var b = new Builder("Hydra", rig, 24500) { AoSize = .2f }; Vector3 red = new(.86f, .150f, .215f), wine = new(.34f, .030f, .065f), pale = new(.95f, .58f, .50f), ochre = new(.52f, .46f, .125f), moss = new(.135f, .120f, .024f), ivory = new(.80f, .74f, .56f);
        var hull = Join(.12f, Egg(V(0, .74f, -.02f), V(.36f, .42f, .32f)), Egg(V(0, .42f, -.05f), V(.34f, .26f, .34f)), Egg(V(0, .98f, .02f), V(.27f, .18f, .21f)), Tube((V(0, .42f, -.24f), .19f), (V(0, .24f, -.50f), .12f), (V(.05f, .13f, -.72f), .080f), (V(.12f, .08f, -.90f), .045f)));
        float Neckish(Spot s) { float n = 0; foreach (var a in necks) { var (t, gap, _, _) = a.Near(s.P, .3f); n = Max(n, Step(.05f, .01f, gap) * Step(.13f, .20f, t + .04f * s.Noise(.05f))); } foreach (var h in heads) n = Max(n, Step(K * 1.15f, K * .95f, Vector3.Distance(s.P, h.at + Vector3.Transform(V(0, 0, K * .5f), h.q)))); return n; }
        var big = Scales(ochre, moss, _ => -Vector3.UnitY, .080f, .5f); var fine = Scales(red, wine, _ => Vector3.UnitY, .034f, .3f).Also(null, (s, t) => { var w = k.Where(s.P); t.Color = Mix(t.Color, pale, .75f * w.On * Step(.1f, .7f, w.Down)); t.Rough = .28f; return t; });
        var hide = big.Also(null, (s, t) => { t.Color = Mix(t.Color, moss * .6f, .5f * Step(.35f, .05f, s.P.Y) + .4f * Step(.1f, .4f, s.Fbm(.2f, 3, 2))); return t; }).Over(fine, Neckish).Mouthed(K, new(.50f, .07f, .10f), wine, 0, heads.Select(h => h.n).ToArray());
        var skin = k.Skin(hull, .06f); foreach (var c in feet) skin = skin.Add(Join(.02f, new[] { -.6f, 0f, .6f }.Select(u => Limb(c with { Y = .07f }, c + V(.14f * Sin(u + .25f), -.030f, .15f * Cos(u + .25f)), .055f, .034f)).ToArray()).Both(), .03f);
        foreach (var (n, at, q) in heads) skin = skin.Add(b.Drake(at, q, K, n, hide, 16, new(.98f, .80f, .10f), .3f, 1.05f, 8, 2.0f, true), .03f);
        var w0 = k.Weights(_ => new() { (body, 1) }, hull, .30f); b.Add("body", skin.And(Box(V(0, 2, 0), V(3, 2, 3)), .01f), hide, cell: .0115f).Weight = p =>
        {
            foreach (var (n, at, q) in heads) { float z = Vector3.Dot(p - at, Vector3.Transform(Vector3.UnitZ, q)); float on = Step(K * 1.25f, K * 1.05f, Vector3.Distance(p, at + Vector3.Transform(V(0, 0, K * .5f), q))) * Step(-.05f, .04f, z); if (on <= 0) continue; var l = w0(p).Select(x => (x.bone, x.w * (1 - on))).ToList(); l.Add((rig["head" + n], on)); return l; }
            return w0(p);
        };
        foreach (var (_, at, q) in heads) b.Focus(at + Vector3.Transform(V(0, 0, K * .5f), q), .15f, 1.3f);
        return b.Make(size, (r, m) => k.Clips("Hydra", r, m));
    }
}
