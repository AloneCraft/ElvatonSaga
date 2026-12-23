using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>メタスライム（024）。液体の金属のように照る、低く平たい緑のスライム。左上に白と金の照りが 2 列並ぶ。目も口も無い。</summary>
public static class MetaSlime
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 green = new(.105f, .42f, .010f), dark = new(.016f, .10f, .012f), gold = new(.92f, .72f, .07f), white = new(1, 1, .93f);
        var body = Join(.08f, Egg(V(0, .19f, 0), V(.415f, .245f, .345f)), Egg(V(-.05f, .27f, -.01f), V(.29f, .175f, .25f)), Egg(V(.13f, .15f, .08f), V(.27f, .17f, .24f)), Custom(p => Gel.Film(new Vector2(p.X / 1.18f, p.Z).Length() - .325f - .018f * Sin(5 * Atan2(p.X, p.Z)), p.Y, .030f), V(-.5f, -.04f, -.45f), V(.5f, .06f, .45f))).Bump(.014f, p => .012f * Sin(p.Y * 34 - 3 * Vector2.Distance(new(p.X, p.Z), new(.1f, .1f)) * 9) * Sdf.Smooth(.30f, .05f, p.Y) + .006f * Sdf.Noise(p * 9)); foreach (var (x, z, r) in new[] { (.40f, .20f, .035f), (-.43f, .10f, .030f), (-.25f, .33f, .028f), (.20f, -.35f, .032f) }) body = body.Add(Egg(V(x, .015f, z), V(r * 1.4f, r, r * 1.3f)), .03f); body = body.And(Box(V(0, 2, 0), V(3, 2, 3)), .012f);
        Vector3 On(float x, float y) => Gel.On(body, x, y); var gleam = new[] { (On(-.33f, .16f), On(-.19f, .345f), .036f, white), (On(-.26f, .13f), On(-.10f, .335f), .030f, gold), (On(-.36f, .10f), On(-.33f, .06f), .026f, gold), (On(.34f, .15f), On(.25f, .06f), .030f, gold) };
        var metal = new Stuff { Height = s => .0015f * s.Noise(.03f), Paint = s => { float flow = Sin(s.P.Y * 40 + 5 * s.Noise(.16f) + s.P.X * 9); var col = Mix(green, dark, .55f * Step(.2f, -.7f, flow) + .5f * Step(.4f, -.6f, s.Up)); col = Mix(col, new(.42f, .80f, .08f), .55f * Step(.5f, 1, flow) + .3f * Step(.4f, 1, s.Up)); float g = 0; foreach (var (a, c, r, k) in gleam) { float h = Step(r, r * .45f, Sdf.Cap(s.P, a, c, 0, 0)); col = Mix(col, k, h); g = Max(g, h); } col = Mix(col, gold, .5f * Step(.045f, .012f, s.P.Y) * Step(-.2f, .4f, s.N.X)); return new(col, .13f + .06f * s.Noise(.02f), 1, .7f, .18f * g, .72f * (1 - g)); } };
        var rig = new Rig(); rig.Add("root", null, default); var goo = new Blob { Move = Ooze.Creep, Attack = Gulp.Slam, Weight = .6f, PuddleHigh = .22f, PuddleWide = 1.30f }; goo.Bones(rig, body, 16, V(0, .40f, 0), V(0, .2f, .33f), V(.40f, .02f, .15f), V(-.40f, .02f, .1f), V(0, .02f, -.33f)); var b = new Builder("MetaSlime", rig, 5000) { AoSize = .08f }; b.Add("body", body, metal).Weight = goo.Soft;
        foreach (var (x, y, z, r) in new[] { (.22f, .29f, .13f, .034f), (.02f, .15f, .36f, .028f), (-.22f, .30f, -.16f, .030f), (.33f, .13f, -.18f, .026f) }) { var at = Gel.On(body, V(x * 3, y + .3f, z * 3), Vector3.Normalize(V(-x * 3, -.3f, -z * 3)), .006f); b.Add("stone", Stones.Stone(at, V(r, r * .8f, r), (int)(x * 100) + 40, .006f, 11), Rock(new(.30f, .27f, .18f), new(.07f, .06f, .04f), .03f)).With(q => q.Max = 80).Weight = goo.Hold(at); } b.Folds("body"); return b.Make(size, (r, m) => goo.Clips("MetaSlime", r, m));
    }
}
