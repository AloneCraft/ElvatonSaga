using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ハンマーヘッド（055）。左右に張り出す白い槌形の頭と、白い大きな拳を持つ、青いシュモクザメの拳闘士。</summary>
public static class Hammerhead
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.35f, .37f, .47f, .42f, .12f, .15f).Spread(12); j.Attack = Strike.Punch; j.Death = Fall.Forward; j.Weight = .6f; j.Hunch = 18; j.Crouch = .14f; j.Wide = .14f; j.Stagger = .30f; j.HandL = V(.26f, -.36f, .60f); j.HandR = V(.34f, -.50f, .22f); j.ElbowL = j.ElbowR = V(1, -.3f, -.7f); j.Cycle = .85f; j.Head += V(0, -.03f, .05f);
        var rig = j.Build(fingers: false, toes: false); rig.Add("jaw", "head", V(0, 2.055f, .10f), .06f, V(0, 2.00f, .36f)); var b = new Builder("Hammerhead", rig, 24000) { AoSize = .18f }; Vector3 blue = new(.075f, .105f, .80f), navy = new(.020f, .026f, .24f), white = new(.80f, .80f, .78f), grey = new(.40f, .40f, .46f), flesh = new(.45f, .10f, .12f);
        var body = Folk.Muscle(j, .108f, .140f, V(.33f, .31f, .23f), .74f, 1.25f, .15f); var fist = Folk.Hands(j, .112f, .95f, .95f, 3).S.Add(Egg(Vector3.Lerp(j.Wrist, j.Knuckle, .62f), V(.115f, .125f, .125f)).Both(), .05f); body = body.Add(fist, .04f).Add(Folk.Foot(j, .088f, 3).S.Both(), .03f);
        // 槌の頭：平たく横へ長い。両端に目、下側に口
        var o = V(0, 2.15f, .20f); var bar = Join(.05f, Egg(o + V(0, .01f, 0), V(.20f, .115f, .235f)), Limb(o + V(-.34f, .0f, .045f), o + V(.34f, .0f, .045f), .088f, .088f), Egg(o + V(.37f, .005f, .045f), V(.105f, .100f, .125f)).Both(), Limb(o + V(0, .02f, -.05f), j.Neck + V(0, .03f, -.06f), .150f, .205f)); bar = bar.Stretch(V(1, 1.05f, 1), o);
        var eye = o + V(.455f, .010f, .075f); bar = bar.Cut(Egg(eye + V(.012f, 0, .010f), V(.030f, .034f, .034f)).Both().Tag("eye"), .012f).Cut(Limb(o + V(.20f, -.03f, .150f), o + V(.24f, -.035f, .145f), .010f, .010f).Both().Tag("nose"), .01f); var gap = Egg(o + V(0, -.155f, .10f), V(.150f, .075f, .185f)); bar = bar.Cut(gap.Tag("mouth"), .02f); body = body.Add(bar, .06f);
        for (int i = 0; i < 4; i++) { int z = i; body = body.Cut(Limb(V(.165f, 2.02f - .012f * i, .02f - .045f * i), V(.205f, 1.90f - .012f * i, .05f - .045f * i), .007f, .007f).Both().Tag("gill"), .010f); }
        float Pale(Vector3 p) { float n = .035f * Sdf.Noise(p * 10); float h = Step(1.99f, 2.06f, p.Y + n) * Step(-.12f, -.02f, p.Z + n); float a = Vector3.Dot(p with { X = Abs(p.X) } - j.Wrist, Vector3.Normalize(j.Knuckle - j.Wrist)); float hand = Vector3.Distance(p with { X = Abs(p.X) }, j.Knuckle) < .36f ? Step(-.05f, .03f, a + n) : 0; return Max(h, Max(hand, Step(.24f, .15f, p.Y + n))); }
        var hide = Skin(blue, navy, .35f, .25f, 1.6f).Also(s => .0010f * s.Noise(.008f, 3), (s, t) => { t.Color = Mix(t.Color, blue * 1.35f, .4f * Step(.1f, .5f, s.Fbm(.25f, 3, 3))); t.Rough = .36f + .1f * s.Noise(.04f); return t; }).Over(Skin(white, grey, .6f, .15f, 1.4f).Also(s => -.0030f * Step(.93f, 1, Streak(s.P, V(.6f, 1, .3f), .010f, .10f, 5)), (s, t) => { t.Color = Mix(t.Color, new(.55f, .32f, .32f), .5f * Step(.55f, .9f, Streak(s.P, V(.6f, 1, .3f), .010f, .10f, 5))); t.Color = Mix(t.Color, grey, .4f * Max(0, s.Fbm(.12f, 3, 6))); return t; }), s => Pale(s.P)).Also(null, (s, t) => { t.Color = Mix(t.Color, flesh, Step(.004f, -.012f, s.Dist("mouth"))); t.Color = Mix(t.Color, navy * .5f, .9f * Max(s.Near("eye", .012f), Max(s.Near("gill", .006f), s.Near("nose", .008f)))); float st = s.P.Y > o.Y && Abs(s.P.X) > .18f && Abs(s.P.X) < .47f ? Step(.030f, .016f, Abs(s.P.Z - o.Z - .02f + .10f * (.45f - Abs(s.P.X)))) : 0; t.Color = Mix(t.Color, blue, .9f * st); return t; });
        b.Add("body", body, hide, "* !jaw"); b.Focus(o, .42f, 1.4f); foreach (int s in new[] { 1, -1 }) b.Eye("eye", eye with { X = (eye.X + .002f) * s }, .034f, V(s, .05f, .55f), new(.10f, .22f, 1), "head", .62f, slit: true, glow: .35f, white: new(.40f, .50f, .75f)).Max = 200;
        b.Add("jaw", Join(.03f, Tube((o + V(.125f, -.125f, -.02f), .030f), (o + V(.115f, -.185f, .13f), .036f), (o + V(0, -.200f, .215f), .040f), (o + V(-.115f, -.185f, .13f), .036f), (o + V(-.125f, -.125f, -.02f), .030f)), Egg(o + V(0, -.215f, .08f), V(.105f, .030f, .125f))), hide.Also(null, (s, t) => { float inn = Step(.0f, .6f, s.Up) * Step(.10f, .08f, Abs(s.P.X)) * Step(o.Z + .19f, o.Z + .16f, s.P.Z); t.Color = Mix(Mix(white, grey, .3f + .3f * s.Noise(.03f)), flesh, inn); return t; }), "jaw").Max = 700;
        Vector3 Arc(float t, float y, float r) { float a = (t - .5f) * 2.7f; return o + V(Sin(a) * .125f * r, y, .03f + Cos(a) * .175f * r); } Vector3 Out(float t) => V(Sin((t - .5f) * 2.7f), 0, Cos((t - .5f) * 2.7f)); b.Teeth("tooth", 13, t => Arc(t, -.095f, 1), _ => V(0, -1, .1f), Out, .058f, .019f, "head", t => .8f + .3f * Abs(Sin(t * 30)), new(.88f, .85f, .74f)); b.Teeth("tooth2", 11, t => Arc(t, -.170f, 1), _ => V(0, 1, .1f), Out, .050f, .017f, "jaw", null, new(.88f, .85f, .74f));
        b.Add("fin", Plate(Smooth(new(-.13f, 0), new(-.02f, .13f), new(.10f, .22f), new(.085f, .10f), new(.12f, 0)), .020f, .006f).Turn(Vector3.UnitY, 90).Turn(Vector3.UnitX, -40).Move(0, 1.72f, -.165f), hide, "chest").Max = 260;
        b.Add("loin", Folk.Muscle(j, .108f, .140f, V(.33f, .31f, .23f), .74f, 0, .15f).Grow(.014f).And(Box(j.Pelvis + V(0, -.03f, 0), V(.5f, .17f, .5f)).Bump(.02f, p => .014f * Sdf.Noise(p * 12)), .01f), Leather(new(.035f, .05f, .20f)), "pelvis thigh_l thigh_r spine").Max = 1300;
        return b.Make(size, (r, m) => j.Clips("Hammerhead", r, m));
    }
}
