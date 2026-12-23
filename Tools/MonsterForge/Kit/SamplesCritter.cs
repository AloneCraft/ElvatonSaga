using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>四つ足の見本：狼ほどの獣。かみついて、横に倒れる。</summary>
public static class KitBeast
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .66f, -.10f), .16f); rig.Add("chest", "body", new(0, .68f, .22f), .16f); rig.Add("neck", "chest", new(0, .76f, .42f), .10f); rig.Add("head", "neck", new(0, .90f, .58f), .10f, new(0, .86f, .88f)); rig.Add("jaw", "head", new(0, .83f, .64f), .04f, new(0, .78f, .86f));
        var c = new Critter { Attack = Hit.Bite, Fall = Drop.Side, Weight = .4f, Cycle = .6f, Lift = .13f };
        c.Legs(rig, "f", "chest", new(.13f, .60f, .26f), new(.14f, .34f, .20f), new(.14f, .07f, .27f), new(.14f, .03f, .37f), .055f, 0, fore: true); c.Legs(rig, "h", "body", new(.12f, .62f, -.34f), new(.14f, .38f, -.24f), new(.14f, .16f, -.44f), new(.14f, .03f, -.33f), .06f, .5f);
        for (int i = 0; i < 4; i++) rig.Add("tail" + i, i == 0 ? "body" : "tail" + (i - 1), new(0, .70f - .07f * i, -.44f - .10f * i), .04f, i == 3 ? new Vector3(0, .42f, -.84f) : null); c.Chains.Add(Chain.Tail("tail*", .5f, 9));
        var b = new Builder("KitBeast", rig, 11000);
        var trunk = Join(.09f, Egg(new(0, .67f, .20f), new(.155f, .19f, .24f)), Egg(new(0, .66f, -.16f), new(.125f, .15f, .30f)), Limb(new(0, .74f, .32f), new(0, .87f, .56f), .12f, .085f), Tube((new(0, .70f, -.42f), .05f), (new(0, .56f, -.64f), .035f), (new(0, .42f, -.84f), .012f)));
        var legs = Join(.04f, Egg(new(.115f, .58f, .24f), new(.07f, .15f, .10f)), Limb(new(.13f, .55f, .25f), new(.14f, .34f, .20f), .062f, .042f), Limb(new(.14f, .34f, .20f), new(.14f, .07f, .27f), .042f, .032f), Egg(new(.14f, .035f, .31f), new(.045f, .035f, .075f)), Egg(new(.11f, .58f, -.32f), new(.08f, .15f, .13f)), Limb(new(.13f, .52f, -.30f), new(.14f, .38f, -.24f), .07f, .048f), Limb(new(.14f, .38f, -.24f), new(.14f, .16f, -.44f), .045f, .030f), Limb(new(.14f, .16f, -.44f), new(.14f, .05f, -.38f), .030f, .032f), Egg(new(.14f, .035f, -.36f), new(.043f, .035f, .070f))).Both(.02f);
        var head = Join(.03f, Egg(new(0, .91f, .60f), new(.085f, .08f, .10f)), Limb(new(0, .89f, .66f), new(0, .865f, .87f), .055f, .032f)).Add(Horn(new(.055f, .96f, .57f), new(.075f, 1.03f, .55f), new(.08f, 1.09f, .53f), .032f).Both(), .015f); var jaw = Limb(new(0, .825f, .64f), new(0, .805f, .85f), .036f, .022f);
        var fur = Fur(new(.30f, .27f, .25f), new(.10f, .09f, .09f), p => p.Y < .5f ? -Vector3.UnitY : new Vector3(0, -.35f, -1), .010f, .06f);
        b.Add("body", trunk.Add(legs, .04f).Add(head, .03f), fur, "* !jaw"); b.Add("jaw", jaw, fur, "jaw"); b.Focus(new(0, .88f, .70f), .2f);
        foreach (float x in new[] { -.045f, .045f }) b.Eye("eye", new(x, .918f, .672f), .015f, new(x * 9, .1f, 1), new(.95f, .65f, .1f), "head", glow: .3f);
        b.Teeth("teeth", 10, s => new(.038f * Sin((s - .5f) * PI), .838f, .74f + .135f * Cos((s - .5f) * PI)), s => new(0, -1, .1f), s => new((s - .5f) * 2, 0, .6f), .030f, .007f, "head");
        return b.Make(size, (r, m) => c.Clips("KitBeast", r, m));
    }
}

