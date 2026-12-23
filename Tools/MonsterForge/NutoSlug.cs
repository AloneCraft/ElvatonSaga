using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ヌト（025）。ぬめる桃色の、一つ目の肉の幼虫。頭を低くし、尾を後ろの上へ持ち上げる。</summary>
public static class NutoSlug
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Supple = 0.65f, Move = Creep.Inch, Attack = Lunge.Slam, Weight = .35f, Cycle = .7f, Hump = .07f, Humps = 1, Strike = .30f, Belly = 80, Lift = new[] { 0, .02f, .16f, .46f }, Rest = new[] { 0f, 10, -8, -16 }, Slack = new[] { 10f, 26, 6, -26 }, At = new(0, .12f) };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .235f; var bar = new[] { (.66f, 0f), (.62f, .085f), (.52f, .160f), (.34f, .225f), (.08f, .250f), (-.20f, .225f), (-.48f, .150f), (-.72f, .085f), (-.88f, .045f), (-.92f, 0f) };
        var k = s.Bones(rig, y, .05f, -.90f, 6, .36f, 1, .66f, z => Quick.At(z, bar)); k.Pitch = new[] { 5f }; k.Face = new(-4, 0, 0); k.Bend = .55f; k.Fall = 20; k.WalkPitch = new[] { 2f };
        var b = new Builder("NutoSlug", rig, 13000) { AoSize = .10f }; Vector3 pink = new(.84f, .55f, .47f), flesh = new(.62f, .30f, .26f), plum = new(.24f, .085f, .17f);
        // 浅い横じわ。背の筋と腹の足裏で、上下をはっきりさせる
        float Fold(Vector3 p) { float q = p.Z * 11.5f + .5f * Sdf.Noise(p * 6) + .35f * Cos(3 * Atan2(p.X, p.Y - y)); return Pow(.5f + .5f * Sin(q * 2 * PI), 3); }
        var body = Quick.Bar(y, bar).Bump(.014f, p => -.006f * Fold(p) * Step(.60f, .45f, p.Z) + .006f * Sdf.Noise(p * 9)); body = body.Add(Egg(V(0, .055f, -.05f), V(.175f, .055f, .42f)), .05f);
        var eye = V(.105f, y + .085f, .495f); body = body.Add(Ball(eye, .105f), .05f).Cut(Ball(eye + V(.012f, .018f, .035f), .080f), .012f).Tag("skin").And(Box(V(0, 1, 0), V(2, 1, 3)), .02f);
        var skin = Skin(pink, flesh, .4f, .85f, .7f).Also(s => .0012f * Veins(s.P, .13f, 4, 2), (s, t) => { float v = Veins(s.P, .13f, 4, 2) * Step(-.2f, .3f, s.Fbm(.2f, 3, 5)); t.Color = Mix(t.Color, new(.30f, .17f, .30f), .45f * v); t.Color = Mix(t.Color, plum, .22f * Fold(s.P) * Step(.6f, .4f, s.P.Z)); t.Color = Mix(t.Color, flesh * .8f, .55f * Step(.12f, .02f, s.P.Y)); t.Rough = .14f + .16f * Max(0, s.Noise(.03f, 8)); t.Soft = .95f; return t; });
        b.Add("body", body, skin, "*").Weight = s.Along(.28f); b.Focus(V(.08f, .30f, .50f), .20f, 1.8f);
        b.Eye("eye", eye + V(.008f, .012f, .012f), .083f, V(.38f, .10f, 1), new(.10f, .04f, .05f), "head", .62f, white: new(.80f, .74f, .66f));
        b.Folds("body"); return Serpent.Settle(b.Make(size, (r, m) => s.Clips("NutoSlug", r, m)));
    }
}
