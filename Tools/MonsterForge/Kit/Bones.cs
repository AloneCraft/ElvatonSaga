using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;

namespace MonsterForge;

/// <summary>骸骨の部品：頭の骨・あご・歯・背骨・あばら・骨盤・手足の骨・握った手。関節は Biped から取り、Add で全部を並べる。1 本ずつ別の骨に固く付くので、曲げても伸びない。</summary>
public sealed class Bones
{
    public readonly Biped J;
    /// <summary>長さの単位。胴の長さから決まり、身長 1.9m で 1。</summary>
    public readonly float U;
    /// <summary>骨の太さの倍率と、頭の大きさの倍率（1 で、あごの先から頭のてっぺんまで 0.245m × U）。</summary>
    public float Thick = 1.1f, Head = 1.08f;
    /// <summary>あばらの本数（片側）、胸の幅の半分・奥行の半分（m、U を掛ける前）。</summary>
    public int Pairs = 8; public float Wide = .150f, Deep = .112f;
    /// <summary>折れて短くなったあばら（段の番号。左は正、右は負で 1 から数える）と、残る長さ（0〜1）。</summary>
    public Dictionary<int, float> Broken = new();
    /// <summary>目の光。強さ 0 なら置かない。</summary>
    public Vector3 Eye = new(.45f, .75f, 1); public float Glow = .8f;
    /// <summary>頭の骨の中心（耳の高さ）。頭に付ける物は At(…) で置く。</summary>
    public Vector3 SkullAt; float S => Head * U;
    /// <summary>頭の骨の中の位置（1 倍・m。前が +Z）を、体の位置へ直す。</summary>
    public Vector3 At(float x, float y, float z) => SkullAt + new Vector3(x, y, z) * S;

    Bones(Biped j) { J = j; U = (j.Neck.Y - j.Pelvis.Y) / .565f; SkullAt = j.Crown with { X = 0, Z = j.Head.Z + .022f * U } - new Vector3(0, .124f * Head * U, 0); }
    public static Bones Of(Biped j, float head = 1.08f) { var b = new Bones(j) { Head = head }; b.SkullAt = j.Crown with { X = 0, Z = j.Head.Z + .022f * b.U } - new Vector3(0, .124f * head * b.U, 0); return b; }

    /// <summary>骸骨の関節と、軽くて乾いた性格の数字。h は頭のてっぺんまでの高さ（m）。</summary>
    public static Biped Body(float h = 1.9f)
    {
        float k = h / 1.9f; Vector3 V(float x, float y, float z) => new Vector3(x, y, z) * k; var sh = V(.205f, 1.505f, -.03f); var el = sh + Vector3.Normalize(new(.40f, -.915f, -.03f)) * .335f * k; var fo = Vector3.Normalize(new(.28f, -.93f, .22f)); var wr = el + fo * .285f * k;
        return new Biped { Pelvis = V(0, 1.00f, -.02f), Spine = V(0, 1.15f, -.03f), Chest = V(0, 1.30f, -.05f), Neck = V(0, 1.565f, -.055f), Head = V(0, 1.70f, -.022f), Crown = V(0, 1.90f, 0), Clav = V(.022f, 1.530f, .035f), Shoulder = sh, Elbow = el, Wrist = wr, Knuckle = wr + fo * .095f * k, Hip = V(.095f, .96f, -.005f), Knee = V(.108f, .515f, .02f), Ankle = V(.112f, .085f, -.02f), Ball = V(.126f, .020f, .105f), Toe = V(.132f, .015f, .175f), RTorso = .12f * k, RArm = .035f * k, RLeg = .045f * k, RHead = .10f * k, Weight = .25f, Hunch = 9, Crouch = .06f, ShoulderLift = 16, Death = Fall.Crumble };
    }
    /// <summary>骨組みを作る。あご（jaw）と、手から離れて落とせる持ち物の骨（held_r・held_l）を足す。</summary>
    public static Rig Build(Biped j, bool heldR = true, bool heldL = true, bool toes = true)
    {
        var r = j.Build(fingers: false, toes: toes); var s = Of(j); r.Add("jaw", "head", s.At(0, -.018f, -.002f), .03f * s.U, s.At(0, -.104f, .076f));
        if (heldR) r.Add("held_r", "hand_r", s.Grip(-1), .02f * s.U, null, true); if (heldL) r.Add("held_l", "hand_l", s.Grip(1), .02f * s.U, null, true); return r;
    }
    /// <summary>握りこぶしの真ん中（持ち物の柄が通る点）。side は左手が 1、右手が -1。柄は基準の姿勢で +Z へ通す。</summary>
    public Vector3 Grip(int side) { var (d, n, _) = Hand(); var c = J.Knuckle - d * .004f * U + n * .030f * U; return c with { X = c.X * side }; }
    /// <summary>握った手の向き（基準の姿勢）。along は柄が通る向き（親指の側）、knuckle は拳の先の向き、back は手の甲の向き。剣は GripR = (along, knuckle)、腕に通す盾は GripL = (along, back)。</summary>
    public (Vector3 along, Vector3 knuckle, Vector3 back) Axes(int side) { var (d, n, a) = Hand(); Vector3 S(Vector3 v) => v with { X = v.X * side }; return (S(a), S(d), S(-n)); }
    (Vector3 d, Vector3 n, Vector3 a) Hand() { var d = Vector3.Normalize(J.Knuckle - J.Wrist); var n = -Vector3.UnitX; n = Vector3.Normalize(n - d * Vector3.Dot(n, d)); return (d, n, Vector3.Normalize(Vector3.Cross(n, d)) is var a && a.Z < 0 ? -a : Vector3.Normalize(Vector3.Cross(n, d))); }

