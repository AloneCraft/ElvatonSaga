using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>8 本脚・はさみ・尾の見本：サソリ。脚は 2 節にして、骨を 30 本に収める。尾を頭越しに突く。</summary>
public static class KitStinger
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .26f, .05f), .16f, new(0, .25f, .34f)); var c = new MultiLeg { Attack = Sting.Tail, Death = Husk.Flip, Weight = .3f, Reach = .35f, Low = .015f, Lift = .08f, Curled = .9f };
        // 尾：付け根から針の先へ、頭の上へ巻いた点を並べる
        var at = new Vector3[] { new(0, .28f, -.30f), new(0, .40f, -.52f), new(0, .60f, -.62f), new(0, .80f, -.56f), new(0, .92f, -.38f), new(0, .90f, -.20f), new(0, .76f, -.06f) }; for (int i = 0; i < 6; i++) rig.Add("tail" + i, i == 0 ? "body" : "tail" + (i - 1), at[i], .05f, i == 5 ? at[6] : null);
        c.Pincers(rig, "body", new(.13f, .24f, .30f), new(.38f, .30f, .46f), new(.34f, .24f, .68f), new(.24f, .22f, .92f), .04f); // 8 本 × 2 節 + 腕 6 + 尾 6 + 2 = 30
        for (int i = 0; i < 4; i++) { float a = (38 - i * 30) * PI / 180; Vector3 P(float d, float y) => new(.10f + Cos(a) * d, y, .02f + Sin(a) * d - .02f * i); c.Legs(rig, "abcd"[i].ToString(), "body", P(.06f, .22f), P(.30f, .40f), default, P(.56f, .008f), .025f, i % 2 * .5f, foot: false); }
        var b = new Builder("KitStinger", rig, 14000); var shell = Chitin(new(.36f, .10f, .06f), new(.12f, .03f, .03f), .26f);
        b.Add("body", Join(.04f, Egg(new(0, .26f, .16f), new(.17f, .10f, .22f)), Egg(new(0, .27f, -.12f), new(.19f, .11f, .26f))).Bump(.01f, p => .008f * Abs(Sin(p.Z * 38))), shell, "body"); var claw = Join(.012f, Egg(new(0, .10f, 0), new(.055f, .11f, .075f)), Horn(new(0, .16f, .035f), new(0, .24f, .07f), new(0, .30f, .010f), .030f, .6f), Horn(new(0, .16f, -.035f), new(0, .23f, -.07f), new(0, .29f, -.005f), .026f, .6f));
        b.Add("arm", Limb(default, new(0, .3f, 0), .032f, .040f), shell).Copies = c.On("arm", .3f); b.Add("fore", Limb(default, new(0, .23f, 0), .040f, .045f), shell).Copies = c.On("fore", .23f); b.Add("claw", claw, shell).Copies = c.On("hand", .26f); // 指を開かせる時は、片方を別の部品にして nip_l・nip_r の骨へ付ける
        b.Add("thigh", Limb(default, new(0, .30f, 0), .026f, .020f), shell).Copies = c.On("thigh", .30f); b.Add("shin", Limb(default, new(0, .46f, 0), .020f, .004f), shell).Copies = c.On("shin", .46f); for (int i = 0; i < 5; i++) b.Add("tail", Egg(default, new(.055f - .004f * i, Vector3.Distance(at[i], at[i + 1]) * .58f, .055f - .004f * i)).Place((at[i] + at[i + 1]) / 2, at[i + 1] - at[i], Vector3.UnitX), shell, "tail" + i); b.Add("sting", Ball(new(0, .89f, -.19f), .052f).Add(Horn(new(0, .87f, -.16f), new(0, .84f, -.04f), new(0, .70f, -.02f), .032f), .02f), shell, "tail5");
        return b.Make(size, (r, m) => c.Clips("KitStinger", r, m));
    }
}

