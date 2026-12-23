using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>イルガルーン（036）。緑の頭巾と衣を着た、子供ほどの背の青白い小鬼の戦士。曲がった木の根の杖を持つ。</summary>
public static class Irugaroon
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.04f, .26f, .37f, .42f, .37f, .17f).Spread(20); j.Attack = Strike.Slam; j.Death = Fall.Side; j.Weight = .05f; j.Hunch = 14; j.Crouch = .10f; j.Cycle = .5f; j.HandR = V(.42f, -.36f, .52f); j.AimR = V(.10f, 1, .14f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.52f, -.55f, .30f); var gr = Folk.Grip(j) with { X = -Folk.Grip(j).X }; j.GripR = (Vector3.UnitZ, -Vector3.UnitY); var rig = j.Build(fingers: false, toes: false);
        var b = new Builder("Irugaroon", rig, 17000) { AoSize = .09f }; Vector3 pale = new(.86f, .77f, .43f), shade = new(.40f, .26f, .13f), green = new(.16f, .235f, .010f), dark = new(.045f, .070f, .008f), orange = new(.92f, .43f, .02f), ivory = new(.84f, .76f, .52f), black = new(.012f, .010f, .010f);
        var body = Folk.Muscle(j, .031f, .043f, V(.105f, .10f, .080f), .95f, .25f, .040f).Add(Folk.Hands(j, .034f, .45f, 1, 4, 1.1f).S, .010f).Add(Folk.Foot(j, .036f).S.Both(), .012f); var o = V(0, .835f, .035f); const float K = .37f; var look = new Folk.Look { Jaw = .92f, Brow = 1.15f, Nose = 1.45f, Mouth = 1.2f, Open = .16f, Eye = 1.95f, Cheek = 1.35f, NoEars = true, Iris = new(.95f, .62f, .08f), White = new(.050f, .035f, .030f), Glow = .55f, Slit = true, Fang = .8f }; var head = b.Head(o, K, look); body = body.Add(head, .02f);
        var skin = Skin(pale, shade, .9f, .5f, .6f).Mouthed(K, "").Also(null, (s, t) => { t.Color = Mix(t.Color, new(.24f, .12f, .10f), .75f * Step(.030f, .004f, s.Dist("eye"))); return t; }); b.Add("body", body, skin, "*"); b.Focus(o + V(0, 0, .07f), .16f, 2);
        // 頭巾：丸い帽子から、左右の布が肩まで垂れる
        var linen = Cloth(green, dark, .8f, .0035f).Dirty(new(.10f, .085f, .035f), .6f, .30f); var hood = Join(.03f, Egg(V(0, .885f, .005f), V(.178f, .190f, .185f)), Limb(V(.145f, .80f, .0f), V(.130f, .655f, .02f), .055f, .050f).Both(), Egg(V(0, .72f, -.075f), V(.135f, .13f, .070f))).Bump(.01f, p => .006f * Sin(p.Y * 70 + 3 * Sdf.Noise(p * 9)) * Step(.85f, .72f, p.Y)).Cut(Egg(V(0, .825f, .145f), V(.120f, .152f, .150f)), .012f).Cut(Egg(V(0, .80f, .02f), V(.125f, .165f, .130f)), .01f).Cut(Box(V(0, .57f, 0), V(.3f, .055f, .3f)).Bump(.01f, p => .012f * Sdf.Noise(p * 30))); b.Add("hood", hood, linen, "head neck", 0, 1.2f);
        // 衣：ひざまで。裾はほつれる
        var robe = Join(.03f, Cone(V(0, .16f, 0), V(0, .60f, 0), .155f, .085f, .02f), Egg(V(0, .565f, 0), V(.115f, .090f, .085f)), Limb(j.Shoulder, Vector3.Lerp(j.Shoulder, j.Elbow, .62f), .052f, .060f).Both()).Bump(.02f, p => .011f * Sin(Atan2(p.X, p.Z) * 9 + Sin(p.Y * 12)) * Step(.55f, .25f, p.Y)).Cut(Box(V(0, .12f, 0), V(.4f, .095f, .4f)).Bump(.03f, p => .020f * Sdf.Noise(p * 26))).Cut(Join(.01f, Limb(j.Hip, j.Knee with { Y = .1f }, .058f, .060f).Both(), Box(V(0, .15f, 0), V(.05f, .10f, .05f))), .01f); b.Add("robe", robe, linen, "* !head !hand* !fore* !shin* !foot*", 0, 1.2f);
        // 橙の飾り・玉の胸飾り・牙
        var stone = Slime(orange, orange * .4f).Also(null, (_, t) => { t.Glow = .06f; return t; }); b.Add("jewel", Join(.004f, Rod((V(0, 1.045f, .125f), .020f), (V(0, 1.085f, .12f), .027f), (V(0, 1.155f, .085f), .004f)), Ball(V(0, 1.030f, .155f), .020f)), stone, "head").Max = 240; var beads = b.Add("bead", Ball(default, .0145f), stone, "chest neck"); beads.Copies = Enumerable.Range(0, 13).Select(i => { float a = (i / 12f - .5f) * 2.5f; return new Copy { At = V(Sin(a) * .098f, .645f - .070f * Cos(a) * Cos(a), .055f + .062f * Cos(a)), Scale = .75f + .35f * Cos(a) }; }).ToList(); beads.Max = 44; b.Add("tooth", Horn(V(0, .575f, .120f), V(0, .545f, .126f), V(.004f, .505f, .118f), .013f), Fang(ivory, shade, .07f), "chest").Max = 70;
        b.Add("sash", Tube((V(.10f, .435f, .03f), .013f), (V(.05f, .425f, .112f), .014f), (V(-.05f, .425f, .112f), .014f), (V(-.10f, .435f, .03f), .013f), (V(-.05f, .435f, -.105f), .013f), (V(.05f, .435f, -.105f), .013f), (V(.10f, .435f, .03f), .013f)), Leather(new(.20f, .12f, .05f)), "pelvis spine").Max = 320;
        b.Add("staff", Rod((V(.012f, -.40f, 0), .011f), (V(-.010f, -.22f, .006f), .015f), (V(0, 0, 0), .013f), (V(.022f, .18f, 0), .017f), (V(.004f, .32f, .010f), .021f), (V(.030f, .42f, 0), .030f), (V(.012f, .48f, -.02f), .012f)).Add(Rod((V(.018f, .36f, 0), .014f), (V(.075f, .42f, .015f), .010f), (V(.090f, .49f, .010f), .003f)), .01f).Bump(.006f, p => .005f * Sdf.Noise(p * V(38, 12, 38))).Place(gr, Vector3.UnitZ, Vector3.UnitX), Wood(new(.19f, .21f, .045f), new(.060f, .055f, .020f), Vector3.UnitZ), "hand_r").Max = 700;
        return b.Make(size, (r, m) => j.Clips("Irugaroon", r, m));
    }
}