/// <summary>八本脚の見本：蜘蛛。前足で払い、ひっくり返って死ぬ。</summary>
public static class KitSpider
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .36f, .06f), .16f, new(0, .36f, .30f)); rig.Add("tail0", "body", new(0, .38f, -.10f), .2f, new(0, .46f, -.62f));
        var c = new Critter { Attack = Hit.Claw, Fall = Drop.Back, Weight = .2f, Cycle = .5f, Lift = .10f, Reach = .3f }; c.Chains.Add(new Chain("tail0") { Soft = .1f, Wag = 2, Firm = true }); var b = new Builder("KitSpider", rig, 12000); var shell = Chitin(new(.16f, .11f, .10f), new(.30f, .12f, .06f)); Shape all = null;
        for (int i = 0; i < 4; i++) { float a = (50 - i * 36) * PI / 180, r = i is 0 or 3 ? .80f : .70f; Vector3 At(float d, float y) => new(.06f + Cos(a) * d, y, .06f + Sin(a) * d); Vector3 h = At(.12f, .36f), k = At(r * .46f, .64f), f = At(r * .88f, .10f), t = At(r, .01f); c.Legs(rig, "abcd"[i].ToString(), "body", h, k, f, t, .035f, i % 2 * .5f, i == 0); var one = Join(.012f, Limb(h, k, .040f, .030f), Limb(k, f, .032f, .020f), Limb(f, t, .020f, .006f)).Add(Ball(k, .036f), .01f); all = all == null ? one : all.Add(one, .01f); }
        b.Add("body", Join(.03f, Egg(new(0, .36f, .06f), new(.17f, .11f, .20f)), Egg(new(0, .34f, .24f), new(.10f, .08f, .08f))).Add(all.Add(all.Flip()), .02f), shell, "* !tail0"); b.Add("belly", Egg(new(0, .44f, -.38f), new(.24f, .21f, .30f)).Add(Limb(new(0, .37f, -.06f), new(0, .40f, -.2f), .05f, .08f), .04f), shell, "tail0");
        foreach (var (x, y, r) in new[] { (.030f, .385f, .020f), (.070f, .385f, .014f) }) foreach (int s in new[] { -1, 1 }) b.Add("eye", Ball(new(x * s, y, .300f - x * .35f), r), Flat(new(.75f, .08f, .04f), .15f, .3f), "body");
        b.Add("fang", Horn(new(.035f, .31f, .29f), new(.045f, .24f, .34f), new(.02f, .17f, .32f), .018f).Both(), Bone(new(.30f, .20f, .12f), new(.12f, .07f, .05f)), "body");
        return b.Make(size, (r, m) => c.Clips("KitSpider", r, m));
    }
}

