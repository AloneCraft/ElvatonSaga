using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ダークマスター（066）。とがった頭巾と、しずく形にふくらんだ漆黒の衣の魔術師。白い仮面のような顔だけがのぞき、衣の片側のへりに青い星屑が光る。</summary>
public static class DarkMaster
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 black = new(.030f, .032f, .046f), deep = new(.008f, .008f, .014f), blue = new(.055f, .27f, .53f), white = new(.92f, .93f, .95f);
        var g = new Gown { Head = V(0, 1.50f, .08f), Shoulder = V(.15f, 1.25f, .02f), ElbowL = V(.22f, 1.00f, .08f), ElbowR = V(.22f, 1.00f, .08f), WristL = V(.12f, .98f, .16f), WristR = V(.12f, .98f, .16f), KnuckleL = V(-.02f, -.03f, .075f), KnuckleR = V(-.02f, -.03f, .075f), PalmL = V(0, -1, 0), PalmR = V(0, -1, 0), HandR = .040f, Longer = 1.5f, Sleeves = false, Tear = .03f, Tears = 8, Cols = 7, Waist = .95f, Folds = new(17, .034f, .10f, 22, 1.0f, 7) { Crisp = .75f },
            Rings = new Ring[] { new(1.40f, .03f, .12f, .10f, .11f), new(1.27f, .0f, .215f, .17f, .18f), new(1.05f, -.01f, .30f, .27f, .26f), new(.78f, -.03f, .40f, .35f, .35f), new(.48f, -.05f, .475f, .40f, .42f), new(.22f, -.06f, .45f, .38f, .41f), new(.04f, -.06f, .345f, .30f, .32f) } };
        var rig = g.Bones(); var b = new Builder("DarkMaster", rig, 21000) { AoSize = .2f }; Func<Stuff, Stuff> dye = s => s.Also(null, (q, t) => { t.Rough = .62f; t.Soft = .6f; return t; }); g.Wear(b, Mix(black, blue, .10f), deep, deep, dye, .0f, .03f, 0, .2f);
        var skin = Skin(new(.72f, .76f, .84f), new(.25f, .32f, .46f), .4f, .3f, .7f); g.Hands(b, skin, .04f, new(.20f, .24f, .34f)); var c = g.Head; var velvet = new Stuff { Height = s => .001f * s.Noise(.004f), Paint = s => new(Mix(deep, Mix(black, blue, .30f), Math.Clamp(.35f + .5f * s.Fbm(.05f, 3, 3) + .5f * s.Cav * -1, 0, 1)), .65f, 1, .3f) };
        var hood = Robe.Hood(c, V(.168f, .20f, .180f), V(0, 1.82f, -.04f), V(0, 1.34f, -.10f), c + V(0, -.015f, .16f), V(.122f, .160f, .12f), (V(0, 1.325f, .02f), V(.245f, .11f, .19f)), -3, .28f); b.Add("hood", hood, velvet, "head neck chest", 0, 1.1f);
        // 仮面の顔：つながった横長の目のくぼみ、青い頬の影、鼻も口も無い
        var o = c + V(0, -.020f, .055f); var mask = Join(.03f, Egg(o, V(.108f, .142f, .085f)), Egg(o + V(0, -.075f, .018f), V(.050f, .050f, .055f))).Add(Limb(o + V(-.052f, .054f, .062f), o + V(.052f, .054f, .062f), .020f, .020f), .03f).Cut(Rod((o + V(-.070f, .016f, .068f), .017f), (o + V(0, .005f, .088f), .010f), (o + V(.070f, .016f, .068f), .017f)).Tag("eye"), .012f); b.Add("mask", mask, new Stuff { Paint = s => { var q = s.P - o; float cheek = Step(.030f, .008f, new Vector2(Abs(q.X) - .055f, (q.Y + .025f) * .7f).Length()); var k = Mix(white * (.96f + .05f * s.Noise(.03f)), new(.12f, .40f, .86f), .75f * cheek); return new(Mix(k, V(.004f, .004f, .010f), s.Near("eye", .005f)), .28f, 1, .6f, .06f); } }, "head", 0, 1.4f).Max = 1300; foreach (int s in new[] { 1, -1 }) b.Add("glim", Ball(o + V(.034f * s, .010f, .066f), .0065f), new Stuff { Paint = _ => new(new(.40f, .75f, 1), .4f, 1, 0, 2.4f) }, "head").Max = 40;
        // 画面左のへりに散る星屑。青 3 に白 1
        for (int i = 0; i < 54; i++) { float v = .10f + .84f * ((i * .618f) % 1), a = .745f + .125f * Sin(i * 2.4f) * (.4f + .6f * ((i * .37f) % 1)); var at = g.Robe.At(a, v); var n = Vector3.Normalize(V(at.X, 0, at.Z)); float r = .008f + .011f * Pow((i * .73f) % 1, 2); bool w = i % 4 == 0; b.Add("star", Egg(at + n * (r * .7f + .006f), V(r, r, r)), new Stuff { Paint = _ => new(w ? V(.95f, .97f, 1) : V(.10f, .42f, 1), .4f, 1, 0, 2.2f) }, "body").With(q => { q.Weight = g.On(at); q.Max = 40; }); }
        var f = g.Moves(Blow.Cast, .3f); f.Look = 8; return b.Make(size, (r, m) => f.Clips("DarkMaster", r, m)).Scaled(1.07f);
    }
}
