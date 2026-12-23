using System.Numerics;
using static System.MathF;
using static MonsterForge.Stuffs;
using static MonsterForge.Shape;

namespace MonsterForge;

/// <summary>土台の確かめ用の小さな形。球の出っ張り・薄い板・剣・細い角を 1 枚に並べる。KIT.md の最短の見本も兼ねる。</summary>
public static class KitSample
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .5f, 0)); var b = new Builder("KitSample", rig, 6000);
        // 緑の点は出っ張り、赤い点はへこみ。どちらも画像の凹凸だけで表す
        Vector3 up = Vector3.Normalize(new(.35f, .45f, .8f)), dn = Vector3.Normalize(new(-.45f, .1f, .85f)); var c = new Vector3(-.5f, .3f, 0); float Dot(Spot s, Vector3 d) => 1 - Sdf.Smooth(.02f, .07f, Vector3.Distance(s.P, c + d * .3f));
        b.Add("ball", Ball(c, .3f), new Stuff { Height = s => .03f * (Dot(s, up) - Dot(s, dn)), Paint = s => new(Vector3.Lerp(Vector3.Lerp(new(.6f), new(.2f, .7f, .2f), Dot(s, up)), new(.8f, .2f, .2f), Dot(s, dn)), .5f) });
        b.Add("wing", Plate(Shape.Smooth(new(0, 0), new(.45f, .1f), new(.5f, .5f), new(.2f, .35f), new(.05f, .55f)), .010f, .002f, q => .25f * q.X * q.X).Move(0, .1f, -.1f), new Stuff { Paint = s => new(new(.5f, .3f, .25f), .7f) });
        b.Add("sword", Blade(.7f, .07f, .014f, .12f).Add(Box(default, new(.09f, .012f, .012f), .004f)).Move(.75f, .15f, 0), new Stuff { Paint = s => new(new Vector3(.62f, .64f, .68f) * (.9f + .2f * s.Noise(.02f)), .3f, metal: 1) });
        b.Add("horn", Horn(new(.95f, .15f, 0), new(1.15f, .3f, 0), new(1.05f, .75f, .1f), .05f), new Stuff { Height = s => .002f * Sin(s.P.Y * 260), Paint = s => new(Vector3.Lerp(new(.35f, .28f, .2f), new(.85f, .8f, .68f), s.Edge), .5f) });
        b.Add("ember", Box(new(-1.0f, .15f, 0), new(.12f), .01f).Cut(Ball(new(-1.0f, .27f, .12f), .1f)), new Stuff { Paint = s => new(new(1, .45f, .1f), .5f, glow: .8f) });
        return b.Make(size, (r, m) => new() { Creature.Clip(r, "AS_KitSample_Idle", 1, true, (p, t) => p.Rot(1, Vector3.UnitY, .3f * Sin(t * 2 * PI))) });
    }
}