/// <summary>飛ぶ虫の見本：大きな蜂。羽をふるわせて浮き、腹を前へ曲げて刺し、落ちて裏返る。</summary>
public static class KitWasp
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .42f, 0), .12f, new(0, .42f, .14f)); rig.Add("head", "body", new(0, .44f, .16f), .09f, new(0, .40f, .32f)); rig.Add("abd", "body", new(0, .40f, -.14f), .11f, new(0, .28f, -.60f)); foreach (var (n, x) in new[] { ("_l", 1f), ("_r", -1f) }) { rig.Add("wing" + n + "a", "body", new(.07f * x, .52f, .04f), .02f, new(.70f * x, .56f, -.16f)); rig.Add("wing" + n + "b", "body", new(.07f * x, .51f, -.06f), .02f, new(.48f * x, .53f, -.30f)); }
        var c = new MultiLeg { Fly = true, Attack = Sting.Dive, Weight = .2f, Reach = .45f, Hover = .45f, Cycle = .6f }; for (int i = 0; i < 3; i++) { float z = .10f - i * .09f; c.Legs(rig, "abc"[i].ToString(), "body", new(.06f, .34f, z), new(.20f, .30f, z + .04f - i * .05f), new(.19f, .12f, z - .02f - i * .06f), new(.17f, .004f, z - .06f - i * .08f), .02f, i % 2 * .5f, i == 0); }
        var b = new Builder("KitWasp", rig, 11000); Vector3 yellow = new(.62f, .42f, .08f), black = new(.07f, .05f, .04f); var shell = Chitin(black, black * .5f, .35f); b.Add("body", Egg(new(0, .43f, 0), new(.12f, .12f, .16f)), Fur(new(.45f, .30f, .10f), black, _ => -Vector3.UnitZ, .008f, .05f), "body"); b.Add("head", Join(.02f, Egg(new(0, .43f, .23f), new(.095f, .10f, .07f)), Limb(new(0, .36f, .25f), new(0, .32f, .27f), .03f, .02f)), shell, "head"); foreach (int x in new[] { 1, -1 }) b.Add("eye", Egg(new(.075f * x, .46f, .245f), new(.035f, .06f, .045f)), Flat(new(.20f, .06f, .04f), .12f), "head");
        b.Add("abd", Join(.02f, Tube((new(0, .40f, -.12f), .035f), (new(0, .39f, -.22f), .10f), (new(0, .36f, -.34f), .12f), (new(0, .31f, -.48f), .08f), (new(0, .27f, -.58f), .02f)), Horn(new(0, .28f, -.56f), new(0, .26f, -.63f), new(0, .22f, -.70f), .014f)), Chitin(yellow, yellow * .5f, .3f).Over(shell, s => Step(.1f, .3f, Sin(s.P.Z * 60))), "abd");
        foreach (var (n, len, z) in new[] { ("a", .64f, .04f), ("b", .42f, -.06f) }) { var w = Plate(Smooth(new(0, .02f), new(len * .5f, .07f), new(len, .02f), new(len * .9f, -.07f), new(len * .4f, -.08f), new(0, -.02f)), .005f, .001f).Turn(Vector3.UnitX, -90).Turn(Vector3.UnitY, n == "a" ? 16 : 30).Move(.07f, n == "a" ? .52f : .51f, z); var glass = new Stuff { Height = s => .0012f * Veins(s.P, .09f, 16), Paint = s => new(Mix(new Vector3(.62f, .60f, .52f), new Vector3(.20f, .15f, .10f), Veins(s.P, .09f, 16)), .25f, 1, 1) }; b.Add("wing_l" + n, w, glass, "wing_l" + n); b.Add("wing_r" + n, w.Flip(), glass, "wing_r" + n); }
        b.Add("thigh", Limb(default, new(0, .15f, 0), .018f, .014f), shell).Copies = c.On("thigh", .15f); b.Add("shin", Limb(default, new(0, .20f, 0), .015f, .009f), shell).Copies = c.On("shin", .20f); b.Add("foot", Limb(default, new(0, .11f, 0), .009f, .004f), shell).Copies = c.On("foot", .11f); return b.Make(size, (r, m) => c.Clips("KitWasp", r, m));
    }
}
