using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ブラックアイ（056）。紫の火の粉が漂う黒い闇の塊に、紫の瞳の大きな目が 1 つだけ開く。</summary>
public static class BlackEye
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 purple = new(.32f, .06f, .92f), black = new(.008f, .006f, .014f), lilac = new(.70f, .45f, 1), white = new(.88f, .86f, .82f); var c = V(0, 1.36f, 0); var o = c + V(0, 0, .20f); var er = V(.66f, .345f, .32f);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", c, .5f); rig.Add("eye", "body", o, .3f, o + V(0, 0, .3f)); rig.Add("lid_u", "body", o + V(0, .02f, -.05f), .1f); rig.Add("lid_d", "body", o + V(0, -.02f, -.05f), .1f); const int N = 9; var home = new Vector3[N]; for (int i = 0; i < N; i++) { float a = i * 2 * PI / N + .2f; home[i] = c + V(1.02f * Sin(a), .74f * Cos(a) + .06f, .10f * Cos(i * 2.2f)); rig.Add("bit" + i, "body", home[i], .1f, home[i] + V(0, .1f, 0)); }
        var b = new Builder("BlackEye", rig, 19000) { AoSize = .25f }; var fog = new Stuff { Paint = s => { float k = Step(.05f, .55f, s.Fbm(.22f, 4, 3)), rim = Step(.55f, 1.05f, new Vector2((s.P.X - c.X) / 1.2f, (s.P.Y - c.Y) / .88f).Length()); return new(Mix(black, purple * .16f, .8f * k * (.3f + .7f * rim)), .95f, 1, .15f, .10f * k * rim); } };
        var mass = Join(.16f, Egg(c, V(1.02f, .72f, .40f)), Egg(c + V(.52f, .30f, -.05f), V(.52f, .40f, .32f)), Egg(c + V(-.56f, .22f, -.05f), V(.50f, .44f, .32f)), Egg(c + V(.10f, .50f, -.05f), V(.55f, .34f, .30f)), Egg(c + V(-.12f, -.46f, -.03f), V(.60f, .30f, .28f)), Egg(c + V(.62f, -.24f, -.03f), V(.42f, .30f, .26f))); mass = mass.Bump(.13f, p => .10f * Sdf.Noise(p * 2.6f) + .045f * Sdf.Noise(p * 6.5f + V(3, 1, 0)) + .018f * Sdf.Noise(p * 15)).Cut(Egg(o + V(0, 0, .05f), er * 1.05f), .04f); b.Add("cloud", mass, fog, "body eye").Max = 5200;
        for (int i = 0; i < 11; i++) { float a = i * 2 * PI / 11 + .35f; var d = V(Sin(a), Cos(a), 0); var at = c + V(d.X * .95f, d.Y * .62f, -.04f); var side = V(d.Y, -d.X, 0); float l = .30f + .16f * Abs(Sin(i * 1.9f)); b.Add("wisp", Rod((at - d * .12f, .16f), (at + d * l * .35f + side * .06f, .115f), (at + d * l * .75f + side * .17f, .055f), (at + d * l + side * .30f, .004f)).Bump(.02f, p => .02f * Sdf.Noise(p * 11)), fog, "bit" + (int)(((a - .2f) / (2 * PI) * N + N + .5f) % N)).Max = 330; }
        float R(Vector3 p) => new Vector2(p.X - o.X, p.Y - o.Y).Length(); var ball = new Stuff { Height = s => -.004f * Step(.27f, .24f, R(s.P)) * Step(.13f, .16f, R(s.P)) * (.5f + .5f * Streak(s.P, s.P - o, .008f, .1f)), Paint = s =>
        {
            float r = R(s.P), a = Atan2(s.P.Y - o.Y, s.P.X - o.X), end = Step(.32f, .62f, Abs(s.P.X)); var col = Mix(white, new(.72f, .58f, .36f), .5f * end); col = Mix(col, new(.50f, .05f, .10f), .55f * Veins(s.P, .13f, 5, 2) * Step(.30f, .42f, r)); float ray = .5f + .5f * Sin(a * 40 + 5 * s.Noise(.05f)); float iris = Step(.262f, .252f, r); col = Mix(col, Mix(purple * .55f, lilac, ray * .55f + .4f * Step(.24f, .15f, r)), iris); col = Mix(col, black, Step(.268f, .258f, r) * Step(.236f, .25f, r)); col = Mix(col, V(.002f, .002f, .003f), Step(.150f, .142f, r)); float hi = Step(.040f, .030f, Vector2.Distance(new(s.P.X, s.P.Y), new(o.X - .085f, o.Y + .085f))); col = Mix(col, V(1, 1, 1), hi); return new(col, .06f, 1, .9f, .55f * iris * Step(.142f, .150f, r) + .6f * hi);
        } }; b.Add("eye", Egg(o, er), ball, "eye", 0, 1.5f).Max = 1900; b.Focus(o + V(0, 0, .3f), .35f, 1.5f);
        foreach (int s in new[] { 1, -1 }) { var lid = Egg(o, er * 1.10f).Cut(Egg(o, er * 1.02f)).And(Custom(p => (.200f - .26f * Pow((p.X - o.X) / er.X, 2) * .75f - s * (p.Y - o.Y) + .012f * Sin(p.X * 34)) * .85f, o - er * 1.2f, o + er * 1.2f), .02f); b.Add("lid", lid.Bump(.01f, p => .010f * Sdf.Noise(p * 16)), fog, s > 0 ? "lid_u" : "lid_d").Max = 900; }
        for (int i = 0; i < 36; i++) { float a = i * 2.39996f, u = .78f + .42f * ((i * .618f) % 1); var at = c + V(1.10f * u * Sin(a), .82f * u * Cos(a) + .05f, .28f * Sin(i * 1.7f) + .10f); if (Abs(at.Y - c.Y) < .42f && Abs(at.X) < .82f) at.X = .95f * Sign(at.X); int k = (int)(((Atan2((at.X) / 1.02f, (at.Y - c.Y) / .74f) - .2f) / (2 * PI) * N + 2 * N + .5f) % N); float g = .020f + .022f * ((i * .37f) % 1); b.Add("spark", Egg(at, V(g, g * 1.25f, g)), new Stuff { Paint = s => new(Mix(purple, lilac, Step(.2f, .9f, s.N.Z)), .5f, 1, .2f, 1.5f) }, "bit" + k).Max = 44; }
        var f = new Props { IdleSec = 4, Cycle = 1.2f, DeathSec = 1.7f, Crumbles = false }; var h = new Hovering { Bob = .05f, Tilt = 2.5f, Lean = 7, Reach = .42f, Fall = 1.0f, Lie = V(-30, 0, 8) }; f.Act = (p, n, t) =>
        {
            var e = h.Move(p, f, n, t); float blink = n == "Idle" ? Props.Bell(t, 2.4f, 2.52f, 2.58f, 2.75f) : 0, shut = Math.Clamp(blink + 1.1f * e.Hurt + .35f * e.Back + .62f * e.Down, 0, 1) - .25f * e.Hit; p.T[rig["lid_u"]] = V(0, -.205f * shut, .01f * shut); p.T[rig["lid_d"]] = V(0, .195f * shut, .01f * shut); p.R[rig["eye"]] = Props.Ry(5 * Sin(e.W) * e.Live) * Props.Rx(3 * Sin(2 * e.W) + 10 * e.Down); p.T[rig["eye"]] = V(0, 0, .06f * e.Hit - .05f * e.Hurt);
            for (int i = 0; i < N; i++) { int k = rig["bit" + i]; var d = Vector3.Normalize(home[i] - c); var side = V(d.Y, -d.X, 0); float r = .05f * Sin(e.W + i * 1.9f) - .20f * e.Back + .12f * e.Hit + .30f * e.Hurt - .30f * e.Out; p.T[k] = d * r + side * .07f * Sin(e.W + i) + V(0, 0, -.16f) * e.Walk * Abs(d.X); p.R[k] = Props.Rz(-9 * Sin(e.W + i * 1.3f) - 20 * e.Hurt - 25 * e.Out); }
        }; return b.Make(size, (r, q) => f.Clips("BlackEye", r, q));
    }
}
