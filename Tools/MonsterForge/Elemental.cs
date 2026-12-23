using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>エレメンタル（019）。宙で回る赤紫の八面体の結晶。平らな面と鋭い稜線、奥に白桃色の芯。まわりに小さなかけらが浮く。</summary>
public static class Elemental
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 bright = new(.80f, .10f, .60f), dark = new(.26f, .012f, .19f), white = new(1, .92f, .98f), c = V(0, 1.0f, 0); const float R = .74f;
        // 上下・左右の端を小さく面取りした正八面体。4 つの塊に分け、倒れる時に面に沿って割れる
        Shape Octa(Vector3 at, float r, float cut, float round) => Custom(p => { var q = Vector3.Abs(p - at); float d = (q.X + q.Y + q.Z - r) * .577f; d = Sdf.SMax(d, Max(q.X, Max(q.Y, q.Z)) - r * cut, round); return Sdf.SMax(d, (q.X + q.Y - r * .985f) * .707f, round * .5f); }, at - new Vector3(r), at + new Vector3(r));
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", c, .3f, c + V(0, R, 0)); var cuts = new[] { V(1, .18f, .3f), V(-.25f, 1, .2f) }; for (int i = 0; i < 4; i++) { var u = V(i % 2 == 0 ? 1 : -1, i < 2 ? 1 : -1, 0) * .25f; rig.Add("part" + i, "body", c + u, .25f, c + u * 1.5f); }
        var shard = Enumerable.Range(0, 6).Select(i => { float a = i * PI / 3 + .3f; return (at: c + V(Sin(a) * .80f, .16f * Sin(i * 2.4f), Cos(a) * .80f), r: .075f + .035f * Abs(Sin(i * 1.7f))); }).ToArray(); for (int i = 0; i < 6; i++) rig.Add("shard" + i, "root", shard[i].at, .06f, shard[i].at + V(0, .1f, 0));
        var b = new Builder("Elemental", rig, 7500) { AoSize = .10f };
        var gem = new Stuff { Height = s => .0006f * s.Noise(.02f) - .004f * Cracks(s, .30f, .003f, 4, .35f), Paint = s => { var q = s.P - c; var o = V(Sign(q.X), Sign(q.Y), Sign(q.Z)); float tone = .50f + .22f * o.X * -.2f + .30f * o.Y + .14f * o.X * o.Z; var look = Vector3.Normalize(s.P - c); float deep = s.Fbm(.22f, 4, 7), vein = Veins(s.P + .25f * s.N * s.Noise(.12f), .17f, 16, 3), facet = Cells((s.P + look * .1f) / .20f).id; var col = Mix(dark, bright, Math.Clamp(tone + .35f * deep, .05f, 1)); col = Mix(col, white, .30f * vein + .55f * Step(.80f, .95f, facet) * Step(0, .5f, tone)); float core = Step(.50f, .12f, (q - Vector3.Dot(q, s.N) * s.N).Length()); col = Mix(col, new(1, .62f, .88f), .38f * core * core); col = Mix(col, white, .85f * Step(.08f, .4f, s.Edge)); return new(col, .10f + .12f * Max(0, deep), 1, .9f, .16f + .55f * core * core + .35f * vein + .25f * Step(.08f, .4f, s.Edge)); } }; var inner = new Stuff { Paint = s => new(Mix(new(1, .55f, .85f), white, .5f + .5f * s.Noise(.05f)), .2f, 1, .5f, 1.6f) };
        var crystal = Octa(c, R, .93f, .010f); float Side(Vector3 p, int k) => Vector3.Dot(p - c, Vector3.Normalize(cuts[k])) + .035f * Sin((p.X + p.Z) * 9) * (k == 1 ? 1 : 0) + .03f * Sin((p.Y - p.Z) * 11) * (k == 0 ? 1 : 0); for (int i = 0; i < 4; i++) { float sx = i % 2 == 0 ? 1 : -1, sy = i < 2 ? 1 : -1; b.Add("gem", crystal.And(Custom(p => Max(-sx * Side(p, 0), -sy * Side(p, 1)) + .0015f, c - new Vector3(R * 1.1f), c + new Vector3(R * 1.1f)).Tag("split" + i)), gem.Over(inner, s => Step(.0015f, .0f, Min(Abs(Side(s.P, 0)), Abs(Side(s.P, 1))) - .002f) * Step(-.004f, -.02f, crystal.F(s.P))), "part" + i); }
        for (int i = 0; i < 6; i++) { var (at, r) = shard[i]; b.Add("shard", Octa(at, r * 1.6f, .95f, .003f).Turn(V(0, 0, 1), 25 * Sin(i * 2f), at), gem, "shard" + i).Max = 90; }
        var f = new Props { IdleSec = 6, Cycle = 2, DeathSec = 1.5f }; f.Fall.Start = .30f; f.Act = (p, n, t) =>
        {
            float a = n == "Idle" ? t / f.IdleSec * 360 : n == "Walk" ? 0 : n == "Attack" ? 1080 * Sdf.Smooth(.0f, .95f, t) : 0, w = n == "Idle" ? 2 * PI * t / 3 : n == "Walk" ? 2 * PI * t / f.Cycle : 0; float dash = n == "Attack" ? Props.Bell(t, .20f, .36f, .42f, .95f) : 0, draw = n == "Attack" ? Props.Bell(t, 0, .14f, .18f, .32f) : 0, hit = n == "Hurt" ? Props.Bell(t, 0, .07f, .12f, .48f) : 0, die = n == "Death" ? Sdf.Smooth(0, .3f, t) : 0;
            var mv = V(0, .05f * Sin(w), 0) + V(0, .10f, -.20f) * draw + V(0, -.05f, .95f) * dash + V(.08f, .04f, -.32f) * hit + V(0, -.08f, 0) * die; if (n == "Walk") a = 40 * Sin(w); p.T[1] = mv; p.R[1] = Props.Rx(74 * dash - 18 * draw - 26 * hit * Cos(t * 24) + (n == "Walk" ? 12 + 3 * Sin(w) : 0)) * Props.Rz(14 * hit * Sin(t * 30) + 9 * die) * Props.Ry(a);
            for (int i = 0; i < 6; i++) { int k = rig["shard" + i]; var at = shard[i].at; float o = n == "Idle" ? -360 * t / f.IdleSec : n == "Attack" ? -720 * Sdf.Smooth(0, .95f, t) : n == "Walk" ? -20 * Sin(w + 1) + 20 * Sin(1) : 0; var q = Vector3.Transform((at - c) * (1 + .45f * draw - .25f * dash + .5f * hit + .15f * die), Props.Ry(o)) + c; p.T[k] = q - at + mv * (n == "Attack" ? .85f : .7f) + V(0, .03f * (Sin(w + i) - Sin(i)), 0); p.R[k] = Props.Ry(o * 2) * Props.Rx(o); }
        }; return b.Make(size, (r, m) => f.Clips("Elemental", r, m));
    }
}
