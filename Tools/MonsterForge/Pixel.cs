using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ピクセル（076）。悪魔に取りつかれ、体が滅んでも戦う騎士。青黒い鎧が骨に食いこみ、すき間から桃色の腱がのぞく。剣と盾の縁は緑に光る。</summary>
public static class Pixel
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.10f, .37f, .47f, .43f, .185f, .14f).Spread(12); j.Attack = Strike.Slash; j.Death = Fall.Crumble; j.Weight = .7f; j.Hunch = 7; j.Crouch = .06f; j.Cycle = 1.15f; j.Sway = 1.5f; j.Stagger = .22f; j.HandR = V(.50f, -.30f, .48f); j.AimR = V(.05f, 1, .10f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.44f, -.56f, .42f); j.ElbowL = V(1, -.2f, -.4f);
        var gl = Folk.Grip(j); var gr = gl with { X = -gl.X }; var face = V(1, 0, 0); j.GripR = (Vector3.UnitZ, -Vector3.UnitY); j.GripL = (Vector3.UnitY, face); j.AimL = V(0, 1, 0); j.EdgeL = V(.50f, 0, 1); var rig = j.Build(fingers: false, toes: false); var b = new Builder("Pixel", rig, 24800) { AoSize = .13f };
        Vector3 iron = new(.12f, .22f, .74f), dark = new(.022f, .032f, .13f), pink = new(1f, .33f, .54f), wine = new(.42f, .06f, .16f), green = new(.24f, .95f, .08f), rust = new(.17f, .075f, .040f);
        // 芯：骨にからむ桃色の腱。腰は背骨だけ
        var chest = V(.205f, .22f, .135f); var thin = Folk.Muscle(j, .052f, .072f, chest, .20f, .9f, .065f).Cut(Egg(V(0, 1.20f, .13f), V(.17f, .10f, .17f)), .05f).Cut(Limb(V(.13f, 1.12f, -.02f), V(.13f, 1.25f, -.02f), .085f, .085f).Both(), .04f).Add(Folk.Hands(j, .050f, 1, 1).S, .02f);
        float Cord(Vector3 p) => Sin(p.X * 170 + p.Z * 130 + 4 * Sdf.Noise(p * 9)); var sinew = Slime(pink, wine, 0).Also(s => .004f * Cord(s.P), (s, t) => { t.Color = Mix(t.Color, wine, .55f * Step(.2f, -.6f, Cord(s.P)) + .5f * (1 - s.Ao)); t.Rough = .42f; return t; }); b.Add("core", thin, sinew, "*", 0, .8f); b.Add("spine", Join(.012f, Enumerable.Range(0, 5).Select(i => Egg(V(0, 1.075f + .058f * i, -.02f), V(.056f, .024f, .052f))).ToArray()), Metal(iron, .3f, .45f), "pelvis spine", 0, 1).Max = 420;
        var steel = Metal(iron, .35f, .42f).Worn(new(.36f, .50f, 1), .8f).Also(s => -.003f * Step(.92f, 1, Streak(s.P, V(.4f, 1, .2f), .007f, .09f, 5)), (s, t) => { t.Color = Mix(t.Color, dark, .55f * (1 - s.Ao) + .45f * Step(.1f, .5f, s.Fbm(.11f, 4, 6))); t.Metal *= .75f; return t; }); var full = Folk.Muscle(j, .062f, .082f, V(.225f, .23f, .150f), .62f, .2f); b.Suit(j, full, steel, .020f, 1.45f, 2, null, "breast lame cuisse rere");
        // あばら：鎧の帯が 5 段。間から腱が見える
        for (int i = 0; i < 5; i++) { float y = 1.545f - .066f * i, w = .245f - .016f * Abs(i - 1.2f); var hoop = Egg(V(0, y, .0f), V(w, .9f, w * .69f)).Shell(.018f).And(Custom(p => Abs(p.Y - y + .22f * Max(0, p.Z) * .6f - .10f * Abs(p.X) * .6f) - .0175f, V(-.3f, y - .12f, -.3f), V(.3f, y + .12f, .3f)), .005f).Cut(Box(V(0, y, .3f), V(.012f, .2f, .2f))); b.Add("rib", hoop, steel, "chest", 0, .9f).Max = 420; } b.Add("sternum", Rod((V(0, 1.60f, .150f), .022f), (V(0, 1.42f, .172f), .018f), (V(0, 1.27f, .150f), .010f)), sinew, "chest").Max = 160; b.Add("yoke", full.Grow(.024f).And(Custom(p => Max(Abs(p.Y - 1.625f) - .042f, Abs(p.X) - .30f), V(-.35f, 1.5f, -.3f), V(.35f, 1.75f, .3f)), .008f), steel, "chest neck clav*").Max = 800; b.Add("sweep", full.Grow(.018f).And(Box(j.Pelvis + V(0, .02f, 0), V(.4f, .075f, .4f)), .01f), steel, "pelvis").Max = 620; b.Add("tab", Plate(new Vector2[] { new(-.045f, .06f), new(.045f, .06f), new(.030f, -.20f), new(0, -.26f), new(-.030f, -.20f) }, .012f, .003f).Turn(Vector3.UnitX, 6).Move(0, 1.02f, .160f), sinew, "pelvis").Max = 160;
        // 丸い兜：桃色の穴の目と、四角い口
        var c = V(0, 1.905f, .02f); var helm = Join(.02f, Egg(c + V(0, .02f, 0), V(.158f, .170f, .165f)), Cone(c + V(0, -.165f, 0), c, .128f, .150f, .01f)); helm = helm.Cut(Egg(c + V(.062f, .005f, .150f), V(.040f, .030f, .055f)).Both().Tag("eye"), .008f).Cut(Box(c + V(0, -.090f, .145f), V(.036f, .024f, .05f), .006f).Tag("mouth"), .006f).Add(Limb(c + V(0, .185f, -.05f), c + V(0, .13f, .125f), .018f, .014f), .012f); b.Add("helm", helm, steel.Also(null, (s, t) => { float k = Max(s.Near("eye", .005f), s.Near("mouth", .005f)); t.Color = Mix(t.Color, pink * .9f, k); t.Metal *= 1 - k; float g = Step(.032f, .010f, Vector3.Distance(s.P, c + V(-.075f, .150f, .075f)) - .01f); t.Color = Mix(t.Color, green, .7f * g); t.Glow = .4f * g; return t; }), "head", 0, 1.4f); foreach (int s in new[] { 1, -1 }) b.Add("eye", Ball(c + V(.055f * s, .010f, .118f), .0155f), new Stuff { Paint = _ => new(green, .4f, 1, 0, 3) }, "head").Max = 70; b.Focus(c, .2f, 1.4f);
        // 左肩の青いとげ
        foreach (var (d, l) in new[] { (V(.35f, 1, .05f), .30f), (V(.95f, .7f, .1f), .22f), (V(.1f, .9f, -.6f), .20f) }) { var u = Vector3.Normalize(d); var q = j.Shoulder + u * .07f; b.Add("thorn", Horn(q, q + u * l * .55f, q + u * l + V(.03f, .03f, 0), .034f), steel, "clav_l arm_l").Max = 90; }
        // 緑に光る幅広の剣と、縦長の盾
        var glow = new Stuff { Height = s => .002f * s.Noise(.02f), Paint = s => new(Mix(green, new(.70f, 1, .45f), .5f * Step(.1f, .5f, s.Edge)) * (.75f + .3f * s.Noise(.05f)), .25f, 1, .4f, .75f + .4f * s.Edge) }; Shape Hold(Shape s) => s.Place(gr, Vector3.UnitZ, Vector3.UnitX); b.Add("blade", Hold(Blade(.92f, .125f, .026f, .10f, 0, false, .85f).Move(0, .095f, 0)), glow, "hand_r", 0, 1.2f).Max = 420; b.Add("hilt", Hold(Join(.008f, Limb(V(0, -.20f, 0), V(0, .10f, 0), .018f, .018f), Box(V(0, .090f, 0), V(.145f, .022f, .024f), .008f), Ball(V(0, -.215f, 0), .032f))), steel, "hand_r").Max = 340;
        var line = Shape.Smooth(new(-.185f, .44f), new(0, .47f), new(.185f, .44f), new(.195f, .10f), new(.14f, -.30f), new(0, -.62f), new(-.14f, -.30f), new(-.195f, .10f)); Shape Sh(Shape s) => s.Place(gl + face * .080f, Vector3.UnitY, face); float Bow(Vector2 q) => .055f - 1.4f * q.X * q.X; b.Add("shield", Sh(Plate(line, .022f, .005f, Bow)), steel, "hand_l", 0, 1.2f).Max = 700; b.Add("rim", Sh(Plate(line, .038f, .008f, Bow).Cut(Plate(line, .3f, 0).Size(.86f))), glow, "hand_l").Max = 900; b.Add("crest", Sh(Plate(Shape.Smooth(new(-.050f, .30f), new(.050f, .30f), new(.060f, .05f), new(.030f, -.30f), new(0, -.40f), new(-.030f, -.30f), new(-.060f, .05f)), .036f, .008f, Bow)), sinew, "hand_l").Max = 300;
        return b.Make(size, (r, m) => j.Clips("Pixel", r, m));
    }
}