/// <summary>人型の動きの試し：剣と盾の戦士。武器は手の骨だけに付ける。</summary>
public static class KitFighter
{
    public static Creature Make(int size)
    {
        var j = Biped.Human(1.8f); j.Attack = Strike.Slash; j.Death = Fall.Back; j.Weight = .45f; j.Hunch = 5;
        j.HandR = new(.22f, -.52f, .52f); j.HandL = new(.30f, -.42f, .55f); var grip = Vector3.Lerp(j.Wrist, j.Knuckle, .55f); var gl = grip; var gr = grip with { X = -grip.X }; var fore = Vector3.Normalize(j.Wrist - j.Elbow);
        // 基準の姿勢で武器を握らせる。向きは Aim・Edge が決めるので、ここでは体に当たらない向きなら何でもよい
        Vector3 bladeDir = Vector3.UnitZ, edge = -Vector3.UnitY, face = new(1, 0, 0); j.GripR = (bladeDir, edge); j.GripL = (Vector3.UnitY, face); j.AimL = new(0, 1, 0); j.EdgeL = new(.45f, 0, 1);
        var rig = j.Build(fingers: false); var b = new Builder("KitFighter", rig, 9000); var steel = Stuffs.Metal(new(.55f, .57f, .60f));
        b.Add("body", j.Draft(.05f, .075f, new(.17f, .20f, .12f)), Stuffs.Skin(new(.62f, .42f, .33f), new(.36f, .18f, .16f)), cell: .009f);
        b.Add("helm", Ball(new(0, 1.70f, .01f), .125f).Shell(.012f).Cut(Box(new(0, 1.60f, .15f), new(.07f, .09f, .1f))).Cut(Box(new(0, 1.45f, 0), new(.3f, .13f, .3f))), steel, "head");
        b.Add("sword", Blade(.80f, .055f, .012f, .14f).Move(0, .10f, 0).Add(Box(new(0, .10f, 0), new(.010f, .012f, .09f), .004f)).Add(Limb(new(0, -.10f, 0), new(0, .10f, 0), .013f, .013f)).Add(Ball(new(0, -.12f, 0), .022f)).Turn(Vector3.UnitY, 90).Place(gr, bladeDir, Vector3.UnitX), steel, "hand_r");
        b.Add("shield", Plate(Shape.Smooth(new(-.2f, .28f), new(.2f, .28f), new(.2f, -.05f), new(0, -.32f), new(-.2f, -.05f)), .018f, .004f, q => -1.2f * q.X * q.X).Place(gl + face * .07f, Vector3.UnitY, face), Stuffs.Wood(new(.42f, .27f, .15f), new(.22f, .13f, .07f), Vector3.UnitY), "hand_l");
        return b.Make(size, (r, m) => j.Clips("KitFighter", r, m));
    }
}
/// <summary>人型の動きの試し：子供ほどの小鬼。両手の槍で突く。</summary>
public static class KitImp
{
    public static Creature Make(int size)
    {
        var j = Biped.Human(.95f, .28f, .42f, .46f, .24f, .19f); j.Attack = Strike.Thrust; j.Death = Fall.Side; j.Weight = 0; j.Hunch = 22; j.Crouch = .12f; j.Cycle = .5f; j.TwoHand = .24f; j.HandR = new(.20f, -.62f, .30f); j.AimR = new(.35f, .45f, .8f); j.EdgeR = new(0, -1, .4f);
        var gr = Vector3.Lerp(j.Wrist, j.Knuckle, .55f); gr.X *= -1; j.GripR = (Vector3.UnitZ, -Vector3.UnitY); var rig = j.Build(fingers: false, toes: false); var b = new Builder("KitImp", rig, 7000);
        b.Add("body", j.Draft(.030f, .036f, new(.095f, .10f, .08f), 1.05f), Stuffs.Skin(new(.34f, .46f, .22f), new(.16f, .22f, .10f), unit: .6f), cell: .006f); b.Focus(new(0, .84f, .05f), .13f);
        foreach (float x in new[] { -.045f, .045f }) b.Eye("eye", new(x, .85f, .085f), .024f, new(x, 0, 1), new(.85f, .55f, .1f), "head", slit: true, glow: .2f);
        b.Add("spear", Limb(new(0, -.35f, 0), new(0, .55f, 0), .010f, .009f).Add(Blade(.15f, .05f, .012f, .10f).Move(0, .53f, 0)).Place(gr, Vector3.UnitZ, Vector3.UnitX), Stuffs.Wood(new(.40f, .28f, .17f), new(.2f, .13f, .08f), Vector3.UnitZ).Over(Stuffs.Metal(new(.5f, .5f, .52f)), s => Stuffs.Step(.51f, .53f, s.P.Z - gr.Z)), "hand_r");
        return b.Make(size, (r, m) => j.Clips("KitImp", r, m));
    }
}