/// <summary>節のある体の見本：蛇。鎌首を起こしてかみつく。</summary>
public static class KitSerpent
{
    public static Creature Make(int size)
    {
        // 頭の側から尾の先へ、体の中心の点を並べる。骨も形も、同じ点から作る
        var at = new Vector3[] { new(0, .62f, .62f), new(0, .52f, .46f), new(0, .34f, .36f), new(0, .15f, .22f), new(0, .10f, .0f), new(0, .10f, -.24f), new(0, .095f, -.48f), new(0, .085f, -.72f), new(0, .07f, -.96f), new(0, .05f, -1.20f), new(0, .03f, -1.44f), new(0, .012f, -1.66f) }; float Thick(int i) => i < 5 ? .075f + .006f * i : Max(.012f, .10f - (i - 4) * .0135f);
        var rig = new Rig(); rig.Add("root", null, default); var c = new Critter { Move = Gait.Crawl, Attack = Hit.Bite, Weight = .3f, Cycle = .8f, Wave = 30, Front = .38f }; c.Segments(rig, .08f, at); rig.Add("head", "seg0", at[0], .07f, new(0, .60f, .86f)); rig.Add("jaw", "head", new(0, .575f, .66f), .03f, new(0, .55f, .84f));
        var b = new Builder("KitSerpent", rig, 10000); Shape body = null; for (int i = 0; i < at.Length - 1; i++) { var s = Limb(at[i], at[i + 1], Thick(i), Thick(i + 1)); body = body == null ? s : body.Add(s, .03f); }
        var skin = Scales(new(.22f, .30f, .12f), new(.10f, .12f, .05f), p => new(0, -.2f, -1), .022f); body = body.Add(Egg(new(0, .625f, .70f), new(.085f, .055f, .13f)), .04f).Add(Egg(new(0, .615f, .82f), new(.05f, .035f, .06f)), .03f);
        b.Add("body", body, skin, "* !jaw"); b.Add("jaw", Egg(new(0, .572f, .76f), new(.055f, .020f, .11f)), skin, "jaw"); b.Focus(new(0, .6f, .76f), .18f); foreach (float x in new[] { -.058f, .058f }) b.Eye("eye", new(x, .648f, .775f), .015f, new(x * 12, .2f, 1), new(.9f, .7f, .1f), "head", slit: true, glow: .2f);
        b.Add("fang", Horn(new(.025f, .600f, .845f), new(.026f, .57f, .855f), new(.024f, .535f, .845f), .007f).Both(), Bone(new(.9f, .87f, .75f), new(.6f, .5f, .35f)), "head");
        return b.Make(size, (r, m) => c.Clips("KitSerpent", r, m));
    }
}

/// <summary>跳ねる塊の見本：粘液の塊。のしかかり、つぶれて広がって死ぬ。</summary>
public static class KitBlob
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); var c = new Critter { Move = Gait.Hop, Attack = Hit.Slam, Fall = Drop.Melt, Weight = .4f, Cycle = .8f, Reach = .4f }; var soft = c.Blob(rig, default, .42f, .62f); var b = new Builder("KitBlob", rig, 5000);
        b.Add("body", Join(.10f, Egg(new(0, .26f, 0), new(.40f, .32f, .38f)), Egg(new(.03f, .44f, 0), new(.24f, .20f, .23f)), Egg(new(0, .06f, 0), new(.47f, .09f, .45f))).Bump(.02f, p => .02f * Sdf.Noise(p * 6)).And(Box(new(0, 1, 0), new(1, 1, 1)), .02f), Slime(new(.25f, .55f, .30f), new(.05f, .20f, .10f))).Weight = soft;
        foreach (var (x, y, z) in new[] { (-.10f, .42f, .300f), (.12f, .44f, .285f) }) { var hold = soft(new(x, y, z)); b.Eye("eye", new(x, y, z), .045f, new(x, .1f, 1), new(.8f, .7f, .2f), "top").Weight = _ => hold; }
        return b.Make(size, (r, m) => c.Clips("KitBlob", r, m));
    }
}

/// <summary>浮く敵の見本：触手を垂らした一つ目。力をためて放ち、落ちて転がる。</summary>
public static class KitFloater
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .85f, 0), .2f); var c = new Critter { Move = Gait.Float, Attack = Hit.Cast, Fall = Drop.Side, Hover = .3f, Cycle = .9f, Weight = .5f }; var b = new Builder("KitFloater", rig, 11000); Shape arms = null;
        for (int i = 0; i < 6; i++) { float a = i * PI / 3 + .3f; Vector3 At(float r, float y) => new(Sin(a) * r, y, Cos(a) * r); var p = new[] { At(.20f, .62f), At(.26f, .42f), At(.24f, .22f), At(.28f, .02f) }; for (int k = 0; k < 3; k++) rig.Add($"arm{i}_{k}", k == 0 ? "body" : $"arm{i}_{k - 1}", p[k], .035f, k == 2 ? p[3] : null); var s = Tube((p[0], .045f), (p[1], .036f), (p[2], .024f), (p[3], .010f)); arms = arms == null ? s : arms.Add(s, .02f); } c.Chains.Add(Chain.Tail("arm*", .6f, 9));
        var skin = Skin(new(.50f, .22f, .30f), new(.20f, .08f, .16f), .7f, .8f); b.Add("body", Ball(new(0, .85f, 0), .32f).Cut(Egg(new(0, .87f, .27f), new(.20f, .15f, .14f)), .03f).Add(arms, .06f), skin); b.Eye("eye", new(0, .87f, .14f), .195f, Vector3.UnitZ, new(.85f, .6f, .1f), "body", slit: true, glow: .15f);
        return b.Make(size, (r, m) => c.Clips("KitFloater", r, m));
    }
}

