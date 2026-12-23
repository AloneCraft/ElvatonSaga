using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ファイアアーマン（007）。黄の炎でできた人。黒く焦げた細い体が、割れ目の奥に透ける。</summary>
public static class FireMan
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.52f, .27f, .49f, .45f, .15f).Spread(16); j.Attack = Strike.SlamBoth; j.Death = Fall.Forward; j.Weight = .25f; j.Hunch = 16; j.Crouch = .08f; j.Stagger = .22f; j.HandL = V(.42f, -.66f, .42f); j.HandR = V(.40f, -.72f, .30f); j.Cycle = .7f;
        var rig = j.Build(fingers: false); Vector3 h = j.Head; for (int i = 0; i < 2; i++) rig.Add("plume" + i, i == 0 ? "head" : "plume0", V(0, 1.44f + .13f * i, -.02f - .06f * i), .06f, V(0, 1.57f + .13f * i, -.08f - .08f * i)); foreach (int s in new[] { 1, -1 }) rig.Add(s > 0 ? "cape_l" : "cape_r", "chest", V(.09f * s, 1.12f, -.12f), .09f, V(.13f * s, 1.30f, -.36f)); j.Chains.Add(new Chain("plume*") { Soft = .6f, Wag = 9 }); j.Chains.Add(new Chain("cape_l cape_r") { Soft = .6f, Wag = 9 });
        var b = new Builder("FireMan", rig, 21000) { AoSize = .10f }; Vector3 core = new(1f, .80f, .16f), edge = new(.92f, .20f, .012f), soot = new(.030f, .016f, .012f), hot = new(1, .95f, .62f); var c = V(0, 1.405f, .02f); const float K = .235f;
        var body = Folk.Muscle(j, .052f, .078f, V(.165f, .19f, .115f), .72f, .8f).Add(Folk.Hands(j, .044f, .25f, .25f).S, .02f).Add(Folk.Foot(j, .046f, 1).S.Both(), .02f); var skull = Join(.03f, Egg(c + V(0, .02f, 0), V(.092f, .115f, .108f)), Egg(c + V(0, -.07f, .035f), V(.062f, .062f, .062f))); body = body.Add(skull, .03f);
        var eyes = Egg(c + V(.036f, .010f, .100f), V(.024f, .018f, .035f)).Turn(Vector3.UnitZ, -14, c + V(.036f, .010f, .100f)).Both(); var maw = Egg(c + V(0, -.078f, .095f), V(.032f, .030f, .040f)); body = body.Cut(eyes.Tag("eye"), .008f).Cut(maw.Tag("mouth"), .008f).Bump(.02f, p => .010f * Sdf.Noise(p * V(13, 5, 13)) + .006f * Sdf.Noise(p * V(24, 9, 24)));
        // 熱い所は黄、上と後ろは赤だいだい。黒は割れ目の奥だけ
        var fire = new Stuff { Height = s => -.006f * Cracks(s, .085f, .006f, 4, .38f) + .003f * s.Noise(.03f, 3), Paint = s => { var q = s.P * V(9, 3.2f, 9); float n = Sdf.Fbm(q + V(0, 0, Sdf.Noise(q * .7f) * 2), 4), up = Step(.2f, 1.6f, s.P.Y), heat = Math.Clamp(.72f + .75f * n - .22f * up - .25f * Step(0, -.2f, s.P.Z) + .12f * s.N.Z, 0, 1); var t = Mix(edge, core, heat); t = Mix(t, hot, .55f * Step(.75f, 1, heat)); float ck = Cracks(s, .085f, .006f, 4, .38f); t = Mix(t, soot, .85f * ck); float e = Max(s.Near("eye", .006f), s.Near("mouth", .006f)); t = Mix(t, hot, e); return new(t, .7f, 1, .2f, (.42f + .40f * heat) * (1 - .9f * ck) + .5f * e); } };
        b.Add("body", body, fire, "* !plume* !cape*"); b.Focus(c + V(0, 0, .06f), .13f, 2);
        // 炎の舌
        Stuff Tongue(float len) => new() { Height = s => .0015f * s.Noise(.02f), Paint = s => { float u = Math.Clamp(s.P.Y / len + .12f * s.Noise(.05f, 2), 0, 1); var t = Mix(Mix(hot, core, Step(0, .35f, u)), edge, Step(.30f, .85f, u)); t = Mix(t, edge * .35f, .7f * Step(.88f, 1.02f, u)); return new(t, .7f, 1, .2f, .85f * (1 - .55f * u)); } };
        Shape Lick(float len, float r) => Rod((V(0, -.12f * len, 0), r * .6f), (V(0, .12f * len, .02f * len), r), (V(0, .48f * len, .05f * len), r * .72f), (V(0, .80f * len, -.04f * len), r * .34f), (V(0, len, -.12f * len), r * .05f)).Stretch(V(1, 1, .62f));
        var plain = body; var lick = b.Add("lick", Lick(.17f, .030f), Tongue(.17f), "* !plume* !cape*"); lick.Copies = Parts.Scatter(plain, .085f, p => p.Z < .06f && p.Y > .10f && p.Y < 1.30f || Abs(p.X) > .22f && p.Y > .7f || p.Y < .55f && p.Y > .10f ? 1 : 0, p => V(p.X * .25f, 1, -.55f), .42f, .010f, p => .65f + 1.1f * Abs(Sdf.Noise(p * 9)), 3, 120); lick.Max = lick.Min = 44; lick.Shade = false;
        foreach (var (at, d, l, r, bone) in new[] { (V(0, 1.47f, .02f), V(0, 1, -.35f), .30f, .062f, "plume0 plume1"), (V(.05f, 1.46f, -.01f), V(.28f, 1, -.6f), .24f, .048f, "plume0 plume1"), (V(-.05f, 1.46f, -.01f), V(-.30f, 1, -.55f), .25f, .048f, "plume0 plume1"), (V(.02f, 1.43f, -.07f), V(.05f, .6f, -1), .24f, .050f, "head plume0"), (V(.10f, 1.17f, -.10f), V(.32f, .75f, -1), .36f, .070f, "cape_l"), (V(-.10f, 1.18f, -.10f), V(-.32f, .75f, -1), .38f, .070f, "cape_r"), (V(0, 1.02f, -.10f), V(0, .7f, -1), .30f, .060f, "spine") }) b.Add("flame", Lick(l, r).Place(at, d, V(0, .2f, -1)), new Stuff { Height = s => 0, Paint = s => { float u = Math.Clamp(Vector3.Dot(s.P - at, Vector3.Normalize(d)) / l + .15f * s.Noise(.05f, 2), 0, 1); var t = Mix(core, edge, Step(.15f, .75f, u)); t = Mix(t, edge * .35f, .7f * Step(.85f, 1, u)); return new(t, .7f, 1, .2f, .85f * (1 - .55f * u)); } }, bone).Max = 260;
        return b.Make(size, (r, m) => j.Clips("FireMan", r, m));
    }
}
