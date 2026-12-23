using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>見本：素手の衣の霊。衣・袖・頭巾と、つかむ・魔法の動き。敵の名簿には入らない。環境変数 MF_BLOW・MF_SINK で型を見比べる。</summary>
public static class KitWraith
{
    static Vector3 M(Vector3 v) => v with { X = -v.X };
    public static Creature Make(int size)
    {
        Vector3 main = new(.32f, .08f, .10f), shade = new(.09f, .02f, .04f), lining = new(.55f, .42f, .22f), head = new(0, 1.52f, .10f), sh = new(.19f, 1.30f, .02f), el = new(.33f, 1.02f, .10f), wr = new(.25f, .98f, .38f);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .85f, 0), .22f); rig.Add("chest", "body", new(0, 1.17f, 0), .20f); rig.Add("neck", "chest", new(0, 1.37f, .03f), .08f); rig.Add("head", "neck", new(0, 1.45f, .07f), .14f, head + new Vector3(0, .25f, 0));
        foreach (var (s, k) in new (string, Func<Vector3, Vector3>)[] { ("_r", M), ("_l", v => v) }) { rig.Add("arm" + s, "chest", k(sh), .07f); rig.Add("fore" + s, "arm" + s, k(el), .06f); rig.Add("hand" + s, "fore" + s, k(wr), .04f, k(wr + new Vector3(0, -.02f, .14f))); var c = k(Vector3.Lerp(el, wr, .7f)); rig.Add("cuff" + s, "fore" + s, c, .05f, c + new Vector3(0, -.25f, 0)); }
        var robe = Robe.Body(new Ring[] { new(1.40f, .02f, .10f, .09f, .10f), new(1.29f, 0, .23f, .15f, .19f), new(1.05f, 0, .25f, .20f, .24f), new(.70f, -.03f, .31f, .27f, .31f), new(.30f, -.09f, .38f, .33f, .39f), new(-.01f, -.17f, .42f, .35f, .45f) }, new(10, .045f, .25f, 15, .7f, 5), d => .08f * Pow(.5f + .5f * Cos(d * PI / 180), .8f), .22f, 11);
        var skirt = Robe.Columns(rig, robe, "body", .88f); rig.B[rig["body"]].Under = 1;
        Drape Arm(Func<Vector3, Vector3> k, int seed) => Robe.Sleeve(new[] { (k(sh), .070f), (k(Vector3.Lerp(sh, el, .5f)), .085f), (k(el), .095f), (k(wr), .115f) }, new(6, .020f, .1f, 30, .7f, seed), .18f, .05f, .06f, 6); var sr = Arm(M, 4); var sl = Arm(v => v, 9);
        Stuff Cloth(Func<Spot, (bool, float, float)> at, float fade, float streak = 0) => Robe.Fabric(main, shade, lining, at, .02f, fade, streak);
        var b = new Builder("KitWraith", rig, 14000) { AoSize = .2f }; b.Add("robe", robe.Shape, Cloth(Robe.On(robe), .12f, .2f)).Weight = skirt.Weight(rig);
        b.Add("sleeve_r", sr.Shape, Cloth(Robe.On(sr), .05f)).Weight = Robe.SleeveWeight(rig, sr, "chest", "arm_r", "fore_r", "cuff_r"); b.Add("sleeve_l", sl.Shape, Cloth(Robe.On(sl), .05f)).Weight = Robe.SleeveWeight(rig, sl, "chest", "arm_l", "fore_l", "cuff_l");
        var hood = Robe.Hood(head, new(.15f, .19f, .18f), new(0, 1.76f, .0f), new(0, 1.36f, -.08f), head + new Vector3(0, -.01f, .17f), new(.105f, .15f, .13f), (new(0, 1.335f, .03f), new(.255f, .10f, .19f)), -4, .3f);
        b.Add("hood", hood, Cloth(s => (Vector3.Distance(s.P, head) < .19f && Vector3.Dot(s.N, Vector3.Normalize(s.P - head)) < -.35f, Max(.003f, s.Dist("rim")) + .02f, .6f), .03f), "head neck chest", .0055f);
        // 顔は影のかたまり。目だけが光る
        b.Add("face", Egg(head + new Vector3(0, 0, .02f), new(.10f, .14f, .11f)), new Stuff { Paint = s => new(new Vector3(.05f, .035f, .045f) * (1 + s.Noise(.03f)), .9f) }, "head", .005f); foreach (int s in new[] { 1, -1 }) b.Add("eye", Egg(head + new Vector3(.038f * s, .015f, .122f), new(.018f, .009f, .010f)), new Stuff { Paint = _ => new(new(.98f, .70f, .22f), .4f, 1, .6f, .9f) }, "head", .002f).Max = 60;
        foreach (var (s, m) in new[] { ("_r", -1), ("_l", 1) }) { var w = new Vector3(wr.X * m, wr.Y, wr.Z); var parts = new List<Shape> { Egg(w + new Vector3(0, 0, .04f), new(.034f, .018f, .045f)), Limb(new Vector3(el.X * m, el.Y, el.Z), w, .026f, .020f) }; for (int i = 0; i < 4; i++) { float x = (i - 1.5f) * .021f; parts.Add(Tube((w + new Vector3(x, .004f, .07f), .0105f), (w + new Vector3(x * 1.4f, .006f, .115f), .009f), (w + new Vector3(x * 1.5f, -.022f, .150f), .0065f), (w + new Vector3(x * 1.45f, -.055f, .160f), .003f))); } parts.Add(Tube((w + new Vector3(-.026f * m, -.004f, .03f), .011f), (w + new Vector3(-.056f * m, -.014f, .065f), .009f), (w + new Vector3(-.050f * m, -.034f, .100f), .004f))); b.Add("hand" + s, Join(.010f, parts.ToArray()), Bone(new(.42f, .40f, .38f), new(.16f, .13f, .13f), .6f), $"hand{s} fore{s}", .0042f, 1.2f); }
        var f = new Floater { Attack = Blow.Grasp, Skirt = skirt, Hang = new[] { "cuff_r", "cuff_l" }, Weight = .2f }; return b.Make(size, (r, m) => f.Clips("KitWraith", r, m));
    }
}

/// <summary>見本：宙に浮くどくろ。衣も腕も無い物へ Floater を使う時の最小の形（骨は root・body・jaw だけ）。</summary>
public static class KitFloatHead
{
    public static Creature Make(int size)
    {
        const float K = 2.4f; var at = new Vector3(0, .157f * K, 0); var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", at, .2f, at + new Vector3(0, .2f, 0)); rig.Add("jaw", "body", at + new Vector3(0, -.035f, 0) * K, .06f, at + new Vector3(0, -.14f, .10f) * K);
        var (skull, jaw) = DeathMaster.Skull(); var bone = Bone(new(.74f, .68f, .55f), new(.30f, .22f, .16f), .8f); var b = new Builder("KitFloatHead", rig, 5000); b.Add("skull", skull.Size(K).Move(at), bone, "body", .0075f); b.Add("jaw", jaw.Size(K).Move(at), bone, "jaw", .0075f);
        var f = new Floater { Attack = Blow.Lunge, Death = Sink.Plunge, Hover = .9f, Bob = .06f, Lean = 16, Reach = .33f }; return b.Make(size, (r, m) => f.Clips("KitFloatHead", r, m));
    }
}
