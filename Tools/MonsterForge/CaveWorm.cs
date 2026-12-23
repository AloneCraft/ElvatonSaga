using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ケーブワム（063）。洞窟にすむ、目の無い巨大な青いイモムシ。丸い頭と、深い藍色の溝で分かれた節。</summary>
public static class CaveWorm
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Supple = .6f, Move = Creep.Inch, Attack = Lunge.Slam, Weight = .8f, Cycle = .8f, Hump = .09f, Humps = 1, Strike = .42f, Belly = 75, Lift = new[] { .06f, .20f, .14f, 0 }, Rest = new[] { 4f, 22, 26, 2, -16 }, Slack = new[] { 14f, 34, 30, -6, -26 }, At = new(.12f, .30f) };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .50f; var bar = new[] { (1.10f, 0f), (1.02f, .25f), (.86f, .415f), (.58f, .515f), (.25f, .500f), (.0f, .500f), (-.40f, .505f), (-.80f, .470f), (-1.18f, .380f), (-1.50f, .230f), (-1.64f, .13f), (-1.70f, 0f) };
        var k = s.Bones(rig, y, .0f, -1.70f, 6, .56f, 1, 1.10f, z => Quick.At(z, bar)); k.Pitch = new[] { 12f }; k.Face = new(2, 0, 0); k.Bend = .5f; k.Fall = 18; k.WalkPitch = new[] { 4f };
        var b = new Builder("CaveWorm", rig, 17000) { AoSize = .20f }; Vector3 blue = new(.17f, .30f, .74f), indigo = new(.040f, .018f, .26f), pale = new(.48f, .60f, .86f), violet = new(.30f, .11f, .34f), black = new(.018f, .010f, .025f);
        float[] cut = { .22f, -.22f, -.66f, -1.08f, -1.42f }; float Off(Vector3 p) => p.Z + .05f * Cos(Atan2(p.X, p.Y - y)); // 溝は、背で後ろへ下がる弧
        var mouth = V(0, y - .10f, 1.10f); float Rim(Vector3 p) => new Vector2(p.X, p.Y - mouth.Y).Length(); float Pucker(Vector3 p) => Step(.30f, .06f, Rim(p)) * Step(.80f, .95f, p.Z);
        var body = Quick.Bar(y, bar).Bump(.10f, p => -.095f * Pow(Quick.Groove(Off(p), .105f, cut), 1.4f) + .012f * Sdf.Noise(p * 3.2f) - .020f * Pucker(p) * Pow(.5f + .5f * Cos(13 * Atan2(p.X, p.Y - mouth.Y)), 2)); foreach (float z in new[] { .42f, 0f, -.44f, -.87f, -1.25f }) { float r = Quick.At(z, bar); body = body.Add(Egg(V(.62f * r, y - .82f * r, z), V(.17f * r + .02f, .10f * r + .03f, .10f)).Both(), .04f); } body = body.Cut(Join(.03f, Ball(mouth + V(0, 0, -.06f), .085f), Limb(mouth + V(0, 0, -.08f), mouth + V(0, .02f, -.30f), .075f, .10f)).Tag("mouth"), .035f).And(Box(V(0, 1.5f, 0), V(3, 1.5f, 4)), .03f);
        var skin = Skin(blue, new(.050f, .070f, .32f), .5f, .35f, 1.6f).Also(s => .0025f * s.Noise(.05f, 7), (s, t) => { float g = Quick.Groove(Off(s.P), .100f, cut), v = Veins(s.P, .20f, 9, 2); t.Color = Mix(t.Color, indigo, .95f * g); t.Color = Mix(t.Color, violet, .30f * v * Step(.1f, .5f, g)); t.Color = Mix(t.Color, pale, .42f * Step(.45f, .95f, s.Up) * Step(-.15f, .25f, s.Fbm(.22f, 3, 4)) * (1 - g)); t.Color = Mix(t.Color, indigo * .8f, .55f * Step(.20f, .02f, s.P.Y)); t.Color = Mix(t.Color, violet, .7f * Step(.09f, .01f, s.Dist("mouth"))); t.Color = Mix(t.Color, black, .95f * Step(.0f, -.025f, s.Dist("mouth"))); t.Rough = .16f + .22f * Max(0, s.Noise(.06f, 8)) + .1f * g; t.Soft = .9f; return t; });
        b.Add("body", body, skin, "*").Weight = s.Along(.42f);
        // 口の奥の内向きの歯。2 重に並べる
        for (int row = 0; row < 2; row++) { int n = 14; float r = .080f - .016f * row, z = -.055f - .055f * row; int w = row; b.Teeth("tooth", n, q => mouth + V(Sin(2 * PI * q * n / (n + 1f) + w * .2f) * r, Cos(2 * PI * q * n / (n + 1f) + w * .2f) * r, z), q => V(-Sin(2 * PI * q * n / (n + 1f) + w * .2f) * .9f, -Cos(2 * PI * q * n / (n + 1f) + w * .2f) * .9f, .30f), q => V(0, 0, 1), .052f, .011f, "head", null, new(.82f, .78f, .66f)); }
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("CaveWorm", r, m)));
    }
}
