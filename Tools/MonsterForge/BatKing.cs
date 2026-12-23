using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>バットキング（020）。破れた大きな翼を M の字に上げた、青い大コウモリの王。大きな耳、頭の骨の冠、毒の牙。</summary>
public static class BatKing
{
    // 頭は体より大きめに作る。元の絵では、横に張った耳と顔が体の半分を占める。頭の部品はどれも同じ倍率で広げる
    const float G = 1.24f; static readonly Vector3 Neck = new(0, .44f, .03f), Up = new(0, .035f, 0);
    static Vector3 H(float x, float y, float z) => (new Vector3(x, y, z) - Neck) * G + Neck + Up;
    static Vector3 H(Vector3 p) => H(p.X, p.Y, p.Z);
    static Shape H(Shape s) => s.Size(G, Neck).Move(Up);
    static readonly Vector3 EyeAt = new(.088f, .516f, .166f);

    // 足の指（左）：付け根、曲げた関節、爪の大きさ。前の 4 本は扇に開き、後ろの 1 本と合わせてつかむ
    static readonly (Vector3 a, Vector3 k, float size, int _)[] Toes = { (new(.049f, .060f, .040f), new(.030f, .066f, .062f), .82f, 0), (new(.057f, .061f, .044f), new(.051f, .069f, .078f), 1.08f, 0), (new(.067f, .061f, .044f), new(.075f, .069f, .076f), 1.0f, 0), (new(.076f, .060f, .038f), new(.097f, .066f, .057f), .78f, 0), (new(.062f, .058f, .010f), new(.061f, .062f, -.020f), .85f, 0) };
    static Vector3 Tip(Vector3 a, Vector3 k) { var d = k - a; d.Y = 0; return k + Vector3.Normalize(d) * .012f - new Vector3(0, .014f, 0); }

