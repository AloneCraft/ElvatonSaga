using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デスナイト（068）。黒い鎧の残骸をまとい、立てた剣と赤いだ円の盾を持つ、骸骨の騎士。</summary>
public static class DeathKnight
{
    public static Creature Make(int size)
    {
        var j = Bones.Body(1.90f); j.Attack = Strike.Slash; j.Cycle = .72f; j.IdleSec = 3; j.Stagger = .20f; j.Wide = .07f; j.AttackSec = 1.05f; j.DeathSec = 1.6f;
        // 元の絵：剣は体から離して真上へ立てる。盾は体の左の外、肩から腰の下まで
        j.HandR = new(.52f, -.58f, .36f); j.ElbowR = new(.25f, -1, -.35f); j.HandL = new(.60f, -.58f, .30f); j.ElbowL = new(.15f, -1, -.9f); j.AimR = new(.04f, 1, .06f); j.EdgeR = new(.35f, 0, 1); j.AimL = new(-.03f, 1, -.04f); j.EdgeL = new(.30f, 0, 1);
        var bn = Bones.Of(j, 1.24f); var (ar, kr, _) = bn.Axes(-1); var (al, _, bl) = bn.Axes(1); j.GripR = (ar, kr); j.GripL = (al, bl);
        bn.Broken[-5] = .62f; bn.Broken[4] = .80f; var rig = Bones.Build(j); var b = new Builder("DeathKnight", rig, 19500) { AoSize = .12f, AoPower = 1.0f };
        rig.Add("rag1", "pelvis", new(0, 1.00f, .125f), .04f, new(0, .80f, .150f)); rig.Add("rag2", "rag1", new(0, .80f, .150f), .04f, new(0, .60f, .160f)); j.Chains.Add(new Chain("rag*") { Soft = .5f, Wag = 4, Drape = .75f, Axis = Vector3.UnitX }); j.Loose.Drop[0] = new("head", .52f, new(-.35f, .25f, .22f)); j.Loose.Drop[2] = new("held_l", .32f, new(2.5f, .6f, .5f), -1.4f); /* 倒れた脚の下へ盾が入らないよう、遠くへ離す。頭は体のそばに残す */ j.Extra = Bones.Rattle(rig); Armor.HipPlates(j, new(.130f, 1.005f, .020f));

        var bone = Bones.Old(new(.85f, .79f, .665f)).Dirty(new(.20f, .150f, .105f), .36f, .20f); var iron = Armor.Iron(); bn.Add(b, bone);
        Head(b, bn, bone, iron); Body(b, bn, iron); Limbs(b, j, iron);
        b.Sword("sword", bn.Grip(-1), ar, kr, .86f, .056f, "held_r", Steel(new(.84f, .84f, .82f), .09f, .34f).Also(paint: (_, t) => { t.Metal *= .45f; return t; }) /* 元の絵の剣は白い。金属のままだと、暗い背景を映して黒く沈む */, iron, Leather(new(.17f, .12f, .09f)), .115f);
        Buckler(b, j, bn.Grip(1), al, bl, iron); b.Folds("rag"); return b.Make(size, (r, m) => j.Clips("DeathKnight", r, m));
    }

