using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>アイスナイト（026）。白く曇った氷と紫の氷の板鎧の騎士。猫の耳のような短い角のかぶと、太い氷の剣、細長い盾。</summary>
public static class IceKnight
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.84f, .32f, .48f, .42f, .145f, .12f).Spread(10); j.Attack = Strike.Slash; j.Death = Fall.Crumble; j.Weight = .6f; j.Hunch = 2; j.Crouch = .03f; j.Cycle = .95f; j.HandR = V(.42f, -.40f, .46f); j.AimR = V(.12f, 1, .12f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.44f, -.52f, .40f); j.ElbowL = V(1, -.2f, -.4f);
        var gl = Folk.Grip(j); var gr = gl with { X = -gl.X }; var face = V(1, 0, 0); j.GripR = (Vector3.UnitZ, -Vector3.UnitY); j.GripL = (Vector3.UnitY, face); j.AimL = V(0, 1, 0); j.EdgeL = V(.55f, 0, 1); var rig = j.Build(fingers: false, toes: false); var b = new Builder("IceKnight", rig, 24500) { AoSize = .12f };
        Vector3 white = new(.80f, .84f, .90f), violet = new(.33f, .095f, .88f), deep = new(.075f, .022f, .22f), pale = new(.66f, .52f, .95f);
        // 氷：内に走る白いひびと、面ごとに違う明るさ、縁の霜
        Stuff Ice(Vector3 a, Vector3 d, float glow) => new() { Height = s => -.0022f * Cracks(s, .10f, .003f, 3, .45f) + .0012f * s.Noise(.012f, 4) + .0016f * (Cells(s.P / .075f).id - .5f), Paint = s => { var f = Cells(s.P / .075f); var c = Mix(a, d, .10f + .55f * Max(0, s.Fbm(.14f, 4, 2)) + .22f * f.id); c = Mix(c, white * 1.08f, .55f * Veins(s.P, .13f, 12, 5) + .8f * Cracks(s, .10f, .003f, 3, .45f)); c = Mix(c, white * 1.1f, .85f * Step(.10f, .45f, s.Edge + .25f * s.Noise(.02f))); c = Mix(c, d * .6f, .6f * (1 - s.Ao)); return new(c, .14f + .30f * Step(0, .5f, s.Fbm(.07f, 3, 9)), 1, .8f, glow * (.5f + .5f * f.id)); } };
        var frost = Ice(white, pale * .85f, .05f); var purple = Ice(violet, deep * 2.2f, .10f); var voidy = new Stuff { Height = s => .003f * s.Noise(.03f), Paint = s => new(Mix(deep * .30f, violet * .7f, .5f * Step(.1f, .5f, s.Fbm(.10f, 3, 4))), .4f, 1, .3f, .25f * Step(.15f, .5f, s.Fbm(.10f, 3, 4))) };
        var body = Folk.Muscle(j, .056f, .076f, V(.215f, .22f, .125f), .60f, .3f).Add(Folk.Hands(j, .050f, 1, 1).S, .02f); b.Add("core", body, voidy, "*", 0, .6f); b.Suit(j, body, purple, .020f, 1.6f, 4, n => n is "lame" or "greave" or "rere" or "couter" or "poleyn" ? frost : purple);
        foreach (int s in new[] { 1, -1 }) b.Add("gaunt" + (s > 0 ? "_l" : "_r"), Egg(gl with { X = gl.X * s } + V(.012f * s, .012f, 0), V(.052f, .066f, .062f)).Bump(.006f, p => .006f * Abs(Sin(p.Z * 95))), purple, s > 0 ? "hand_l" : "hand_r").Max = 300;
        // のどの白い三角の板、肩から垂れるつらら
        b.Add("gorget", Plate(new Vector2[] { new(-.105f, .06f), new(.105f, .06f), new(.02f, -.115f), new(-.02f, -.115f) }, .016f, .003f, q => -3.2f * q.X * q.X).Turn(Vector3.UnitX, -16).Move(0, 1.40f, .160f), frost, "chest").Max = 160; var icicle = b.Add("icicle", Rod((V(0, 0, 0), .011f), (V(.002f, .05f, 0), .007f), (V(0, .11f, 0), .001f)), frost, "*"); icicle.Copies = new(); icicle.Max = 30; icicle.Shade = false; foreach (int s in new[] { 1, -1 }) for (int i = 0; i < 9; i++) { float a = -1.3f + .33f * i; icicle.Copies.Add(new Copy { At = j.Shoulder with { X = j.Shoulder.X * s } + V((.06f + .06f * Cos(a)) * s, -.045f, .115f * Sin(a)), Q = Shape.Frame(-Vector3.UnitY, Vector3.UnitZ), Scale = .6f + .6f * Abs(Sin(i * 2.3f)), Bone = s > 0 ? "arm_l" : "arm_r" }); } for (int i = 0; i < 9; i++) { float a = i * 40 * PI / 180; icicle.Copies.Add(new Copy { At = V(.15f * Sin(a), j.Pelvis.Y - .035f, .115f * Cos(a)), Q = Shape.Frame(-Vector3.UnitY, Vector3.UnitZ), Scale = .7f + .5f * Abs(Sin(i * 1.7f)), Bone = "pelvis" }); }
        // かぶと：短く太い角、鼻当てで分かれた目のすき間、広がるほお
        var c = V(0, 1.705f, .012f); var helm = Join(.03f, Egg(c, V(.112f, .140f, .128f)), Cone(c + V(0, -.155f, .0f), c + V(0, -.02f, 0), .135f, .108f, .01f), Limb(c + V(0, .13f, -.09f), c + V(0, .06f, .10f), .030f, .024f)).Cut(Box(c + V(0, .012f, .13f), V(.090f, .013f, .10f), .003f).Tag("slit"), .003f).Cut(Box(c + V(0, -.12f, .13f), V(.012f, .055f, .10f), .003f).Tag("slit2"), .003f).Add(Box(c + V(0, -.005f, .118f), V(.013f, .060f, .020f), .005f), .004f);
        var ear = Rod((V(.070f, .075f, 0), .052f), (V(.105f, .165f, -.005f), .038f), (V(.118f, .262f, -.010f), .003f)).Move(c); helm = helm.Add(ear.Both(), .02f); b.Add("helm", helm, frost.Also(null, (s, t) => { float low = Step(-.05f, -.13f, s.P.Y - c.Y); t.Color = Mix(t.Color, violet, .75f * low); float k = Max(s.Near("slit", .004f), s.Near("slit2", .004f)); t.Color = Mix(t.Color, deep * .3f, k); t.Glow *= 1 - k; return t; }), "head", 0, 1.5f); foreach (int s in new[] { 1, -1 }) b.Add("glow", Egg(c + V(.043f * s, .012f, .098f), V(.026f, .008f, .010f)), new Stuff { Paint = _ => new(new(.75f, .55f, 1), .4f, 1, 0, 2.4f) }, "head").Max = 70;
        // 剣：幅の広い白い氷の刃
        Shape Hold(Shape s) => s.Place(gr, Vector3.UnitZ, Vector3.UnitX); b.Add("blade", Hold(Blade(.74f, .135f, .036f, .17f, 0, false, .85f).Bump(.006f, p => .006f * Sdf.Noise(p * 17)).Move(0, .085f, 0)), frost, "hand_r", 0, 1.3f).Max = 700; b.Add("hilt", Hold(Join(.008f, Limb(V(0, -.12f, 0), V(0, .10f, 0), .016f, .016f), Rod((V(-.135f, .115f, 0), .006f), (V(-.07f, .085f, 0), .022f), (V(0, .082f, 0), .028f), (V(.07f, .085f, 0), .022f), (V(.135f, .115f, 0), .006f)), Ball(V(0, -.14f, 0), .028f))), purple, "hand_r").Max = 420;
        // 盾：上辺が平らで、下が細くとがる
        var line = Shape.Smooth(new(-.155f, .40f), new(0, .42f), new(.155f, .40f), new(.165f, .10f), new(.115f, -.25f), new(0, -.56f), new(-.115f, -.25f), new(-.165f, .10f)); Shape Sh(Shape s) => s.Place(gl + face * .075f, Vector3.UnitY, face); float Bow(Vector2 q) => .05f - 1.6f * q.X * q.X; b.Add("shield", Sh(Plate(line, .024f, .005f, Bow).Add(Limb(V(0, .36f, .055f), V(0, -.46f, .050f), .020f, .008f), .012f)), purple, "hand_l", 0, 1.4f).Max = 1100; b.Add("rim", Sh(Plate(line, .040f, .008f, Bow).Cut(Plate(line, .2f, 0).Size(.88f))), frost, "hand_l").Max = 1100;
        return b.Make(size, (r, m) => j.Clips("IceKnight", r, m));
    }
}
