using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ブパ（008）。育ちきる前に殻を破って歩きだした、青い斑の光る緑のさなぎ。</summary>
public static class Pupa
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .74f, .04f), .30f, V(0, .82f, .22f)); rig.Add("head", "body", V(0, .98f, .20f), .22f, V(0, .86f, .56f)); rig.Add("abd", "body", V(0, .60f, -.06f), .24f, V(0, .02f, -.42f));
        var c = new MultiLeg { Attack = Sting.Crash, Death = Husk.Side, Weight = .55f, Reach = .35f, Cycle = .6f, Lift = .12f, Nod = .7f };
        c.Legs(rig, "a", "body", V(.17f, .66f, .28f), V(.42f, .74f, .52f), V(.40f, .14f, .66f), V(.38f, .020f, .78f), .035f, 0, fore: true); c.Legs(rig, "b", "body", V(.20f, .56f, .10f), V(.54f, .66f, .10f), V(.58f, .14f, .16f), V(.62f, .020f, .24f), .035f, .5f);
        var b = new Builder("Pupa", rig, 18000) { AoSize = .16f };
        Vector3 green = new(.100f, .235f, .022f), deep = new(.016f, .050f, .012f), lime = new(.36f, .55f, .10f), blue = new(.10f, .27f, .95f), wet = new(.022f, .030f, .018f);
        // ───── 胴：後ろの細い先から、背、かがんだ頭へ弧を描く筒。節ごとに段を付ける ─────
        var line = new (Vector3 p, float r)[] { (V(0, .02f, -.44f), .016f), (V(0, .16f, -.40f), .055f), (V(0, .36f, -.31f), .165f), (V(0, .60f, -.20f), .300f), (V(0, .86f, -.10f), .390f), (V(0, 1.05f, .06f), .370f), (V(0, 1.09f, .27f), .275f), (V(0, 1.00f, .44f), .165f), (V(0, .92f, .53f), .070f) };
        var hull = Rod(line); float Along(Vector3 p) { float best = 9, at = 0, len = 0; for (int i = 0; i + 1 < line.Length; i++) { var a = line[i].p; var e = line[i + 1].p - a; float t = Math.Clamp(Vector3.Dot(p - a, e) / e.LengthSquared(), 0, 1), d = Vector3.Distance(p, a + e * t); if (d < best) { best = d; at = len + t * e.Length(); } len += e.Length(); } return at; }
        const float Seg = .155f; var form = hull.Bump(.03f, p => { float q = Along(p) / Seg, f = q - Floor(q); return .022f * Step(0, .35f, f) * Step(1, .90f, f) - .008f + .006f * Sdf.Noise(p * 7); });
        // わきに畳まれた羽の形。背には正中の稜線
        form = form.Add(Egg(default, V(.050f, .33f, .150f)).Turn(Vector3.UnitX, 24).Turn(Vector3.UnitZ, 10).Move(.300f, .76f, .13f).Both(), .035f).Add(Tube((V(0, .50f, -.50f), .010f), (V(0, .86f, -.49f), .028f), (V(0, 1.24f, -.25f), .028f), (V(0, 1.34f, .10f), .020f), (V(0, 1.20f, .42f), .010f)), .03f);
        // 割れ目：前の下側が裂けて、濡れた黒い中身がのぞく
        var split = Join(.02f, Limb(V(.02f, .98f, .56f), V(-.03f, .72f, .36f), .045f, .075f), Limb(V(-.03f, .72f, .36f), V(.02f, .50f, .20f), .075f, .020f), Limb(V(-.03f, .74f, .38f), V(.16f, .66f, .34f), .040f, .012f), Limb(V(0, .82f, .45f), V(-.15f, .84f, .42f), .035f, .010f)).Tag("split");
        form = form.Cut(split, .012f).Cut(Ball(V(.095f, .985f, .505f), .050f).Both(), .015f).Tag("shell");
        var gem = new[] { V(.24f, 1.27f, .20f), V(-.20f, 1.30f, .16f), V(.10f, 1.34f, -.02f), V(-.34f, 1.12f, .10f), V(.37f, 1.08f, -.02f), V(-.12f, 1.22f, -.30f), V(.22f, 1.12f, -.36f), V(-.34f, .86f, -.22f), V(.36f, .80f, -.14f), V(.12f, .82f, -.46f), V(-.12f, 1.16f, .38f), V(.17f, 1.10f, .38f), V(-.24f, .62f, -.32f) };
        var husk = new Stuff
        {
            Height = s => .0022f * Veins(s.P, .20f, 5, 2) + .0009f * s.Noise(.02f, 3), Paint = s =>
            {
                float q = Along(s.P) / Seg, f = q - Floor(q), v = Veins(s.P, .20f, 5, 2), big = s.Fbm(.25f, 3, 1); var k = Mix(green, deep, .30f + .5f * big + .5f * Step(.18f, 0, f) + .5f * Step(.90f, 1, f)); k = Mix(k, lime, .35f * v + .45f * s.Edge + .30f * Step(.4f, .9f, s.Up) * Step(-.1f, .3f, big)); k = Mix(k, deep * .4f, .8f * s.Cav + .7f * (1 - s.Ao)); k = Mix(k, wet, Step(.004f, -.004f, s.Dist("split"))); return new(k, Math.Clamp(.20f + .15f * big + .3f * s.Cav, .1f, .8f), 1, .75f);
            }
        };
        b.Add("shell", form, husk, "body head abd", detail: 1.2f); b.Add("flesh", hull.Grow(-.055f).And(Box(V(0, .75f, .45f), V(.3f, .38f, .42f), .03f), .02f).Bump(.02f, p => .014f * Sdf.Noise(p * 14)), Slime(new(.045f, .060f, .030f), wet), "body head", detail: .8f);
        foreach (var g in gem) { var p = g; var n = Sdf.Grad(hull.F, p); p -= n * (hull.F(p) - .012f); float r = .042f + .016f * Abs(Sin(g.X * 37 + g.Y * 11)); b.Add("gem", Egg(default, V(r * 1.15f, r * .62f, r)).Place(p, n, V(.3f, .2f, 1)), new Stuff { Paint = s => new(Mix(blue, new(.35f, .62f, 1), .5f * s.Up + .3f * s.Noise(.02f)), .10f, 1, .8f, .22f) }, p.Y > .95f && p.Z > .15f ? "head" : p.Y > .6f ? "body" : "abd").Max = 150; }
        foreach (int x in new[] { 1, -1 }) b.Eye("eye", V(.088f * x, .985f, .478f), .040f, V(.45f * x, -.10f, 1), new(.70f, .62f, .08f), "head", .7f, glow: .15f, white: new(.08f, .10f, .03f));
        // ───── 背のとげ・足 ─────
        for (int i = 0; i < 5; i++) { var a = new[] { V(0, 1.31f, .17f), V(0, 1.27f, -.16f), V(0, 1.07f, -.40f), V(0, .82f, -.47f), V(0, .57f, -.44f) }[i]; var d = Vector3.Normalize(a - V(0, .86f, .02f)); float l = new[] { .17f, .25f, .24f, .20f, .15f }[i]; b.Add("spine", Horn(a - d * .05f, a + d * l * .55f + V(0, .01f, 0), a + d * l + V(0, -.05f, -.02f), .036f, .85f), Fang(lime, deep, l), i == 0 ? "head" : i < 3 ? "body" : "abd"); }
        var hard = Bitoru.Hard(green * .9f, deep, .24f).Also(null, (s, t) => { t.Color = Mix(t.Color, lime, .4f * s.Edge); return t; });
        b.Add("hip", Ball(default, .062f), Slime(new(.045f, .060f, .030f), wet)).Copies = c.On("thigh", .4f); b.Add("thigh", Quick.Joint(.40f, .034f, .046f, .026f), hard).Copies = c.On("thigh", .40f);
        var shin = Quick.Joint(.60f, .031f, .032f, .013f); foreach (var (y, l) in new[] { (.14f, .07f), (.29f, .09f), (.42f, .06f) }) shin = shin.Add(Horn(V(0, y, .018f), V(0, y + l * .3f, .03f + l * .5f), V(0, y + l, .03f + l * .8f), .014f), .006f); b.Add("shin", shin, hard, detail: 1.4f).Copies = c.On("shin", .60f);
        b.Add("foot", Join(.004f, Limb(default, V(0, .09f, 0), .016f, .015f), Horn(V(.004f, .08f, 0), V(.026f, .115f, .008f), V(.018f, .155f, -.006f), .013f).Both()), hard).Copies = c.On("foot", .14f);
        return b.Make(size, (r, m) => c.Clips("Pupa", r, m));
    }
}
