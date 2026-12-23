using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ラドック（002）。鋼のトゲの首輪をはめた、やせた灰色の野犬。元の絵は、腰を高く上げて左下へ飛びかかる姿。</summary>
public static class RadDog
{
    public static Creature Make(int size)
    {
        // 元の絵：腰が頭と同じ高さで、前が低い。前足は斜め前へ長く伸びる
        var j = Quadruped.Dog(.80f, .66f, .132f, .285f, 38, .30f); j.Attack = Maul.Pounce; j.Weight = .3f; j.Cycle = .52f; j.JawBind = 22; j.Reach = .45f; j.Breaths = 3; j.Heave = 2.2f; j.RFore = .045f;
        j.Hind = j.Hind with { Hip = j.Hind.Hip with { X = .092f }, Knee = j.Hind.Knee with { X = .128f } }; // ももの付け根は胴の幅の内に置く。外だと、ももだけ横へ飛び出す
        j.Tail = new Vector3[] { new(0, .715f, -.45f), new(0, .64f, -.58f), new(0, .55f, -.69f), new(0, .48f, -.80f) }; j.Chains.Add(Chain.Tail("tail*", .45f, 8)); j.Chains.Add(new Chain("ear_*") { Soft = .12f, Wag = 3, Firm = true });
        j.Ready = a => { a.Turn = new(18, 0, 0); a.Move = new(0, -.035f, -.02f); a.Arch = 10; a.Neck = new(-4, 0, 0); a.Head = new(8, 0, 0); a.Jaw = .42f; a.Ear = 16; a.Tail = 10; a.Paw(0, .01f, 0, .27f); a.Paw(1, -.01f, 0, .13f); a.Paw(2, .02f, 0, -.12f, 6); a.Paw(3, -.02f, 0, .02f); };
        // 待機：頭を低く左右へ振り、途中で一度だけ耳を伏せて牙をむく
        j.Tune = (name, t, a) => { if (name != "Idle") return; float w = 2 * PI * t / j.IdleSec, k = Step(1.25f, 1.55f, t) * Step(2.45f, 2.0f, t); a.Neck += new Vector3(9 * k, 5 * Sin(w - .9f), 0); a.Head += new Vector3(-5 * k, 3 * Sin(w - 1.4f), 2.5f * k * Sin(t * 26)); a.Jaw += .42f * k; a.Ear += 30 * k; };
        var rig = j.Build(); var hd = j.Heads[0]; var o = hd.Head; Vector3 H(float x, float y, float z) => o + new Vector3(x, y, z); foreach (int s in new[] { 1, -1 }) rig.Add(s > 0 ? "ear_l" : "ear_r", "head", H(.050f * s, .062f, -.005f), .03f, H(.085f * s, .17f, -.035f)); foreach (var q in rig.B) if (q.Name.StartsWith("ear")) q.Loose = true;
        var b = new Builder("RadDog", rig, 23000) { AoSize = .13f };

        // ───── 胴：深い胸、絞れた腹、浮いた肋骨・背骨・腰骨・肩甲骨 ─────
        var nape = hd.Neck; var trunk = Join(.075f, Egg(new(0, .665f, .19f), new(.124f, .150f, .245f)), Egg(new(0, .540f, .195f), new(.044f, .112f, .215f)), Egg(new(0, .575f, .335f), new(.090f, .13f, .10f)), Egg(new(0, .680f, -.10f), new(.085f, .088f, .26f)), Egg(new(0, .700f, -.33f), new(.092f, .092f, .14f)), Limb(new(0, .775f, .24f), new(0, .755f, -.28f), .038f, .036f), Limb(new(0, .690f, .31f), Vector3.Lerp(nape, o, .55f), .105f, .080f), Limb(Vector3.Lerp(nape, o, .5f), o + new Vector3(0, .005f, -.005f), .082f, .068f));
        trunk = trunk.Add(Join(.02f, Egg(default, new(.030f, .125f, .068f)).Turn(Vector3.UnitX, -22).Move(.086f, .690f, .265f), Egg(default, new(.030f, .075f, .056f)).Turn(Vector3.UnitX, 30).Move(.124f, .560f, .215f), Limb(new(.052f, .755f, -.255f), new(.080f, .720f, -.33f), .026f, .030f), Limb(new(.050f, .70f, -.43f), new(.075f, .68f, -.38f), .028f, .030f)).Both(), .024f);
        var plain = trunk; trunk = trunk.Bump(.012f, p =>
        {
            float x = Abs(p.X), slant = p.Z + (p.Y - .62f) * .42f, on = Step(-.06f, .02f, slant) * Step(.30f, .22f, slant) * Step(.45f, .52f, p.Y) * Step(.76f, .69f, p.Y) * Step(.03f, .07f, x); float rib = on * .0042f * Sin((slant + .010f * Sdf.Noise(p * 9)) * 2 * PI / .050f) * (.75f + .5f * Sdf.Noise(p * 6));
            float bone = Step(.74f, .77f, p.Y) * Step(.030f, .008f, x) * Step(.36f, .28f, p.Z) * .0045f * (.4f + Pow(Max(0, Sin(p.Z * 2 * PI / .052f)), 1.5f)); return rib + bone + .0025f * Sdf.Noise(p * 14);
        });
        var fore = j.ForeLeg(.046f, .047f, .0270f).Add(Quadruped.Paw(j.Fore, .044f), .020f); var hind = j.HindLeg(.094f, .045f, .0230f).Add(Quadruped.Paw(j.Hind, .039f), .020f);
        // 腰骨からももへ下りる筋と、ひざの前から脇腹へ張る皮。これでももの上の端が腰へ溶け込む
        var rump = Join(.04f, Egg(default, new(.040f, .085f, .085f)).Turn(Vector3.UnitX, 18).Move(.068f, .690f, -.315f), Limb(new(.066f, .735f, -.27f), new(.100f, .590f, -.285f), .030f, .036f), Limb(new(.062f, .690f, -.43f), new(.100f, .560f, -.375f), .030f, .030f), Limb(new(.070f, .640f, -.15f), new(.112f, .520f, -.235f), .012f, .018f), Egg(new(.062f, .655f, -.205f), new(.030f, .062f, .062f)));

        // ───── 頭：平たい額、長い鼻づら、しわを寄せて牙をむいた口 ─────
        Shape At(Shape s) => s.Turn(Vector3.UnitX, 13).Move(o); var skull = Join(.020f, Egg(new(0, .022f, .028f), new(.066f, .058f, .085f)), Limb(new(0, .014f, .10f), new(0, .000f, .213f), .040f, .027f), Tube((new(0, .048f, .046f), .025f), (new(0, .0265f, .108f), .0225f), (new(0, .0140f, .185f), .0195f)), Egg(new(.052f, -.008f, .045f), new(.028f, .046f, .054f)).Both(), Limb(new(.036f, -.014f, .095f), new(.018f, -.018f, .208f), .020f, .016f).Both());
        // 眉は、鼻の付け根から外へ斜めに上がる細い稜線。丸いこぶだと角に見える。外の端は細めて頭の中へ沈める。太いまま切れると、棒を置いたように見える
        skull = skull.Add(Join(.012f, Tube((new(.011f, .036f, .126f), .0065f), (new(.026f, .0505f, .106f), .0115f), (new(.045f, .0585f, .080f), .0122f), (new(.059f, .0520f, .048f), .0070f), (new(.062f, .0390f, .022f), .0035f)), Limb(new(.044f, .008f, .096f), new(.066f, .016f, .050f), .012f, .012f)).Both(), .025f).Cut(Limb(new(0, .0885f, .030f), new(0, .0650f, .100f), .0042f, .0010f), .014f);
        var slope = Vector3.Normalize(new Vector3(.62f, .10f, 1)); var eyeAt = new Vector3(.030f, .034f, .060f); while (skull.F(eyeAt) < 0) eyeAt += slope * .0005f; // 顔の面の上の、目の場所
        // まぶた：目玉に沿って盛った肉へ、目玉より小さい切れ目を開ける。顔の皮と同じ式と色で細かい面を張り、縁だけ皮の中へ沈めて継ぎ目を消す。体の側には、その下に隠れる穴を開ける
        var ballAt = eyeAt - slope * .0125f; var flesh = skull.Add(Ball(ballAt, .0146f).Both(), .012f); var slit = Join(.003f, Egg(new(-.0008f, -.0010f, 0), new(.0136f, .0064f, .0088f)), Egg(new(-.0112f, -.0026f, -.0005f), new(.0052f, .0022f, .0050f))).Place(ballAt + slope * .0135f, new(-.42f, 1, 0), slope).Both().Tag("socket");
        float FromEye(Vector3 p) => Vector3.Distance(p with { X = Abs(p.X) }, eyeAt); var lids = flesh.Cut(slit, .0012f).Bump(.003f, p => .0005f - .0022f * Step(.0145f, .0250f, FromEye(p))).And(Ball(eyeAt, .0245f).Both()); skull = flesh.Cut(Ball(eyeAt, .0135f).Both(), .002f);
        var palate = Join(.008f, Limb(new(0, -.052f, .080f), new(0, -.043f, .218f), .026f, .014f)).Tag("mouth"); skull = skull.Cut(palate, .008f); var head = At(skull);
        var body = trunk.Add(rump.Add(hind, .045f).Both(), .045f).Add(fore.Both(), .018f).Add(head, .030f);
        var coat = Coat(j, o); b.Add("body", body, coat, "*", .0048f).Weight = j.Skin(rig); b.Focus(H(0, -.01f, .12f), .19f, 2.4f); var lid = b.Add("lid", At(lids), coat, "head", .0011f); lid.Max = 1500; lid.Min = 1100;

        // 下あご：形は開いた姿で作る（JawBind 度）
        var hinge = new Vector3(0, -.028f, .060f); Shape Chin(Shape s) => At(s.Turn(Vector3.UnitX, j.JawBind, hinge));
        var jaw = Join(.012f, Limb(new(.036f, -.040f, .055f), new(.017f, -.050f, .180f), .021f, .013f).Both(), Egg(new(0, -.050f, .190f), new(.020f, .014f, .020f)), Limb(new(0, -.060f, .06f), new(0, -.057f, .18f), .022f, .012f)).Cut(Limb(new(0, -.026f, .06f), new(0, -.034f, .190f), .023f, .0105f).Tag("mouth"), .006f); b.Add("jaw", Chin(jaw), coat, "jaw", 0, 1.1f);
        var tongue = Join(.01f, Limb(new(0, -.044f, .07f), new(0, -.040f, .14f), .017f, .015f), Limb(new(0, -.040f, .14f), new(0, -.045f, .182f), .015f, .011f)).Stretch(new(1, .55f, 1), new(0, -.042f, 0)).Cut(Limb(new(0, -.030f, .08f), new(0, -.033f, .20f), .003f, .002f), .005f); b.Add("tongue", Chin(tongue), Wet(new(.58f, .24f, .24f), new(.30f, .09f, .10f)), "jaw").Max = 420;
        b.Add("nose", At(Join(.006f, Box(new(0, .013f, .230f), new(.0155f, .0085f, .013f), .007f), Egg(new(.0095f, .008f, .233f), new(.0085f, .0085f, .0095f)).Both(), Limb(new(0, .010f, .238f), new(0, -.010f, .234f), .005f, .003f)).Cut(Egg(new(.0095f, .007f, .2425f), new(.0040f, .0032f, .006f)).Both(), .002f).Cut(Limb(new(0, .012f, .2455f), new(0, -.010f, .239f), .0008f, .0008f), .0015f)), Wet(new(.09f, .085f, .09f), new(.03f, .03f, .03f)), "head", 0, 1.5f).Max = 560;
        foreach (int s in new[] { 1, -1 }) { var turn = Quaternion.CreateFromAxisAngle(Vector3.UnitX, 13 * PI / 180); var c = eyeAt - slope * .0125f; c.X *= s; b.Eye("eye", o + Vector3.Transform(c, turn), .0122f, Vector3.Transform(new(.42f * s, .02f, 1), turn), new(.70f, .42f, .09f), "head", .60f, glow: .10f, white: new(.45f, .22f, .18f)); }
        // 牙：上は頭に、下はあごに付く。犬歯だけ長い
        var tilt = Quaternion.CreateFromAxisAngle(Vector3.UnitX, 13 * PI / 180); var drop = Quaternion.CreateFromAxisAngle(Vector3.UnitX, (13 + j.JawBind) * PI / 180); Vector3 Row(float s, float y, float w, float back, float front) { float a = (s - .5f) * 2, k = Abs(a); return new(MathF.Sign(a) * w * (k < .25f ? k / .25f * .55f : .55f + .45f * (k - .25f) / .75f * 1.9f), y, front - (k < .25f ? .010f * k / .25f : .010f + (k - .25f) / .75f * (front - back))); }
        float Fangs(float s) { float k = Abs(s - .5f) * 2; return k < .25f ? .48f : k > .8f ? .80f : .62f; } var ivory = new Vector3(.88f, .83f, .68f);
        b.Teeth("teeth", 16, s => o + Vector3.Transform(Row(s, -.030f, .023f, .100f, .216f), tilt), s => Vector3.Transform(new((s - .5f) * .25f, -1, .08f), tilt), s => new((s - .5f) * 2.4f, 0, .7f), .022f, .0052f, "head", Fangs, ivory);
        b.Teeth("teeth2", 14, s => o + Vector3.Transform(Row(s, -.038f, .019f, .100f, .197f) - hinge, drop) + Vector3.Transform(hinge, tilt), s => Vector3.Transform(new((s - .5f) * .25f, 1, .10f), drop), s => new((s - .5f) * 2.4f, 0, .7f), .019f, .0048f, "jaw", Fangs, ivory);
        // 犬歯：下の牙が上の牙の前へ入る。前後と左右にずらし、重なって塊にならないようにする
        b.Teeth("canine", 2, s => o + Vector3.Transform(new((s - .5f) * .043f, -.026f, .184f), tilt), s => Vector3.Transform(new((s - .5f) * .26f, -1, .02f), tilt), _ => Vector3.UnitZ, .040f, .0066f, "head", null, ivory, -.12f);
        b.Teeth("canine2", 2, s => o + Vector3.Transform(new Vector3((s - .5f) * .033f, -.040f, .199f) - hinge, drop) + Vector3.Transform(hinge, tilt), s => Vector3.Transform(new((s - .5f) * .42f, 1, .10f), drop), _ => Vector3.UnitZ, .033f, .0060f, "jaw", null, ivory, -.12f);

        // 耳：後ろへ引いた立ち耳。右は先がちぎれている
        foreach (int s in new[] { 1, -1 })
        {
            var line = s > 0 ? Smooth(new(-.034f, 0), new(-.030f, .050f), new(-.006f, .120f), new(.006f, .124f), new(.026f, .070f), new(.036f, .0f), new(0, -.012f)) : Smooth(new(-.036f, 0), new(-.030f, .045f), new(-.010f, .098f), new(.000f, .080f), new(.010f, .086f), new(.016f, .052f), new(.027f, .056f), new(.036f, 0), new(0, -.012f));
            var root = H(.045f * s, .046f, -.006f); var open = Vector3.Normalize(new Vector3(1.1f * s, .25f, 1)); // open は耳の穴の向き
            var ear = Plate(line, .0065f, .003f, q => -26f * q.X * q.X + .5f * q.Y * q.Y, .010f).Place(root, new(.45f * s, 1, -.50f), open); b.Add("ear", ear, EarSkin(root, open), s > 0 ? "ear_l" : "ear_r", .0018f, 1.2f).Max = 330;
        }
        b.Claws("claw", .026f, .0062f, new(.16f, .14f, .13f), j.Nails(true, .044f).Concat(j.Nails(false, .039f)).ToArray());

        // ───── 首輪：黒革の帯、上下の鉄の輪、2 列に開いたトゲ ─────
        var axis = Vector3.Normalize(o - nape); var mid = Vector3.Lerp(nape, o, .60f); Shape Slab(float at, float half) => Box(default, new(.3f, half, .3f)).Place(mid + axis * at, axis, Vector3.UnitX);
        var neckForm = trunk; b.Add("collar", neckForm.Grow(.013f).And(Slab(0, .041f), .004f), Leather(new(.085f, .075f, .07f)), "neck", .005f, .8f); b.Add("rim", Join(0, neckForm.Grow(.0160f).And(Slab(.039f, .0042f), .002f), neckForm.Grow(.0160f).And(Slab(-.039f, .0042f), .002f)), Metal(new(.30f, .32f, .37f), .16f, .42f, unit: .4f), "neck", .0035f, .7f);
        var side = Vector3.UnitX; var upv = Vector3.Cross(axis, side); var spikes = b.Add("spike", Spike(.185f, .0255f), Blued(.185f), "neck", .0035f, 1.5f); spikes.Copies = new(); spikes.Min = 90; spikes.Max = 120;
        var stubs = b.Add("stub", Stub(.0255f), Broken(), "neck", .0016f, 1.6f); stubs.Copies = new(); stubs.Min = 200; stubs.Max = 300;
        var studs = b.Add("stud", Egg(default, new(.0070f, .0042f, .0070f)), Metal(new(.34f, .35f, .39f), .12f, .40f, unit: .3f), "neck", .0016f); studs.Copies = new(); studs.Min = studs.Max = 24;
        for (int i = 0; i < 12; i++) // 右の真横の 2 本は折れ、その隣は少し短い。長いままだと、右へ倒れた時に首が高く突っ張る
        {
            float a = (i + .5f) * PI / 6; int row = i % 2; var d = side * Sin(a) + upv * Cos(a); var c = mid + axis * (row == 0 ? .016f : -.016f); float Out(Vector3 from, float to) { float q = .02f; for (int k = 0; k < 160 && neckForm.F(from + d * q) < to; k++) q += .001f; return q; } float r = Out(c, .012f); // 帯の表まで進む
            float up = Step(.3f, .8f, Cos(a)), low = Step(-.4f, -.95f, Cos(a)), right = -Sin(a), big = (right > .6f && right < .9f ? .76f : 1 + .45f * up - .08f * low) * (.95f + .10f * Abs(Sin(i * 5.1f))); // 頭の上へ出る数本を長くする
            (right > .9f ? stubs : spikes).Copies.Add(new Copy { At = c + d * r, Q = Frame(Vector3.Normalize(d + axis * (row == 0 ? .75f + .25f * up : -.12f)), i == 8 ? -axis : axis), Scale = right > .9f ? 1.1f : big, Bone = "neck" }); var c2 = mid + axis * (row == 0 ? -.024f : .024f); studs.Copies.Add(new Copy { At = c2 + d * Out(c2, .0128f), Q = Frame(d, axis), Bone = "neck" }); // 反対の列の空いた所に鋲
        }

        // ───── 輪郭に出る荒い毛：首すじ・背すじ・のど・ひじ・もも・尾 ─────
        // 房の根元は、その場所の毛の色に合わせる。先だけ暗く（背は青く）する
        var fuzz = plain.Add(rump.Add(hind, .045f).Both(), .045f).Add(fore.Both(), .018f).Add(head, .03f); float Along(Vector3 p) => Vector3.Dot(p - mid, axis); static float Yes(bool x) => x ? 1 : 0;
        var hide = j.Skin(rig); void Hair(string name, Func<Vector3, bool> where, Func<Vector3, Vector3> flow, Vector3 tip, Vector3 root, float len, float width, float gap, float lift, string bones, int max, Func<Vector3, float> size = null) { var t = b.Tufts(name, fuzz, p => Yes(where(p)), flow, tip, root, len, width, gap, lift, bones, size, max, 3); if (bones[0] == '*') t.Weight = hide; } // 皮と同じ割り当てにしないと、ひじを曲げた時に房だけ宙に浮く
        // 房には、地の毛に焼き付けた影が入らない。胸や腹の下では、その分だけ暗い色を渡す
        Vector3 grey = new(.29f, .29f, .295f), dusk = new(.22f, .22f, .225f), pale = new(.25f, .247f, .242f), cheek = new(.31f, .305f, .298f), ruff = new(.25f, .247f, .243f), slate = new(.20f, .22f, .28f), blue = new(.23f, .295f, .455f); float Fray(Vector3 p) => .022f * Sdf.Noise(p * 45); // 生え際をぎざぎざにする
        Hair("mane", p => p.Y > .70f && Abs(p.X) < .036f + Fray(p) * .6f && p.Z > -.46f && Along(p) < -.050f && (p.Z < .25f || Vector3.Dot(p - mid, upv) > .02f), _ => new(0, .05f, -1), blue, slate, .070f, .011f, .0185f, .17f, "* !jaw", 190, p => .62f + .60f * Step(-.05f, .32f, p.Z));
        Hair("chest", p => Along(p) < -.055f && p.Z > .27f + Fray(p) && p.Y < .73f + Fray(p) && Abs(p.X) < .085f + Fray(p), p => new(p.X * 1.5f, -1, -.35f), pale, dusk, .074f, .0095f, .0200f, .11f, "* !jaw", 100);
        Hair("belly", p => p.Y < .555f && Abs(p.X) < .035f && p.Z is < .24f and > -.10f, _ => new(0, -.45f, -1), pale, dusk, .055f, .010f, .020f, .18f, "* !jaw", 34);
        Hair("elbow", p => p.Z < j.Fore.Knee.Z - .024f && p.Z > .10f && p.Y is > .42f and < .52f && Abs(p.X) > .10f, _ => new(0, -.8f, -.6f), grey, dusk, .034f, .008f, .018f, .08f, "* !jaw", 7);
        Hair("cheek", p => { var q = p - o; float e = Fray(p); return q.Z > -.075f && q.Z < .035f + e && q.Y < .035f + e && q.Y > -.085f && Abs(q.X) > .035f && Along(p) > .042f; }, p => new(MathF.Sign(p.X) * .45f, -.45f, -1), cheek, ruff, .040f, .0060f, .0125f, .09f, "head", 84, p => .42f + .70f * Step(.035f, -.035f, p.Z - o.Z));
        Hair("crown", p => { var q = p - o; return q.Z < -.022f + .6f * Fray(p) && q.Y > .03f && Abs(q.X) < .070f && Along(p) > .048f; }, p => new(p.X * 3, .1f, -1), slate, slate, .036f, .0065f, .0135f, .09f, "head", 30, p => .5f + .5f * Step(-.02f, -.05f, p.Z - o.Z));
        Hair("breech", p => p.Z < -.400f + Fray(p) && p.Y > .44f && p.Y < .65f + Fray(p) && Abs(p.X) is > .045f and < .16f, _ => new(0, -1, -.35f), pale, dusk, .054f, .010f, .0195f, .14f, "* !jaw !tail*", 48);
        var t = j.Tail; var brush = Tube((t[0], .030f), (t[1], .026f), (t[2], .022f), (Vector3.Lerp(t[2], t[3], .8f), .009f)); b.Add("tail", brush, coat, "pelvis tail*");
        b.Tufts("brush", brush, p => p.Z < -.49f ? 1 : 0, _ => t[3] - t[0], new(.27f, .275f, .295f), slate, .078f, .0085f, .0190f, .11f, "tail*", p => .8f + .35f * Step(-.5f, -.62f, p.Z), 74, 3);
        return b.Make(size, (r, m) => j.Clips("RadDog", r, m));
    }