    /// <summary>野ざらしの古い骨。関節と溝に茶色が染み、所々が灰色に風化して、細い割れが走る。</summary>
    public static Stuff Old(Vector3? color = null, Vector3? stain = null) { var c0 = color ?? new(.74f, .67f, .53f); var c1 = stain ?? new(.34f, .255f, .165f); return Stuffs.Bone(c0, c1).Also(s => -.0011f * Stuffs.Cracks(s, .045f, .0011f, 7, .42f) + .0006f * s.Fbm(.008f, 3, 6), (s, t) =>
    {
        float rag = s.Fbm(.055f, 4, 21) + .35f * s.Noise(.007f, 22), grim = Stuffs.Step(.10f, .75f, .55f * s.Cav + .75f * (1 - s.Ao) + rag * .6f), pale = Stuffs.Step(.10f, .45f, s.Fbm(.09f, 4, 23)); t.Color = Stuffs.Mix(t.Color, c1 * new Vector3(.78f, .72f, .66f), grim * .62f); t.Color = Stuffs.Mix(t.Color, new Vector3(.56f, .54f, .48f), pale * .42f * (1 - grim)); t.Color = Stuffs.Mix(t.Color, c1 * .32f, Stuffs.Cracks(s, .045f, .0011f, 7, .42f) * .75f); t.Rough = Math.Clamp(t.Rough + .14f * grim + .10f * pale, .3f, .92f); return t;
    }); }