    public static Creature Make(int size)
    {
        // 元の絵：翼が主役で、体は中央の小さな逆三角形。明るい青は耳・顔・胸と、翼の上の縁
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .34f, -.02f), .13f); rig.Add("hip", "body", new(0, .22f, -.03f), .08f, new(0, .15f, -.03f)); rig.Add("head", "body", Neck + Up, .18f, H(0, .54f, .13f)); rig.Add("jaw", "head", H(0, .435f, .08f), .03f, H(0, .39f, .24f)); rig.B[rig.Add("lid", "head", H(EyeAt with { X = 0 }), .03f)].Own = true; // まぶたは左右いっしょに、目の中心を通る横の軸で回す
        foreach (var (s, x) in new[] { ("l", 1f), ("r", -1f) }) { rig.Add("ear_" + s, "head", H(.108f * x, .575f, .020f), .05f, new(.38f * x, .90f, -.02f)); rig.Add($"leg_{s}1", "hip", new(.05f * x, .17f, -.02f), .035f); rig.Add($"leg_{s}2", $"leg_{s}1", new(.064f * x, .078f, .016f), .025f, new(.062f * x, .04f, .075f)); }
        var left = new Wing
        {
            Shoulder = new(.12f, .47f, -.06f), Elbow = new(.35f, .90f, -.08f), Wrist = new(.72f, 1.31f, -.03f), Low = new(.070f, .15f, -.06f), Hip = "hip", ArmR = .030f, FingerR = .0120f, Lead = 1.7f, Tears = 6, Holes = 1, Seed = 3, Joints = new[] { 2, 2, 2, 1 },
            Fingers = new[] { new Vector3[] { new(1.00f, 1.27f, .02f), new(1.205f, .90f, .0f), new(1.17f, .33f, -.07f) }, new Vector3[] { new(.90f, 1.10f, .0f), new(.99f, .78f, -.04f), new(.90f, .47f, -.11f) }, new Vector3[] { new(.75f, 1.0f, -.04f), new(.71f, .74f, -.08f), new(.63f, .50f, -.13f) }, new Vector3[] { new(.60f, 1.0f, -.06f), new(.47f, .70f, -.10f), new(.38f, .42f, -.14f) } }
        };
        var right = left.Other(8); left.Bones(rig); right.Bones(rig); var b = new Builder("BatKing", rig, 23500) { AoSize = .15f };

        Vector3 navy = new(.135f, .150f, .300f), night = new(.045f, .048f, .115f), sky = new(.43f, .545f, .82f), hide = new(.160f, .205f, .445f), lit = new(.325f, .325f, .600f);
        // 頭：横に広く、鼻づらは短い。まゆの出っ張りで目を陰に入れる。口は耳の下まで裂ける
        var skull = Join(.05f, Egg(new(0, .515f, .05f), new(.168f, .132f, .130f)), Egg(new(.088f, .458f, .095f), new(.072f, .060f, .080f)).Both(), Egg(new(0, .472f, .180f), new(.074f, .050f, .082f)));
        skull = skull.Add(Limb(new(.024f, .516f, .222f), new(.110f, .562f, .150f), .020f, .023f).Both(), .018f).Add(Limb(new(.110f, .562f, .150f), new(.152f, .568f, .070f), .023f, .010f).Both(), .034f).Add(Egg(new(.104f, .590f, .022f), new(.056f, .050f, .052f)).Both(), .045f).Add(Join(.012f, Limb(new(.034f, .498f, .238f), new(.074f, .482f, .196f), .0095f, .0100f), Limb(new(.032f, .478f, .250f), new(.090f, .462f, .180f), .0110f, .0125f), Limb(new(.026f, .456f, .258f), new(.098f, .436f, .150f), .0135f, .0200f)).Both(), .009f);
        // 鼻先の葉のひだは、鼻づらから生える肉として頭に溶かす。縁は薄く、真ん中に浅いすじ
        var leaf = Plate(Smooth(new(-.020f, -.014f), new(.020f, -.014f), new(.029f, .012f), new(.023f, .040f), new(.011f, .064f), new(0, .076f), new(-.011f, .064f), new(-.023f, .040f), new(-.029f, .012f)), .019f, .006f, q => -.10f * q.X * q.X / .03f, .014f).Turn(Vector3.UnitX, -30).Move(0, .496f, .259f).Tag("leaf");
        skull = skull.Add(Egg(new(0, .478f, .250f), new(.038f, .024f, .022f)), .016f).Add(Limb(new(0, .516f, .228f), new(0, .578f, .150f), .021f, .016f), .018f).Add(leaf, .012f).Cut(Egg(default, new(.0085f, .0060f, .016f)).Turn(Vector3.UnitZ, 28).Move(.0155f, .474f, .272f).Both().Tag("nose"), .006f);
        skull = skull.Cut(Egg(default, new(.036f, .0150f, .045f)).Turn(Vector3.UnitZ, 29).Move(.088f, .518f, .192f).Both().Tag("eye"), .010f).Cut(Egg(new(0, .416f, .15f), new(.078f, .034f, .125f)).Tag("mouth"), .010f); skull = H(skull);
        var torso = Join(.06f, Egg(new(0, .365f, -.02f), new(.150f, .130f, .120f)), Egg(new(0, .255f, -.03f), new(.105f, .110f, .090f)), Egg(new(0, .165f, -.035f), new(.070f, .055f, .058f)), Limb(new(.06f, .42f, -.04f), new(.15f, .50f, -.065f), .080f, .048f).Both());
        // 足はひざを前へ折って縮め、指を下へ握る
        var leg = Join(.02f, Limb(new(.045f, .17f, -.02f), new(.071f, .122f, .032f), .034f, .0195f), Limb(new(.071f, .122f, .032f), new(.064f, .078f, .014f), .0195f, .0160f), Egg(new(.063f, .062f, .026f), new(.022f, .016f, .024f))); foreach (var (a, k, _, _) in Toes) leg = leg.Add(Join(.006f, Limb(a, k, .0105f, .0088f), Limb(k, Tip(a, k), .0098f, .0070f)), .008f);
        var body = Join(.05f, skull, torso).Add(leg.Both(), .025f).Bump(.005f, p => .005f * Sdf.Noise(p * 22));

        var face = H(Join(.03f, Egg(new(0, .49f, .20f), new(.125f, .075f, .10f)), Egg(new(0, .44f, .20f), new(.10f, .05f, .10f)))); float Bare(Vector3 p) => Max(Step(.012f, -.012f, face.F(p) + .012f * Sdf.Noise(p * 60)), Step(.190f, .105f, p.Y + .012f * Sdf.Noise(p * 50)));
        Vector3 Flow(Vector3 p) => p.Y > .50f ? Vector3.Normalize(new(p.X * 2.2f, (p.Y - .60f) * 2, -.45f)) : Vector3.Normalize(new(p.X * 1.2f, -1, -.10f)); // 頭の毛は顔から後ろと外へ、体の毛は下へ
        float Chest(Vector3 p) => Step(-.02f, .05f, p.Z) * Step(.18f, .30f, p.Y) * Step(.18f, .10f, Abs(p.X)) * Step(.50f, .44f, p.Y); float Cheek(Vector3 p) => Step(.40f, .46f, p.Y) * Step(.70f, .60f, p.Y) * Step(-.02f, .05f, p.Z);
        var fur = Fur(navy, night, Flow, .0085f, .055f).Over(Fur(sky * .82f, navy, Flow, .0085f, .06f), s => Max(Chest(s.P), Max(.8f * Cheek(s.P), .75f * Step(.215f, .14f, s.P.Y))));
        var skin = Stuffs.Skin(sky * .96f, new(.14f, .17f, .38f), .8f, .6f, .6f).Also(s => -.0016f * Step(.15f, .55f, Abs(s.Noise(.016f, 5))) - .0012f * Step(.80f, .92f, Cells(s.P / .011f).id) * Step(.4f, .1f, Cells(s.P / .011f).d1), (s, t) => { t.Color *= 1 + .45f * s.Fbm(.028f, 4, 17); t.Color = Mix(t.Color, navy, .50f * Step(.030f, .004f, s.Dist("eye")) + .18f * Step(-.1f, .5f, s.Fbm(.07f, 3, 21))); float e = s.Near("eye", .009f), m = s.Near("mouth", .007f); t.Color = Mix(t.Color, new(.36f, .31f, .50f), .20f * Step(.0f, .4f, s.Fbm(.05f, 3, 9)) + .10f * Step(.24f, .31f, s.P.Z)); t.Color = Mix(t.Color, night * 1.6f, Step(.35f, .8f, s.Noise(.007f, 4)) * .5f + s.Cav * .4f); t.Rough += .10f; t.Color = Mix(t.Color, new(.030f, .028f, .070f), e * .85f); t.Color = Mix(t.Color, new(.24f, .06f, .10f), m); t.Color = Mix(t.Color, new(.035f, .025f, .050f), s.Near("nose", .003f) * .9f); t.Color = Mix(t.Color, new(.36f, .36f, .60f), Step(.010f, -.004f, s.Dist("leaf")) * .40f); t.Rough = Mix(t.Rough, .25f, m); return t; });
        b.Add("body", body, fur.Over(skin, s => Bare(s.P)), "* !wing* !ear* !jaw", .0046f); b.Focus(H(0, .49f, .17f), .20f, 2.0f); b.Focus(new(0, .09f, .03f), .13f, 1.6f);

        // 下あご：骨ごと開く
        var jaw = Join(.02f, Limb(new(.066f, .432f, .085f), new(.034f, .390f, .225f), .021f, .015f).Both(), Egg(new(0, .390f, .195f), new(.048f, .017f, .050f))).Cut(Egg(new(0, .418f, .17f), new(.042f, .022f, .085f)).Tag("mouth"), .008f); b.Add("jaw", H(jaw), skin, "jaw", detail: 1.7f).Max = 800;
        b.Add("tongue", H(Limb(new(0, .414f, .11f), new(0, .410f, .205f), .018f, .012f).Stretch(new(1.5f, .6f, 1), new(0, .41f, .15f))), Slime(new(.42f, .10f, .16f), new(.16f, .03f, .08f), 0), "jaw", detail: 1.1f).Min = 90;
        // 目は黒く、縦長のひとみの輪だけが光る
        foreach (int e in new[] { -1, 1 }) { var c = H(EyeAt with { X = EyeAt.X * e }); b.Eye("eye", c, .028f, new(-.13f * e, -.05f, 1), new(.66f, .44f, .12f), "head", .43f, true, .26f, new(.030f, .028f, .045f)); Shape Half(float up) { var n = Vector3.Normalize(new(-.32f * e, Cos(up), -Sin(up))); return Box(default, new(.05f)).Place(c - n * .05f, n, Vector3.UnitZ); } var edge = Vector3.Normalize(new(-.32f * e, Cos(.30f), -Sin(.30f)));
            b.Add("lid", Ball(c, .0314f).Shell(.0026f).Cut(Half(.30f).And(Half(1.35f))), new Stuff { Height = s => .0011f * Sin(Vector3.Dot(s.P - c, edge) * 900 + 2 * s.Noise(.012f)) + .0008f * s.Noise(.005f, 3), Paint = s => { float d = Vector3.Dot(s.P - c, edge) + .0015f * s.Noise(.006f); var k = Mix(sky * .74f, navy, .35f + .6f * s.Noise(.009f, 2) + .5f * s.Cav); return new(Mix(k, new(.020f, .018f, .035f), Step(.0075f, .0030f, d)), .62f, 1, .4f); } }, "lid", .0012f).Min = 260; } // 上まぶたが虹彩の上へかかり、にらむ目になる。倒れた時は閉じる

        // 耳：付け根は巻いた筒で、先へ向けて前に開く。奥に横のひだが並ぶ
        var up = Vector3.Normalize(new(.69f, .72f, -.10f)); var ear = new Ear { Len = .405f, Half = .118f, At = H(.108f, .575f, .020f) - up * .045f, Q = Frame(up, new(.22f, 0, 1)) };
        var earIn = Stuffs.Skin(sky * 1.02f, new(.30f, .37f, .70f), .3f, .7f, .4f).Also(s => { var (u, v, _) = ear.Where(s.P); return .0016f * Sin(v * 92 + 2.5f * u * u + 2 * s.Noise(.06f)) * Step(.16f, .26f, v) * Step(.80f, .60f, v) * Step(.85f, .5f, Abs(u)); }, (s, t) => { var (u, v, _) = ear.Where(s.P); t.Color = Mix(t.Color, new(.13f, .13f, .34f), .75f * Step(.42f, .12f, v)); t.Color = Mix(t.Color, new(.40f, .34f, .66f), .18f * Step(.5f, .0f, Abs(u)) * Step(.2f, .4f, v)); return t; });
        ear.Add(b, "ear", earIn, Fur(sky * .90f, navy * 1.5f, p => up with { X = up.X * Sign(p.X) }, .0085f, .055f));

        // 冠のように立つ、頭の骨の突起
        var bone = Bone(new(.60f, .57f, .50f), new(.17f, .15f, .18f), .45f).Dirty(navy, .5f, 0).Also(paint: (s, t) => { t.Color = Mix(t.Color, night, Step(.045f, .0f, s.P.Y - .715f + .5f * Abs(s.P.X)) * .8f); return t; }); foreach (var (x, l, z) in new[] { (0f, .125f, .070f), (.036f, .098f, .067f), (-.037f, .090f, .067f), (.064f, .064f, .074f), (-.063f, .070f, .074f) }) b.Add("crown", H(Horn(new(x, .622f - .35f * Abs(x), z), new(x * 1.35f, .655f + l * .5f, z + .014f), new(x * 1.75f, .645f + l - .3f * Abs(x), z - .035f), .0190f, .80f).Bump(.003f, p => .003f * Sdf.Noise(p * 70))), bone, "head", detail: 1.3f).Max = 170;

        // 牙は青緑の毒でぬれている
        Vector3 ivory = new(.78f, .76f, .66f), venom = new(.16f, .62f, .50f); Stuff Wet(float from, float len) => new() { Height = s => .0004f * Streak(s.P, Vector3.UnitY, .003f, .03f), Paint = s => { float k = Step(.25f, .95f, (s.P.Y - from) / len + .3f * s.Noise(.010f)); return new(Mix(ivory, venom, k * .85f) * (1 - .35f * s.Cav), .14f, 1, .6f, .06f * k); } };
        foreach (float x in new[] { 1f, -1f }) { b.Add("fang", H(Horn(new(.036f * x, .447f, .236f), new(.039f * x, .405f, .260f), new(.030f * x, .345f, .238f), .0110f, .7f)), Wet(H(0, .447f, 0).Y, -.125f), "head", detail: 1.5f).Max = 110; b.Add("fang", H(Horn(new(.026f * x, .392f, .226f), new(.028f * x, .415f, .240f), new(.025f * x, .440f, .232f), .0070f, .7f)), Wet(H(0, .392f, 0).Y, .055f), "jaw", detail: 1.5f).Max = 80; }
        Vector3 Row(float s, float w, float z, float y) => H((s - .5f) * 2 * w, y, z - .11f * MathF.Pow(Abs(s - .5f) * 2, 2)); b.Teeth("teeth", 13, s => Row(s, .066f, .238f, .441f), _ => -Vector3.UnitY, s => new(s - .5f, 0, .5f), .021f, .0052f, "head", color: ivory); b.Teeth("teeth", 10, s => Row(s, .050f, .226f, .400f), _ => Vector3.UnitY, s => new(s - .5f, 0, .5f), .018f, .0048f, "jaw", color: ivory);

        // 翼：手首にかぎ爪。足に 4 本ずつの爪と、足の間の小さな膜
        left.Add(b, "wing", left.Hide(hide, night * 1.5f, lit, sky * .84f)); right.Add(b, "wing", right.Hide(hide, night * 1.5f, lit, sky * .84f));
        foreach (var (w, s) in new[] { (left, "l"), (right, "r") }) { float x = s == "l" ? 1 : -1; b.Add("hook", Horn(new(.715f * x, 1.295f, -.03f), new(.745f * x, 1.39f, .0f), new(.815f * x, 1.375f, .060f), .020f, .7f), Bone(new(.42f, .42f, .50f), new(.15f, .15f, .22f), .4f), $"wing_{s}2"); b.Claws("claw", .052f, .0092f, new(.34f, .34f, .42f), .30f, Toes.Select(q => { Vector3 m = new(x, 1, 1), at = Tip(q.a, q.k), d = q.k - q.a; d.Y = 0; d = Vector3.Normalize(d); return (at * m, (new Vector3(0, -1, 0) + d * .55f) * m, (d + new Vector3(0, .5f, 0)) * m, q.size, $"leg_{s}2"); }).ToArray()); }
        b.Add("tail", Plate(Smooth(new(-.075f, .17f), new(.075f, .17f), new(.066f, .10f), new(.030f, .065f), new(0, .012f), new(-.030f, .065f), new(-.066f, .10f)), .006f, .001f, q => -.075f + .20f * (.17f - q.Y)), Leather(hide), "hip", detail: .7f);

        // 毛の束：胸のえりは明るく長く、背と肩は暗い。ほおの毛は耳の下から後ろ下へ流し、翼の膜へ向けない
        float Wild(Vector3 p) => Math.Clamp(.95f + 1.1f * Sdf.Noise(p * 37), .5f, 1.45f); Vector3 Stray(Vector3 p, Vector3 d) => d + d.Length() * .32f * new Vector3(Sdf.Noise(p * 43 + new Vector3(7)), 0, Sdf.Noise(p * 39 + new Vector3(3))); Vector3 Mane(Vector3 p) => Stray(p, new(p.X * .7f, -1, -.18f)); // 長さを .5〜1.4 倍、向きを左右 15 度ほどばらす
        b.Locks("ruff", body, p => Bare(p) < .1f && Chest(p) > .25f && p.Z > .0f && !(p.Y > .415f && Abs(p.X) < .11f && p.Z > .07f) ? 1 : 0, p => Stray(p, new(p.X * 1.1f, -1, -.10f)), sky * 1.22f, sky * .60f, .100f, .046f, .0245f, .14f, "* !wing* !jaw !ear*", Wild, 92);
        b.Locks("cheek", body, p => Bare(p) < .1f && p.Y > .40f + .05f * Sdf.Noise(p * 26) && p.Y < .54f && Abs(p.X) > .10f && p.Z > -.03f && p.Z < .13f ? 1 : 0, p => Stray(p, new(p.X * .8f, -.95f, -.55f)), sky * 1.0f, sky * .55f, .085f, .040f, .022f, .06f, "head", p => Wild(p) * (1.25f - .75f * Step(.42f, .56f, p.Y)), 46);
        b.Locks("mane", Join(.05f, skull, torso), p => p.Y is > .15f and < .60f && p.Z < .0f || p.Y is > .14f and < .27f ? 1 : 0, Mane, navy * 1.6f, navy * .6f, .100f, .048f, .034f, .12f, "* !wing* !jaw !ear*", p => Min(Wild(p), (p.Y - .02f) / .13f), 84); // 腰の毛は、足の先より下へ垂らさない

        var f = new Flyer { Hover = .95f, Top = 2, LegReach = .075f, Rest = new(-60, 16, 48) }; f.Wings(left, right); f.Chains.Add(new Chain("ear_*") { Soft = .25f, Wag = 3, Beat = 3, Axis = Vector3.UnitX });
        // 耳とまぶたで力の入り方を見せる。打たれると伏せて目をつぶり、噛む時は寝かせる。倒れると、着地より遅れて背中へ倒れ、1 度だけ跳ねる
        var fold = Track.Of(new (float, float[])[] { (0, new[] { 0f, 0 }), (.07f, new[] { 34f, 40 }), (.30f, new[] { 22f, 12 }), (.58f, new[] { 10f, 30 }), (.68f, new[] { 6f, 60 }), (.84f, new[] { 80f, 74 }), (.94f, new[] { 62f, 68 }), (1.06f, new[] { 78f, 80 }), (1.5f, new[] { 80f, 80 }) });
        f.Extra = (p, n, _, t) =>
        {
            float ear = 0, lid = 0; if (n == "Idle") lid = 62 * Step(.09f, .02f, Abs(t - 1.75f)); if (n == "Hurt") { float k = Step(0, .08f, t) * Step(.36f, .16f, t); ear = 38 * k; lid = 58 * k; } if (n == "Attack") ear = 30 * Step(.18f, .30f, t) * Step(.80f, .50f, t); if (n == "Death") { var v = fold(t); ear = v[0]; lid = v[1]; }
            p.R[rig["lid"]] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, lid * PI / 180); foreach (var (e, x, rest) in new[] { ("ear_l", 1f, new Vector3(.30f, -.12f, -.95f)), ("ear_r", -1f, new Vector3(-.80f, .10f, -.60f)) }) p.R[rig[e]] = n == "Death" ? Quaternion.Slerp(Quaternion.Identity, Ik.Aim(up with { X = up.X * x }, rest), ear / 80) : Quaternion.CreateFromAxisAngle(Vector3.UnitX, -ear * PI / 180); // 上になる左の耳は首の後ろへ、下の右の耳は床へ
        };
        return b.Make(size, (r, m) => f.Clips("BatKing", r, m));
    }
}
