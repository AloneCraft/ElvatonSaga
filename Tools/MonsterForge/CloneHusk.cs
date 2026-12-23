using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>クローン（070）。目も鼻も無い、大きな肌色の頭の出来損ない。黒い長衣に包まれて背を丸め、小さな丸い口だけを開けている。</summary>
public static class CloneHusk
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 black = new(.020f, .021f, .030f), deep = new(.006f, .006f, .014f), blue = new(.055f, .060f, .85f), flesh = new(1, .76f, .47f), raw = new(.72f, .38f, .24f);
        var g = new Gown { Head = V(0, 1.42f, .28f), Shoulder = V(.20f, 1.18f, .04f), ElbowL = V(.33f, .88f, .10f), ElbowR = V(.32f, .92f, .12f), WristL = V(.22f, .70f, .34f), WristR = V(.20f, .74f, .38f), KnuckleL = V(-.02f, -.05f, .08f), KnuckleR = V(-.02f, -.05f, .08f), PalmL = V(-.5f, -.6f, -.4f), PalmR = V(-.5f, -.6f, -.4f), HandR = .044f, Longer = 1.5f, Curl = .3f, CurlR = .3f, Upper = .10f, Cuff = .125f, Droop = .17f, Tear = .08f, Tears = 9, Waist = .80f, Folds = new(9, .050f, .15f, 12, .9f, 11),
            Rings = new Ring[] { new(1.33f, .10f, .13f, .10f, .15f), new(1.24f, .02f, .235f, .15f, .30f), new(1.02f, -.02f, .285f, .18f, .36f), new(.68f, -.02f, .32f, .22f, .37f), new(.32f, -.03f, .37f, .28f, .40f), new(.0f, -.04f, .44f, .36f, .46f) } };
        var rig = g.Bones(); var b = new Builder("CloneHusk", rig, 20500) { AoSize = .18f }; Func<Stuff, Stuff> dye = s => s.Also(null, (q, t) => { float lit = Step(.022f, .042f, t.Color.Z); t.Color = Mix(t.Color, blue, .8f * Pow(Step(.35f, 1f, q.Edge * 1.4f + .35f * lit), 1.5f)); t.Color = Mix(t.Color, blue * .3f, .12f * lit); return t; }); g.Wear(b, black * 1.5f, deep, deep, dye, 0, .04f, 0, .4f);
        var skin = Skin(flesh, raw, .3f, .15f, .9f).Also(s => .0012f * s.Noise(.05f), (s, t) => { t.Color = Mix(t.Color, new(.42f, .30f, .48f), .22f * Veins(s.P, .085f, 6, 2)); t.Color = Mix(t.Color, V(.03f, .008f, .008f), s.Near("mouth", .007f)); t.Color = Mix(t.Color, raw, .45f * Step(.035f, .010f, s.Dist("mouth")) + .35f * (1 - s.Ao)); t.Rough = .26f; t.Soft = .95f; return t; }); g.Hands(b, skin, 0);
        var c = g.Head; var face = Join(.09f, Egg(c + V(0, .075f, -.015f), V(.205f, .205f, .220f)), Egg(c + V(0, -.10f, .045f), V(.158f, .165f, .165f))); foreach (int s in new[] { 1, -1 }) face = face.Cut(Egg(c + V(.078f * s, .012f, .235f), V(.052f, .040f, .048f)), .045f).Cut(Egg(c + V(.225f * s, .0f, .05f), V(.045f, .060f, .07f)), .05f); face = face.Add(Egg(c + V(0, -.035f, .200f), V(.030f, .045f, .030f)), .05f).Add(Ring(c + V(0, -.130f, .192f), V(0, -.15f, 1), .030f, .013f), .022f).Cut(Limb(c + V(0, -.130f, .24f), c + V(0, -.125f, .12f), .026f, .022f).Tag("mouth"), .012f);
        face = face.Bump(.014f, p => { var q = p - c; return .010f * Sin(q.Y * 62 + 3 * Sdf.Noise(p * 7)) * Step(-.04f, -.14f, q.Z) * Step(.10f, -.02f, q.Y) + .004f * Sdf.Noise(p * 13); }).Add(Limb(c + V(0, -.10f, -.06f), V(0, 1.20f, .05f), .100f, .110f), .05f); b.Add("face", face, skin, "head neck", 0, 1.3f); b.Focus(c + V(0, 0, .1f), .2f, 1.5f);
        // 首の後ろに落ちた頭巾
        var fold = Rod((V(-.17f, 1.24f, .16f), .035f), (V(-.225f, 1.31f, .02f), .055f), (V(-.13f, 1.38f, -.13f), .070f), (V(.0f, 1.39f, -.18f), .078f), (V(.13f, 1.38f, -.13f), .070f), (V(.225f, 1.31f, .02f), .055f), (V(.17f, 1.24f, .16f), .035f)).Bump(.012f, p => .010f * Sin(p.Y * 70 + p.X * 30 + 4 * Sdf.Noise(p * 6))); b.Add("cowl", fold, dye(Cloth(black * 1.5f, deep, .6f, .003f)), "chest neck").Max = 1500;
        var f = g.Moves(Blow.Grasp, .5f); f.Look = 8; f.Reach = .42f; f.Lean = 9; return b.Make(size, (r, m) => f.Clips("CloneHusk", r, m)).Scaled(.88f);
    }
}