    /// <summary>割れた兜と、低い 2 つの角。残る鉄は、額の帯・後ろ・左の耳の上・角を渡す帯だけ。元の絵は頭がほぼ白なので、てっぺんと左の前は骨を見せる。</summary>
    static void Head(Builder b, Bones k, Stuff bone, Stuff iron)
    {
        float s = k.Head; var bowl = Egg(k.At(0, .050f, -.010f), new Vector3(.0865f, .088f, .106f) * s); var worn = Armor.Iron(new(.27f, .27f, .29f), .20f).Worn(new(.62f, .61f, .59f), .8f);
        // 前の下のふちは、眉の弓に沿う。その線に、折り返した丸いふちを付ける
        float Brow(float x) => .0375f - 3.2f * x * x; Vector3 Lip(float x) => Armor.On(bowl.Grow(.0015f), k.At(x, Brow(x), .11f * Sqrt(Max(0, 1 - x * x / .0076f)))).at; var xs = new[] { -.036f, -.018f, 0, .018f, .036f, .052f, .064f };
        var face = Custom(p => { var q = (p - k.SkullAt) / s; return Sdf.SMax(Sdf.SMax(q.Y - Brow(q.X), .012f - q.Z, .020f), Abs(q.X) - .100f, .02f) * s * .8f; }, k.At(-.10f, -.12f, -.02f), k.At(.10f, .05f, .13f));
        var helm = bowl.Shell(.007f).Add(bowl.Grow(.0045f).Shell(.011f).Trim(k.At(0, .036f, 0), new(0, 1, -.10f)).Trim(k.At(0, .058f, 0), new(0, -1, .10f)), .003f).Cut(face).Add(Join(.002f, Enumerable.Range(0, xs.Length - 1).Select(i => Limb(Lip(xs[i]), Lip(xs[i + 1]), .0046f, .0046f)).ToArray()), .003f)
            .Trim(k.At(0, -.014f, -.02f), new(0, 1, -.22f)).Torn(k.At(0, .074f, 0), new(-.10f, 1, .22f), .020f, .045f, 5).Torn(k.At(-.014f, .062f, .03f), new(-1, .30f, .42f), .036f, .050f, 3)
            .Cut(Join(.002f, Limb(k.At(.056f, .092f, .080f), k.At(.049f, .062f, .085f), .012f, .0055f), Limb(k.At(.049f, .062f, .085f), k.At(.058f, .047f, .080f), .0055f, .0035f), Limb(k.At(.058f, .047f, .080f), k.At(.053f, .034f, .085f), .0035f, .0008f)).Stretch(new(1, 1, 1.6f), k.At(.053f, .06f, .083f))); b.Add("helm", helm, worn, "head", .0030f, 1.1f);
        // 角の根元を渡す帯。右は角の先で折れている
        var top = Egg(k.At(0, .052f, -.022f), new Vector3(.073f, .072f, .084f) * s).Grow(.007f); var bar = new List<(Vector3, Vector3, float)>(); foreach (float x in new[] { -.056f, -.040f, -.020f, 0, .020f, .040f, .058f, .072f }) { var (p, n) = Armor.On(top, k.At(x, .14f - Max(0, x - .03f) * 1.6f, .010f)); if (x > .06f) (p, n) = Armor.On(bowl.Grow(.003f), k.At(.084f, .060f, .010f)); bar.Add((p, Vector3.UnitZ * .0145f * (x < -.05f ? .5f : 1), .0054f)); }
        b.Add("helmbar", Bones.Strip(3, bar.ToArray()), worn, "head", 0, .8f);
        b.Rivets("helmstud", .0055f, worn, "head", new[] { 20f, 62, 95, 125, 160, 195 }.Select(a => Armor.On(bowl.Grow(.0045f), k.At(.09f * Sin(a * PI / 180), .048f, -.01f + .11f * Cos(a * PI / 180)))));
        foreach (int x in new[] { -1, 1 }) { b.Add("horn", Horn(k.At(.040f * x, .102f, .012f), k.At(.066f * x, .134f, .020f), k.At((x > 0 ? .066f : .070f) * x, x > 0 ? .176f : .164f, .002f), .0235f * s, .8f), bone, "head", 0, 1.2f); b.Add("hornring", Cone(k.At(.037f * x, .096f, .0115f), k.At(.0475f * x, .114f, .0140f), .0285f * s, .0245f * s, .002f), worn, "head", 0, .6f); }
    }