/// <summary>質感の見本。同じ形の札（球と台）を並べ、色と凹凸を見比べる。左上から Skin Fur Scales Chitin Bone Metal／Cloth Leather Rock Clay Slime Fire／Wood と、目玉・歯・爪・毛の房。</summary>
public static class KitStuffs
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("base", "root", new(0, 1, 0), 2); var b = new Builder("KitStuffs", rig, 24000); Vector3 up = Vector3.UnitY; Vector3 down(Vector3 p) => new(0, -1, .2f);
        var all = new (string, Stuff)[] { ("skin", Skin(new(.62f, .42f, .33f), new(.36f, .18f, .16f))), ("fur", Fur(new(.55f, .38f, .20f), new(.16f, .10f, .06f), down)), ("scales", Scales(new(.22f, .42f, .24f), new(.07f, .11f, .07f), down)), ("chitin", Chitin(new(.36f, .10f, .08f), new(.10f, .04f, .05f))), ("bone", Bone(new(.82f, .76f, .62f), new(.42f, .30f, .17f))), ("metal", Metal(new(.55f, .57f, .60f))),
            ("cloth", Cloth(new(.35f, .10f, .12f), new(.12f, .04f, .06f))), ("leather", Leather(new(.36f, .22f, .13f))), ("rock", Rock(new(.45f, .43f, .40f), new(.20f, .19f, .18f))), ("clay", Clay(new(.80f, .76f, .66f), new(.36f, .28f, .14f))), ("slime", Slime(new(.25f, .55f, .30f), new(.05f, .20f, .12f))), ("fire", Fire(new(1, .78f, .25f), new(.75f, .16f, .03f), s => (s.P.Y - .73f) / .34f)), ("wood", Wood(new(.42f, .27f, .15f), new(.22f, .13f, .07f), up)) };
        for (int i = 0; i < all.Length; i++) { var c = new Vector3(-1.25f + i % 6 * .5f, 1.45f - i / 6 * .55f, 0); b.Add(all[i].Item1, Join(.04f, Ball(c, .17f), Box(c - up * .16f, new(.17f, .05f, .12f), .02f)), all[i].Item2, "base"); }
        b.Eye("eye", new(-.72f, .36f, 0), .13f, new(0, 0, 1), new(.75f, .45f, .10f), "base"); b.Eye("cat", new(-.40f, .36f, 0), .13f, new(0, 0, 1), new(.35f, .65f, .15f), "base", slit: true, glow: .4f);
        b.Teeth("teeth", 7, t => new(-.1f + .36f * t, .46f, .05f * Sin(PI * t)), t => -up, t => Vector3.UnitZ, .14f, .026f, "base"); b.Claws("claw", .22f, .035f, new(.20f, .16f, .13f), (new(.42f, .30f, 0), new(0, .4f, 1), up, 1, "base"), (new(.52f, .30f, 0), new(.1f, .4f, 1), up, 1, "base"));
        var ball = Ball(new(1.0f, .36f, 0), .15f); b.Add("furball", ball, Fur(new(.55f, .38f, .20f), new(.16f, .10f, .06f), down), "base"); b.Tufts("tuft", ball, _ => 1, down, new(.55f, .38f, .20f), new(.16f, .10f, .06f), max: 90);
        return b.Make(size, (r, m) => new());
    }
}

/// <summary>人型の動きの試し：3m の巨人。両手の打ち下ろし。</summary>
public static class KitGiant
{
    public static Creature Make(int size)
    {
        var j = Biped.Human(3, .38f, .46f, .47f, .13f, .20f).Spread(10); j.Attack = Strike.SlamBoth; j.Hunch = 14; j.Cycle = 1; j.Sway = 1.3f; j.HandL = j.HandR = new(.45f, -.70f, .30f); var rig = j.Build(); var b = new Builder("KitGiant", rig, 9000);
        b.Add("body", j.Draft(.14f, .18f, new(.44f, .42f, .36f), 1.0f), Skin(new(.50f, .44f, .36f), new(.26f, .20f, .18f), .7f, .4f, 1.6f), cell: .016f);
        return b.Make(size, (r, m) => j.Clips("KitGiant", r, m));
    }
}

