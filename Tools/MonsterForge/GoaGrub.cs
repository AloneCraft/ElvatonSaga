using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ゴア（062）。青い金属のような大きな丸い頭に、黄緑の帯の尾が付いた、しずく形の太いイモムシ。</summary>
public static class GoaGrub
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Supple = .4f, Move = Creep.Inch, Attack = Lunge.Slam, Weight = .75f, Cycle = .8f, Hump = .06f, Humps = 1, Strike = .35f, Belly = 100, Lift = new[] { 0, .02f, .06f, .12f }, Rest = new[] { 0f, 16, 10, -14 }, Cheek = 40, Slack = new[] { 10f, 26, 14, -10 }, At = new(0, .15f), JawOpen = 34 };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .465f; var bar = new[] { (.84f, 0f), (.78f, .20f), (.64f, .365f), (.38f, .465f), (.05f, .475f), (-.28f, .400f), (-.58f, .315f), (-.86f, .225f), (-1.04f, .13f), (-1.10f, 0f) };
        var k = s.Bones(rig, y, -.05f, -1.10f, 5, .42f, 1, .96f, z => Quick.At(z, bar)); k.Pitch = new[] { 3f }; k.Face = new(0, 0, 0); k.Bend = .4f; k.Fall = 14; k.WalkPitch = new[] { 2f }; foreach (int x in new[] { 1, -1 }) rig.Add(x > 0 ? "jaw_l" : "jaw_r", "head", V(.19f * x, .22f, .66f), .05f, V(.10f * x, .11f, .98f)); s.Extra = (p, clip, f, t) => { float open = clip == "Attack" ? .10f + .6f * Step(.08f, .20f, f) * Step(.46f, .38f, f) : clip == "Hurt" ? .5f * Sin(PI * f) + .10f : clip == "Death" ? .10f - .60f * Step(0, .3f, f) : .10f * (2 - Cos(2 * PI * f)); p.Rot(rig["jaw_l"], Vector3.UnitY, .60f * open); p.Rot(rig["jaw_r"], Vector3.UnitY, -.60f * open); };
        var b = new Builder("GoaGrub", rig, 15000) { AoSize = .15f }; Vector3 blue = new(.060f, .085f, .66f), deep = new(.012f, .014f, .10f), olive = new(.34f, .33f, .035f), moss = new(.12f, .11f, .015f), black = new(.016f, .015f, .022f);
        float[] cut = { -.24f, -.50f, -.68f, -.88f }; float Olive(float z) => Max(Step(-.26f, -.28f, z) * Step(-.48f, -.46f, z), Step(-.70f, -.72f, z) * Step(-.86f, -.84f, z));
        var body = Quick.Bar(y, bar).Bump(.05f, p => -.045f * Quick.Groove(p.Z, .055f, cut) + .022f * Olive(p.Z) + .005f * Sdf.Noise(p * 6)); body = body.Cut(Egg(V(0, .15f, .74f), V(.15f, .10f, .16f)).Tag("mouth"), .03f); foreach (float z in new[] { .30f, .12f, -.06f, -.34f, -.58f, -.78f }) body = body.Add(Limb(V(.17f, .17f, z), V(.20f, .035f, z), .075f, .050f).Both(), .03f);
        body = body.And(Box(V(0, 1, 0), V(3, 1, 3)), .02f);
        var skin = Bitoru.Hard(blue, deep, .13f).Over(Skin(olive, moss, .8f, .3f, 1).Also(null, (s, t) => { t.Rough = .30f; return t; }), s => Olive(s.P.Z)).Also(null, (s, t) => { float g = Quick.Groove(s.P.Z, .045f, cut); t.Color = Mix(t.Color, black, .85f * g); t.Rough = Mix(t.Rough, .25f, g); t.Color = Mix(t.Color, black, .92f * Step(.02f, -.02f, s.Dist("mouth"))); t.Color = Mix(t.Color, new(.55f, .65f, .95f), .35f * Step(.80f, 1, Vector3.Dot(s.N, Vector3.Normalize(V(.35f, .8f, .45f)))) * Step(-.2f, 0, s.P.Z)); return t; });
        b.Add("body", body, skin, "*").Weight = s.Along(.36f);
        var horn = Skin(olive, moss, .5f, .1f, .6f).Also(null, (s, t) => { t.Rough = .28f; t.Color = Mix(t.Color, black, .7f * Step(.86f, .97f, s.P.Z)); return t; }); foreach (int x in new[] { 1, -1 }) { b.Add("jaw", Join(.02f, Horn(V(.20f * x, .235f, .64f), V(.31f * x, .20f, .86f), V(.045f * x, .19f, 1.00f), .100f, .7f), Horn(V(.20f * x, .19f, .88f), V(.15f * x, .185f, .90f), V(.10f * x, .185f, .905f), .030f)), horn, x > 0 ? "jaw_l" : "jaw_r", detail: 1.3f); for (int i = 0; i < 3; i++) b.Add("eye", Ball(V((.245f + .045f * i) * x, .335f + .020f * i, .735f - .045f * i), .021f), Flat(black, .05f), "head").Max = 80; }
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("GoaGrub", r, m)));
    }
}
