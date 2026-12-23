using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
namespace MonsterForge;

/// <summary>図鑑 021 メーバ。緑の核が中で光る、藍色の大きな粘液の塊。右上へ仮足を伸ばし、上から覆いかぶさる。</summary>
public static class Moeba
{
    public static Creature Make(int size)
    {
        // 元の絵の 1 マスは 6.2cm。正面から見た（列, 行）を、そのまま位置に直す
        static float X(float col) => (col - 10) * .062f; static float Y(float row) => (20.5f - row) * .062f;
        var trunk = Gel.Drip(.05f, (new(-.02f, .60f, 0), .42f), (new(.10f, .86f, -.05f), .32f), (new(.215f, 1.01f, -.03f), .205f), (new(.295f, 1.125f, .02f), .118f), (new(.355f, 1.205f, .08f), .066f), (new(.410f, 1.262f, .14f), .040f), (new(.435f, 1.283f, .175f), .044f)); // 先はしずくになって、少し前へ垂れる
        var mass = new[] { Egg(new(0, .57f, 0), new(.55f, .33f, .46f)), Egg(new(-.37f, .60f, .05f), new(.26f, .28f, .30f)), Egg(new(-.27f, .79f, -.06f), new(.24f, .19f, .27f)), Egg(new(.40f, .55f, -.03f), new(.235f, .30f, .29f)), Egg(new(.10f, .52f, .24f), new(.32f, .24f, .26f)), Egg(new(.05f, .60f, -.26f), new(.35f, .29f, .24f)) };
        // 下を重くたるませ、床には薄い膜がにじむ。床をさぐる仮足は枝分かれし、間は膜でつながる
        var feet = new List<(Vector2, Vector2, float, float)>(); Vector2 On(float a, float d) => new(Sin(a) * d, Cos(a) * d);
        foreach (var (a, far, w, fork) in new[] { (.42f, .64f, .062f, -.34f), (-.86f, .43f, .040f, .30f), (2.24f, .68f, .046f, -.30f), (-2.62f, .50f, .058f, .42f), (-1.75f, .46f, .030f, 0f) })
        {
            // 根元は太く、途中でくびれて曲がり、先にしずくがたまる
            feet.Add((On(a, .20f), On(a + .06f, far * .60f), w * 2.2f, w * 1.15f)); feet.Add((On(a + .06f, far * .60f), On(a + .20f, far * .82f), w * 1.15f, w * .70f)); feet.Add((On(a + .20f, far * .82f), On(a + .22f, far), w * .70f, w * .80f)); if (fork != 0) feet.Add((On(a + .04f, far * .55f), On(a + fork, far * .80f), w * 1.0f, w * .60f));
        }
        var apron = Gel.Apron(new(-.02f, 0, .02f), a => .335f + .050f * Sin(3 * a + 1) + .034f * Sin(5 * a + 2.2f) + .020f * Sin(8 * a), .036f, .16f, feet.ToArray());
        // 腹から床へ垂れて、膜につながる太い筋。首に付けておく。離すと脚に見える
        var ropes = new[] { Gel.Drip(.03f, (new(.23f, .38f, .28f), .075f), (new(.225f, .22f, .275f), .036f), (new(.235f, .10f, .290f), .030f), (new(.26f, .02f, .33f), .050f)), Gel.Drip(.03f, (new(-.33f, .36f, .10f), .080f), (new(-.335f, .20f, .13f), .034f), (new(-.335f, .10f, .15f), .028f), (new(-.36f, .02f, .17f), .046f)), Gel.Drip(.03f, (new(.06f, .36f, -.29f), .075f), (new(.10f, .20f, -.305f), .036f), (new(.12f, .10f, -.315f), .030f), (new(.13f, .02f, -.35f), .050f)) };
        // たるんだ腹のしわと、膜にたまった水ぶくれ
        var sacks = new[] { Egg(new(-.42f, .40f, .23f), new(.115f, .10f, .11f)), Egg(new(.46f, .36f, .15f), new(.12f, .105f, .12f)), Egg(new(.21f, .27f, .36f), new(.11f, .085f, .09f)), Egg(new(-.20f, .30f, -.35f), new(.14f, .10f, .11f)), Egg(new(.28f, .33f, -.35f), new(.12f, .10f, .10f)), Egg(new(-.30f, .22f, .30f), new(.085f, .07f, .08f)) };
        var body = Gel.Fuse(.030f, mass.Concat(sacks).Append(trunk).Concat(new[] { Egg(new(-.03f, .28f, .03f), new(.42f, .26f, .39f)), Egg(new(0, .13f, .02f), new(.335f, .18f, .32f)) }).ToArray()).Bump(.03f, p => (.022f * Sdf.Noise(p * 5.5f + new Vector3(3, 1, 7)) + .008f * Sdf.Noise(p * 13)) * Sdf.Smooth(1.24f, 1.02f, p.Y));
        body = Gel.Fuse(.026f, ropes.Append(body).Append(Gel.Fuse(.030f, body, apron)).ToArray());
        var domes = new List<(Vector3 at, float r)>(); foreach (var (x, y, r, back) in new[] { (-.20f, .97f, .034f, false), (-.27f, .93f, .022f, false), (-.13f, .99f, .018f, false), (.47f, .80f, .036f, false), (.52f, .74f, .021f, false), (.10f, .70f, .030f, false), (.155f, .665f, .018f, false), (-.02f, .95f, .038f, true), (.06f, .91f, .024f, true), (-.36f, .74f, .030f, true), (.36f, .86f, .026f, true), (-.50f, .52f, .024f, false) }) { var at = Gel.On(body, x, y, back, r * .25f); domes.Add((at, r)); body = body.Add(Ball(at, r), .018f); }

        Vector3 green = new(.42f, .84f, .20f), moss = new(.030f, .17f, .085f);
        var gel = new Gel { Thin = new(.33f, .31f, .72f), Body = new(.105f, .044f, .37f), Deep = new(.020f, .010f, .080f), Sheen = new(.36f, .54f, .95f), Clear = .13f, Glow = .09f, Stain = new(.145f, .035f, .27f), Murk = .60f, Silt = new(.085f, .075f, .085f), Domes = domes };
        Vector3 At(float col, float row, float depth, bool back = false) => Gel.On(body, X(col), Y(row), back, depth);
        void Nucleus(Shape s, float glow = .5f, Vector3? fade = null) => gel.Cores.Add(new() { Shape = s.Bump(.04f, p => .012f + .022f * Sdf.Noise(p * 13)), Bright = green, Dark = moss, Glow = glow, Grain = .042f, Fade = fade ?? new(.3f, -.9f, 0) });
        Nucleus(Gel.Drip(.02f, (At(13, 4.2f, .080f), .030f), (At(11.7f, 5.9f, .075f), .066f), (At(9.8f, 7.1f, .080f), .058f), (At(8.6f, 8, .085f), .030f)), .6f, new(-.8f, -.5f, 0));             // 先の根元から左下への帯
        Nucleus(Gel.Drip(.02f, (At(5.3f, 9.1f, .080f), .028f), (At(4.4f, 10.4f, .072f), .056f), (At(5.0f, 12.3f, .085f), .028f)), .5f);                                     // 左の三日月
        Nucleus(Join(.09f, Egg(At(8.6f, 14.1f, .105f), new(.115f, .120f, .09f)), Egg(At(11, 14.6f, .110f), new(.110f, .095f, .09f)), Ball(At(10.1f, 12.8f, .105f), .078f), Ball(At(10.2f, 16.1f, .090f), .055f)), .6f, new(.9f, -.3f, 0)); // 中央のいちばん大きい塊
        Nucleus(Gel.Drip(.02f, (At(16.8f, 9.1f, .080f), .034f), (At(16.8f, 10.8f, .074f), .058f), (At(16, 12.4f, .080f), .060f), (At(14.2f, 12.1f, .095f), .030f)), .55f, new(-.8f, -.4f, 0));     // 右のかぎ形
        Nucleus(Gel.Drip(.02f, (At(7, 7.6f, .082f, true), .05f), (At(8.6f, 9.6f, .100f, true), .080f), (At(8.2f, 11.4f, .090f, true), .040f))); Nucleus(Egg(At(14, 11, .105f, true), new(.085f, .12f, .09f)), .45f, new(-.6f, .7f, 0)); Nucleus(Egg(At(9.5f, 15, .095f, true), new(.10f, .05f, .07f)), .3f); // 背中にも置き、どこから見ても同じ生き物にする
        Nucleus(Gel.Drip(.02f, (Gel.On(body, new(.9f, .68f, -.20f), -Vector3.UnitX, .08f), .036f), (Gel.On(body, new(.9f, .50f, -.13f), -Vector3.UnitX, .085f), .062f)), .5f); Nucleus(Gel.Drip(.02f, (Gel.On(body, new(-.9f, .74f, -.18f), Vector3.UnitX, .08f), .042f), (Gel.On(body, new(-.9f, .58f, -.22f), Vector3.UnitX, .085f), .066f), (Gel.On(body, new(-.9f, .49f, -.12f), Vector3.UnitX, .08f), .032f)), .5f, new(0, -.4f, -.9f));
        // 飲みこんだ獲物の小骨。腹の下に沈み、影のように見える
        void Bone(Vector3 a, Vector3 b, float r) => gel.Cores.Add(new() { Shape = Gel.Drip(.008f, (a, r * 1.8f), (Vector3.Lerp(a, b, .2f), r), (Vector3.Lerp(a, b, .8f), r), (b, r * 1.7f)), Bright = new(.40f, .37f, .46f), Dark = new(.05f, .04f, .10f), Glow = 0, Grain = .02f });
        Bone(At(5.6f, 15.3f, .040f), At(7.0f, 16.9f, .050f), .011f); Bone(At(13.6f, 15.0f, .045f), At(14.9f, 14.0f, .040f), .010f); Bone(At(12.9f, 16.4f, .050f), At(14.3f, 16.2f, .045f), .008f); Bone(At(6, 13.4f, .045f, true), At(4.6f, 14.8f, .040f, true), .011f); Bone(At(12.6f, 15.2f, .045f, true), At(13.8f, 14.2f, .040f, true), .010f); Bone(Gel.On(body, new(.9f, .42f, .10f), -Vector3.UnitX, .045f), Gel.On(body, new(.9f, .33f, .02f), -Vector3.UnitX, .04f), .010f);
        // 元の絵の水色：先のかぎ形（列13〜15・行2〜3）と、左の縁の三日月（列2〜3・行8〜11）
        gel.Gleams.Add((.048f, new[] { At(12.9f, 3.7f, 0), At(13.2f, 2.9f, 0), At(13.8f, 2.35f, 0), At(14.7f, 2.0f, 0), At(15.5f, 1.75f, 0) })); gel.Gleams.Add((.050f, new[] { At(3.4f, 7.6f, 0), At(2.6f, 8.6f, 0), At(2.15f, 9.7f, 0), At(2.1f, 11.2f, 0) }));
        gel.Gleams.Add((.034f, new[] { Gel.On(body, new(.9f, .86f, -.06f), -Vector3.UnitX), Gel.On(body, new(.9f, .78f, -.02f), -Vector3.UnitX), Gel.On(body, new(.9f, .69f, .0f), -Vector3.UnitX) })); gel.Gleams.Add((.036f, new[] { At(9.2f, 5.6f, 0, true), At(8.1f, 6.1f, 0, true), At(7.2f, 6.9f, 0, true) })); // 横と後ろにも 1 本ずつ
        // 先の中：細くのびた緑のしずくと、水色に透ける先端
        gel.Tips.Add((new(.27f, 1.06f, -.01f), new(.44f, 1.29f, .18f), new(.17f, .30f, .80f)));
        foreach (var (x, y, z, r) in new[] { (.305f, 1.130f, .035f, .013f), (.352f, 1.196f, .078f, .009f) }) gel.Cores.Add(new() { Shape = Gel.Drip(.01f, (new(x, y, z), r), (new(x + .030f, y + .042f, z + .032f), r * .45f)), Bright = new(.24f, .52f, .34f), Dark = moss, Glow = .16f, Grain = .02f, Fade = new(.6f, .8f, 0) });
        body = gel.Swell(body, .009f).And(Box(new(0, 2, 0), new(3, 2, 3)), .02f);

        var rig = new Rig(); rig.Add("root", null, default); var goo = new Blob { Weight = .55f, Lag = .055f, PuddleWide = 1.10f, PuddleHigh = .12f, PuddleRagged = .12f }; Vector3 Foot(float a, float d) => new(-.02f + Sin(a) * d, .022f, .02f + Cos(a) * d); goo.Bones(rig, body, 23, new(.40f, 1.24f, .12f), new(.27f, 1.08f, .0f), new(-.02f, .56f, .44f), Foot(.60f, .42f), Foot(-.72f, .38f), Foot(2.38f, .46f), Foot(-2.55f, .42f), new(-.02f, .19f, .355f), new(-.31f, .19f, .02f)); // 先・打たれる所・仮足には必ず骨を置く
        var b = new Builder("Moeba", rig, 14000) { AoSize = .20f }; b.Add("body", body, gel.Make(body)).Weight = goo.Soft; goo.Pool(b, gel, body, .52f, (24, .15f, 0), (-66, .17f, .5f), (122, .12f, .8f), (-152, .16f, .3f));
        b.Folds("body"); return b.Make(size, (r, m) => goo.Clips("Moeba", r, m));
    }
}