/// <summary>衣と頭巾の見本：杖を持つ魔道士。衣の下の胴と脚は作らない（見えないし、動いた時に突き抜けない）。</summary>
public static class KitRobe
{
    public static Creature Make(int size)
    {
        var j = Biped.Human(1.7f).Spread(32); j.Attack = Strike.Cast; j.Crouch = .02f; j.Swing = .6f; j.HandR = new(.36f, -.45f, .55f); j.AimR = new(.08f, 1, .05f); j.EdgeR = new(0, 0, 1); j.GripR = (Vector3.UnitY, Vector3.UnitZ);
        var rig = j.Build(fingers: false, toes: false); j.Draft(.035f, .055f, new(.13f, .17f, .10f)); // 骨の太さだけ使う
        var hem = j.Skirt(top: .98f, low: .09f, rTop: .17f, rLow: .33f); j.Chains.Add(new Chain("beard") { Soft = .4f, Wag = 2 }); rig.Add("beard", "head", new(0, 1.50f, .07f), .03f, new(0, 1.33f, .11f));
        var b = new Builder("KitRobe", rig, 13000); Vector3 M(Vector3 v) => v with { X = -v.X }; var skin = Skin(new(.52f, .38f, .28f), new(.28f, .17f, .13f), 1); var cloth = Cloth(new(.13f, .20f, .30f), new(.05f, .07f, .13f)).Dirty(new(.20f, .16f, .10f), .7f, .25f);
        // 1. 中身の詰まった形を作る。裾と袖口は、切る所より先まで伸ばしておく
        var sleeve = Limb(j.Shoulder, Vector3.Lerp(j.Elbow, j.Wrist, 1.25f), .075f, .105f); float Fold(Vector3 p) => .020f * Sin(Atan2(p.X, p.Z) * 11 + 1.5f * Sin(p.Y * 5)) * Step(1.05f, .25f, p.Y);
        var solid = Join(.06f, Cone(new(0, -.10f, 0), new(0, 1.05f, 0), .36f, .15f, .02f), Egg(new(0, 1.20f, 0), new(.17f, .25f, .125f)), Limb(new(-.13f, 1.40f, 0), new(.13f, 1.40f, 0), .065f, .065f), sleeve, sleeve.Flip()).Bump(.02f, Fold);
        // 2. 中を抜いて、裾・袖口・襟を切って開ける
        var down = Vector3.Normalize(j.Wrist - j.Elbow); var cuff = Cone(j.Wrist - down * .02f, j.Wrist + down * .4f, .2f, .2f); var robe = solid.Shell(.010f).Cut(Box(new(0, -.41f, 0), new(1, .5f, 1))).Cut(cuff).Cut(cuff.Flip()).Cut(Ball(new(0, 1.50f, .02f), .075f), .01f);
        b.Add("robe", robe, cloth, "* !beard").Hem = hem;
        b.Add("hood", Egg(new(0, 1.565f, -.01f), new(.125f, .165f, .145f)).Add(Horn(new(0, 1.66f, -.06f), new(0, 1.72f, -.14f), new(0, 1.60f, -.24f), .07f), .05f).Shell(.010f).Cut(Egg(new(0, 1.545f, .16f), new(.078f, .115f, .11f)), .01f).Cut(Box(new(0, 1.33f, 0), new(.3f, .08f, .3f))), cloth, "head neck");
        b.Add("face", Join(.02f, Egg(new(0, 1.55f, .015f), new(.075f, .10f, .085f)), Egg(new(0, 1.545f, .10f), new(.013f, .035f, .022f)), Limb(new(0, 1.36f, 0), new(0, 1.50f, 0), .045f, .045f)).Cut(Join(0, Ball(new(.03f, 1.572f, .095f), .016f), Ball(new(-.03f, 1.572f, .095f), .016f)), .012f), skin, "head neck", detail: 1.6f);
        foreach (float x in new[] { -.03f, .03f }) b.Eye("eye", new(x, 1.572f, .080f), .014f, new(x * .3f, 0, 1), new(.45f, .65f, .8f), "head", glow: .3f);
        b.Tufts("beard", Egg(new(0, 1.49f, .055f), new(.055f, .05f, .045f)), p => p.Z > .06f && p.Y < 1.50f ? 1 : 0, _ => new(0, -1, .35f), new(.62f, .60f, .55f), new(.30f, .28f, .25f), .15f, .035f, .014f, .15f, "beard", max: 60);
        foreach (int s in new[] { 1, -1 })
        {
            Vector3 S(Vector3 v) => s > 0 ? v : M(v); b.Add("hand", Join(.012f, Limb(S(j.Elbow), S(j.Wrist), .03f, .024f), Egg(S(Vector3.Lerp(j.Wrist, j.Knuckle, .55f)), new(.028f, .05f, .035f))), skin, s > 0 ? "fore_l hand_l" : "fore_r hand_r");
            b.Add("shoe", Limb(S(j.Ankle), S(j.Toe) with { Y = .035f }, .045f, .035f).And(Box(new(0, 1, 0), new(1, 1, 1)), .01f), Leather(new(.22f, .15f, .10f)), s > 0 ? "foot_l" : "foot_r");
        }
        var grip = M(Vector3.Lerp(j.Wrist, j.Knuckle, .55f)); b.Add("staff", Limb(new(0, -.70f, 0), new(0, .75f, 0), .014f, .018f).Add(Ring(new(0, .84f, 0), Vector3.UnitZ, .075f, .014f), .02f).Bump(.004f, p => .004f * Sdf.Noise(p * 25)).Move(grip), Wood(new(.36f, .25f, .15f), new(.17f, .11f, .07f), Vector3.UnitY), "hand_r");
        b.Add("gem", Ball(grip + new Vector3(0, .84f, 0), .042f), Slime(new(.35f, .75f, .95f), new(.05f, .25f, .45f)).Also(paint: (s, t) => { t.Glow = .45f; return t; }), "hand_r");
        return b.Make(size, (r, m) => j.Clips("KitRobe", r, m));
    }
}