/// <summary>翼のある敵の見本：大コウモリ。羽ばたいて飛びかかり、落ちて翼ごと床に伏せる。</summary>
public static class KitBat
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .17f, 0), .14f, new(0, .33f, 0));
        foreach (var (s, x) in new[] { ("_l", 1f), ("_r", -1f) }) { rig.Add("wing" + s + "1", "body", new(.10f * x, .22f, -.04f), .03f); rig.Add("wing" + s + "2", "wing" + s + "1", new(.36f * x, .38f, -.056f), .03f); rig.Add("wing" + s + "3", "wing" + s + "2", new(.64f * x, .38f, -.073f), .03f, new(.95f * x, .27f, -.09f)); }
        var c = new Critter { Move = Gait.Float, Attack = Hit.Bite, Fall = Drop.Side, Weight = .1f, Cycle = .6f }; c.Chains.Add(Chain.Wings("wing_l* wing_r*", 20, 2)); // 曲げる軸は書かない。膜の平たい向きから決まる
        var b = new Builder("KitBat", rig, 9000); Vector3 brown = new(.32f, .24f, .22f), dark = new(.12f, .08f, .08f);
        var ear = Horn(new(.06f, .32f, 0), new(.09f, .40f, 0), new(.10f, .50f, -.02f), .04f).Stretch(new(1, 1, .5f)); var body = Join(.05f, Egg(new(0, .168f, 0), new(.13f, .16f, .12f)), Ball(new(0, .29f, .04f), .095f)).Add(ear.Both(), .015f).And(Box(new(0, 1, 0), new(2, 1, 2)), .01f);
        b.Add("body", body, Fur(brown, dark, _ => -Vector3.UnitY, .008f, .05f), "body"); foreach (float x in new[] { -.038f, .038f }) b.Eye("eye", new(x, .31f, .122f), .018f, new(x, 0, 1), new(1, .4f, .05f), "body", glow: .6f);
        b.Tufts("tuft", body, p => p.Y is < .27f and > .08f ? 1 : 0, _ => -Vector3.UnitY, brown, dark, .06f, .025f, .035f, bones: "body", max: 90);
        // 翼：1 枚の板に、前の縁の骨を重ねる。縁の管は、板の輪郭と同じ点を通す。ずれると、すき間から向こうが見える
        float Back(Vector2 q) => -.06f * q.X; Vector2[] top = { new(0, 0), new(.10f, .12f), new(.23f, .20f), new(.36f, .24f), new(.52f, .20f), new(.69f, .13f), new(.86f, .06f) }; var web = Plate(top.Concat(new Vector2[] { new(.70f, -.08f), new(.55f, -.02f), new(.42f, -.20f), new(.28f, -.06f), new(.14f, -.22f) }).ToArray(), .005f, .001f, Back);
        var wing = web.Add(Tube(top.Select((q, i) => (new Vector3(q, Back(q)), .013f - .0014f * i)).ToArray()), .004f).Move(.09f, .22f, -.04f); var hide = Leather(new(.28f, .12f, .12f));
        b.Add("wing_l", wing, hide, "wing_l*"); b.Add("wing_r", wing.Flip(), hide, "wing_r*"); return b.Make(size, (r, m) => c.Clips("KitBat", r, m));
    }
}