    /// <summary>トゲ：座金の上に立つ、細長い円すい。座金が大きいと隣と重なり、革の帯が隠れる。</summary>
    static Shape Spike(float len, float r) => Join(.004f, Cone(new(0, -.012f, 0), new(0, .005f, 0), r * 1.17f, r * 1.07f, .003f), Cone(default, new(0, len, 0), r, 0));
    /// <summary>折れたトゲ。斜めに割れ、片側に裂けた先が残る。</summary>
    static Shape Stub(float r)
    {
        float Edge(Vector3 p) { var c = Cells(new Vector3(p.X, 0, p.Z) / .0095f + new Vector3(3.3f)); return .046f + .62f * p.X + .034f * Step(.1f, 1, p.X / (r * .72f) - .35f * Abs(p.Z) / r) - .0085f * c.d1; }
        var gone = Custom(p => (Edge(p) - p.Y) * .6f, new(-.06f, .012f, -.06f), new(.06f, .20f, .06f)).Tag("break"); return Join(.004f, Cone(new(0, -.012f, 0), new(0, .005f, 0), r * 1.17f, r * 1.07f, .003f), Cone(default, new(0, .105f, 0), r, r * .46f)).Cut(gone, .0006f);
    }
    /// <summary>折れ口は、光らない暗い灰色の地金。</summary>
    static Stuff Broken() { var steel = Blued(.120f); return new() { Height = s => steel.Height(s) + s.Near("break", .0015f) * .0004f * s.Noise(.0016f), Paint = s => { var t = steel.Paint(s); float k = s.Near("break", .0014f); t.Color = Mix(t.Color, new Vector3(.27f, .27f, .285f) * (1 + .35f * s.Noise(.003f) + .3f * s.Fbm(.012f)) * (1 - .4f * s.Cav), k); t.Rough = Mix(t.Rough, .82f, k); t.Metal *= 1 - .8f * k; return t; } }; }
    /// <summary>青黒く焼いた鋼。根元は鉄の色、途中は焼きの青、先と欠けた所は研がれた地金。元の絵の青い光を、毛でなくここへ持たせる。</summary>
    static Stuff Blued(float len)
    {
        var steel = Metal(new(.29f, .43f, .95f), .07f, .34f, unit: .4f);
        static float Chip(Spot s) => Step(.30f, .46f, Sdf.Noise(s.P * new Vector3(230, 60, 230)) + .35f * s.Noise(.026f, 22)); static float Nick(Spot s) => Veins(s.P, .021f, 34, 3) * Step(-.1f, .35f, s.Noise(.02f, 8));
        return new()
        {
            Height = s => .3f * steel.Height(s) - .00022f * Chip(s) - .0002f * Nick(s) + .00012f * Streak(s.P, Vector3.UnitY, .0016f, .05f, 4),
            Paint = s =>
            {
                var t = steel.Paint(s); float y = s.P.Y / len, mid = s.Fbm(.022f, 3, 5), grind = Streak(s.P, Vector3.UnitY, .0016f, .05f, 4), chip = Chip(s), nick = Nick(s);
                t.Color = Mix(new Vector3(.085f, .105f, .165f) * (1 + .5f * mid), t.Color, Step(.04f, .34f, y + .16f * mid)); t.Color = Mix(t.Color, new(.60f, .70f, .92f), Step(.62f, 1, y + .06f * mid) * .75f);
                t.Color *= 1 + .26f * grind + .34f * mid; t.Color = Mix(t.Color, new(.40f, .45f, .56f), Max(chip * .55f, Max(nick * .60f, s.Edge * .5f))); t.Color = Mix(t.Color, t.Color * .40f, (1 - s.Ao) * .55f + s.Cav * .6f);
                t.Metal *= .55f; t.Rough = Math.Clamp(t.Rough + .10f + .26f * mid + .10f * grind + .14f * Step(.4f, .1f, y) - .08f * Step(.7f, 1, y), .26f, .75f); return t; // 金属らしさは少し下げる。満点だと、暗い場所で青が黒く沈む
            }
        };
    }
    static Stuff Wet(Vector3 color, Vector3 dark) => new() { Height = s => .0010f * s.Noise(.004f), Paint = s => new(Mix(color, dark, .25f + .5f * s.Fbm(.02f) + s.Cav * .7f + (1 - s.Ao) * .6f), .24f + .1f * s.Noise(.006f), 1, .6f) };
    /// <summary>耳：裏は体と同じ毛、内側だけ暗い皮。</summary>
    static Stuff EarSkin(Vector3 root, Vector3 open) => new()
    {
        Height = s => .0012f * Streak(s.P, new(0, 1, -.4f), .0030f, .04f),
        Paint = s =>
        {
            float a = Streak(s.P, new(0, 1, -.4f), .0030f, .04f), far = Vector3.Distance(s.P, root), inner = Step(.15f, .45f, Vector3.Dot(s.N, open)) * Step(.020f, .045f, far);
            var fur = Mix(new Vector3(.32f, .325f, .345f), new(.16f, .165f, .185f), Step(.05f, .13f, far) * .75f) * (1 + .30f * a); var bare = Mix(new Vector3(.19f, .16f, .155f), new(.10f, .09f, .09f), .5f + .5f * a);
            var c = Mix(fur, bare, inner * .9f); return new(Mix(c, c * .4f, (1 - s.Ao) * .5f + s.Cav * .4f), .78f, 1, .5f);
        }
    };

