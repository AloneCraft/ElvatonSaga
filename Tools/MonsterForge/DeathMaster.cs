using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デスマスター（037）。藍の衣をまとい、白い大鎌を体の前で斜めに構える死神。足は無く、裾が後ろへ流れて浮いている。</summary>
public static class DeathMaster
{
    static readonly Vector3 Main = new(.170f, .098f, .530f), Shade = new(.040f, .022f, .165f), Teal = new(.24f, .50f, .65f), Glow = new(.30f, .74f, .98f);
    static Vector3 M(Vector3 v) => v with { X = -v.X };

    public static Creature Make(int size)
    {
        // 元の絵：頭は体の前寄りで、背が右下へなだらかに広がる。鎌の柄は左上から右下への一直線
        Vector3 chest = new(0, 1.30f, .02f), head = new(0, 1.70f, .21f), along = Vector3.Normalize(new(-.50f, .46f, .73f)), left = new(.22f, .90f, .45f), right = left + along * .42f, joint = left + along * .78f, butt = left - along * 1.18f; // left・right は柄を握る所。横から見て、柄の尻は裾の近くまで伸びる
        var drop = Vector3.Normalize(-Vector3.UnitY + along * .10f); drop = Vector3.Normalize(drop - along * Vector3.Dot(drop, along)); // 刃は柄の先から真下へ垂れる
        Vector3 shR = new(-.21f, 1.42f, .05f), shL = M(shR), elR = new(-.41f, 1.16f, .34f), elL = new(.47f, 1.18f, .23f); // 左ひじは外へ張り、柄が袖口の外を通るようにする
        var hr = new Grip(right, along, elR); var hl = new Grip(left, along, elL);

        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .95f, -.02f), .25f); rig.Add("chest", "body", chest, .22f); rig.Add("neck", "chest", new(0, 1.53f, .10f), .10f); rig.Add("head", "neck", new(0, 1.63f, .17f), .15f, head + new Vector3(0, .3f, 0)); rig.Add("jaw", "head", head + new Vector3(0, -.035f, .0f), .03f, head + new Vector3(0, -.14f, .10f)); rig.Add("scythe", "root", right, 0, joint);
        foreach (var (s, sh, el, h) in new[] { ("_r", shR, elR, hr), ("_l", shL, elL, hl) }) { rig.Add("arm" + s, "chest", sh, .08f); rig.Add("fore" + s, "arm" + s, el, .07f); rig.Add("hand" + s, "fore" + s, h.Wrist, .04f, h.At); var c = Vector3.Lerp(el, h.Wrist, .72f); rig.Add("cuff" + s, "fore" + s, c, .05f, c + new Vector3(0, -.30f, 0)); }

        // 衣：胴は肩から裾へ広がり、裾ほど後ろへ流れる。前の裾は高く、後ろは床まで長く引く
        var robe = Robe.Body(new Ring[] { new(1.47f, .05f, .16f, .12f, .14f), new(1.32f, .02f, .24f, .18f, .24f), new(1.08f, -.02f, .30f, .24f, .31f), new(.80f, -.05f, .37f, .31f, .36f), new(.50f, -.12f, .46f, .38f, .45f), new(.25f, -.22f, .52f, .40f, .52f), new(-.02f, -.40f, .55f, .40f, .60f) },
            new(11, .055f, .25f, 26, .9f, 3, .55f), d => .13f * Pow(.5f + .5f * Cos(d * PI / 180), .8f), .30f, 12);
        var skirt = Robe.Columns(rig, robe, "body", .98f, 7); rig.B[rig["body"]].Under = 1;
        var cape = Robe.Body(new Ring[] { new(1.60f, .10f, .115f, .10f, .13f), new(1.53f, .07f, .22f, .16f, .20f), new(1.44f, .05f, .335f, .22f, .27f), new(1.28f, .03f, .41f, .29f, .35f), new(1.08f, 0, .45f, .33f, .42f) }, new(7, .060f, .30f, -22, 1.1f, 8, .85f), d => .12f * Pow(.5f + .5f * Cos(d * PI / 180), 2), .13f, 14, more: (a, v) => (.095f * Pow(Max(0, Cos((a - .18f) * 2 * PI)), 4) + .105f * Pow(Max(0, Cos((a + .16f) * 2 * PI)), 4)) * Step(.22f, .6f, v));
        Drape Arm(Vector3 sh, Vector3 el, Grip h, int seed, float droop, float bare) { Vector3 end = h.Wrist - (h.Wrist - el) * bare, a = Vector3.Lerp(sh, el, .58f), z = Vector3.Lerp(el, end, .46f); // ひじは角を落とした弧で曲げる
            return Robe.Sleeve(new[] { (sh + (sh - el) * .02f, .058f), (Vector3.Lerp(sh, el, .32f), .068f), (a, .086f), (Vector3.Lerp(a, z, .5f) * .66f + el * .34f, .098f), (z, .110f), (end, .116f) }, new(6, .026f, .1f, 40, .8f, seed, .5f), droop, .05f, .08f, 6); }
        var sleeveR = Arm(shR, elR, hr, 21, .17f, .05f); var sleeveL = Arm(shL, elL, hl, 34, .05f, .17f); // 左は短く。長いと、すぐ下を通る柄が袖口に入る

        var b = new Builder("DeathMaster", rig, 18500) { AoSize = .22f };
        b.Add("robe", robe.Shape, Cloth(robe, .24f, .32f).Also(paint: (s, t) => Bands(robe, s, t)), detail: .85f).Weight = skirt.Weight(rig);
        b.Add("cape", cape.Shape, Cloth(cape, .05f, .05f), detail: .95f).Weight = p => { float up = Step(1.42f, 1.58f, p.Y) * 1.6f, side = Step(.17f, .34f, Abs(p.X)) * .42f; float low = Step(1.38f, 1.10f, p.Y) * .38f; return new() { (rig["neck"], up * .5f), (rig["chest"], (1 - up * .5f) * (1 - side) * (1 - low)), (rig["body"], (1 - up * .5f) * (1 - side) * low), (rig[p.X > 0 ? "arm_l" : "arm_r"], (1 - up * .5f) * side) }; }; // 裾の一部は腰に付ける。胸だけだと、倒れた時に固い傘のまま残る
        b.Add("sleeve_r", sleeveR.Shape, Cloth(sleeveR, .06f, .16f)).Weight = Robe.SleeveWeight(rig, sleeveR, "chest", "arm_r", "fore_r", "cuff_r"); b.Add("sleeve_l", sleeveL.Shape, Cloth(sleeveL, .06f, .16f)).Weight = Robe.SleeveWeight(rig, sleeveL, "chest", "arm_l", "fore_l", "cuff_l");

        Vector3 open = head + new Vector3(0, -.008f, .215f), mouth = new(.147f, .216f, .17f);
        var hood = Robe.Hood(head + new Vector3(0, .015f, -.03f), new(.203f, .246f, .236f), new(0, 1.915f, .085f), new(0, 1.38f, -.070f), open, mouth, (new(0, 1.480f, .075f), new(.215f, .10f, .205f)), -6, .74f, side: new(.34f, .165f, .190f), sunk: true, droop: new(0, 2.035f, -.065f));
        b.Add("hood", hood, Cloth(s => (Vector3.Distance(s.P, head) < .25f && Vector3.Dot(s.N, Vector3.Normalize(s.P - head)) < -.35f, Max(.003f, s.Dist("rim")) + .02f, .6f + 6 * s.Noise(.05f, 3) * .06f), .03f, 0), "head neck chest", .0048f, 1.05f);

        Face(b, head); foreach (var (h, s, el) in new[] { (hr, "_r", elR), (hl, "_l", elL) }) Hand(b, h, s, el); Scythe(b, joint, butt, along, drop, left, right);
        b.Focus(head + new Vector3(0, -.01f, .08f), .17f, 1.7f);
        var f = new Floater { Attack = Blow.Sweep, Weapon = "scythe", Axis = along, Edge = drop, Skirt = skirt, Hang = new[] { "cuff_r", "cuff_l" }, Weight = .4f, Look = 33 };
        b.Folds("robe cape hood sleeve_r sleeve_l"); return b.Make(size, (r, m) => f.Clips("DeathMaster", r, m));
    }
    /// <summary>元の絵にある、手元から裾へ流れる水色の太いひだ。左右の前寄りに 2 本ずつ。</summary>
    static Texel Bands(Drape robe, Spot s, Texel t)
    {
        var (a, v, inside, _, fold) = robe.Read(s.P); if (inside) return t; float k = 0, sway = .035f * Sdf.Noise(new Vector3(a * 9, v * 4, 3)), ragged = robe.Strand(robe.Lay(s.P), .016f, .5f, 12);
        foreach (var (at, half, from) in new[] { (.10f, .026f, .40f), (.27f, .036f, .34f), (.89f, .028f, .44f), (.72f, .030f, .40f) }) { float d = a + sway + .04f * v - at; d = Abs(d - Round(d)); k = Max(k, Step(1.25f, .65f, d / (half * (.6f + .7f * v)) + .45f * ragged) * Step(from, from + .16f, v + .06f * ragged)); }
        t.Color = Mix(t.Color, Teal * (.32f + .85f * fold + .14f * ragged) * (.45f + .55f * s.Ao), k * .88f); t.Glow = Max(t.Glow, .07f * k * fold); return t;
    }
    static Stuff Cloth(Drape d, float fade, float streak) => Robe.Fabric(Main, Shade, Teal, Robe.On(d), .22f, fade, streak, drape: d);
    static Stuff Cloth(Func<Spot, (bool, float, float)> at, float fade, float streak) => Robe.Fabric(Main, Shade, Teal, at, .22f, fade, streak);

    /// <summary>柄を握る手の置き場所。Wrist は手首、At は握る所の中心。前腕は el から来る。</summary>
    readonly struct Grip
    {
        public readonly Vector3 At, Wrist; public readonly Quaternion Q; public Grip(Vector3 at, Vector3 along, Vector3 el) { var back = el - at; back = Vector3.Normalize(back - along * Vector3.Dot(back, along)); At = at; Wrist = at + back * .098f + along * -.012f; Q = Frame(along, -back); }
    }

    /// <summary>どくろ。頭の中心が原点で、顔は +Z。高さは約 0.33m。</summary>
    internal static (Shape skull, Shape jaw) Skull()
    {
        var skull = Join(.028f, Egg(new(0, .060f, -.025f), new(.098f, .100f, .120f)), Egg(new(0, .080f, .042f), new(.080f, .076f, .070f)), Egg(new(0, -.010f, .050f), new(.070f, .066f, .060f)), Limb(new(-.018f, -.062f, .088f), new(.018f, -.062f, .088f), .030f, .030f));
        // 眉の骨は外上がり、ほお骨は横へ張り出して後ろへ回る
        skull = Join(.030f, skull, Limb(new(.012f, .034f, .108f), new(.064f, .050f, .076f), .0150f, .0120f).Both(), Limb(new(.040f, -.032f, .092f), new(.078f, -.022f, .054f), .0170f, .0140f).Both());
        skull = Join(.013f, skull, Limb(new(.080f, -.020f, .050f), new(.095f, -.002f, -.018f), .0110f, .008f).Both(), Limb(new(0, .036f, .114f), new(0, .001f, .131f), .0105f, .0075f), Limb(new(0, -.068f, .100f), new(0, -.050f, .121f), .010f, .004f));
        var socket = Join(.012f, Egg(default, new(.031f, .026f, .044f)), Egg(new(.010f, .004f, 0), new(.022f, .024f, .042f))).Turn(Vector3.UnitZ, 14).Move(.0365f, .006f, .114f).Both().Tag("socket");
        var nose = Join(.007f, Egg(new(.0085f, -.036f, .118f), new(.0090f, .0110f, .036f)).Both(), Egg(new(0, -.019f, .122f), new(.0062f, .0150f, .034f))).Tag("nose"); // 逆さの心臓の形
        skull = skull.Cut(Egg(new(.114f, .040f, .034f), new(.030f, .050f, .060f)).Both(), .018f).Cut(Egg(new(.072f, -.068f, .070f), new(.030f, .034f, .046f)).Both(), .012f).Cut(socket, .007f).Cut(nose, .003f).Cut(Box(new(0, -.110f, .04f), new(.2f, .018f, .2f)), .008f);
        skull = skull.Bump(.004f, p => p.Y < -.045f && p.Z > .07f ? .0026f * Step(-.050f, -.066f, p.Y) * Step(.07f, .09f, p.Z) * Cos(Atan2(p.X, p.Z - .060f) * 11.2f) : 0); // 歯の根のふくらみ
        skull = Join(.012f, skull, Egg(new(.064f, -.018f, -.020f), new(.019f, .016f, .024f)).Both()); // あごの付け根を受ける骨
        // 上あごの歯ぐき。奥歯まで続く土手にする
        skull = Join(.008f, skull, Arch((0, .1105f), (.0135f, .1075f), (.0255f, .0980f), (.0345f, .0815f), (.0390f, .0630f), (.0405f, .0460f)).Rim(z => (-.082f, -.046f, .0070f)));
        // 下あご：縦に高い薄い板。奥の角から幅の広い枝が立ち上がり、ほお骨の弓の内側へ入る
        var body = Arch((0, .1090f), (.0125f, .1060f), (.0245f, .0965f), (.0340f, .0800f), (.0400f, .0600f), (.0460f, .0380f), (.0535f, .0140f), (.0600f, -.0080f)).Rim(z => { float t = Step(.105f, -.005f, z); return (-.150f + .002f * Step(.09f, .11f, z) + .022f * t * t, -.115f + .010f * Step(.045f, -.005f, z), .0068f + .0022f * Step(.08f, .105f, z)); });
        var branch = Shape.Plate(Smooth(new(-.017f, .010f), new(-.022f, -.052f), new(-.008f, -.066f), new(.016f, -.056f), new(.021f, -.020f), new(.018f, .032f), new(.012f, .042f), new(.004f, .020f), new(-.006f, .018f), new(-.012f, .038f)), .0115f, .004f).Place(new(.0660f, -.066f, -.006f), Vector3.Normalize(new(.10f, 1, -.16f)), Vector3.UnitX);
        var jaw = Join(.010f, body, branch.Both(), Egg(new(.011f, -.146f, .104f), new(.016f, .011f, .012f)).Both(.010f));
        return (skull, jaw);
    }
    /// <summary>歯の並びに沿った、左右対称の弓なりの線（X・Z。まん中から奥へ）。Rim で縦の板にする。</summary>
    sealed class Curve
    {
        readonly Vector2[] p; public Curve((float x, float z)[] k) { var half = new List<Vector2>(); Vector2 G(int i) => i < 0 ? new(-k[-i].x, k[-i].z) : new(k[Math.Min(i, k.Length - 1)].x, k[Math.Min(i, k.Length - 1)].z); for (int i = 0; i + 1 < k.Length; i++) for (int n = 0; n < 5; n++) { float t = n / 5f; Vector2 a = G(i - 1), b = G(i), c = G(i + 1), d = i + 2 < k.Length ? G(i + 2) : 2 * c - b; half.Add(.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t)); } half.Add(G(k.Length - 1)); p = half.ToArray(); }
        /// <summary>まん中から長さ s（m。負なら右）の点と、外を向く角度。</summary>
        public (Vector2 at, float turn) Go(float s) { float m = Abs(s); int i = 0; while (i + 2 < p.Length && m > Vector2.Distance(p[i], p[i + 1])) { m -= Vector2.Distance(p[i], p[i + 1]); i++; } var d = Vector2.Normalize(p[i + 1] - p[i]); var q = p[i] + d * m; float a = Atan2(-d.Y, d.X); return s < 0 ? (q with { X = -q.X }, -a) : (q, a); }
        /// <summary>縦の板にする。size は奥行 Z → 下のふち・上のふちの高さと、厚みの半分。</summary>
        public Shape Rim(Func<float, (float low, float high, float half)> size) => Custom(v => { var q = new Vector2(Abs(v.X), v.Z); float d = 9, z = 0; for (int i = 0; i + 1 < p.Length; i++) { var e = p[i + 1] - p[i]; var c = p[i] + e * Math.Clamp(Vector2.Dot(q - p[i], e) / e.LengthSquared(), 0, 1); float m = Vector2.Distance(q, c); if (m < d) { d = m; z = c.Y; } } var (lo, hi, h) = size(z); float r = h * .8f; var w = new Vector2(d - h + r, Abs(v.Y - (lo + hi) / 2) - (hi - lo) / 2 + r); return Vector2.Max(w, Vector2.Zero).Length() + Min(Max(w.X, w.Y), 0) - r; }, new(-.08f, -.17f, -.03f), new(.08f, -.03f, .13f), .012f);
    }
    static Curve Arch(params (float x, float z)[] k) => new(k);
    static readonly Curve TeethUp = Arch((0, .1165f), (.0140f, .1130f), (.0270f, .1025f), (.0365f, .0850f), (.0410f, .0650f), (.0425f, .0470f)), TeethLow = Arch((0, .1125f), (.0130f, .1095f), (.0255f, .0995f), (.0350f, .0825f), (.0405f, .0630f), (.0430f, .0470f));
    static void Face(Builder b, Vector3 head)
    {
        const float K = 1.35f; head += new Vector3(0, 0, .008f); // 元の絵は顔が大きい。頭巾の口をほぼふさぐ大きさにする
        var (skull, jaw) = Skull(); var bone = Bone(new(.94f, .91f, .83f), new(.40f, .33f, .27f), .5f).Also(paint: (s, t) =>
        {
            float deep = Max(s.Near("socket", .004f), s.Near("nose", .002f)); t.Color = Mix(t.Color, new Vector3(.022f, .024f, .040f), deep * .95f); t.Color = Mix(t.Color, new(.24f, .22f, .27f), Step(.35f, -.6f, s.Up) * .45f + Step(.8f, .35f, s.Ao) * .35f);
            var q = (s.P - head) / K; float lit = Pow(Step(.034f, .004f, Vector3.Distance(q with { X = Abs(q.X) }, new(.036f, .004f, .072f))), 1.5f); t.Color = Mix(t.Color, new(.05f, .26f, .54f), lit * .8f * deep); t.Glow = .30f * lit * deep; float crack = Cracks(s, .10f, .0016f, 9, .5f) * (1 - deep), grime = Step(.02f, .40f, s.Fbm(.045f, 4, 31)); t.Color = Mix(t.Color, new(.16f, .12f, .10f), crack * .8f); t.Color = Mix(t.Color, new(.40f, .33f, .27f), grime * .38f * (1 - deep)); return t; // 目の奥の光が、くぼみの壁に当たる
        });
        b.Add("skull", skull.Size(K).Move(head), bone, "head", .0032f, 1.5f); b.Add("jaw", jaw.Size(K).Move(head), bone, "jaw", .0036f, 1.2f);
        foreach (int s in new[] { 1, -1 }) { var c = head + new Vector3(.036f * s, .004f, .070f) * K; b.Add("eye", Ball(c, .0056f), new Stuff { Paint = q => new(Mix(new Vector3(.12f, .50f, .95f), new(.42f, .82f, 1), Step(.4f, 1, (q.P.Z - c.Z) / .0056f)), .4f, 1, .6f, .9f) }, "head", .0018f, 1).Max = 60; }
        // 歯：四角い前歯から、奥歯まで切れ目なく続く。上は頭、下はあごの骨に付く
        foreach (bool up in new[] { true, false })
        {
            var tooth = Box(default, new(.0048f, .0100f, .0046f), .0032f); var p = b.Add(up ? "teeth_up" : "teeth_low", tooth, new Stuff { Paint = s => { float gum = Step(-.002f, .011f, up ? s.P.Y : -s.P.Y); return new(Mix(Mix(new Vector3(.78f, .73f, .60f), new(.40f, .31f, .22f), gum * .8f + .5f * s.Noise(.008f)), new(.10f, .08f, .08f), Step(.0040f, .0058f, Abs(s.P.X)) * .7f), .38f, 1, .5f); } }, up ? "head" : "jaw", .0018f, .8f); p.Max = 28; p.Copies = new();
            for (int i = 0; i < 18; i++) { if (i == (up ? 11 : 6)) continue; float lean = i == (up ? 6 : 12) ? .20f : 0, n = i - 8.5f, big = 1.02f - .10f * Step(1, 4, Abs(n)) + .16f * Step(5, 8, Abs(n)) + .05f * Sin(i * 5.1f); var (q, a) = (up ? TeethUp : TeethLow).Go(n * (up ? .0098f : .0095f)); p.Copies.Add(new Copy { At = head + new Vector3(q.X, (up ? -.0855f : -.1105f) + .0010f * Sin(i * 4.3f), q.Y) * K, Q = Quaternion.CreateFromAxisAngle(Vector3.UnitY, a) * Quaternion.CreateFromAxisAngle(Vector3.UnitZ, .06f * Sin(i * 7.3f) + lean), Scale = K * (up ? 1 : .94f) * big, Bone = up ? "head" : "jaw" }); }
        }
    }

    /// <summary>柄を握る骨の手。指 4 本は柄を前から巻き、親指は反対から押さえる。前腕の骨 2 本は袖の中へ消える。</summary>
    static void Hand(Builder b, Grip g, string side, Vector3 elbow)
    {
        int m = side == "_r" ? 1 : -1; Vector3 V(float x, float y, float z) => new(x * m, y, z); Shape Bones(float r, params Vector3[] p) => Join(.004f, p.Zip(p.Skip(1)).SelectMany((q, i) => new[] { Limb(q.First, q.Second, r * .80f, r * .68f), Ball(q.First, r * 1.18f) }).Append(Ball(p[^1], r * .85f)).ToArray());
        var all = new List<Shape> { Join(.010f, Egg(V(.004f, -.004f, -.092f), new(.024f, .030f, .018f)), Ball(V(.010f, .016f, -.084f), .014f), Ball(V(.008f, -.022f, -.084f), .014f)) };
        for (int i = 0; i < 4; i++) { float y = (1.5f - i) * .0265f, l = i == 3 ? .92f : 1, t = .004f * Sin(i * 2.6f + m); all.Add(Bones(.0082f * l, V(.012f, y * .55f, -.076f), V(.041f, y, -.022f), V(.038f * l, y + t, .024f), V(.004f, y + t, .043f * l), V(-.022f, y + t * 1.5f, .030f))); }
        all.Add(Bones(.0092f, V(-.004f, .024f, -.080f), V(-.032f, .042f, -.040f), V(-.035f, .046f, .002f), V(-.010f, .044f, .034f)));
        var bone = Bone(new(.76f, .70f, .56f), new(.32f, .24f, .17f), .5f); b.Add("hand" + side, Join(.005f, all.ToArray()).Spin(g.Q).Move(g.At), bone, "hand" + side, .0034f, 1.25f);
        var d = elbow - g.Wrist; var o = Vector3.Transform(Vector3.UnitY, g.Q) * .013f; b.Add("fore" + side, Join(0, Limb(g.Wrist + o, g.Wrist + d * .75f + o * .6f, .0125f, .010f), Limb(g.Wrist - o, g.Wrist + d * .75f - o * .6f, .0105f, .010f)), bone, "fore" + side, .004f, .6f);
    }

    /// <summary>大鎌。白い骨のような柄と、幅の広い三日月の刃。背に青い光が走り、内側の刃先は白く研いである。</summary>
    static void Scythe(Builder b, Vector3 joint, Vector3 butt, Vector3 along, Vector3 drop, Vector3 left, Vector3 right)
    {
        // 柄：骨をつないだような、節のある白木。わずかに反る
        float len = Vector3.Distance(joint, butt); var up = Vector3.Normalize(Vector3.UnitY - along * along.Y); Vector3 S(float t) => butt + along * len * t + up * .020f * Sin(t * 2 * PI); float Node(Vector3 p) { float t = Vector3.Dot(p - butt, along) / len; float k = 0; foreach (var (at, h) in new[] { (.04f, .010f), (.15f, .008f), (.27f, .010f), (.39f, .008f), (.51f, .009f), (.70f, .007f), (.92f, .009f) }) k += h * Exp(-Pow((t - at) * len / .016f, 2)); return k; }
        var pole = Tube(Enumerable.Range(0, 9).Select(i => (S(i / 8f), .0240f - .003f * Abs(i - 4) / 4)).ToArray()).Bump(.016f, p => Node(p) + .0030f * Sdf.Noise(p * 22) + .0016f * Streak(p, along, .012f, .12f)); var spike = Horn(butt + along * .02f, butt - along * .05f, butt - along * .13f + up * .012f, .021f, .8f);
        float At(Vector3 p) => Vector3.Dot(p - butt, along); float[] wraps = { Vector3.Dot(left - butt, along), Vector3.Dot(right - butt, along) };
        var wood = Wood(new(.87f, .83f, .73f), new(.44f, .36f, .27f), along).Also(paint: (s, t) => { t.Color = Mix(t.Color, new(.30f, .24f, .20f), Step(.35f, .1f, s.Noise(.06f, 5) + .5f) * .5f); t.Color *= 1.02f + .16f * Step(1.15f, .3f, At(s.P)); return t; }).Over(Leather(new(.13f, .11f, .19f)), s => { float k = 0; foreach (float w in wraps) k = Max(k, Step(.085f, .080f, Abs(At(s.P) - w))); return k; }); // 握る所は黒ずんだ革ひも
        b.Add("pole", pole, wood, "scythe", detail: 1.1f); b.Add("spike", spike, Metal(new(.50f, .53f, .60f), .2f), "scythe");
        // 刃：背は大きく外へふくらみ、先は体の側へ巻きこむ
        var side = -along; var face = Vector3.Cross(side, drop); var turn = Quaternion.CreateFromRotationMatrix(new(side.X, side.Y, side.Z, 0, drop.X, drop.Y, drop.Z, 0, face.X, face.Y, face.Z, 0, 0, 0, 0, 1)); Vector3 Local(Vector3 p) { var q = p - joint; return new(Vector3.Dot(q, side), Vector3.Dot(q, drop), Vector3.Dot(q, face)); }
        // 地は暗い鋼、刃先の研ぎ面だけ白く光る。背の青は、ふちから内へぼかす。研ぎ跡は刃先に直角の、ごく細い筋。太い筋やしみは木目に見えるので入れない
        float Grind(Spot s, float seed) { var (u, x, w) = Crescent.Find(Local(s.P)); float t = Max(.0022f, s.Px * 2.2f); return Streak(new(u * 1.05f + .22f * x * w, x * w, 0), Vector3.UnitY, t, t * 24, seed); }
        var steel = new Stuff { Height = s => { var q = Local(s.P); return .00010f * Grind(s, 2) + .00025f * s.Noise(.07f, 2) - .0016f * Rune(q); }, Paint = s =>
        {
            var q = Local(s.P); var (u, x, w) = Crescent.Find(q); float de = (1 - x) * w, cut = Step(Crescent.Bevel(w) + .0015f, Crescent.Bevel(w) - .0015f, de), back = Pow(Step(.036f, 0, (x + 1) * w + .010f * s.Noise(.05f, 3)), 1.4f), g = Grind(s, 2), big = s.Fbm(.22f, 3, 1), grime = Math.Clamp(Step(.20f, .02f, u) + .8f * Step(-.45f, -.95f, x), 0, 1) * Step(-.18f, .30f, s.Fbm(.05f, 4, 6)), rune = Rune(q);
            var c = new Vector3(.58f, .61f, .67f) * (1 + .07f * g + .16f * big + .10f * x); c = Mix(c, new(.17f, .18f, .23f), grime * .6f); c = Mix(c, new(.22f, .25f, .33f), Step(.0055f, .001f, Abs(de - Crescent.Bevel(w) - .004f)) * .35f); c = Mix(c, new Vector3(.95f, .97f, .98f) * (1 + .04f * g), cut); c = Mix(c, new(.16f, .42f, .62f), back * .9f); c = Mix(c, Glow * .7f, rune * .8f);
            return new(c, Math.Clamp(Mix(.30f + .05f * g + .08f * big + .35f * grime, .20f, cut) + .15f * back, .15f, .9f), 1, 0, Max(.36f * Pow(back, 1.5f), .36f * rune), Mix(.70f, .30f, cut) * (1 - Max(Max(back, rune) * .6f, grime * .5f)));
        } };
        var blade = b.Add("blade", Crescent.Make().Spin(turn).Move(joint), steel, "scythe", detail: 1.7f); blade.Min = 420; blade.Hard = 9; // 研ぎ面との境に折り目を残す
        // 口金：刃の根元を両側からはさむ角ばった板と、2 本の鋲。刃の根元はこの中に納まる。背へは小さな爪が突き出す
        var iron = Metal(new(.20f, .21f, .30f), .10f, .42f, new(.16f, .13f, .16f), .6f);
        Vector2[] strap = { new(-.036f, -.092f), new(.034f, -.092f), new(.052f, -.070f), new(.052f, .018f), new(.022f, .062f), new(-.062f, .188f), new(-.108f, .142f), new(-.060f, .010f), new(-.052f, -.074f) }, core = { new(-.034f, -.088f), new(.032f, -.088f), new(.048f, -.068f), new(.048f, .016f), new(.010f, .040f), new(-.050f, .030f), new(-.048f, -.072f) };
        var grip = Join(.004f, Plate(strap, .010f, .003f).Move(0, 0, .0175f), Plate(strap, .010f, .003f).Move(0, 0, -.0175f), Plate(core, .032f, .003f), Cone(new(-.026f, .046f, -.0275f), new(-.026f, .046f, .0275f), .0125f, .0125f, .004f), Cone(new(-.072f, .134f, -.0275f), new(-.072f, .134f, .0275f), .0110f, .0110f, .004f)).Spin(turn).Move(joint);
        b.Add("collar", Join(.004f, grip, Cone(joint - along * .125f, joint - along * .02f, .0275f, .036f, .004f), Cone(joint - along * .130f, joint - along * .112f, .0345f, .0345f, .004f), Cone(joint - along * .078f, joint - along * .066f, .0360f, .0360f, .003f)), iron, "scythe", .0040f, 1.3f); b.Add("fluke", Horn(joint + along * .015f, joint + along * .11f - drop * .03f, joint + along * .17f - drop * .10f, .026f, .8f), iron, "scythe");
    }
    /// <summary>刃の根元に彫った、細い溝の文様。</summary>
    static float Rune(Vector3 q) { var (u, x, w) = Crescent.Find(q); if (u < .16f || u > .66f) return 0; float y = (x + .16f) * w, wave = .011f * Sin(u * 38); return Max(Step(.0040f, .0008f, Abs(y - wave)), Step(.0040f, .0008f, Abs(y + wave))) * Step(.16f, .20f, u) * Step(.66f, .56f, u); }

    /// <summary>三日月の刃。原点は柄の先、+Y が垂れる向き、+X が体の側（刃先）。格子で張ると刃先が欠けるので、断面を並べて張る。</summary>
    static class Crescent
    {
        const int N = 80; const float T = .013f; static readonly Vector2[] C = new Vector2[N + 1], D = new Vector2[N + 1]; static readonly float[] W = new float[N + 1];
        static Crescent()
        {
            Vector2 a = new(.014f, -.062f), b = new(-.235f, .25f), c = new(-.08f, .66f), d = new(.255f, .80f); for (int i = 0; i <= N; i++) { float t = i / (float)N, s = 1 - t; C[i] = a * s * s * s + b * 3 * s * s * t + c * 3 * s * t * t + d * t * t * t; var g = (b - a) * s * s + (c - b) * 2 * s * t + (d - c) * t * t; g = Vector2.Normalize(g); D[i] = new(g.Y, -g.X); W[i] = .118f * (.36f + .64f * Step(0, .30f, t)) * Pow(Max(0, 1 - Pow(t, 2.3f)), .85f) + .0006f; }
        }
        /// <summary>u は根元 0〜先 1、x は背 -1〜刃先 1、w はそこの幅の半分（m）。</summary>
        public static (float u, float x, float w) Find(Vector3 p) { var q = new Vector2(p.X, p.Y); int k = 0; float m = 9; for (int i = 0; i <= N; i++) { float e = Vector2.DistanceSquared(q, C[i]); if (e < m) { m = e; k = i; } } k = Math.Min(k, N - 1); float t = At(k); if (t < 0 && k > 0) t = At(--k); t = Math.Clamp(t, k == 0 ? -1 : 0, 1); float w = W[k] + (W[k + 1] - W[k]) * t; return ((k + t) / N, Vector2.Dot(q - Vector2.Lerp(C[k], C[k + 1], t), Vector2.Normalize(Vector2.Lerp(D[k], D[k + 1], t))) / w, w); float At(int i) => Vector2.Dot(q - C[i], C[i + 1] - C[i]) / Vector2.DistanceSquared(C[i], C[i + 1]); }
        /// <summary>刃先の研ぎ面の幅（m）。w はそこの幅の半分。</summary>
        public static float Bevel(float w) => Min(.027f, w * .8f);
        // 研ぎ面で急に薄くなり、背の角は落とす
        static float Half(float x, float w) { float k = Min(1, w / .05f), de = (1 - x) * w, b = Bevel(w); return de < b ? .0004f + .0085f * k * de / b : Min(Min(T * k, .0089f * k + (de - b) * .05f), (x + 1) * w * .8f + T * .35f); }
        public static Shape Make()
        {
            float F(Vector3 p) { var (u, x, w) = Find(p); float y = x * w, over = Abs(y) - w, z = Abs(p.Z) - Half(Math.Clamp(x, -1, 1), w), end = Max(Vector2.Dot(new Vector2(p.X, p.Y) - C[0], new Vector2(D[0].Y, -D[0].X)), -9); return Max(Max(over, z) * .85f, u <= 0 ? end * .85f : u >= 1 ? Vector2.Dot(new Vector2(p.X, p.Y) - C[N], new Vector2(-D[N].Y, D[N].X)) : -1); }
            var lo = new Vector3(-.30f, -.20f, -T * 1.2f); var hi = new Vector3(.27f, .83f, T * 1.2f); return new Shape(F, lo, hi, T) { Need = 1e3f, Keen = true, Net = (_, _) =>
            {
                int n = 8, m = 27; var s = new Solid { Cell = .01f }; for (int j = 0; j <= m; j++) { int i = Math.Min(N, (int)Round(N * j / (float)m)); float bevel = 1 - Bevel(W[i]) / W[i]; float[] xs = { 1, bevel, Min(.13f, bevel - .3f), -.86f, -1 }; foreach (int k in new[] { 0, 1, 2, 3, 4, -3, -2, -1 }) { float x = xs[Math.Abs(k)], h = Half(x, W[i]) * (k == 0 ? 0 : k < 0 ? -1 : k == 4 ? 0 : 1); var q = C[i] + D[i] * x * W[i]; s.V.Add(new(q.X, q.Y, h)); } }
                void Tri(int a, int b, int c) { s.I.Add(a); s.I.Add(b); s.I.Add(c); } for (int j = 0; j < m; j++) for (int i = 0; i < n; i++) { int a = j * n + i, b = j * n + (i + 1) % n; Tri(a, a + n, b); Tri(b, a + n, b + n); } for (int i = 1; i + 1 < n; i++) { Tri(0, i, i + 1); Tri(m * n, m * n + i + 1, m * n + i); }
                double vol = 0; for (int i = 0; i < s.I.Count; i += 3) vol += Vector3.Dot(s.V[s.I[i]], Vector3.Cross(s.V[s.I[i + 1]], s.V[s.I[i + 2]])); if (vol < 0) for (int i = 0; i < s.I.Count; i += 3) (s.I[i + 1], s.I[i + 2]) = (s.I[i + 2], s.I[i + 1]); return s;
            } };
        }
    }
}