    /// <summary>胴：首と腰の鎖かたびらの切れ端、左胸と背中に残る胸当て、帯と草ずり、ちぎれた前布。</summary>
    static void Body(Builder b, Bones k, Stuff iron)
    {
        Stuff Mesh(float r, float slant) => Armor.Mail(new(.42f, .42f, .45f), p => new(Atan2(p.X, p.Z + .02f) * r, p.Y * slant), .0185f); /* slant は、面が斜めな分だけ輪が縦に伸びるのを直す倍率 */ Vector3 V(float x, float y, float z) => new(x, y, z);
        var trunk = Join(.05f, Egg(V(0, 1.41f, -.025f), V(.180f, .185f, .150f)), Egg(V(0, 1.30f, -.02f), V(.150f, .15f, .130f)));
        var plate = trunk.Shell(.008f).Cut(Box(V(0, 1.66f, .02f), V(.5f, .13f, .5f))).Cut(Egg(V(.21f, 1.50f, -.02f), V(.075f, .090f, .085f)).Both()).Torn(V(.050f, 1.38f, .09f), V(-1, -.22f, .42f), .045f, .075f, 2).Torn(V(0, 1.245f, 0), V(.1f, -1, 0), .035f, .06f, 6); b.Add("plate", plate, iron, "chest", .0038f);
        // 革帯：左の胸当ての下から、あばらに沿って右の脇を回り、背中の板の下へ入る
        Vector3 Hull(float deg, float y) { float a = deg * PI / 180, sum = 0, w = 0; for (int i = 0; i < k.Pairs; i++) for (float t = .04f; t < .99f; t += .03f) { var p = k.Rib(i, t); float e = Atan2(p.X, p.Z + .03f) - Abs(a), g = Exp(-e * e / .05f - (p.Y - y) * (p.Y - y) / .0016f); sum += g * new Vector2(p.X, p.Z + .03f).Length(); w += g; } float r = sum / w + .0135f; return V(Sin(a) * r, y, Cos(a) * r - .03f); }
        var way = new[] { (42f, 1.525f), (18, 1.495f), (-6, 1.455f), (-30, 1.412f), (-55, 1.372f), (-80, 1.340f), (-105, 1.320f), (-130, 1.312f), (-152, 1.315f), (-168, 1.325f) }.Select(q => Hull(q.Item1, q.Item2)).ToArray(); way[^1] += V(0, 0, -.030f); way[^2] += V(0, 0, -.012f); Vector3 Dir(int i) => Vector3.Normalize(way[Math.Min(i + 1, way.Length - 1)] - way[Math.Max(i - 1, 0)]); Vector3 Out(int i) => Vector3.Normalize((way[i] - V(0, 0, -.03f)) with { Y = 0 });
        var strap = Bones.Strip(4, way.Select((p, i) => (p, Vector3.Normalize(Vector3.Cross(Dir(i), Out(i))) * .0155f, .0031f)).ToArray()).Grow(.0001f); b.Add("strap", strap, Leather(new(.19f, .125f, .085f)), "chest", 0, 1.2f);
        b.Add("buckle", Join(.002f, Box(default, V(.0235f, .0185f, .0032f), .002f).Cut(Box(default, V(.0165f, .0120f, .01f), .002f)), Limb(V(0, -.015f, .003f), V(0, .017f, .004f), .0024f, .0020f)).Place(way[3] + Out(3) * .005f, Dir(3), Out(3)), iron, "chest", 0, .8f);
        // 首まわりの鎖：肩の骨の筋の上へかぶさる広さ。後ろと左へ長く残り、前の右はちぎれている
        // たるみ：肩から肩へ弓なりに下がるひだと、裾へ向けて開く縦のひだ
        float Sag(Vector3 p) { float a = Atan2(p.X, p.Z + .035f), low = Step(1.60f, 1.50f, p.Y), arc = p.Y + .085f * (1 - Cos(2 * a)) * .5f; return low * (.0065f * Sin(arc * 128) * (.35f + .65f * Abs(Cos(a))) + .0075f * Sin(a * 9 + 14 * (p.Y - 1.5f) + .8f) * Step(1.57f, 1.47f, p.Y)); }
        var neck = Cone(V(0, 1.44f, -.03f), V(0, 1.625f, -.045f), .238f, .068f, .01f).Bump(.015f, Sag).Shell(.0075f).Trim(V(0, 1.47f, 0), Vector3.UnitY).Trim(V(0, 1.612f, 0), -Vector3.UnitY).Torn(V(0, 1.515f, .06f), V(-.35f, -.75f, .75f), .03f, .045f, 1).Torn(V(0, 1.49f, 0), V(0, -1, 0), .025f, .04f, 4); b.Add("aventail", neck, Mesh(.165f, 1.36f), "chest", .0030f, 1.35f);
        // 腰：帯、後ろ寄りの鎖の裾、左右の草ずり
        var hips = Cone(V(0, .80f, -.01f), V(0, 1.06f, -.012f), .190f, .128f, .01f).Stretch(new(1.05f, 1, .92f)); b.Add("skirt", hips.Shell(.009f).Trim(V(0, .82f, 0), Vector3.UnitY).Trim(V(0, 1.035f, 0), -Vector3.UnitY).Torn(V(0, .885f, 0), V(.10f, -1, .35f), .055f, .06f, 6).Cut(Box(V(0, .86f, .16f), V(.052f, .15f, .10f))), Mesh(.160f, 1.03f), "pelvis", .0040f, 1.15f);
        b.Add("belt", hips.Grow(.007f).Shell(.012f).Trim(V(0, 1.000f, 0), V(0, 1, .06f)).Trim(V(0, 1.040f, 0), V(0, -1, -.06f)).Add(Box(V(0, 1.022f, .139f), V(.030f, .028f, .013f), .004f), .004f), Leather(new(.17f, .115f, .08f)).Over(iron, s => Step(.034f, .031f, Abs(s.P.X)) * Step(.10f, .11f, s.P.Z)), "pelvis", .0042f);
        // 草ずり：ももの付け根の出っぱりが裏を通るので、帯から離して広げる。前の 2 枚は、ももに合わせて開く
        foreach (var (a, len, w) in new[] { (58f, .185f, .135f), (104f, .215f, .125f), (-52f, .150f, .130f), (-100f, .195f, .120f) })
        {
            float r = a * PI / 180; var o = V(Sin(r), 0, Cos(r)); var l = Armor.Lame(w, len); string side = a > 0 ? "l" : "r"; if (a == -52) l = l.Torn(V(.02f, -.10f, 0), V(.5f, -1, 0), .03f, .05f, 8);
            var part = b.Add("tasset", l.Turn(Vector3.UnitX, -21).Turn(Vector3.UnitY, a).Move(o * V(.162f, 0, .143f) + V(0, 1.012f, -.01f)), iron, "tass_" + side); if (Abs(a) > 90) part.Weight = Armor.HalfHip(b.Rig, side);
        }
        // 前布：帯から垂れ、下はふぞろいに裂け、虫食いの穴がある。裾ほど深いひだで、左右の角が前後へめくれる
        var edge = new Vector2[] { new(-.066f, .02f), new(.066f, .02f), new(.073f, -.10f), new(.068f, -.17f), new(.076f, -.25f), new(.067f, -.315f), new(.062f, -.268f), new(.057f, -.300f), new(.050f, -.352f), new(.044f, -.318f), new(.0405f, -.255f), new(.037f, -.315f), new(.030f, -.350f), new(.025f, -.405f), new(.018f, -.382f), new(.0145f, -.330f), new(.011f, -.392f), new(.003f, -.432f), new(-.006f, -.405f), new(-.013f, -.335f), new(-.0175f, -.195f), new(-.0205f, -.330f), new(-.029f, -.372f), new(-.038f, -.350f), new(-.0425f, -.288f), new(-.046f, -.338f), new(-.055f, -.318f), new(-.062f, -.285f), new(-.071f, -.19f), new(-.0625f, -.145f), new(-.069f, -.08f) };
        float Fold(Vector2 q) { float low = Step(.01f, -.30f, q.Y), u = q.X + .010f * Sin(q.Y * 11); return (.0025f + .0125f * low) * Sin(u * 112 + .9f) + (.001f + .0040f * low) * Sin(u * 205 + 7 * q.Y + 2) + .006f * Sin(q.Y * 17 + q.X * 12) * low + .034f * low * low * Sin(q.X * 30 + .5f); }
        var cloth = Sheet(edge, q => .0042f - .0014f * Step(-.05f, -.35f, q.Y), Fold);
        foreach (var (x, y, w, l) in new[] { (.044f, -.165f, .0075f, .016f), (-.043f, -.225f, .0060f, .021f), (.008f, -.262f, .0085f, .015f), (-.010f, -.120f, .0035f, .012f), (.030f, -.095f, .0025f, .009f) }) cloth = cloth.Cut(Custom(p => (new Vector2((p.X - x) / w, (p.Y - y) / l).Length() + .45f * Sdf.Noise(p * 210) - 1) * w * .7f, V(x - w * 2, y - l * 2, -.08f), V(x + w * 2, y + l * 2, .08f)));
        Shape Hang(Shape c) => c.Turn(Vector3.UnitX, -5).Move(0, 1.000f, .139f); float Weave(Spot q) { const float w = .0046f; float u = q.P.X / w, v = q.P.Y / w; bool over = (((int)Floor(u) + (int)Floor(v)) & 1) == 0; float a = Abs(Sin(PI * u)), c = Abs(Sin(PI * v)); return (over ? a * (.6f + .4f * c) : c * (.6f + .4f * a)) * Step(1.8f, 3.2f, w / q.Px); }
        var dye = new Stuff
        {
            Height = q => .0009f * Weave(q) + .0014f * q.Noise(.020f, 3) + .0018f * Streak(q.P, Vector3.UnitY, .009f, .10f, 5),
            Paint = q =>
            {
                float low = Step(.86f, .60f, q.P.Y + .10f * q.Fbm(.07f, 4, 31)), blot = Step(.08f, .32f, q.Fbm(.05f, 4, 32)), worn = Step(.05f, .40f, q.Fbm(.09f, 4, 33)); var c = Mix(new Vector3(.245f, .098f, .092f), new(.105f, .052f, .054f), .45f + .7f * q.Fbm(.12f, 3, 30)); c = Mix(c, new(.265f, .185f, .165f), worn * .40f + q.Edge * .30f);
                c = Mix(c, new(.175f, .135f, .100f), low * .62f); c *= 1 + .38f * Sin((q.P.X + .010f * Sin((q.P.Y - 1) * 11)) * 112 + .9f) * Step(1.0f, .82f, q.P.Y); /* ひだの山は日に焼け、谷は暗い */ c = Mix(c, new(.045f, .026f, .025f), blot * .55f + q.Cav * .45f + (1 - q.Ao) * .55f); return new(c * (.80f + .32f * Weave(q)), .92f, 1, .30f);
            }
        };
        b.Add("rag", Hang(cloth), dye, "rag1 rag2", 0, 1.7f);
        // ほつれた糸：裾と穴の縁から垂れる
        var threads = new[] { (.066f, -.305f, .030f, 1), (.050f, -.345f, .022f, -1), (.025f, -.398f, .034f, 1), (.0035f, -.425f, .026f, -1), (-.029f, -.366f, .036f, 1), (-.055f, -.312f, .024f, -1), (.0085f, -.246f, .020f, 1), (-.043f, -.206f, .018f, -1) }.Select(t => { Vector3 T(float k) => V(t.Item1 + t.Item4 * .0045f * Sin(k * 4.4f), t.Item2 - t.Item3 * k, Fold(new(t.Item1, t.Item2)) + .004f * k * k); return Shape.Tube(2, (T(0), .0013f), (T(.5f), .0011f), (T(1), .0007f)); }).ToArray(); b.Add("thread", Hang(Join(0, threads)), Flat(new(.17f, .10f, .09f), .95f), "rag1 rag2", 0, .5f).Shade = false;
    }

