using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>サンドマン（046）。とがった砂の山が頭巾と外套のように盛り上がった、猫背の砂の人。ひさしの下の闇に、白い目が 2 つ光る。</summary>
public static class Sandman
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.72f, .50f, .38f, .56f, .20f, .20f).Spread(8); j.Attack = Strike.Slash; j.Death = Fall.Forward; j.Weight = .6f; j.Hunch = 20; j.Crouch = .04f; j.Cycle = 1.1f; j.Lift = .04f; j.HandR = V(.36f, -.78f, .34f); j.HandL = V(.26f, -.74f, .48f);
        var rig = j.Build(fingers: false, toes: false); j.Draft(.11f, .15f, V(.40f, .32f, .28f)); var b = new Builder("Sandman", rig, 22000) { AoSize = .24f }; Vector3 gold = new(.86f, .66f, .185f), ochre = new(.40f, .27f, .085f), white = new(.96f, .90f, .70f), black = new(.020f, .014f, .010f);
        // 頂のとがった砂の山が、肩の外まで裾を広げる
        float Dune(Vector3 p) => .016f * Sdf.Noise(p * 4) + .010f * Sin(p.Y * 34 + 5 * Sdf.Noise(p * V(3, 1.4f, 3)) + 2 * p.X) * Step(.0f, .3f, 1.9f - p.Y);
        var peak = Join(.14f, Rod((V(-.06f, 2.10f, -.06f), .012f), (V(-.05f, 1.98f, -.05f), .070f), (V(-.02f, 1.80f, -.02f), .17f), (V(0, 1.58f, .02f), .28f), (V(0, 1.36f, 0), .36f)), Egg(V(0, 1.22f, -.05f), V(.66f, .28f, .38f)), Egg(V(.44f, 1.20f, .0f), V(.36f, .20f, .30f)).Both(), Egg(V(0, 1.02f, -.12f), V(.48f, .34f, .32f)));
        peak = peak.Cut(Egg(V(0, 1.27f, .40f), V(.235f, .26f, .30f)).Tag("hood"), .05f).Add(Egg(V(0, 1.23f, .10f), V(.17f, .20f, .13f)), .02f); var torso = Join(.10f, Egg(V(0, .90f, -.03f), V(.33f, .36f, .25f)), Egg(V(0, .58f, 0), V(.27f, .30f, .23f)));
        Vector3 S = j.Shoulder, E = j.Elbow, W = j.Wrist, K = j.Knuckle; var arm = Join(.07f, Limb(S, E, .17f, .15f), Limb(E, W, .165f, .135f), Egg(Vector3.Lerp(E, W, .4f), V(.18f, .20f, .18f)), Egg(Vector3.Lerp(W, K, .5f), V(.145f, .15f, .15f))); for (int i = 0; i < 3; i++) arm = arm.Add(Rod((Vector3.Lerp(W, K, .6f) + V(0, 0, .09f - .09f * i), .062f), (K + V(-.02f, -.06f, .11f - .10f * i), .050f), (K + V(-.05f, -.21f - .03f * i, .12f - .09f * i), .012f)), .04f);
        var body = peak.Add(torso, .10f).Add(arm.Both(), .08f).Bump(.03f, Dune);
        var sand = new Stuff { Height = s => .0032f * Sin(s.P.Y * 150 + 9 * s.Noise(.16f, 3) + 14 * s.P.X) * Step(.1f, -.3f, s.Fbm(.3f, 3, 8)) + .0016f * s.Noise(.008f, 5) + .004f * s.Noise(.05f, 2), Paint = s => { float up = Step(-.35f, .75f, s.Up + .4f * s.Fbm(.15f, 3, 2)); var c = Mix(ochre, gold, up); c = Mix(c, white, .55f * Step(.25f, .8f, .6f * s.N.X + .8f * s.Up + .3f * s.Noise(.1f) - .25f)); c = Mix(c, ochre * .7f, .5f * Pow(Max(0, Sin(s.P.Y * 150 + 9 * s.Noise(.16f, 3) + 14 * s.P.X)), 3) * (1 - up)); c = Mix(c, black, Step(.02f, -.08f, s.Dist("hood"))); c = Mix(c, black, .75f * (1 - s.Ao)); return new(c * (.9f + .25f * s.Noise(.006f, 9)), .95f, 1, .3f); } };
        b.Add("body", body.And(Box(V(0, 2, 0), V(3, 2, 3)), .01f), sand, "*"); b.Focus(V(0, 1.25f, .15f), .3f, 1.3f);
        // 足元の砂山。床に据え、上だけ腰に付いて動く
        var pile = Join(.10f, Cone(V(0, -.20f, 0), V(0, .62f, 0), .92f, .24f, .06f), Egg(V(.22f, .04f, .52f), V(.40f, .13f, .30f)), Egg(V(-.40f, .04f, .22f), V(.38f, .12f, .36f))).Stretch(V(.92f, 1, .86f)).Bump(.05f, p => .050f * Sin(Atan2(p.X, p.Z) * 7 + p.Y * 6 + 2 * Sdf.Noise(p * 2)) * Step(.6f, .1f, p.Y) + Dune(p)).And(Box(V(0, .5f, 0), V(2, .497f, 2)), .01f); b.Add("pile", pile, sand, "pelvis root").Weight = p => { float k = Step(.12f, .60f, p.Y); return new() { (rig["pelvis"], k), (rig["root"], 1 - k) }; };
        foreach (int s in new[] { 1, -1 }) b.Add("eye", Egg(V(.068f * s, 1.275f, .222f), V(.034f, .017f, .018f)).Turn(Vector3.UnitZ, -12 * s, V(.068f * s, 1.275f, .222f)), new Stuff { Paint = _ => new(new(1, .96f, .84f), .4f, 1, 0, 2.6f) }, "head").Max = 80;
        // 流れ落ちる砂の筋と、舞う砂粒
        var run = b.Add("run", Rod((V(0, 0, 0), .020f), (V(.01f, .14f, 0), .013f), (V(0, .30f, 0), .003f)), sand, "*"); run.Copies = Parts.Scatter(peak, .19f, p => p.Y < 1.30f && p.Y > .98f && Abs(p.X) > .2f ? 1 : 0, _ => -Vector3.UnitY, .06f, .004f, p => .7f + .6f * Abs(Sdf.Noise(p * 9)), 3, 26); run.Max = 40; run.Shade = false;
        return b.Make(size, (r, m) => j.Clips("Sandman", r, m));
    }
}
