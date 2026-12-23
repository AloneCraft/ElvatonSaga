using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ロック（012）。魔力で寄り集まった砂岩の山。屋根の大岩の下の暗いうろに、割れ目がひとみのように光る芯の岩が浮く。</summary>
public static class LivingRock
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 sand = new(.95f, .76f, .17f), olive = new(.36f, .33f, .06f), sulfur = new(.95f, .84f, .22f), black = new(.020f, .018f, .010f), glow = new(1, .88f, .40f);
        var big = new (Vector3 c, Vector3 r)[] { (V(0, 1.30f, -.02f), V(.68f, .33f, .62f)), (V(-.42f, .50f, .10f), V(.40f, .52f, .48f)), (V(.44f, .54f, .08f), V(.41f, .55f, .46f)), (V(.02f, .50f, -.40f), V(.52f, .52f, .34f)), (V(.05f, 1.00f, -.34f), V(.55f, .32f, .30f)) };
        var mid = new (Vector3 c, Vector3 r)[] { (V(-.52f, 1.08f, .14f), V(.24f, .20f, .26f)), (V(.55f, 1.12f, .10f), V(.23f, .20f, .27f)), (V(-.18f, .22f, .52f), V(.21f, .22f, .20f)), (V(.20f, .19f, .54f), V(.18f, .19f, .19f)), (V(-.70f, .24f, -.14f), V(.22f, .24f, .24f)), (V(.72f, .22f, .30f), V(.20f, .22f, .22f)), (V(-.24f, 1.55f, .10f), V(.23f, .16f, .22f)), (V(.28f, 1.52f, -.14f), V(.24f, .17f, .24f)) };
        var rig = new Rig(); rig.Add("root", null, default); var eye = V(0, .86f, .34f); rig.Add("core", "root", eye, .2f, eye + V(0, .2f, 0)); void Bone(string n, Vector3 c, float r) => rig.Add(n, "root", c, r, c + V(0, r, 0)); for (int i = 0; i < big.Length; i++) Bone("big" + i, big[i].c, .4f); for (int i = 0; i < mid.Length; i++) Bone("mid" + i, mid[i].c, .2f);
        var peb = Enumerable.Range(0, 12).Select(i => { float a = i * 2.4f, h = .30f + 1.15f * ((i * 5) % 12) / 11f; return V(Sin(a) * (.95f + .10f * Sin(i * 3f)), h, Cos(a) * (.88f + .10f * Cos(i * 2f))); }).ToArray(); for (int i = 0; i < peb.Length; i++) Bone("peb" + i, peb[i], .06f);
        var b = new Builder("LivingRock", rig, 21000) { AoSize = .28f }; var rock = Rock(sand, olive, .22f).Also(s => .008f * s.Fbm(.05f, 4, 3) - .010f * Cracks(s, .26f, .007f, 6, .35f) - .006f * Step(.55f, .80f, Cells(s.P / .045f).id) * Step(.35f, .15f, Cells(s.P / .045f).d1), (s, t) => { t.Color = Mix(t.Color, sulfur, .6f * Step(.15f, .55f, s.Fbm(.17f, 4, 5)) * Step(-.3f, .5f, s.Up - .4f * s.N.X)); t.Color = Mix(t.Color, sulfur, .35f * Step(.12f, .5f, s.Edge)); t.Color = Mix(t.Color, olive, .65f * Step(.1f, -.6f, s.Up - .4f * s.N.X)); t.Color = Mix(t.Color, new(.13f, .16f, .030f), .7f * Step(.2f, .45f, s.Fbm(.13f, 4, 14)) * Step(.1f, .7f, s.Up)); t.Color = Mix(t.Color, black, .7f * (1 - s.Ao) + .85f * Cracks(s, .26f, .007f, 6, .35f)); float seep = Step(.36f, .16f, Vector3.Distance(s.P, eye + V(0, -.05f, -.08f))) * Step(.75f, .35f, s.Ao); t.Color = Mix(t.Color, glow, .5f * seep); t.Glow = .35f * seep; t.Rough = .92f; return t; });
        for (int i = 0; i < big.Length; i++) b.Add("rock", Stones.Stone(big[i].c, big[i].r, 31 + i * 7, .05f, 17).Cut(Ball(eye, .235f), .05f).And(Box(V(0, 1.5f, 0), V(3, 1.497f, 3)), .01f), rock, "big" + i); for (int i = 0; i < mid.Length; i++) b.Add("rock", Stones.Stone(mid[i].c, mid[i].r, 80 + i * 5, .035f).And(Box(V(0, 1.5f, 0), V(3, 1.497f, 3)), .01f), rock, "mid" + i).Max = 900; for (int i = 0; i < peb.Length; i++) b.Add("pebble", Stones.Stone(peb[i], V(.065f, .055f, .06f) * (.7f + .6f * Abs(Sin(i * 1.7f))), 200 + i, .012f, 11), rock, "peb" + i).Max = 90;
        // 芯：縦の割れ目が光る、ひとみのような岩
        b.Add("core", Stones.Stone(eye, V(.19f, .20f, .17f), 5, .05f, 18), rock.Also(s => -.012f * Step(.030f, .006f, Slit(s.P)), (s, t) => { float k = Step(.022f, .008f, Slit(s.P)), h = Step(.09f, .01f, Slit(s.P)); t.Color = Mix(t.Color, glow, Max(k, .5f * h)); t.Glow = 2.4f * k + .45f * h; return t; }), "core"); float Slit(Vector3 p) { var q = p - eye; return q.Z < 0 ? 1 : Abs(q.X + .012f * Sin(q.Y * 40)) * (1 + 3 * Max(0, Abs(q.Y) - .10f) / .05f); }
        var f = new Props { IdleSec = 8, Cycle = 1.5f, DeathSec = 1.6f }; f.Act = (p, n, t) =>
        {
            float idle = n == "Idle" ? 2 * PI * t / f.IdleSec : 0, walk = n == "Walk" ? 2 * PI * t / f.Cycle : 0, open = n switch { "Attack" => -.10f * Props.Bell(t, 0, .16f, .2f, .32f) + 1.0f * Props.Bell(t, .20f, .36f, .56f, .92f), "Hurt" => 1.15f * Props.Bell(t, 0, .08f, .10f, .42f), _ => 0 }, push = n == "Attack" ? Props.Bell(t, .22f, .36f, .48f, .85f) : 0, back = n == "Hurt" ? Props.Bell(t, 0, .09f, .14f, .45f) : 0, die = n == "Death" ? Sdf.Smooth(0, .15f, t) : 0; var mid0 = V(0, .8f, 0);
            for (int i = 1; i < rig.B.Count; i++)
            {
                var c = rig.B[i].Pos; string s = rig.B[i].Name; var o = c - mid0; var u = o.LengthSquared() > 1e-4f ? Vector3.Normalize(o) : Vector3.UnitY; float ph = i * 1.9f; bool pb = s.StartsWith("peb"), core = s == "core";
                if (pb) { float a = n == "Idle" ? 360 * t / f.IdleSec : 0; p.T[i] = Vector3.Transform(c, Props.Ry(a)) - c + V(0, .04f * (Sin(2 * idle + walk + ph) - Sin(ph)), 0) + u * (.35f * open + .12f * die); p.R[i] = Props.Ry(a * 2) * Props.Rx(20 * (Sin(idle + walk + ph) - Sin(ph)) + 60 * open); continue; }
                float k = core ? 0 : .13f * open; var move = u * k; if (move.Y < 0 && c.Y < .7f) move.Y = 0; move += V(0, 0, core ? .34f * push : -.05f * push) + V(0, 0, -.22f * back * (core ? .6f : 1)) + u * .05f * die;
                if (!core) { move += .016f * V(Sin(2 * idle + ph) - Sin(ph), 0, Cos(2 * idle + ph) - Cos(ph)) + V(0, .014f * (1 + Sin(2 * idle + ph)) - .014f * (1 + Sin(ph)), 0) * (c.Y > .7f ? 1 : 0); p.R[i] = Quaternion.CreateFromAxisAngle(Vector3.Normalize(V(Sin(ph), .4f, Cos(ph))), (3.0f * (Sin(2 * idle + ph) - Sin(ph)) + 9 * open) * PI / 180); } else { move += V(0, .02f * Sin(2 * idle), 0); p.R[i] = Props.Ry(14 * Sin(idle) + (n == "Attack" ? 360 * Sdf.Smooth(.10f, .85f, t) : 0)); }
                if (n == "Walk" && !core) { float side = Sign(c.X + .001f), w = walk + (side > 0 ? 0 : PI); if (c.Y < .7f) move += V(0, .07f * Max(0, Sin(w)), .10f * Cos(w)); else move += V(.03f * Sin(walk), .02f * Sin(2 * walk + ph), .03f * Cos(w)); p.R[i] = Props.Rz(-4 * Sin(walk)) * p.R[i]; }
                p.T[i] = move;
            }
        }; return b.Make(size, (r, m) => f.Clips("LivingRock", r, m));
    }
}
