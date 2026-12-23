using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ノスフェラトゥ（061）。青い擦り切れた衣をまとい、長い爪の手を前へ伸ばす、禿げ頭の青白い吸血鬼。</summary>
public static class Nosferatu
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 navy = new(.045f, .115f, .29f), night = new(.010f, .022f, .070f), sky = new(.17f, .42f, .92f), pale = new(.80f, .82f, .80f), gray = new(.34f, .36f, .44f);
        var g = new Gown { Head = V(0, 1.47f, .20f), Shoulder = V(.18f, 1.27f, .05f), ElbowR = V(.31f, 1.16f, .25f), WristR = V(.24f, 1.25f, .50f), KnuckleR = V(-.01f, .045f, .10f), PalmR = V(0, -1, .3f), ElbowL = V(.33f, 1.00f, .12f), WristL = V(.12f, 1.05f, .33f), KnuckleL = V(-.03f, -.07f, .08f), PalmL = V(-.2f, -.6f, -.8f), HandR = .046f, Curl = .25f, CurlR = .28f, Longer = 1.55f, Cuff = .092f, Droop = .13f, Foot = V(.13f, .09f, .06f), Tear = .09f, Tears = 8, Folds = new(10, .040f, .2f, 10, .75f, 3),
            Rings = new Ring[] { new(1.385f, .10f, .095f, .08f, .10f), new(1.27f, .03f, .205f, .14f, .19f), new(1.04f, -.01f, .205f, .165f, .20f), new(.70f, -.02f, .225f, .19f, .22f), new(.35f, -.04f, .28f, .23f, .28f), new(.06f, -.07f, .325f, .26f, .34f) }, Low = d => .13f * Pow(.5f + .5f * Cos(d * PI / 180), 6) };
        var rig = g.Bones(); var b = new Builder("Nosferatu", rig, 24000) { AoSize = .14f }; g.Wear(b, navy, night, night, s => s.Also(null, (q, t) => { t.Color = Mix(t.Color, sky, .42f * Step(.45f, .95f, t.Color.Z / .29f) * Step(-.1f, .5f, q.Fbm(.20f, 3, 4))); t.Color = Mix(t.Color, new(.05f, .05f, .07f), .45f * Step(.30f, .04f, q.P.Y) * Step(-.1f, .4f, q.Noise(.05f))); return t; }), .02f, .05f, .1f, .7f);
        const float K = .285f; var skin = Skin(pale, gray, .45f, .35f, .8f).Also(null, (s, t) => { t.Color = Mix(t.Color, new(.36f, .40f, .62f), .35f * Veins(s.P, .05f, 6, 2)); return t; }); g.Hands(b, skin, .085f, new(.42f, .38f, .28f)); var c = g.Head; var look = new Folk.Look { Jaw = .74f, Brow = 1.35f, Nose = 1.25f, Mouth = .85f, Open = .20f, Eye = 1.05f, Cheek = 1.15f, Ear = 1.5f, Pointed = true, Tilt = 6, Iris = new(.25f, .60f, 1), White = new(.10f, .14f, .25f), Glow = 1.4f };
        var face = b.Head(c, K, look).Add(Egg(c + V(0, .10f, -.025f), V(.080f, .098f, .092f)), .03f).Cut(Egg(c + V(.080f, -.052f, .060f), V(.022f, .034f, .030f)).Both(), .025f); b.Add("face", face.Add(Limb(c + V(0, -.06f, -.03f), V(0, 1.30f, .05f), .050f, .060f), .03f), skin.Mouthed(K, "").Also(null, (s, t) => { t.Color = Mix(t.Color, new(.10f, .10f, .20f), .80f * Step(.035f, .004f, s.Dist("eye"))); return t; }), "head neck", 0, 1.3f); b.Focus(c + V(0, 0, .05f), .13f, 2);
        foreach (int s in new[] { 1, -1 }) { var a = c + V(.012f * s, -.066f, .105f); b.Add("fang", Horn(a, a + V(0, -.022f, .004f), a + V(0, -.046f, 0), .0065f, .8f), Fang(new(.95f, .93f, .85f), new(.7f, .65f, .5f), .05f), "head").Max = 60; }
        // 耳より低い立て襟
        var collar = Custom(p => { var q = p - V(0, 1.30f, .055f); float r = new Vector2(q.X / 1.05f, q.Z).Length(), h = Math.Clamp(q.Y / .20f, 0, 1), a = Atan2(q.X, q.Z); return Max(Abs(r - .105f - .070f * h * h) - .007f, Max(-q.Y - .02f, Max(q.Y - .145f - .035f * Sin(Abs(a) * 1.5f - .8f), (.95f - Abs(a)) * .12f))) * .75f; }, V(-.26f, 1.26f, -.20f), V(.26f, 1.52f, .28f)); b.Add("collar", collar, Cloth(navy, night, .6f, .003f).Also(null, (s, t) => { t.Color = Mix(t.Color, sky * .7f, .5f * s.Edge); return t; }), "chest neck").Max = 1100;
        var j = Biped.Human(1.8f); j.Ankle = V(.13f, .09f, .06f); j.Ball = V(.155f, .02f, .20f); j.Toe = V(.165f, .015f, .30f); var (foot, toes) = Folk.Foot(j, .058f); foot = foot.Add(Limb(V(.115f, .42f, -.0f), j.Ankle, .050f, .038f), .02f); foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "foot_l" : "foot_r"; b.Add(e, s > 0 ? foot : foot.Flip(), skin, e).Max = 900; foreach (var (at, d) in toes) { Vector3 X(Vector3 v) => v with { X = v.X * s }; b.Add("claw", Horn(X(at), X(at + d * .02f + V(0, .006f, 0)), X(at + d * .042f + V(0, -.006f, 0)), .008f), Bone(new(.42f, .38f, .28f), new(.15f, .12f, .08f), .3f), e).Max = 40; } }
        var f = g.Moves(Blow.Grasp, .3f); f.Look = 10; f.Reach = .42f; f.Extra = g.Feet(.10f); return b.Make(size, (r, m) => f.Clips("Nosferatu", r, m)).Scaled(1.12f);
    }
}