    /// <summary>短く荒い毛。背は青みの差し毛、腹と脚の内は明るい灰、鼻づらと足先は黒ずむ。古傷の所だけ毛が無く、くすんだ皮が出る。</summary>
    static Stuff Coat(Quadruped j, Vector3 o)
    {
        Vector3 Flow(Vector3 p) { var q = p - o; return Vector3.Normalize(Vector3.Lerp(j.Nap(p), Vector3.Normalize(new Vector3(q.X * 2.5f, .15f + q.Y - .75f * Step(.16f, .22f, q.Z) * Step(.0f, -.03f, q.Y), -1)), Step(-.10f, .04f, q.Z) * Step(-.24f, -.10f, q.Y))); }
        Vector3 On(Spot s) { var d = Flow(s.P) + .22f * new Vector3(s.Noise(.05f, 11), s.Noise(.05f, 12), s.Noise(.05f, 13)); d -= s.N * Vector3.Dot(d, s.N); return d.LengthSquared() > 1e-8f ? Vector3.Normalize(d) : Vector3.UnitY; }
        float Face(Vector3 p) => Step(-.02f, .03f, p.Z - o.Z) * Step(-.17f, -.10f, p.Y - o.Y);
        // 顔は画像が細かいので、毛も細くする。太さを場所で変えると模様がゆがむため、2 通りを混ぜる。顔の太さは決まった値にする。s.Px は部品ごとに違い、使うと顔とまぶたの継ぎ目が見える
        static float Hairs(Spot s, Vector3 d, float f) => Mix(f < 1 ? Streak(s.P, d, Max(.0020f, s.Px * 2), .050f) : 0, f > 0 ? Streak(s.P, d, .0016f, .030f) : 0, f);
        // 古傷：脇腹に爪あと 3 本、右肩に 1 本、鼻づらに 1 本。(始め、終わり、幅)
        var scars = new (Vector3 a, Vector3 b, float w)[] { (new(.14f, .70f, .015f), new(.13f, .59f, -.075f), .0035f), (new(.14f, .70f, .060f), new(.14f, .56f, -.040f), .0042f), (new(.14f, .68f, .105f), new(.14f, .56f, .015f), .0032f), (new(-.13f, .72f, .30f), new(-.13f, .57f, .22f), .006f), (o + new Vector3(.012f, .012f, .14f), o + new Vector3(.034f, -.022f, .17f), .003f) };
        float Scar(Vector3 p) { float k = 0; foreach (var (a, c, w) in scars) { if (a.X * p.X < 0 || Abs(p.X) < Abs(a.X) * .4f) continue; var ab = (c - a) with { X = 0 }; var ap = (p - a) with { X = 0 }; float t = Math.Clamp(Vector3.Dot(ap, ab) / ab.LengthSquared(), 0, 1), d = Vector3.Distance(ap, ab * t); k = Max(k, Step(w * 1.6f, w * .5f, d + .0035f * Sdf.Noise(p * 90) + .0025f * Sdf.Noise(p * 260) + w * 1.2f * Pow(Abs(t * 2 - 1), 3))); } return k; }
        float Snarl(Spot s) { var q = s.P - o; return Step(.10f, .125f, q.Z) * Step(.19f, .16f, q.Z) * Step(-.045f, -.01f, q.Y) * Pow(Max(0, Sin((q.Z - Abs(q.X) * .9f + .004f * s.Noise(.02f)) * 2 * PI / .021f)), 2); }
        return new()
        {
            Height = s => { var d = On(s); float sc = Scar(s.P), f = Face(s.P); return (1 - sc) * (Mix(.0017f, .0010f, f) * Hairs(s, d, f) + .0012f * (1 - .7f * f) * Streak(s.P, d, .012f, .060f, 7)) - .0030f * sc + .0011f * Snarl(s); },
            Paint = s =>
            {
                var d = On(s); var p = s.P; var q = p - o; float onHead = Face(p), a = Hairs(s, d, onHead), c2 = (1 - .7f * onHead) * Streak(p, d, .012f, .060f, 7), big = s.Fbm(.20f, 3, 1), mid = s.Fbm(.05f, 3, 4), leg = Step(.50f, .36f, p.Y);
                float back = Step(.05f, .75f, s.N.Y + .35f * mid) * Step(.52f, .68f, p.Y), under = Step(-.05f, -.65f, s.N.Y + .3f * mid) * (1 - onHead) * Step(.35f, .5f, p.Y);
                var c = Mix(new Vector3(.350f, .348f, .350f), new(.185f, .205f, .260f), back * .85f); c = Mix(c, new(.42f, .41f, .385f), under * .60f + Step(.08f, .0f, Abs(p.X)) * leg * .3f); c = Mix(c, new(.30f, .295f, .295f), leg * .55f);
                c = Mix(c, new(.44f, .43f, .42f), onHead * Step(.045f, .0f, q.Y) * Step(.12f, .02f, q.Z) * .6f); c = Mix(c, new(.17f, .165f, .17f), onHead * Step(.13f, .23f, q.Z) * .75f); // ほおは明るく、鼻づらの先は黒ずむ
                c = Mix(c, new(.15f, .15f, .165f), Step(.012f, .045f, s.Fbm(.09f, 3, 9) * .2f) * .38f * Step(.35f, .5f, p.Y) * (1 - onHead)); // まだらの黒毛
                c = Mix(c, new(.17f, .165f, .175f), onHead * Step(.055f, .020f, Vector2.Distance(new(q.Z, q.Y), new(.095f, .022f))) * .65f); // 目のまわりのくま
                c *= 1.12f * (1 + .34f * a + .08f * c2 + .30f * big);
                c = Mix(c, c * .30f, s.Cav * .65f + (1 - s.Ao) * .60f); c = Mix(c, c * 1.35f + new Vector3(.02f), Step(.2f, .7f, a) * .35f + s.Edge * .2f); // くぼみは暗く、毛先と縁は明るく
                c = Mix(c, new(.235f, .195f, .150f), Step(.26f, .02f, p.Y + .06f * mid) * .60f + Step(.1f, .45f, big) * .18f); // 足先の泥と、体のよごれ
                float shin = Step(-.05f, .75f, s.N.Z + .28f * a + .35f * mid) * Step(.56f, .38f, p.Y + .10f * mid) * Step(.045f, .17f, p.Y) * Step(0, .1f, p.Z); c = Mix(c, new Vector3(.215f, .275f, .425f) * (1 + .45f * a) * (1 - .5f * s.Cav), shin * .50f); // 前足の前側の青い差し毛。元の絵の青い縁に当たる。泥の上に重ね、足首まで続ける
                float sc = Scar(p); c = Mix(c, Mix(new Vector3(.29f, .215f, .195f), new(.13f, .085f, .08f), .5f + 1.4f * s.Noise(.007f)), sc * .8f);
                float mouth = s.Near("mouth", .004f), eye = s.Near("socket", .0024f); c = Mix(c, Mix(new Vector3(.36f, .13f, .13f), new(.12f, .035f, .04f), .4f + (1 - s.Ao) + s.Noise(.01f)), mouth); c = Mix(c, new(.055f, .045f, .045f), Max(Step(.25f, .7f, s.Near("mouth", .018f)) * (1 - mouth) * .90f, eye * .80f)); // くちびると、まぶたの縁の細い線は黒い
                return new(c, Math.Clamp(.74f - .10f * a - .32f * mouth - .15f * sc, .25f, .9f), 1, .30f + .3f * mouth);
            }
        };
    }
}
