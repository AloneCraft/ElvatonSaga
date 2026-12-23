using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>メタフロッグ（004）。背が山のように盛り上がった、いぼだらけの大きな毒ヒキガエル。長い舌を打ち出す。</summary>
public static class MetaFrog
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var q = Quadruped.Lizard(.62f, .66f, .38f, .12f, 4, .44f); q.Move = Stride.Hop; q.Fall = Drop.Back; q.Attack = Maul.Spit; q.Weight = .6f; q.Cycle = .8f; q.Lift = .18f; q.Reach = .10f; q.JawMax = 30;
        q.Fore = new(V(.25f, .42f, .24f), V(.42f, .30f, .20f), V(.38f, .10f, .30f), V(.40f, .035f, .36f), V(.46f, .02f, .50f)); q.Hind = new(V(.24f, .36f, -.34f), V(.52f, .42f, -.06f), V(.46f, .10f, -.42f), V(.50f, .035f, -.24f), V(.60f, .02f, .02f));
        q.Pelvis = V(0, .46f, -.34f); q.Spine = V(0, .56f, -.12f); q.Chest = V(0, .56f, .10f); q.Heads[0] = new("", V(0, .56f, .28f), V(0, .57f, .36f), V(0, .52f, .78f), V(0, .50f, .30f), V(0, .44f, .74f)); q.RTorso = .34f; q.RNeck = .26f; q.RHead = .24f; q.RFore = .085f; q.RHind = .165f;
        var rig = q.Build(); rig.Add("throat", "jaw", V(0, .40f, .46f), .12f, V(0, .34f, .60f)); rig.Add("tongue", "head", V(0, .495f, .30f), .03f, V(0, .495f, .66f)); rig.B[^1].Loose = rig.B[^2].Loose = true;
        q.Extra = (p, clip, f, t) => { float o = clip == "Attack" ? Step(.24f, .34f, f) * Step(.62f, .44f, f) : 0; p.T[rig["tongue"]] = V(0, .02f * o, .62f * o); float g = clip == "Idle" ? .5f - .5f * Cos(4 * PI * f) : 0; p.T[rig["throat"]] = V(0, -.030f * g, .030f * g); };
        var b = new Builder("MetaFrog", rig, 21000) { AoSize = .16f }; Vector3 green = new(.060f, .215f, .016f), dark = new(.012f, .045f, .008f), lime = new(.18f, .44f, .014f), belly = new(.36f, .44f, .14f), black = new(.010f, .014f, .008f);
        // 山のように盛った背と、平たく広い頭
        var hump = Join(.14f, Egg(V(0, .62f, -.10f), V(.44f, .42f, .50f)), Egg(V(0, .42f, -.22f), V(.46f, .32f, .46f)), Egg(V(0, .50f, .18f), V(.40f, .34f, .34f))); var face = Join(.08f, Egg(V(0, .50f, .44f), V(.37f, .17f, .34f)), Egg(V(.17f, .47f, .40f), V(.20f, .14f, .30f)).Both());
        const float lip = .475f; float Split(Vector3 p) => p.Y - (lip + .05f * Pow(Abs(p.X) / .36f, 2) - .02f * Step(.5f, .8f, p.Z)); // 口の裂け目。端で少し上がる
        var under = Custom(p => Max(Split(p), .30f - p.Z), V(-.6f, .1f, .28f), V(.6f, .6f, .95f)); var top = Custom(p => -Split(p) + .004f, V(-.6f, .4f, .2f), V(.6f, .9f, .95f));
        var body = hump.Add(face, .10f).Cut(under.Tag("mouth"), .02f); var brow = V(.200f, .675f, .455f); body = body.Add(Ball(brow, .098f).Both(), .06f).Cut(Egg(brow + V(.040f, .010f, .055f), V(.060f, .044f, .060f)).Both().Tag("eye"), .015f);
        body = body.Add(Join(.03f, Limb(q.Fore.Hip, q.Fore.Knee, .105f, .078f), Limb(q.Fore.Knee, q.Fore.Ankle, .080f, .050f)).Both(), .05f).Add(Join(.04f, Limb(q.Hind.Hip, q.Hind.Knee, .175f, .115f), Limb(q.Hind.Knee, q.Hind.Ankle, .105f, .060f), Limb(q.Hind.Ankle, q.Hind.Ball, .058f, .048f)).Both(), .045f);
        Shape Hand(Quadruped.Leg l, int n, float spread, float r, bool web) { var parts = new List<Shape> { Egg(l.Ball + V(0, .018f, 0), V(.070f, .036f, .080f)) }; var d = l.Toe - l.Ball; float a0 = Atan2(d.X, d.Z), len = new Vector2(d.X, d.Z).Length(); for (int i = 0; i < n; i++) { float u = n == 1 ? 0 : i / (n - 1f) * 2 - 1, a = a0 + u * spread; var tip = l.Ball + V(Sin(a), 0, Cos(a)) * len * (1.18f - .22f * Abs(u)); tip.Y = r * 1.6f; parts.Add(Limb(l.Ball + V(0, .018f, 0), tip, r * 1.25f, r * .8f)); parts.Add(Ball(tip, r * 1.15f)); } var s = Join(.018f, parts.ToArray()); return web ? s.Add(Egg(l.Ball + V(Sin(a0), 0, Cos(a0)) * len * .52f + V(0, .012f, 0), V(.125f, .011f, .125f)), .02f) : s; }
        body = body.Add(Join(0, Hand(q.Fore, 4, .85f, .021f, false), Hand(q.Hind, 5, .72f, .023f, true)).Both(), .03f); var plain = body; body = body.Bump(.012f, p => .010f * Sdf.Noise(p * 7) + .004f * Sdf.Noise(p * 22));
        var hide = Skin(green, dark, 1.1f, .1f, 1.3f).Also(s => .0035f * Pow(1 - Cells(s.P / .034f).d1, 2), (s, t) => { float up = s.Up, low = Step(.45f, .20f, s.P.Y + .05f * s.Fbm(.12f)) * Step(.25f, -.35f, up); t.Color = Mix(t.Color, lime, .55f * Step(.05f, .45f, s.Fbm(.17f, 3, 3))); t.Color = Mix(t.Color, dark, .6f * Step(.10f, .4f, s.Fbm(.13f, 3, 8))); t.Color = Mix(t.Color, belly, .85f * low); float edge = Step(.030f, .008f, Abs(Split(s.P))) * Step(.22f, .30f, s.P.Z); t.Color = Mix(t.Color, lime * 1.25f, .85f * edge); t.Color = Mix(t.Color, lime, .7f * Step(.085f, .02f, s.P.Y)); float e = s.Near("eye", .02f); t.Color = Mix(t.Color, lime * 1.2f, .8f * Step(.055f, .03f, s.Dist("eye"))); t.Color = Mix(t.Color, black, .9f * e); float m = Step(.0f, -.012f, s.Dist("mouth")) * Step(.31f, .34f, s.P.Z) * Step(.34f, .37f, s.P.Y); t.Color = Mix(t.Color, new(.36f, .09f, .10f), m); t.Rough = .30f + .25f * Max(0, s.Noise(.05f, 5)) - .1f * m; t.Soft = .6f; return t; });
        var skin = q.Skin(rig).Hull(rig, q, hump, .13f); b.Add("body", body, hide, "*").Weight = skin; b.Focus(V(0, .56f, .52f), .34f, 1.7f);
        // 下あごとのど
        var chin = Join(.06f, face.Grow(-.004f), Egg(V(0, .40f, .42f), V(.30f, .13f, .28f))).Cut(top, .012f).And(Box(V(0, .45f, .68f), V(.6f, .4f, .42f)), .03f); int ja = rig["jaw"], th = rig["throat"]; b.Add("jaw", chin, hide, "jaw").Weight = p => { float k = Step(.15f, .02f, Vector3.Distance(p, V(0, .33f, .50f)) - .06f); return new() { (ja, 1 - k), (th, k) }; };
        b.Add("tongue", Tube((V(0, .492f, .34f), .040f), (V(0, .492f, .50f), .042f), (V(0, .490f, .62f), .050f), (V(0, .490f, .69f), .038f)).Stretch(V(1, .55f, 1), V(0, .49f, 0)), Slime(new(.62f, .20f, .22f), new(.34f, .07f, .09f)), "tongue").Max = 420;
        foreach (int s in new[] { 1, -1 }) b.Eye("eye", (brow + V(.020f, .008f, .030f)) with { X = (brow.X + .020f) * s }, .072f, V(.62f * s, .12f, 1), new(.78f, .50f, .06f), "head", .80f, white: new(.60f, .42f, .08f)).Max = 420;
        // いぼと、黒い穴の開いた毒腺
        var wart = b.Add("wart", Egg(V(0, 0, 0), V(.036f, .026f, .036f)).Bump(.004f, p => .003f * Sdf.Noise(p * 60)), Skin(new(.085f, .24f, .016f), green, .4f, 0, .6f), "*"); wart.Copies = Parts.Scatter(plain, .125f, p => p.Y > .42f && p.Z < .34f || p.Y > .40f && Abs(p.X) > .38f ? 1 : 0, _ => V(0, .1f, -1), .92f, .008f, p => .55f + 1.1f * Abs(Sdf.Noise(p * 13)), 5, 46); wart.Weight = skin; wart.Shade = false; wart.Max = 40; wart.Min = 30;
        var gland = b.Add("gland", Egg(V(0, 0, 0), V(.074f, .050f, .074f)).Cut(Egg(V(0, .052f, 0), V(.024f, .038f, .024f)).Tag("pore"), .014f), Skin(new(.17f, .40f, .015f), new(.06f, .18f, .012f), .5f, 0, .7f).Also(null, (s, t) => { t.Color = Mix(t.Color, black, s.Near("pore", .006f)); t.Rough = .16f; t.Glow = .10f * Step(.03f, .005f, s.Dist("pore")) * (1 - s.Near("pore", .003f)); return t; }), "*"); gland.Copies = new(); gland.Weight = skin; gland.Shade = false; gland.Max = 180;
        foreach (var d in new[] { V(.55f, 1, .35f), V(-.55f, 1, .30f), V(.85f, .75f, -.35f), V(-.85f, .80f, -.45f), V(.15f, 1, -.55f), V(-.95f, .45f, .10f), V(.95f, .42f, .05f) }) { var dir = Vector3.Normalize(d); var c = V(0, .58f, -.10f); while (plain.F(c) < -.012f) c += dir * .004f; b.Pieces[^1].Copies.Add(new Copy { At = c, Q = Shape.Frame(dir, Vector3.UnitZ), Scale = .8f + .35f * Abs(Sin(d.X * 9)) }); }
        return b.Make(size, (r, m) => q.Clips("MetaFrog", r, m));
    }
}
