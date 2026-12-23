using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>インレスピータ（060）。宙に浮く桃色の大きな脳。下に、神経でつながった 2 つの目玉が垂れる。</summary>
public static class BrainGazer
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 pink = new(.95f, .27f, .42f), rose = new(.55f, .07f, .14f), dark = new(.055f, .006f, .022f), pale = new(1, .58f, .64f); var c = V(0, 1.36f, 0);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", c, .4f); rig.Add("stem", "body", V(0, .98f, .06f), .12f, V(0, .72f, .12f)); var eye = V(.60f, .70f, .20f); foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "_l" : "_r"; rig.Add("cord" + e, "body", V(.26f * s, .98f, .02f), .05f, V(.52f * s, .74f, .10f)); rig.Add("eye" + e, "cord" + e, eye with { X = eye.X * s }, .15f, V(eye.X * s, eye.Y, .4f)); } for (int i = 0; i < 5; i++) { float a = i * 2 * PI / 5; var at = V(.10f * Sin(a), .84f, .02f + .08f * Cos(a)); rig.Add("nerve" + i, "stem", at, .02f, at + V(.05f * Sin(a), -.22f, 0)); rig.Add("tip" + i, "nerve" + i, at + V(.05f * Sin(a), -.22f, 0), .02f, at + V(.07f * Sin(a), -.44f, 0)); }
        var b = new Builder("BrainGazer", rig, 23000) { AoSize = .10f };
        float Fold(Vector3 p) { var q = p with { X = Abs(p.X) }; q += .10f * V(Sdf.Noise(q * 3.1f), Sdf.Noise(q * 3.1f + V(7, 0, 0)), Sdf.Noise(q * 3.1f + V(0, 9, 0))); float n = Abs(Sdf.Noise(q * V(5.0f, 5.6f, 4.6f))); return Sdf.Smooth(0, .30f, n); } // 0 が溝の底、1 が山
        float Gap(Vector3 p) => Step(.075f, .0f, Abs(p.X + .010f * Sin(p.Y * 14))) * Step(.85f, 1.05f, p.Y); var brain = Join(.10f, Egg(c + V(.17f, .06f, -.03f), V(.46f, .43f, .52f)).Both(), Egg(c + V(0, -.18f, -.06f), V(.42f, .28f, .40f)), Egg(c + V(.30f, -.12f, .10f), V(.27f, .22f, .30f)).Both()).Bump(.08f, p => .040f * (Fold(p) - 1) - .055f * Gap(p));
        var wet = new Stuff { Height = s => .0012f * s.Noise(.012f), Paint = s => { float k = Fold(s.P), g = Gap(s.P); var col = Mix(rose, pink, Step(.15f, .60f, k)); col = Mix(col, pale, .45f * Step(.75f, 1f, k) * Step(-.1f, .4f, s.Noise(.06f))); col = Mix(col, dark, .92f * Step(.30f, .02f, k)); col = Mix(col, dark, .8f * g); col = Mix(col, new(.42f, .02f, .12f), .75f * Step(.40f, .75f, Veins(s.P, .24f, 7, 2)) * Step(.4f, .7f, k)); return new(col, .13f + .10f * Max(0, s.Noise(.03f, 4)), 1, .8f, .02f); } }; b.Add("brain", brain, wet, "body", 0, 1.2f).Max = 11000;
        // 幹：すぼんだ顔のように、2 つの穴と横長の口
        var stem = Rod((V(0, 1.12f, 0), .20f), (V(0, .97f, .06f), .150f), (V(0, .84f, .10f), .125f), (V(0, .75f, .10f), .075f)).Cut(Egg(V(.058f, .925f, .205f), V(.030f, .036f, .06f)).Both().Tag("hole"), .015f).Cut(Egg(V(0, .810f, .20f), V(.072f, .026f, .09f)).Tag("mouth"), .012f).Bump(.006f, p => .006f * Sin(p.Y * 70 + 3 * Sdf.Noise(p * 8))); b.Add("stem", stem, new Stuff { Paint = s => new(Mix(Mix(rose, pink, .55f + .4f * s.Noise(.03f)), dark, Max(s.Near("hole", .008f), s.Near("mouth", .008f))), .2f, 1, .8f, 0) }, "stem body").Max = 1500; b.Teeth("tooth", 9, s => V(.060f * (2 * s - 1), .832f, .212f - .02f * Pow(2 * s - 1, 2)), _ => V(0, -1, 0), _ => V(0, 0, 1), .030f, .0065f, "stem").Stuff = Fang(new(.90f, .86f, .72f), new(.7f, .5f, .4f), .03f);
        var cord = new Stuff { Paint = s => new(Mix(dark * 1.4f, rose * .8f, Step(.1f, .6f, Veins(s.P, .05f, 3, 2))), .2f, 1, .7f, 0) }; foreach (int s in new[] { 1, -1 })
        {
            string e = s > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * s }; b.Add("cord", Rod((X(V(.20f, 1.06f, .0f)), .055f), (X(V(.34f, .86f, -.02f)), .034f), (X(V(.46f, .70f, -.04f)), .028f), (X(V(.56f, .66f, .02f)), .034f), (X(V(.60f, .69f, .10f)), .060f)), cord, $"body cord{e} eye{e}").Max = 520; var o = X(eye); var ball = new Stuff { Paint = q => { var d = Vector3.Normalize(q.P - o); float a = Acos(Math.Clamp(Vector3.Dot(d, Vector3.Normalize(V(.10f * s, .02f, 1))), -1, 1)); var col = Mix(V(.90f, .87f, .84f), V(.60f, .04f, .06f), Math.Clamp(.8f * Veins(q.P, .06f, 4, 2) * Step(.55f, 1.1f, a) + .75f * Step(1.7f, 2.5f, a), 0, 1)); col = Mix(col, V(.22f, .03f, .07f), Step(.60f, .56f, a)); col = Mix(col, V(.004f, .004f, .006f), Step(.52f, .49f, a)); float hi = Step(.13f, .10f, Vector3.Distance(d, Vector3.Normalize(V(-.22f + .1f * s, .26f, 1)))); return new(Mix(col, V(1, 1, 1), hi), .05f, 1, .9f, .5f * hi); } }; b.Add("eye", Ball(o, .160f), ball, "eye" + e, 0, 1.3f).Max = 700;
        }
        for (int i = 0; i < 5; i++) { float a = i * 2 * PI / 5; var at = V(.10f * Sin(a), .84f, .02f + .08f * Cos(a)); float l = .36f + .10f * (i % 2); b.Add("nerve", Rod((at + V(0, .06f, 0), .034f), (at + V(.05f * Sin(a), -l * .45f, .01f), .018f), (at + V(.03f * Sin(a), -l * .8f, .03f), .011f), (at + V(.08f * Sin(a), -l * 1.15f, 0), .002f)), cord, $"stem nerve{i} tip{i}").Max = 200; }
        var f = new Props { IdleSec = 3.4f, Cycle = 1, DeathSec = 1.6f, Crumbles = false }; var h = new Hovering { Bob = .055f, Tilt = 3, Lean = 15, Reach = .48f, Fall = 1.4f, Lie = V(-26, 10, 9) }; f.Act = (p, n, t) =>
        {
            var e = h.Move(p, f, n, t); float front = e.Back + e.Hit; foreach (int s in new[] { 1, -1 }) { string q = s > 0 ? "_l" : "_r"; p.R[rig["cord" + q]] = Props.Rz(s * (4 * Sin(e.W + s) - 4 * Sin(s) + 22 * e.Hurt + 26 * e.Down + 10 * e.Hit)) * Props.Rx(18 * e.Walk + 14 * e.Hit); p.R[rig["eye" + q]] = Props.Ry(e.Live * (15 * Sin(2 * e.W + s * 1.4f) - 15 * Sin(s * 1.4f)) - 8 * s * front + 150 * s * e.Down) * Props.Rx(e.Live * 14 * Sin(e.W * (s > 0 ? 1 : 2)) + 40 * e.Down); } p.R[rig["stem"]] = Props.Rx(12 * e.Walk - 14 * e.Back + 16 * e.Hit - 40 * e.Down); for (int i = 0; i < 5; i++) { p.R[rig["nerve" + i]] = Props.Rx(7 * Sin(2 * e.W + i) - 7 * Sin((float)i) + 26 * e.Walk + 26 * e.Hit - 20 * e.Back + 40 * e.Down) * Props.Rz(6 * Sin(e.W + i * 2) - 6 * Sin(i * 2f)); p.R[rig["tip" + i]] = Props.Rx(12 * Sin(2 * e.W + i - .9f) - 12 * Sin(i - .9f) + 24 * e.Walk + 26 * e.Hit + 26 * e.Hurt + 35 * e.Down); }
        }; return b.Make(size, (r, q) => f.Clips("BrainGazer", r, q));
    }
}
