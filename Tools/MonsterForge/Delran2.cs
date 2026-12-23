using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デルランの第2形態（111）。人の姿を写しそこねた、鼻も口も無い白い顔の男。深紅の外套に青い帯と靴。</summary>
public static class Delran2
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 red = new(.58f, .022f, .030f), dark = new(.12f, .004f, .010f), blue = new(.045f, .10f, .85f), white = new(.93f, .92f, .92f), gold = new(.55f, .36f, .10f);
        var g = new Gown { Head = V(0, 1.50f, .10f), Shoulder = V(.20f, 1.26f, .02f), ElbowR = V(.37f, 1.02f, .14f), WristR = V(.30f, .93f, .40f), KnuckleR = V(-.01f, -.055f, .085f), PalmR = V(-.3f, -.8f, -.3f), ElbowL = V(.40f, 1.02f, -.02f), WristL = V(.22f, .90f, .24f), KnuckleL = V(-.06f, -.03f, .06f), PalmL = V(-.3f, 0, -1), HandR = .046f, Longer = 1.5f, Curl = .3f, CurlR = .35f, Upper = .092f, Cuff = .100f, Droop = .07f, Foot = V(.23f, .09f, .02f), Tear = .02f, Tears = 5, Waist = .86f, Folds = new(9, .040f, .2f, 6, .6f, 2),
            Rings = new Ring[] { new(1.35f, .04f, .12f, .10f, .11f), new(1.25f, .0f, .23f, .155f, .18f), new(1.00f, .0f, .205f, .165f, .18f), new(.85f, .0f, .20f, .165f, .18f), new(.62f, -.02f, .30f, .23f, .27f), new(.30f, -.05f, .40f, .30f, .37f) }, Low = d => .12f * Pow(.5f + .5f * Cos(d * PI / 180), 8) };
        var rig = g.Bones(); var b = new Builder("Delran2", rig, 22000) { AoSize = .16f }; Func<Stuff, Stuff> dye = s => s.Also(q => .0008f * q.Noise(.003f), (q, t) => { float hem = Step(.050f, .040f, q.P.Y - .33f) * Step(.0f, .01f, q.P.Y - .1f); t.Color = Mix(t.Color, gold, .75f * Max(0, Step(.020f, .012f, Abs(q.Edge - .55f)) * Step(.62f, .5f, q.P.Y))); t.Rough = .75f; return t; }); g.Wear(b, red, dark, dark * 1.5f, dye, 0, .03f, 0, .15f);
        var skin = new Stuff { Height = s => 0, Paint = s => { float e = s.Near("eye", .006f); return new(Mix(Mix(white, new(.60f, .62f, .74f), .5f * (1 - s.Ao)), new(.10f, .12f, .30f), .85f * e), .20f, 1, .8f, 0) { Soft = .9f }; } }; g.Hands(b, skin, 0);
        // 顔：大きな四角い丸。鼻と口は浅いくぼみだけ。左右で形の違う耳
        var c = g.Head; var face = Join(.09f, Box(c + V(0, .03f, 0), V(.105f, .115f, .105f), .06f), Egg(c + V(0, .05f, -.02f), V(.172f, .178f, .175f)), Egg(c + V(0, -.09f, .03f), V(.130f, .105f, .125f))).Cut(Egg(c + V(0, -.045f, .185f), V(.020f, .026f, .025f)), .02f).Cut(Egg(c + V(.004f, -.110f, .172f), V(.048f, .010f, .025f)), .016f); face = face.Add(Egg(c + V(.172f, .0f, -.01f), V(.016f, .048f, .032f)), .012f).Add(Egg(c + V(-.170f, .022f, .0f), V(.020f, .030f, .026f)), .012f); foreach (int s in new[] { 1, -1 }) face = face.Cut(Egg(c + V(.058f * s, .028f, .178f), V(.024f, .052f, .040f)).Tag("eye"), .012f); face = face.Add(Limb(c + V(0, -.10f, -.02f), V(0, 1.26f, .02f), .060f, .070f), .03f); b.Add("face", face, skin, "head neck", 0, 1.2f);
        foreach (int s in new[] { 1, -1 }) b.Add("eye", Egg(c + V(.058f * s, .028f, .150f), V(.022f, .050f, .022f)), new Stuff { Paint = q => new(Mix(V(.04f, .22f, 1), V(.70f, .90f, 1), Step(.02f, .0f, new Vector2(q.P.X - c.X - .052f * s, q.P.Y - c.Y - .045f).Length())), .04f, 1, 1, 1.1f) }, "head").Max = 220;
        // 背中へふくらむ、深紅の高い襟
        var collar = Custom(p => { var q = p - V(0, 1.24f, .02f); float r = new Vector2(q.X, q.Z * .92f).Length(), h = Math.Clamp(q.Y / .36f, 0, 1), a = Abs(Atan2(q.X, q.Z)); return Max(Abs(r - .130f - .16f * Sin(h * 1.7f)) - .010f, Max(-q.Y - .02f, Max(q.Y - .10f - .25f * Step(.7f, 2.2f, a), (.75f - a) * .12f))) * .7f; }, V(-.36f, 1.20f, -.36f), V(.36f, 1.62f, .30f)).Bump(.008f, p => .006f * Sin(Atan2(p.X, p.Z) * 16)); b.Add("collar", collar, Cloth(red, dark, .5f, .002f).Also(null, (s, t) => { t.Color = Mix(t.Color, gold, .8f * Step(.35f, .6f, s.Edge)); return t; }), "chest neck").Max = 1800;
        // 胸から腰への青い細い帯
        var tube = g.Robe; var pts = Enumerable.Range(0, 13).Select(i => { float a = i / 12f; var p = tube.At((.06f + a * 1.02f) % 1, .22f + .20f * Pow(Sin(PI * a * .5f), 1.5f)); return (p + Vector3.Normalize(V(p.X, 0, p.Z)) * .012f, .021f); }).ToArray(); b.Add("sash", Rod(pts), Cloth(blue, blue * .2f, .4f, .002f), "body chest").With(q => { q.Weight = g.Skirt.Weight(rig); q.Max = 700; }); var kn = pts[0].Item1; b.Add("knot", Join(.01f, Ball(kn + V(0, 0, .01f), .032f), Rod((kn, .02f), (kn + V(.03f, -.12f, .035f), .022f), (kn + V(.02f, -.25f, .05f), .010f)), Rod((kn, .02f), (kn + V(-.03f, -.09f, .035f), .020f), (kn + V(-.05f, -.19f, .05f), .010f))), Cloth(blue, blue * .2f, .4f, .002f), "body").Max = 420;
        var shoe = Join(.02f, Limb(V(.17f, .46f, .02f), V(.225f, .13f, .01f), .072f, .052f), Limb(V(.23f, .055f, -.02f), V(.27f, .050f, .16f), .052f, .050f), Horn(V(.265f, .055f, .14f), V(.285f, .045f, .22f), V(.295f, .065f, .30f), .042f, .8f)); var leather = Leather(blue).Also(null, (s, t) => { t.Color = Mix(t.Color, dark, .9f * Step(.24f, .26f, s.P.Y)); t.Color = Mix(t.Color, gold, Step(.012f, .006f, Abs(s.P.Y - .235f))); t.Rough = .3f; return t; }); foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "foot_l" : "foot_r"; b.Add(e, s > 0 ? shoe : shoe.Flip(), leather, e).Max = 900; }
        var f = g.Moves(Blow.Grasp, .5f); f.Look = 10; f.Reach = .40f; f.Extra = g.Feet(.17f, (p, n, u, t) => { if (n == "Idle") p.R[rig["head"]] *= Props.Rz(17 * Props.Bell(u, .3f, .5f, .7f, .95f)); if (n == "Attack") { float k = Props.Bell(t, .22f, .38f, .52f, .92f); int h = rig["hand_r"]; p.T[h] += V(0, 0, .16f) * k; } }); return b.Make(size, (r, m) => f.Clips("Delran2", r, m)).Scaled(.97f);
    }
}