    /// <summary>肩当て・籠手・すね当て。左はほぼ残り、右は割れている。</summary>
    static void Limbs(Builder b, Biped j, Stuff iron)
    {
        Vector3 M(Vector3 v) => v with { X = -v.X }; var s = j.Shoulder; Shape Lap(float r, float drop, float cut) => Armor.Cup(s + new Vector3(.012f + drop * .35f, .004f - drop, 0), new Vector3(.088f, .078f, .094f) * r, s + new Vector3(.02f + drop * .4f, cut - drop, 0), new(-.45f, 1, 0));
        b.Add("pauldron", Lap(1.06f, 0, -.002f).Add(Bones.Strip(3, (s + new Vector3(-.050f, .062f, -.045f), new(.004f, .018f, 0), .005f), (s + new Vector3(-.036f, .078f, .010f), new(.003f, .020f, 0), .005f), (s + new Vector3(-.046f, .062f, .060f), new(.004f, .018f, 0), .005f)), .004f), iron, "clav_l", .0036f);
        b.Add("lame", Lap(1.02f, .042f, -.012f), iron, "arm_l", .0036f); b.Add("pauldronr", Lap(1.04f, 0, .000f).Torn(s + new Vector3(.02f, .02f, .035f), new(.35f, -.35f, 1), .035f, .05f, 9).Flip(), iron, "clav_r", .0028f);
        Vector3 E = j.Elbow, W = j.Wrist, K = j.Knee, A = j.Ankle; var outer = Vector3.Normalize(new(1, .25f, -.15f)); var arm = Armor.Cuff(Vector3.Lerp(E, W, .26f), Vector3.Lerp(E, W, .90f), .043f, .034f, -outer, 95); /* 左は外側に盾の板が来るので、開いた側をそちらへ向ける */ b.Add("vambrace", Armor.Cuff(Vector3.Lerp(E, W, .26f), Vector3.Lerp(E, W, .90f), .040f, .033f, outer, 150), iron, "fore_l", .0032f); b.Add("vambracer", arm.Torn(Vector3.Lerp(E, W, .36f), Vector3.Normalize(E - W) + new Vector3(0, 0, .5f), .03f, .045f, 11).Flip(), iron, "fore_r", .0032f);
        /* 左のすね当ても、前の下半分は欠けて骨が見える */ var shin = Armor.Cuff(Vector3.Lerp(K, A, .065f) + new Vector3(0, 0, -.006f), Vector3.Lerp(K, A, .86f) + new Vector3(0, 0, -.004f), .052f, .034f, -Vector3.UnitZ, 150); b.Add("greave", shin.Torn(Vector3.Lerp(K, A, .56f) + new Vector3(0, 0, .035f), new(-.35f, -1, .62f), .028f, .05f, 5), iron, "shin_l", .0026f); b.Add("greaver", shin.Torn(Vector3.Lerp(K, A, .52f), new(.35f, 1, 0), .05f, .05f, 7).Flip(), iron, "shin_r", .0033f);
        // ひざ当て：前だけを覆う浅い皿に、縦の稜を 1 本。上下の細い板が、ももとすねへ重なる
        Vector3 Q(float x, float y, float z) => K + new Vector3(x, y, z); var dish = Egg(Q(0, .008f, .002f), new(.058f, .068f, .061f)); var keel = new[] { .058f, .034f, .008f, -.018f, -.044f }.Select(y => { var (p, n) = Armor.On(dish, Q(0, y, .06f)); return (p + n * .0015f, new Vector3(.0055f, 0, 0), .0075f * (1 - 10 * Abs(y - .008f))); }).ToArray();
        var fan = Plate(Smooth(new(-.012f, .030f), new(.014f, .027f), new(.036f, .036f), new(.033f, .006f), new(.036f, -.026f), new(.014f, -.018f), new(-.012f, -.020f)), .0065f, .002f, q => -4 * q.X * q.X).Turn(Vector3.UnitY, 74).Move(Q(.0515f, .006f, .026f));
        b.Add("poleyn", Join(.005f, Armor.Cup(Q(0, .008f, .002f), new(.058f, .068f, .061f), Q(0, .008f, .021f), Vector3.UnitZ, .007f, .006f), fan, Bones.Strip(3, keel).Grow(.0001f), Armor.Cuff(Q(0, -.030f, -.006f), Q(0, -.066f, -.007f), .0520f, .0585f, -Vector3.UnitZ, 205, .0065f, .006f)), iron, "shin_l", .0031f, 1.1f);
        b.Add("lameup", Armor.Cuff(Q(-.001f, .086f, -.006f), Q(0, .040f, -.003f), .0390f, .0450f, -Vector3.UnitZ, 215, .0065f, .006f), iron, "thigh_l", .0031f, .8f);
    }

