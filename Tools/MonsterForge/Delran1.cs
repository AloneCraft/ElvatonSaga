using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デルラン第 1 形態（110）。目も口も見えない、太った青い幼虫。皮の下に、まだ形にならない人の影が透ける。</summary>
public static class Delran1
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Supple = .5f, Move = Creep.Inch, Attack = Lunge.Slam, Weight = .6f, Cycle = .8f, Hump = .09f, Humps = 1, Strike = .42f, Belly = 80, Lift = new[] { 0, .04f, .26f, .62f, .98f }, Rest = new[] { 0f, 10, -6, -14 }, Slack = new[] { 12f, 30, 4, -28 }, At = new(0, .10f) };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .335f; var bar = new[] { (.74f, 0f), (.69f, .15f), (.56f, .275f), (.32f, .335f), (.02f, .325f), (-.28f, .275f), (-.60f, .230f), (-.90f, .175f), (-1.14f, .110f), (-1.26f, 0f) };
        var k = s.Bones(rig, y, .02f, -1.26f, 7, .40f, 1, .74f, z => Quick.At(z, bar)); k.Pitch = new[] { 4f }; k.Bend = .5f; k.Fall = 18; k.WalkPitch = new[] { 2f };
        var b = new Builder("Delran1", rig, 15000) { AoSize = .15f }; Vector3 blue = new(.13f, .32f, .95f), violet = new(.17f, .035f, .40f), pale = new(.52f, .62f, .92f), shade = new(.055f, .070f, .40f), flesh = new(.38f, .05f, .20f);
        float[] cut = { .10f, -.22f, -.52f, -.80f, -1.02f }; float Off(Vector3 p) => p.Z + .055f * Cos(Atan2(p.X, p.Y - y)); var nose = V(0, y, .74f);
        // 閉じた星形の切れ目（5 本）
        float Star(Vector3 p) { float r = new Vector2(p.X, p.Y - y).Length(), a = Atan2(p.X, p.Y - y), f = 2 * PI / 5; a -= f * Round(a / f); return p.Z < .5f ? 1 : Max(Abs(Sin(a)) * r, r - .21f); }
        // 内側から皮を押す影：右わきに開いた手、左わきに顔
        float Hand(Vector3 p) { if (p.X > -.05f) return 0; var q = new Vector2(p.Z - .26f, p.Y - .40f); float d = q.Length() - .060f; for (int i = 0; i < 5; i++) { float a = -.95f + .46f * i, l = i == 0 ? .10f : .155f - .01f * Abs(i - 2.6f); var u = new Vector2(Sin(a), Cos(a)); float t = Math.Clamp(Vector2.Dot(q, u), 0, l); d = Min(d, Vector2.Distance(q, u * t) - .017f); } return Step(.020f, -.006f, d); }
        float Mask(Vector3 p) { if (p.X < .05f) return 0; var q = new Vector2((p.Z - .20f) / .115f, (p.Y - .38f) / .155f); float face = Step(1.08f, .85f, q.Length()); foreach (var (c, r) in new[] { (new Vector2(-.38f, .22f), .20f), (new Vector2(.38f, .22f), .20f), (new Vector2(0, -.45f), .24f) }) face *= 1 - .95f * Step(r * 1.35f, r * .8f, Vector2.Distance(q, c)); return face; }
        var body = Quick.Bar(y, bar).Bump(.06f, p => -.050f * Pow(Quick.Groove(Off(p), .075f, cut), 1.3f) + .016f * Hand(p) + .018f * Mask(p) + .008f * Sdf.Noise(p * 4) - .016f * Step(.020f, .002f, Star(p))).And(Box(V(0, 1, 0), V(2, 1, 3)), .03f);
        var skin = Skin(blue, shade, .35f, .4f, 1.1f).Also(q => .0016f * q.Noise(.04f, 7), (q, t) => { float g = Quick.Groove(Off(q.P), .070f, cut), ink = Max(Hand(q.P), Mask(q.P)); t.Color = Mix(t.Color, violet, .95f * g); t.Color = Mix(t.Color, violet, .85f * Step(.10f, -.65f, q.Up + .2f * q.Noise(.1f))); t.Color = Mix(t.Color, shade * .55f, .72f * ink); t.Color = Mix(t.Color, flesh, .30f * Veins(q.P, .16f, 9, 2) * (1 - g)); t.Color = Mix(t.Color, pale, .55f * Step(.62f, .95f, q.Up) * Step(-.2f, .3f, q.Fbm(.2f, 3, 4)) * (1 - g)); float st = Step(.018f, .003f, Star(q.P)); t.Color = Mix(t.Color, flesh * .6f, .9f * st); t.Rough = .12f + .15f * Max(0, q.Noise(.05f, 8)); t.Soft = .95f; return t; });
        b.Add("body", body, skin, "*").Weight = s.Along(.28f); b.Focus(nose, .25f, 1.4f); return Serpent.Settle(b.Make(size, (r, m) => s.Clips("Delran1", r, m)));
    }
}
