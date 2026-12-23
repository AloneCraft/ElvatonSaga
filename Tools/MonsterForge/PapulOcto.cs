using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>パプル（054）。しわの寄った淡い緑の大頭がそのまま体で、口の周りから細い触手を垂らして宙に浮く。</summary>
public static class PapulOcto
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var k = new Kraken { Attack = Swat.Lash, Weight = .4f, Wave = 1.3f, IdleSec = 3.6f, FallTurn = V(-20, 0, 10), FallBag = V(-20, 0, 10), Flatten = 2.2f, Whip = 0, Wrap = 1, Lunge = .4f }; var dn = -Vector3.UnitY;
        void Arm(string n, int bones, float r, float phase, Vector3 curl, params Vector3[] at) => k.Add(new Tentacle(n, bones, r, .012f, V(0, .1f, 1), 0, 1.3f, Tentacle.Spiral(at, curl, .06f, .6f, .02f)) { Role = Grip.Air, Phase = phase, Cup = .5f });
        Arm("fa", 4, .066f, 0, V(1, .2f, 0), V(-.16f, .90f, .14f), V(-.22f, .74f, .22f), V(-.12f, .56f, .26f), V(-.20f, .38f, .22f), V(-.10f, .20f, .24f)); Arm("fb", 4, .062f, .3f, V(-1, .2f, 0), V(.16f, .90f, .14f), V(.24f, .74f, .20f), V(.16f, .56f, .26f), V(.26f, .40f, .24f), V(.20f, .24f, .26f)); Arm("la", 3, .058f, .5f, V(0, 1, 0), V(-.26f, .92f, 0), V(-.38f, .76f, .06f), V(-.36f, .58f, .02f), V(-.50f, .42f, .06f), V(-.62f, .36f, .08f)); Arm("lb", 3, .058f, .7f, V(0, 1, 0), V(.26f, .92f, 0), V(.38f, .78f, .04f), V(.42f, .60f, .0f), V(.54f, .46f, .05f), V(.68f, .44f, .04f));
        Arm("ba", 3, .050f, .2f, V(1, 0, 0), V(-.18f, .92f, -.16f), V(-.28f, .76f, -.24f), V(-.24f, .56f, -.26f), V(-.32f, .36f, -.30f)); Arm("bb", 3, .050f, .6f, V(-1, 0, 0), V(.18f, .92f, -.16f), V(.28f, .76f, -.24f), V(.26f, .56f, -.28f), V(.34f, .38f, -.30f)); Arm("bc", 3, .048f, .9f, V(1, 0, 0), V(0, .92f, -.20f), V(.02f, .74f, -.30f), V(-.06f, .54f, -.32f), V(.02f, .32f, -.38f));
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, 1.05f, 0), .3f); var sack = k.Sack(rig, V(0, 1.28f, -.04f), V(0, 2.16f, -.12f), .60f, drape: .3f, hold: p => Step(1.62f, 1.40f, p.Y) * Step(0, .2f, p.Z)); k.Bones(rig); rig.Add("jaw", "body", V(0, 1.05f, .10f), .12f, V(0, .96f, .44f)); int jaw = rig["jaw"];
        k.Extra = (p, clip, f, t) => { float w = 2 * PI * f, up = clip switch { "Idle" => .05f * (1 - Cos(w)) * .5f, "Walk" => .06f * (1 - Cos(w)) * .5f, _ => 0 }; p.T[rig["root"]] += V(0, up, 0); float o = clip switch { "Attack" => 24 * Step(.0f, .22f, f) * Step(.52f, .44f, f), "Hurt" => 16 * Sin(PI * Sqrt(f)), "Idle" => 3 * (1 - Cos(2 * w)), "Death" => 8 * Step(.2f, .6f, f), _ => 0 }; p.Rot(jaw, Vector3.UnitX, o * PI / 180); };
        var b = new Builder("PapulOcto", rig, 24500) { AoSize = .2f }; Vector3 mint = new(.24f, .80f, .33f), pale = new(.55f, .93f, .58f), navy = new(.035f, .090f, .24f), teal = new(.07f, .33f, .27f), white = new(.86f, .84f, .74f);
        var skull = Join(.12f, Egg(V(0, 1.72f, -.10f), V(.585f, .47f, .55f)), Egg(V(.10f, 1.44f, .02f), V(.50f, .36f, .47f)), Egg(V(0, 1.18f, .06f), V(.38f, .30f, .37f)), Egg(V(.27f, 1.26f, .16f), V(.20f, .20f, .20f))); foreach (var (x, y) in new[] { (.40f, 2.13f), (-.44f, 2.10f) }) skull = skull.Add(Rod((V(x * .75f, y - .16f, -.08f), .13f), (V(x, y, -.08f), .062f), (V(x * 1.08f, y + .055f, -.07f), .025f)), .05f);
        foreach (int s in new[] { 1, -1 }) { skull = skull.Add(Tentacle.Pipe((V(.09f * s, 1.50f, .44f), .05f), (V(.24f * s, 1.62f, .44f), .070f), (V(.42f * s, 1.64f, .28f), .055f)), .06f); skull = skull.Cut(Egg(V(.285f * s, 1.505f, .46f), V(.105f, .080f, .14f)).Turn(Vector3.UnitZ, 12 * s, V(.285f * s, 1.505f, .46f)).Tag("eye"), .03f); }
        var gap = Egg(V(0, 1.075f, .40f), V(.235f, .125f, .25f)); skull = skull.Cut(gap.Tag("mouth"), .03f); var hull = skull; var weight = k.Weights(sack, hull, .30f); var body = k.Skin(skull, .06f);
        float Fold(Vector3 p) { var q = p + .09f * V(Sdf.Noise(p * 2.7f), Sdf.Noise(p * 2.7f + V(5, 2, 9)), 0); float a = Sdf.Noise(q * V(3.0f, 5.6f, 3.0f) + V(3, 1, 7)), top = Step(1.40f, 1.70f, p.Y); return Exp(-a * a * 42) * Mix(.35f, 1, top) * Step(.92f, 1.1f, p.Y); } float Vee(Vector3 p) => p.Z < .2f ? 0 : Step(.030f, .006f, Abs(p.Y - 1.36f - .75f * Abs(p.X))) * Step(.17f, .12f, Abs(p.X));
        body = body.Bump(.035f, p => -.030f * Fold(p) - .018f * Vee(p) + .012f * Sdf.Noise(p * 4));
        var jelly = Skin(mint, teal, .7f, .3f, 1.2f).Also(s => .0025f * s.Noise(.05f, 5), (s, t) => { t.Color = Mix(t.Color, pale, .55f * Step(.0f, .8f, s.Up + .3f * s.Noise(.2f))); float deep = Step(.05f, .45f, s.Fbm(.42f, 4, 11)) * Step(1.2f, 1.5f, s.P.Y); t.Color = Mix(t.Color, navy, .55f * deep); t.Color = Mix(t.Color, navy, .75f * Fold(s.P) + .85f * Vee(s.P)); t.Color = Mix(t.Color, navy * .6f, .9f * s.Near("eye", .02f)); t.Color = Mix(t.Color, new(.030f, .045f, .11f), Step(.005f, -.02f, s.Dist("mouth"))); float side = Step(.15f, -.55f, s.N.X) * Step(1f, 1.3f, s.P.Y); t.Color = Mix(t.Color, navy, .28f * side); var w = k.Where(s.P); t.Color = Mix(t.Color, pale, .5f * w.On * Step(.2f, .7f, w.Down)); t.Rough = .16f + .12f * Max(0, s.Noise(.06f, 3)); t.Soft = 1; t.Glow = .035f * Step(.1f, .5f, s.Fbm(.3f, 3, 4)); return t; });
        b.Add("body", body, jelly, cell: .0125f).Weight = weight; b.Focus(V(0, 1.3f, .40f), .42f, 1.6f); k.Cups(b, body, Slime(pale, teal), weight, .15f, .55f, 8);
        foreach (int s in new[] { 1, -1 }) { var e = V(.285f * s, 1.500f, .385f); b.Eye("eye", e, .072f, V(.35f * s, .02f, 1), white, "body", .34f, glow: 1.6f, white: navy * .7f).Max = 260; }
        var gum = Slime(new(.10f, .30f, .32f), navy); b.Add("jaw", Join(.03f, Tube((V(.27f, 1.06f, .20f), .060f), (V(.19f, .985f, .38f), .066f), (V(0, .965f, .45f), .068f), (V(-.19f, .985f, .38f), .066f), (V(-.27f, 1.06f, .20f), .060f)), Egg(V(0, .955f, .22f), V(.22f, .05f, .20f))), jelly, "jaw").Max = 700;
        Vector3 Arc(float t, float y, float r) { float a = (t - .5f) * 2.1f; return V(Sin(a) * .235f * r, y, .20f + Cos(a) * .225f * r); } var tooth = new Vector3(.86f, .82f, .70f); b.Teeth("tooth", 9, t => Arc(t, 1.185f, 1), _ => V(0, -1, .05f), t => V(Sin((t - .5f) * 2.1f), 0, Cos((t - .5f) * 2.1f)), .105f, .030f, "body", t => 1 + .35f * Step(.12f, .02f, Abs(t - .5f)), tooth); b.Teeth("tooth2", 9, t => Arc(t, 1.005f, .98f), _ => V(0, 1, .05f), t => V(Sin((t - .5f) * 2.1f), 0, Cos((t - .5f) * 2.1f)), .085f, .028f, "jaw", null, tooth);
        b.Folds("body"); return b.Make(size, (r, m) => k.Clips("PapulOcto", r, m));
    }
}