    /// <summary>赤いだ円の盾。太い血の赤の縁取りと、真ん中の黒い鉄の紋。</summary>
    static void Buckler(Builder b, Biped j, Vector3 at, Vector3 up, Vector3 face, Stuff iron)
    {
        // 赤い塗りは、傷の所で木と黒い下地がのぞく。式は、盾の中の位置（横・縦）で書く
        var x = Vector3.Cross(up, face); var c = new Vector2(.03f, -.05f); float Rim(Spot s) { var q = Uv(s.P); return new Vector2(q.X / .275f, q.Y / .475f).Length() * .5f; } Vector2 Uv(Vector3 p) => new Vector2(Vector3.Dot(p - at, x), Vector3.Dot(p - at, up)) - c;
        // 傷：途切れない 1 本の溝で、幅だけが場所で変わる。戻り値は、溝の深さと、片側に出る明るい木の縁
        (float cut, float lip) Scar(Spot s) { var q = Uv(s.P); float cut = 0, lip = 0; foreach (var (a, d, l, w) in new[] { (new Vector2(-.14f, .20f), 62f, .13f, .0062f), (new Vector2(-.05f, -.30f), 24f, .12f, .0055f), (new Vector2(.17f, -.13f), 74f, .09f, .0045f), (new Vector2(-.19f, -.07f), 52f, .07f, .0045f), (new Vector2(.08f, .35f), 14f, .08f, .0055f) }) { var u = new Vector2(Cos(d * PI / 180), Sin(d * PI / 180)); var o = q - a; float t = Vector2.Dot(o, u); if (Abs(t) >= l) continue; float side = o.X * u.Y - o.Y * u.X + .004f * Sin(t * 21 + d), thin = w * Sqrt(Max(0, 1 - t * t / (l * l))) * (1 + .45f * Sin(t * 47 + d) * Cos(t * 19)), wide = Max(thin, s.Px * 1.8f), k = thin / wide; /* 画像の点より細い所は、太くして薄くする。そのまま描くと、縫い目の点線に見える */ cut = Max(cut, k * Step(wide, wide * .25f, Abs(side))); lip = Max(lip, k * Step(wide * 1.9f, wide * 1.1f, side) * Step(wide * .3f, wide * .8f, side)); } return (cut, lip); }
        // 剥げ：木目に沿って長い、ふぞろいな形。ふちの近くに集まる
        float Bare(Spot s) { var q = Uv(s.P); float grain = Sdf.Noise(new(q.X / .017f, q.Y / .085f, 3)) + .55f * Sdf.Noise(new(q.X / .0065f, q.Y / .045f, 8)) + .20f * Sdf.Noise(new(q.X / .004f, q.Y / .012f, 5)); return Step(.60f, .72f, grain + .50f * Step(.33f, .48f, Rim(s)) + .30f * s.Fbm(.12f, 3, 9)); }
        Vector3 red = new(.42f, .062f, .042f), dark = new(.145f, .026f, .023f); var wood = Wood(new(.36f, .24f, .14f), new(.16f, .10f, .06f), up).Also(paint: (s, t) => { if (Vector3.Dot(s.N, face) < 0) return t; var (cut, lip) = Scar(s); t.Color = Mix(t.Color, new(.070f, .040f, .026f), cut * .85f); t.Color = Mix(t.Color, new(.52f, .37f, .23f), lip * (1 - cut) * .8f); return t; });
        var paint = new Stuff { Height = s => .0005f * s.Noise(.035f, 2) + .0008f * Streak(s.P, up, .006f, .12f) - .0045f * Scar(s).cut - .0012f * Bare(s), Paint = s => { float big = s.Fbm(.16f, 4, 1), mid = s.Fbm(.03f, 3, 2), g = Streak(s.P, up, .006f, .12f); var k = Mix(red, dark, .30f + 1.0f * big + .5f * mid + .20f * g); k = Mix(k, dark * .45f, s.Cav * .6f + (1 - s.Ao) * .75f); k = Mix(k, new(.60f, .16f, .10f), s.Edge * .3f + Step(.15f, .5f, mid) * .25f); k = Mix(k, dark * .7f, Step(.36f, .47f, Rim(s)) * .65f); return new(k, .60f + .25f * mid, 1, .15f); } };
        // 真ん中は、焦げて黒い板。元の絵の「赤い太い輪の中の、濃い灰色の芯」に当たる
        var char0 = new Stuff { Height = s => .0010f * Streak(s.P, up, .010f, .10f, 4) - .0016f - .0018f * Cracks(s, .030f, .0016f, 3, .5f), Paint = s => { float g = Streak(s.P, up, .008f, .12f, 4), mid = s.Fbm(.04f, 4, 6); var k = Mix(new Vector3(.050f, .046f, .046f), new Vector3(.135f, .125f, .120f), .45f + .5f * g + .6f * mid); k = Mix(k, new Vector3(.020f, .017f, .016f), Cracks(s, .030f, .0016f, 3, .5f) + s.Cav * .5f + (1 - s.Ao) * .6f); return new(k, .80f + .1f * mid, 1, .1f); } }; float Core(Spot s) { var q = Uv(s.P); float ang = Atan2(q.Y, q.X); return new Vector2(q.X / .150f, q.Y / .305f).Length() + .10f * s.Noise(.045f, 11) + .07f * s.Fbm(.014f, 3, 12) + .035f * Sin(ang * 9); }
        var front = paint.Over(wood, s => { var (cut, lip) = Scar(s); return Max(Max(cut, lip), Bare(s) * .92f); }).Over(char0, s => Step(1.05f, .97f, Core(s))).Over(wood, s => Step(0, -.2f, Vector3.Dot(s.N, face)));
        var on = b.Shield("shield", Armor.Oval(.55f, .95f), at, up, face, c, "held_l", front, iron, Leather(new(.18f, .12f, .08f)), .055f, .042f, .020f, 20, (Vector3.Lerp(j.Elbow, j.Wrist, .50f), j.Wrist - j.Elbow, "fore_l"));
        // 紋：上下へ伸びる炎のような黒い板と、真ん中の丸い山
        var (o0, f0) = on(0, 0, 0); float Bend(Vector2 q) => -.055f * (q.X * q.X / (.275f * .275f) + q.Y * q.Y / (.475f * .475f)); Vector2 P(float a, float d) => new(a * 1.38f, d); /* 幅 0.29m。細いと、遠目に輪の芯が消える */
        var mark = Plate(Smooth(P(.004f, .305f), P(.030f, .200f), P(.078f, .120f), P(.052f, .050f), P(.105f, -.010f), P(.056f, -.070f), P(.066f, -.150f), P(.022f, -.200f), P(-.006f, -.300f), P(-.026f, -.190f), P(-.068f, -.130f), P(-.052f, -.060f), P(-.100f, .010f), P(-.050f, .060f), P(-.060f, .150f), P(-.018f, .205f)), .012f, .003f, Bend, .02f).Add(Egg(new(0, 0, .004f), new(.056f, .066f, .030f)), .008f).Add(Bones.Strip(new Vector2[] { P(0, .27f), P(0, .16f), P(0, .05f), P(0, -.05f), P(0, -.16f), P(0, -.27f) }.Select(q => (new Vector3(q, Bend(q) + .006f), new Vector3(.007f, 0, 0), .006f)).ToArray()), .004f);
        b.Add("mark", mark.Place(o0 + f0 * .004f, up, face), Armor.Iron(new(.33f, .33f, .345f), .18f).Worn(new(.60f, .59f, .57f), .7f), "held_l", .0036f, 1.1f);
    }
}
