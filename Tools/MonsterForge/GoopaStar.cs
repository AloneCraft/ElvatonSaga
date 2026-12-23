using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>グーパ（042）。太く短い五つの角で立つ、山吹色のヒトデの怪物。まん中の黒いくぼみから、外へとがった白い目が 2 つ見つめる。</summary>
public static class GoopaStar
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 gold = new(.92f, .70f, .055f), shade = new(.27f, .15f, .018f), pale = new(.95f, .85f, .33f), ink = new(.010f, .009f, .012f), o = V(0, .72f, 0);
        var arm = new (string n, Vector3 a, Vector3 m, Vector3 e, float r0, float r1)[] { ("top", V(0, .96f, 0), V(0, 1.18f, 0), V(0, 1.35f, 0), .27f, .145f), ("arm_l", V(.24f, .82f, 0), V(.42f, .92f, .02f), V(.57f, 1.00f, .04f), .24f, .125f), ("arm_r", V(-.24f, .82f, 0), V(-.42f, .92f, .02f), V(-.57f, 1.00f, .04f), .24f, .125f), ("leg_l", V(.18f, .46f, 0), V(.31f, .29f, .01f), V(.42f, .15f, .02f), .26f, .145f), ("leg_r", V(-.18f, .46f, 0), V(-.31f, .29f, .01f), V(-.42f, .15f, .02f), .26f, .145f) };
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", o, .28f); foreach (var q in arm) { rig.Add(q.n + "0", "body", q.a, q.r0 * .8f); rig.Add(q.n + "1", q.n + "0", q.m, q.r1, q.e); } rig.Add("eye_l", "body", V(.12f, .76f, .17f), .05f); rig.Add("eye_r", "body", V(-.12f, .76f, .17f), .05f); var b = new Builder("GoopaStar", rig, 16500) { AoSize = .18f };
        var star = Join(.13f, arm.Select(q => Rod((o + (q.a - o) * .4f, q.r0 * .9f), (q.a, q.r0 * .82f), (q.m, q.r1 * 1.18f), (q.e, q.r1))).Append(Egg(o, V(.34f, .33f, .23f))).ToArray()).And(Custom(p => p.Y * -1 + .002f, V(-2, -1, -2), V(2, 3, 2)), .02f); var ridge = Join(.03f, arm.Select(q => Rod((o + (q.a - o) * .9f + V(0, 0, q.r0 * .78f), .030f), (q.m + V(0, 0, q.r1 * 1.1f), .032f), (q.e + V(0, 0, q.r1 * .85f), .018f))).ToArray()); star = star.Add(ridge, .04f);
        float Dia(Vector3 p, float k) => (Sqrt((p.X * p.X) / (.31f * .31f) + .02f) + Sqrt((p.Y - .745f) * (p.Y - .745f) / (.235f * .235f) + .02f) - 1.10f - k) * .17f; var pit = Custom(p => Sdf.SMax(Dia(p, 0), .145f - p.Z, .03f), V(-.4f, .4f, .1f), V(.4f, 1.1f, .6f)); star = star.Add(Custom(p => Sdf.SMax(Abs(Dia(p, .10f)) - .022f, Abs(p.Z - .22f) - .05f, .03f), V(-.5f, .35f, .1f), V(.5f, 1.15f, .35f)), .035f).Cut(pit, .025f);
        var hide = Skin(gold, shade, .7f, 0, 1.6f).Also(s => { var c = Cells(s.P / .052f); return .009f * Step(.34f, .08f, c.d1) * Step(-.02f, .04f, Dia(s.P, 0) + (s.P.Z < .1f ? 1 : 0)) + .003f * s.Noise(.02f); }, (s, t) => { var c = Cells(s.P / .052f); t.Color = Mix(t.Color, pale, .75f * Step(.30f, .06f, c.d1) + .3f * Step(.3f, .9f, s.Up)); t.Color = Mix(t.Color, shade, .40f * Step(.1f, .5f, s.Fbm(.14f, 4, 3)) + .5f * Step(.05f, -.8f, s.Up)); float k = Step(.012f, -.012f, Dia(s.P, 0)) * Step(.12f, .15f, s.P.Z); t.Color = Mix(t.Color, ink, k); t.Rough = .55f - .45f * k; return t; }); b.Add("body", star, hide, "* !eye*"); b.Focus(V(0, .75f, .18f), .3f);
        foreach (int s in new[] { 1, -1 }) b.Add("eye", Plate(new Vector2[] { new(.045f * s, .105f), new(.215f * s, -.005f), new(.045f * s, -.115f) }, .05f, .018f).Move(V(0, .755f, .165f)), new Stuff { Paint = q => new(new Vector3(.95f, .95f, .90f) * (.8f + .2f * q.Ao), .25f, 1, .6f, .75f) }, s > 0 ? "eye_l" : "eye_r").Max = 160;
        // 裏の管足
        b.Add("feet", Join(0, arm.SelectMany(q => Enumerable.Range(0, 4).SelectMany(i => new[] { -1, 1 }.Select(s => { float u = .15f + .25f * i; var p = Vector3.Lerp(o + (q.a - o) * .6f, q.e, u); var d = Vector3.Normalize(q.e - o); var sd = V(d.Y, -d.X, 0) * .045f * s; float z = -(q.r0 * .80f + (q.r1 - q.r0 * .80f) * u) * .93f; return Limb(p + sd + V(0, 0, z + .03f), p + sd * 1.3f + V(0, 0, z - .045f), .015f, .020f); }))).ToArray()), Skin(new(.90f, .62f, .38f), shade, .3f), "* !eye*").Max = 2000;
        var f = new Props { IdleSec = 3, Cycle = .8f, DeathSec = 1.4f, Crumbles = false }; f.Act = (p, n, t) =>
        {
            float w = n == "Idle" ? 2 * PI * t / 3 : n == "Walk" ? 2 * PI * t / f.Cycle : 0, live = n is "Idle" or "Walk" ? 1 : 0, wk = n == "Walk" ? 1 : 0, shut = n == "Attack" ? Props.Bell(t, 0, .18f, .24f, .36f) : 0, open = n == "Attack" ? Props.Bell(t, .25f, .38f, .58f, .95f) : 0, hit = n == "Hurt" ? Props.Bell(t, 0, .07f, .14f, .48f) : 0, d = n == "Death" ? t : 0, fall = d <= 0 ? 0 : Math.Clamp((d - .12f) / .5f, 0, 1), limp = Sdf.Smooth(.45f, .95f, d); fall *= fall; float bounce = d > .62f ? 5 * Exp(-(d - .62f) * 9) * Abs(Sin((d - .62f) * 14)) : 0;
            float sway = 11 * wk * Sin(w); p.R[1] = Props.Rx(3 * live * Sin(w * (wk > 0 ? 2 : 1)) - 12 * shut + 26 * open - 18 * hit - 90 * fall + bounce) * Props.Rz(sway) * Props.Ry(9 * wk * Sin(w)); var piv = V(wk * -.28f * Sin(w), .02f, fall > 0 ? -.18f * fall : 0) - o; p.T[1] = piv - Vector3.Transform(piv, p.R[1]) + V(0, .015f * live * Sin(w) * (1 - wk), 0) + V(0, .02f, -.12f) * shut + V(0, .22f * Sin(PI * Math.Clamp((t - .24f) / .3f, 0, 1)) * (n == "Attack" ? 1 : 0), .45f * open) + V(0, 0, -.22f * hit);
            for (int i = 0; i < arm.Length; i++)
            {
                var q = arm[i]; float s = Sign(q.a.X), ph = i * 1.1f, pulse = 3.5f * Sin(w + ph); bool leg = q.n.StartsWith("leg"); var u = Vector3.Normalize(q.e - o); var ax = Vector3.Normalize(Vector3.Cross(u, Vector3.UnitZ)); // 正で前へ丸まる
                float curl = pulse * (leg ? .3f : 1) + 52 * shut * (leg ? .5f : 1) - 15 * open + 40 * hit * (leg ? .25f : 1) - 9 * limp; float side = leg && wk > 0 ? 0 : 0; Quaternion C(float k) => Quaternion.CreateFromAxisAngle(ax, curl * k * PI / 180); int a = rig[q.n + "0"], e = rig[q.n + "1"]; p.R[a] = C(.8f); p.R[e] = C(1.1f); if (leg && wk > 0) { float lift = Max(0, Sin(w) * s); p.R[a] = Props.Rx(-20 * Cos(w) * s) * Props.Rz(s * 10 * lift); }
                if (q.n.StartsWith("arm")) p.R[a] = Props.Rz(s * (6 * live * Sin(w * (wk > 0 ? 2 : 1)) + 18 * open - 30 * limp)) * p.R[a];
            }
        }; return b.Make(size, (r, m) => f.Clips("GoopaStar", r, m));
    }
}