    // ───── 形の部品 ─────
    /// <summary>平たい帯や骨。点ごとに、中心・幅の向きと半分の幅・半分の厚み。厚みは幅の 0.36 倍より太くする。断面をつないで張るので、細くても欠けない。</summary>
    public static Shape Strip(params (Vector3 p, Vector3 wide, float thin)[] k)
    {
        int n = k.Length; var w = k.Select(x => x.wide.Length()).ToArray();
        float F(Vector3 p)
        {
            float best = 1e9f; for (int i = 0; i + 1 < n; i++)
            {
                var ab = k[i + 1].p - k[i].p; float t = Math.Clamp(Vector3.Dot(p - k[i].p, ab) / ab.LengthSquared(), 0, 1), ra = w[i] + (w[i + 1] - w[i]) * t, rb = k[i].thin + (k[i + 1].thin - k[i].thin) * t; var o = p - k[i].p - ab * t; float far = o.Length(); if (far - Max(ra, rb) > best) continue;
                var dir = Vector3.Normalize(Vector3.Lerp(k[i].wide, k[i + 1].wide, t)); float a = Vector3.Dot(o, dir), b = Sqrt(Max(0, far * far - a * a)), x = a / ra, y = b / rb, k0 = Sqrt(x * x + y * y), k1 = Sqrt(x * x / (ra * ra) + y * y / (rb * rb)); best = Min(best, k1 < 1e-4f ? -Min(ra, rb) : k0 * (k0 - 1) / k1);
            } return best;
        }
        var lo = new Vector3(1e9f); var hi = -lo; for (int i = 0; i < n; i++) { var r = new Vector3(Max(w[i], k[i].thin)); lo = Vector3.Min(lo, k[i].p - r); hi = Vector3.Max(hi, k[i].p + r); }
        float thin = 2 * k.Min(x => Min(x.thin, x.wide.Length())); var net = Nets.Tube(k.Select((x, i) => new Vector4(x.p, (w[i] + x.thin) * .5f)).ToArray(), F); return new Shape(F, lo, hi, thin) { Net = net, Need = net == null ? thin : 1e3f };
    }
    /// <summary>なめらかに通る点へ細かくしてから帯にする。</summary>
    public static Shape Strip(int sub, params (Vector3 p, Vector3 wide, float thin)[] k)
    {
        var r = new List<(Vector3, Vector3, float)>(); for (int i = 0; i + 1 < k.Length; i++) for (int s = 0; s < sub + (i + 2 == k.Length ? 1 : 0); s++) { float t = s / (float)sub; r.Add((Curve(k.Select(x => x.p).ToArray(), i + t), Vector3.Lerp(k[i].wide, k[i + 1].wide, t), k[i].thin + (k[i + 1].thin - k[i].thin) * t)); } return Strip(r.ToArray());
    }
    /// <summary>点の列をなめらかに通る線の、x 番目（小数でよい）の位置。</summary>
    public static Vector3 Curve(Vector3[] k, float x) { int i = Math.Clamp((int)Floor(x), 0, k.Length - 2); float t = x - i; Vector3 b = k[i], c = k[i + 1], a = i > 0 ? k[i - 1] : 2 * b - c, d = i + 2 < k.Length ? k[i + 2] : 2 * c - b; return .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t); }
    /// <summary>両端にこぶのある長い骨。r は中ほどの半径、ha・hb は両端のこぶの半径、side は 2 つのこぶが並ぶ向き、bow は反り。</summary>
    public static Shape Long(Vector3 a, Vector3 b, float r, float ha, float hb, Vector3 side, Vector3 bow = default)
    {
        side = Vector3.Normalize(side); Vector3 P(float t) => Vector3.Lerp(a, b, t) + bow * 4 * t * (1 - t); Shape Knob(Vector3 c, float h, float s) => Join(h * .5f, Ball(c + side * h * .62f, h * .80f), Ball(c - side * h * .62f, h * .74f * s));
        return Join(r * 1.3f, Tube((P(.03f), ha * .72f), (P(.14f), r * 1.25f), (P(.35f), r), (P(.65f), r * .94f), (P(.87f), r * 1.25f), (P(.97f), hb * .72f)), Knob(a, ha, 1), Knob(b, hb, 1));
    }

    /// <summary>頭の骨（下あごは別）。1 倍・m で、原点は耳の高さの中心。眼窩と鼻の穴に「hole」の名札が付く。fierce は怒り眉の傾き（度）。</summary>
    public static Shape Skull(float fierce = 13)
    {
        Shape E(float x, float y, float z, float a, float b, float c) => Egg(new(x, y, z), new(a, b, c));
        var s = Join(.03f, E(0, .052f, -.022f, .073f, .072f, .084f), E(0, .046f, .028f, .061f, .058f, .052f), E(0, -.006f, -.040f, .052f, .038f, .048f)).Cut(E(.094f, .004f, .036f, .026f, .044f, .038f).Both(), .030f); // こめかみを少しへこませる
        s = s.Add(Tube((new(-.054f, .012f, .046f), .0075f), (new(-.034f, .0225f, .068f), .0095f), (new(0, .0135f, .077f), .0085f), (new(.034f, .0225f, .068f), .0095f), (new(.054f, .012f, .046f), .0075f)), .014f);
        // 顔：鼻の穴の両わきから歯ぐきまでを 1 つの台にし、眼窩の外側のふちとほお骨の弓で囲む
        var gum = Tube((new(-.0275f, -.066f, .040f), .0050f), (new(-.0215f, -.067f, .059f), .0052f), (new(0, -.068f, .0690f), .0052f), (new(.0215f, -.067f, .059f), .0052f), (new(.0275f, -.066f, .040f), .0050f));
        var side = Join(.008f, Limb(new(.026f, -.040f, .058f), new(.047f, -.030f, .050f), .0105f, .0085f), Limb(new(.050f, -.026f, .047f), new(.0545f, .010f, .043f), .0070f, .0055f), Strip(3, (new(.049f, -.031f, .048f), new(0, .0082f, 0), .0042f), (new(.0595f, -.026f, .036f), new(0, .0074f, 0), .0038f), (new(.0668f, -.019f, .019f), new(0, .0062f, 0), .0036f), (new(.0672f, -.012f, .001f), new(0, .0062f, 0), .0036f), (new(.0605f, -.005f, -.014f), new(0, .0074f, 0), .0040f), (new(.0490f, .002f, -.027f), new(0, .0095f, 0), .0050f)));
        /* ほお骨の弓の後ろの端が乗る、耳の前の骨の張り出し。あごの丸い頭も、この下へ収まる */ s = s.Add(E(.0450f, .004f, -.030f, .0130f, .0125f, .0190f).Both(), .016f); var face = Join(.012f, E(0, -.030f, .042f, .0265f, .040f, .033f), E(0, -.054f, .038f, .0305f, .022f, .0335f), Limb(new(0, .006f, .072f), new(0, -.013f, .0815f), .0080f, .0052f), gum, side.Both()); s = s.Add(face, .010f);
        s = s.Add(E(.0310f, -.008f, .034f, .0245f, .027f, .034f).Both(), .008f); /* 眼窩の奥と底の壁。無いと、くぼみの下から向こうが見える */ var eye = E(0, 0, 0, .0205f, .0180f, .046f).Turn(Vector3.UnitZ, fierce).Turn(Vector3.UnitY, 8).Move(.0315f, -.003f, .070f).Both(); var nose = Join(.004f, Limb(new(.0070f, -.042f, .084f), new(.0028f, -.021f, .087f), .0082f, .0050f).Both(), Limb(new(.0066f, -.040f, .066f), new(.0030f, -.022f, .068f), .0076f, .005f).Both());
        return s.Cut(eye.Tag("hole"), .005f).Cut(nose.Tag("hole"), .003f);
    }
    /// <summary>下あご。原点は頭の骨と同じ。歯の並ぶ弓と、えらから上へ立つ平たい板。板の上は二またで、前の突起はほお骨の弓の内側へ、後ろの丸い頭は耳の前へ入る。</summary>
    public static Shape Jaw()
    {
        static Vector3 H(float h) => new(0, h, 0); var half = Strip(3, (new(.0462f, -.0845f, .006f), H(.0115f), .0048f), (new(.0432f, -.0905f, .024f), H(.0118f), .0054f), (new(.0345f, -.0950f, .043f), H(.0122f), .0060f), (new(.0200f, -.1010f, .0605f), H(.0110f), .0070f), (new(0, -.1025f, .0675f), H(.0115f), .0078f));
        // 横から見た板の形。横が前後（- が前）、縦が上
        var side = Plate(Smooth(new(.0095f, -.018f), new(.0040f, -.0135f), new(-.0030f, -.0185f), new(-.0085f, -.0300f), new(-.0150f, -.0220f), new(-.0215f, -.0120f), new(-.0262f, -.0250f), new(-.0270f, -.0480f), new(-.0320f, -.0720f), new(-.0400f, -.0880f), new(-.0330f, -.1010f), new(-.0140f, -.0985f), new(-.0010f, -.0930f), new(.0085f, -.0790f), new(.0105f, -.0560f), new(.0085f, -.0340f)), .0080f, .0032f, q => .13f * (q.Y + .045f) + .9f * Max(0, -q.Y - .070f) * Max(0, q.X + .022f) * 8).Place(new(.0480f, 0, 0), Vector3.UnitY, Vector3.UnitX);
        half = Join(.014f, half, side, Egg(new(.0500f, -.0150f, -.0045f), new(.0098f, .0056f, .0062f))); return Join(.014f, half, half.Flip(), Egg(new(0, -.1080f, .0695f), new(.0130f, .0070f, .0075f)), Egg(new(.0125f, -.1085f, .0665f), new(.0065f, .0055f, .0065f)).Both());
    }
    static Shape Tooth() => Box(new(0, .0062f, 0), new(.0036f, .0088f, .0030f), .0016f);
    /// <summary>椎骨 1 個。上が +Y、とげが -Z。</summary>
    public static Shape Vertebra() => Join(.006f, Cone(new(0, -.0135f, 0), new(0, .0135f, 0), .0205f, .0205f, .005f), Limb(new(0, 0, -.016f), new(0, -.016f, -.050f), .0085f, .0058f), Limb(new(0, 0, -.012f), new(.034f, .004f, -.026f), .0075f, .0055f).Both());

    /// <summary>背骨が通る線。0〜4 が、骨盤・腰・胸の下・首の付け根・頭の付け根。</summary>
    public Vector3 Spine(float x) => Curve(new[] { J.Pelvis + new Vector3(0, .02f, -.035f) * U, J.Spine + new Vector3(0, 0, -.018f) * U, J.Chest + new Vector3(0, .02f, -.045f) * U, J.Neck + new Vector3(0, -.01f, -.012f) * U, J.Head + new Vector3(0, .005f, -.008f) * U }, x);
    /// <summary>あばらの i 段目（0 が上）を、背骨（0）から胸骨（1）まで進む線。</summary>
    public Vector3 Rib(int i, float t)
    {
        float k = i / (Pairs - 1f), top = J.Neck.Y - .028f * U, low = J.Chest.Y - .035f * U, y = top + (low - top) * k; float s = 2; for (int n = 0; n < 24; n++) s = Math.Clamp(s + (y - Spine(s).Y) / (Spine(3).Y - Spine(2).Y) * .7f, 1, 3.6f); var b = Spine(s); float a = PI * t;
        float w = U * Wide * (.50f + .50f * Sin(PI * Math.Clamp(.10f + .52f * k, 0, 1))) * (1 - .12f * Max(0, k - .6f) / .4f), zf = U * (Deep * (.42f + .62f * Min(1, k * 1.5f)) - .012f), drop = U * (.035f + .080f * k);
        return new(w * Pow(Max(0, Sin(a)), .82f) + .016f * U * t, b.Y - drop * Stuffs.Step(.05f, 1, t) + .012f * U * Sin(a), b.Z + (zf - b.Z) * (1 - Cos(a)) * .5f - .020f * U * Sin(a) * (1 - t));
    }
    /// <summary>あばらと胸骨。下の 2 段は胸骨へ届かない。Broken で折れた骨を作る。</summary>
    public Shape Ribs()
    {
        var l = new List<Shape>(); float r = Thick * U; for (int s = -1; s <= 1; s += 2) for (int i = 0; i < Pairs; i++)
        {
            float end = i >= Pairs - 2 ? (i == Pairs - 1 ? .60f : .72f) : .985f; if (Broken.TryGetValue(s * (i + 1), out float cut)) end = Min(end, cut); int n = Math.Max(5, (int)(13 * end)); var c = new Vector3(0, J.Chest.Y + .1f * U, 0);
            l.Add(Strip(Enumerable.Range(0, n + 1).Select(q => { float t = end * q / n; var p = Rib(i, t); var d = Vector3.Normalize(Rib(i, t + .01f) - Rib(i, t - .01f)); var n0 = Vector3.Normalize((p - c) with { Y = 0 }); var w = Vector3.Normalize(Vector3.Cross(d, n0)); float fat = (t < .1f ? .9f : 1) * (end < .98f && q == n ? .62f : 1); return (p with { X = p.X * s }, (w with { X = w.X * s }) * .0100f * r * fat, .0060f * r * fat); }).ToArray()));
        }
        int last = Pairs - 3; Vector3 F(int i) => Rib(i, 1) with { X = 0 }; l.Add(Strip(3, (F(0) + new Vector3(0, .018f, -.004f) * U, new(.024f * r, 0, 0), .0085f * r), (F(1), new(.017f * r, 0, 0), .0075f * r), (F(last / 2 + 1), new(.019f * r, 0, 0), .0075f * r), (F(last), new(.016f * r, 0, 0), .0070f * r), (F(last) + new Vector3(0, -.035f, .002f) * U, new(.006f * r, 0, 0), .0045f * r))); return Join(0, l.ToArray());
    }
    /// <summary>骨盤と仙骨。腸骨は、ふちが太く真ん中がへこんだ扇の板で、外へ開く。球の殻で作ると、後ろから尻の山に見える。</summary>
    public Shape Pelvis()
    {
        var h = J.Hip; Vector3 V(float x, float y, float z) => new(x * h.X / .095f, h.Y + y * U, h.Z + z * U); float r = Thick * U;
        // 扇は、横が前後（+ が後ろ）、縦が上、厚みの向きが外で書く
        float Bow(Vector2 q) => -1.9f * q.X * q.X + .10f * Max(0, q.Y - .08f) - .012f * Exp(-((q.X - .008f) * (q.X - .008f) + (q.Y - .062f) * (q.Y - .062f)) / .0011f); Vector3 On(Vector2 q) => new(q, Bow(q));
        var crest = new Vector2[] { new(-.066f, .056f), new(-.056f, .086f), new(-.028f, .110f), new(.010f, .118f), new(.046f, .106f), new(.074f, .080f), new(.078f, .058f) };
        var fan = Plate(Smooth(crest.Concat(new Vector2[] { new(.060f, .038f), new(.034f, .022f), new(.020f, -.014f), new(-.022f, -.014f), new(-.038f, .018f), new(-.050f, .036f) }).ToArray()), .0085f * Thick, .003f, Bow);
        var wing = Join(.014f, Enumerable.Range(0, crest.Length - 1).Select(i => { float R(int k) => (k is 0 or 6 ? .0056f : .0082f) * Thick; return Limb(On(crest[i]), On(crest[i + 1]), R(i), R(i + 1)); }).Append(fan).ToArray()).Cut(Ball(On(new(-.046f, .112f)), .013f), .004f).Cut(Ball(On(new(.031f, .122f)), .012f), .004f).Cut(Ball(On(new(.066f, .100f)), .009f), .003f);
        var side = Vector3.Normalize(new Vector3(.93f, 0, -.37f)); wing = wing.Size(U).Place(V(.079f, .010f, -.002f), Vector3.UnitY + side * .15f, side);
        var low = Join(.010f * U, Ball(V(.090f, .000f, 0), .034f * r), Tube((V(.082f, .010f, .012f), .013f * r), (V(.045f, -.018f, .048f), .010f * r), (V(.006f, -.030f, .058f), .012f * r)), Tube((V(.084f, -.012f, -.012f), .016f * r), (V(.072f, -.068f, -.018f), .017f * r), (V(.040f, -.066f, .018f), .009f * r), (V(.008f, -.040f, .052f), .009f * r)));
        // 仙骨：後ろの真ん中の三角。とげの列と、神経の通る穴を 3 段
        var sac = Plate(Smooth(new(.030f, .056f), new(.052f, .050f), new(.053f, .026f), new(.038f, -.008f), new(.020f, -.040f), new(.008f, -.056f), new(-.008f, -.056f), new(-.020f, -.040f), new(-.038f, -.008f), new(-.053f, .026f), new(-.052f, .050f), new(-.030f, .056f)), .024f, .008f, q => -2.2f * q.X * q.X - 2.5f * q.Y * q.Y);
        for (int i = 0; i < 4; i++) sac = sac.Add(Egg(new(0, .038f - .024f * i, .013f - .001f * i * i), new(.0060f, .0095f, .0095f - .001f * i)), .005f); for (int i = 0; i < 3; i++) sac = sac.Cut(Ball(new(.026f - .006f * i, .030f - .025f * i, .013f), .0070f - .0008f * i).Both(), .004f);
        sac = sac.Add(Limb(new(0, -.052f, -.006f), new(0, -.080f, -.018f), .0085f, .0050f), .006f).Size(U).Place(V(0, .056f, -.070f), new(0, .96f, .28f), new(0, .28f, -.96f)); return Join(.007f * U, Join(.012f * U, wing, low).Both(.006f), sac);
    }
    /// <summary>鎖骨と肩甲骨（左）。肩甲骨は、ふちの太い三角の薄い板で、外側ほど前へ回り、あばらの後ろに沿う。</summary>
    public Shape Shoulder()
    {
        var s = J.Shoulder; float r = Thick * U; Vector3 V(float x, float y, float z) => s + new Vector3(x, y, z) * U; var bone = Tube((J.Clav, .012f * r), (Vector3.Lerp(J.Clav, s, .33f) + new Vector3(0, .008f, .022f) * U, .0085f * r), (Vector3.Lerp(J.Clav, s, .70f) + new Vector3(0, .014f, -.004f) * U, .0085f * r), (V(-.005f, .026f, .004f), .012f * r));
        float Bow(Vector2 q) => 1.5f * q.X * q.X; Vector3 On(float x, float y, float lift = 0) => new(x, y, Bow(new(x, y)) - lift); Vector2[] rim = { new(.052f, .036f), new(.020f, .056f), new(-.036f, .066f), new(-.052f, .050f), new(-.049f, .000f), new(-.038f, -.060f), new(-.028f, -.080f), new(-.014f, -.074f), new(.012f, -.026f), new(.044f, .016f) };
        var edge = Enumerable.Range(0, rim.Length).Select(i => { var (a, b) = (rim[i], rim[(i + 1) % rim.Length]); float R(int k) => (k % rim.Length >= 6 ? .0062f : .0046f) * Thick; return Limb(On(a.X, a.Y), On(b.X, b.Y), R(i), R(i + 1)); });
        var blade = Join(.012f, edge.Append(Plate(Smooth(rim), .0055f * Thick, .002f, Bow)).Concat(new[] { Limb(On(-.047f, .034f, .002f), On(-.010f, .041f, .012f), .0042f * Thick, .0058f * Thick), Limb(On(-.010f, .041f, .012f), On(.036f, .058f, .015f), .0058f * Thick, .0072f * Thick) }).ToArray()).Size(U).Turn(Vector3.UnitY, -32).Move(V(-.068f, -.045f, -.055f));
        return Join(.016f * U, bone, blade, Limb(V(-.030f, .013f, -.046f), V(-.004f, .030f, -.012f), .0080f * r, .0115f * r), Ball(V(-.016f, .000f, -.014f), .017f * r));
    }
    /// <summary>柄を握った左手。手首から先を 1 つの固い形にする。</summary>
    public Shape Fist()
    {
        var (d, n, a) = Hand(); float r = Thick * U; Vector3 V(float x, float y, float z) => J.Knuckle + (d * x + n * y + a * z) * U; var l = new List<Shape> { Join(.006f * U, Enumerable.Range(0, 7).Select(i => Ball(V(-.093f + .013f * (i / 4), .002f + .004f * (i % 2), (i < 4 ? -.018f + .012f * i : -.014f + .015f * (i - 4))), .0095f * r)).ToArray()) };
        for (int i = 0; i < 4; i++)
        {
            float z = .031f - .0205f * i, e = i == 1 ? .004f : i == 3 ? -.008f : 0, q = i == 3 ? .88f : 1; Vector3 k0 = V(-.078f, 0, z * .62f), k1 = V(e, -.002f, z), k2 = V(e + .030f * q, .030f, z), k3 = V(e + .012f * q, .056f, z * .97f), k4 = V(e - .014f * q, .054f, z * .95f);
            l.Add(Join(.004f * U, Limb(k0, k1, .0072f * r, .0062f * r), Ball(k1, .0098f * r), Limb(k1, k2, .0070f * r, .0058f * r), Ball(k2, .0082f * r), Limb(k2, k3, .0062f * r, .0054f * r), Ball(k3, .0070f * r), Limb(k3, k4, .0060f * r, .0038f * r)));
        }
        Vector3 t0 = V(-.080f, .010f, .026f), t1 = V(-.044f, .030f, .046f), t2 = V(-.014f, .056f, .040f), t3 = V(.004f, .069f, .020f); l.Add(Join(.004f * U, Limb(t0, t1, .0085f * r, .0070f * r), Ball(t1, .0098f * r), Limb(t1, t2, .0072f * r, .0060f * r), Ball(t2, .0084f * r), Limb(t2, t3, .0062f * r, .0040f * r))); return Join(.002f * U, l.ToArray());
    }
    /// <summary>左足の骨。甲までと、指先とに分ける。</summary>
    public (Shape foot, Shape toes) Foot()
    {
        float r = Thick * U; Vector3 A = J.Ankle, B = J.Ball, T = J.Toe; var f = new List<Shape> { Join(.010f * U, Ball(A, .023f * r), Limb(A + new Vector3(0, -.012f, -.006f) * U, A with { Y = .027f * U, Z = A.Z - .040f * U }, .019f * r, .0225f * r), Egg(A + new Vector3(.002f, -.028f, .036f) * U, new Vector3(.028f, .021f, .038f) * r)) }; var g = new List<Shape>();
        for (int i = 0; i < 5; i++)
        {
            float x = (i - 1.9f) * .0195f * U, fat = i == 0 ? 1.4f : 1, back = i switch { 0 => .004f, 1 => 0, 2 => .005f, 3 => .013f, _ => .024f } * U, y = .0095f * fat * r; Vector3 k0 = new(A.X + x * .55f, .046f * U - i * .005f * U, A.Z + .062f * U - back * .5f), k1 = new(B.X + x, y, B.Z - back), k2 = new(T.X + x * 1.05f, y * .85f, Mix(B.Z, T.Z, .50f) - back), k3 = new(T.X + x * 1.05f, .0062f * fat * r, T.Z - back * 1.3f);
            f.Add(Join(.004f * U, Limb(k0, k1, .0088f * fat * r, .0066f * fat * r), Ball(k1, .0095f * fat * r))); g.Add(Join(.004f * U, Limb(k1, k2, .0066f * fat * r, .0056f * fat * r), Ball(k2, .0078f * fat * r), Limb(k2, k3, .0060f * fat * r, .0042f * fat * r)));
        }
        return (Join(.004f * U, f.ToArray()), Join(0, g.ToArray())); static float Mix(float a, float b, float t) => a + (b - a) * t;
    }

    // ───── まとめて並べる ─────
    /// <summary>左右の同じ部品。形は左側に作り、右は写す。面も画像も 1 つ分で済む。</summary>
    public static List<Copy> Pair(string bone) => new() { new Copy { Bone = bone + "_l" }, new Copy { Bone = bone + "_r", Mirror = true } };
    /// <summary>骨を全部並べる。skip に書いた部品（空白区切り）は置かない：skull jaw teeth eye spine ribs pelvis shoulder arm fore hand thigh shin foot。</summary>
    public void Add(Builder b, Stuff bone, string skip = "")
    {
        var no = skip.Split(' ').ToHashSet(); float r = Thick * U; var X = Vector3.UnitX; void Two(string name, string on, Shape s, float detail = 1) { b.Add(name, s, bone, on + "_l", 0, detail).Copies = Pair(on); }
        var dark = new Vector3(.055f, .042f, .034f); // 目の奥は、光が入らない暗い茶
        if (!no.Contains("skull")) { b.Add("skull", Skull().Size(S).Move(SkullAt), bone.Over(Stuffs.Flat(dark, .9f), s => Stuffs.Step(.004f, -.001f, s.Dist("hole")) * Stuffs.Step(.068f, .048f, (s.P.Z - SkullAt.Z) / S)), "head", .0034f * S, 1.6f); }
        if (!no.Contains("jaw")) b.Add("jaw", Jaw().Size(S).Move(SkullAt), bone, "jaw", 0, 1.7f);
        if (!no.Contains("teeth"))
        {
            var fang = Stuffs.Fang(new(.80f, .73f, .56f), new(.46f, .34f, .20f), .016f); foreach (int up in new[] { 1, 0 }) { var p = b.Add(up == 1 ? "teethup" : "teethlow", Tooth().Size(S), fang, up == 1 ? "head" : "jaw", .0012f * S, 1); p.Copies = new(); p.Max = 20; int n = up == 1 ? 12 : 11; for (int i = 0; i < n; i++) { float a = (i - (n - 1) / 2f) / (n / 2f) * 1.28f, w = up == 1 ? 1 : .93f; if (up == 0 && i == 7) continue; /* 1 本抜けている */ var at = At(.0290f * w * Sin(a), up == 1 ? -.0700f : -.0975f, .0365f + .0355f * w * Cos(a)); p.Copies.Add(new Copy { At = at, Q = Frame(new(.04f * Sin(i * 7.7f), up == 1 ? -1 : 1, .04f * Sin(i * 3.1f)), new(Sin(a) * 1.3f, 0, Cos(a))), Scale = .92f + .16f * Abs(Sin(i * 5.3f)), Bone = up == 1 ? "head" : "jaw" }); } }
        }
        if (!no.Contains("eye") && Glow > 0) foreach (int s in new[] { 1, -1 }) { var c = At(.0300f * s, -.004f, .040f); b.Add("eye", Ball(c, .0066f * S), new Stuff { Paint = q => { float k = Stuffs.Step(1.0f, .15f, Vector2.Distance(new(q.P.X, q.P.Y), new(c.X, c.Y)) / (.0068f * S)); return new(Stuffs.Mix(dark * .6f, Stuffs.Mix(Eye, Vector3.One, .3f * k), k * k), .5f, 1, .5f, Glow * k * k); } }, "head", .0016f * S, .7f).Shade = false; }
        if (!no.Contains("spine"))
        {
            // 首・胸・腰で大きさを変えながら、線に沿って等間隔に積む
            var p = b.Add("spine", Vertebra().Size(r * .92f), bone, "pelvis spine chest neck", 0, .8f); p.Copies = new(); float x = .36f; while (x < 3.90f) { float size = x < 1 ? 1.18f : x < 3 ? 1.12f - .16f * (x - 1) : .84f - .06f * (x - 3); p.Copies.Add(new Copy { At = Spine(x), Q = Frame(Spine(x + .05f) - Spine(x - .05f), Vector3.UnitZ), Scale = size }); float want = .0335f * size * U, go = 0; while (go < want && x < 4) { go += Vector3.Distance(Spine(x), Spine(x + .02f)); x += .02f; } }
            (p.Copies[0], p.Copies[3]) = (p.Copies[3], p.Copies[0]); // 影は先頭の 1 個で焼く。骨盤のそばの物だと、全部が暗くなる
        }
        if (!no.Contains("ribs")) b.Add("ribs", Ribs(), bone, "chest", 0, 1); if (!no.Contains("pelvis")) b.Add("pelvis", Pelvis(), bone, "pelvis", .0044f * U, 1); if (!no.Contains("shoulder")) Two("shoulder", "clav", Shoulder(), 1);
        Vector3 S0 = J.Shoulder, E = J.Elbow, W = J.Wrist, H = J.Hip, K = J.Knee, A = J.Ankle; var arm = Vector3.Normalize(Vector3.Cross(E - S0, Vector3.UnitZ));
        if (!no.Contains("arm")) Two("arm", "arm", Join(.012f * U, Long(S0 + new Vector3(.004f, -.004f, 0) * U, E, .0112f * r, .017f * r, .0150f * r, arm), Ball(S0 + new Vector3(-.004f, .003f, 0) * U, .0225f * r)), 1);
        if (!no.Contains("fore")) { var u = Vector3.Normalize(E - W); Two("fore", "fore", Join(.004f * U, Long(E + u * .012f * U - Vector3.UnitZ * .010f * U, W - Vector3.UnitZ * .013f * U, .0076f * r, .0135f * r, .0088f * r, arm, new Vector3(0, 0, -.010f) * U), Long(E - u * .024f * U + Vector3.UnitZ * .011f * U, W + Vector3.UnitZ * .010f * U, .0078f * r, .0105f * r, .0125f * r, arm, new Vector3(.008f, 0, .012f) * U)), 1); }
        if (!no.Contains("hand")) Two("hand", "hand", Fist(), 1.1f);
        if (!no.Contains("thigh")) { var top = H + new Vector3(.042f, -.020f, -.004f) * U; Two("thigh", "thigh", Join(.012f * U, Long(top - new Vector3(0, .03f, 0) * U, K + new Vector3(0, .012f, -.004f) * U, .0138f * r, .017f * r, .0215f * r, X, new Vector3(.006f, 0, .012f) * U), Ball(H, .0245f * r), Limb(H, top, .0145f * r, .017f * r), Ball(top + new Vector3(.010f, .010f, -.006f) * U, .0165f * r)), 1); }
        if (!no.Contains("shin")) Two("shin", "shin", Join(.004f * U, Long(K - new Vector3(.004f, .022f, 0) * U, A + new Vector3(-.004f, .018f, 0) * U, .0122f * r, .0205f * r, .0145f * r, X, new Vector3(0, 0, .006f) * U), Long(K + new Vector3(.026f, -.050f, -.012f) * U, A + new Vector3(.020f, .008f, -.006f) * U, .0062f * r, .0085f * r, .0095f * r, Vector3.UnitZ), Egg(K + new Vector3(0, .004f, .030f) * U, new Vector3(.0175f, .019f, .0105f) * r)), 1);
        if (!no.Contains("foot")) { var (f, t) = Foot(); if (b.Rig["toe_l"] >= 0) { Two("foot", "foot", f, .9f); Two("toes", "toe", t, .9f); } else Two("foot", "foot", Join(0, f, t), .9f); }
    }

    // ───── 骸骨らしい動きの味付け ─────
    /// <summary>あごを鳴らす・盾が震える・足が着くたび骨がずれる・打たれると骨がずれて元へかみ合う。j.Extra に入れる。power は大きさの倍率。</summary>
    public static Action<Pose, string, float, float> Rattle(Rig rig, float power = 1)
    {
        int head = rig["head"], jaw = rig["jaw"], cl = rig["clav_l"], cr = rig["clav_r"], hl = rig["held_l"], neck = rig["neck"], spine = rig["spine"]; float u = rig.B[head].Pos.Y / 1.7f * power; const float D = PI / 180;
        return (p, n, k, t) =>
        {
            float w = 2 * PI * k; void Move(int b, float x, float y, float z) { if (b >= 0) p.T[b] += new Vector3(x, y, z) * u; } void Turn(int b, Vector3 a, float deg) { if (b >= 0) p.R[b] = Quaternion.Normalize(p.R[b] * Quaternion.CreateFromAxisAngle(a, deg * power * D)); }
            if (n == "Idle") { float on = Stuffs.Step(.50f, .56f, k) * Stuffs.Step(.80f, .72f, k); Turn(jaw, Vector3.UnitX, 7 * on * Abs(Sin(w * 11))); Turn(hl, Vector3.UnitZ, .9f * Sin(w * 13) * (.5f + .5f * Sin(w - 1)) + .5f * Sin(w * 7)); Turn(hl, Vector3.UnitY, .7f * Sin(w * 9)); Move(head, 0, .0015f * on * Sin(w * 22), 0); }
            if (n == "Walk") { float hit = Exp(-9 * (2 * k % 1)) * Stuffs.Step(1, .8f, 2 * k % 1), s = Stuffs.Step(0, .07f, 2 * k % 1) * hit; Move(head, 0, -.010f * s, .004f * s); Move(cl, .003f * s, -.009f * s, 0); Move(cr, -.003f * s, -.009f * s, 0); Turn(jaw, Vector3.UnitX, 9 * s); Turn(hl, Vector3.UnitX, 2.5f * s); }
            if (n == "Hurt") { float a = Stuffs.Step(0, .07f, t) * Stuffs.Step(.27f, .13f, t), b = Stuffs.Step(.20f, .25f, t) * Stuffs.Step(.33f, .26f, t); /* ずれて、かみ合う時に少し行き過ぎる */ Move(neck, -.012f * a, .006f * a, -.018f * a); Move(head, -.026f * a + .008f * b, .020f * a - .004f * b, -.024f * a + .008f * b); Turn(jaw, Vector3.UnitX, 16 * a); Move(jaw, .008f * a, -.012f * a, 0); Move(spine, .016f * a - .004f * b, 0, -.020f * a + .005f * b); Move(cl, .020f * a, .012f * a, .010f * a); Move(cr, -.024f * a, .016f * a, -.010f * a); }
        };
    }
}
