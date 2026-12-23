using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>アナコンダル（035）。水色の太い体に、深い緑の斑点が背に 1 列並ぶ大蛇。頭は平たく、目は暗い帯の中の切れ長のくぼみ。</summary>
public static class Anacondal
{
    // まっすぐ伸ばした体の軸。z=0 が首の付け根、頭が +Z。胴の太さは元の絵のとおり、長さの 1/10 まで太くする
    const float Y = .172f, Skull = 1.10f, Tail = -2.15f, K = 1.16f, Nose = Skull + .50f * K; const int Around = 46, Halves = 700; // K は頭の大きさ
    static readonly float[] Rz = { Tail, -2.07f, -1.95f, -1.6f, -1.2f, -.8f, -.4f, 0, .45f, .85f, Skull, 1.3f }, Rr = { .008f, .030f, .054f, .108f, .160f, .188f, .186f, .164f, .141f, .128f, .124f, .110f };
    /// <summary>間隔がばらばらの点を、なめらかにつないで読む。</summary>
    static float Line(float[] x, float[] y, float a)
    {
        if (a <= x[0]) return y[0]; if (a >= x[^1]) return y[^1]; int i = 0; while (a > x[i + 1]) i++;
        float Slope(int k) => k <= 0 || k >= x.Length - 1 ? 0 : (y[k + 1] - y[k - 1]) / (x[k + 1] - x[k - 1]);
        float h = x[i + 1] - x[i], t = (a - x[i]) / h, u = t * t, v = u * t; return (2 * v - 3 * u + 1) * y[i] + (v - 2 * u + t) * h * Slope(i) + (3 * u - 2 * v) * y[i + 1] + (v - u) * h * Slope(i + 1);
    }
    static float R(float z) => Line(Rz, Rr, z);
    /// <summary>口の合わせ目の高さ。横で下がり、奥で上がる。前から見ると、への字になる。</summary>
    static float Lip(float z) => Y + K * Line(new[] { 0f, .08f, .16f, .27f, .38f, .50f }, new[] { .010f, .004f, -.016f, -.033f, -.027f, -.014f }, (z - Skull) / K);
    // うろこの並び。1 周の枚数は、細い尾では段ごとに減らす。同じ枚数のままだと、1 枚が画像の数点になって毛羽立って見える。縦の間隔は 1 枚の幅に合わせる。Long が縦横の比
    static int Ring(float r) => r > .108f ? Around : Math.Max(10, 4 + 6 * (int)MathF.Round((2 * PI * r / (.0148f * Pow(Max(.004f, r) / .108f, .35f)) - 4) / 6));
    const float Long = 1.45f; static readonly float[] Rows = Count();
    static float[] Count() { const int n = 500; float d = (Nose - Tail) / n; var a = new float[n + 1]; for (int i = 0; i < n; i++) a[i + 1] = a[i] + d / (Wide(Tail + (i + .5f) * d) * Long); return a; }
    static float Wide(float z) { float r = Max(.008f, R(z)); return 2 * PI * r / Ring(r); }
    /// <summary>半段ごとの、1 周の枚数。</summary>
    static readonly int[] Rings = Enumerable.Range(0, Halves).Select(m => { int i = 0; while (i < 500 && Rows[i] < m * .5f) i++; return Ring(Max(.008f, R(Tail + (Nose - Tail) * i / 500))); }).ToArray();
    static float Row(float z) { float x = Math.Clamp((z - Tail) / (Nose - Tail) * 500, 0, 499.9f); int i = (int)x; return Rows[i] + (Rows[i + 1] - Rows[i]) * (x - i); }

    static Vector3 H(float x, float y, float z) => new(x * K, Y + y * K, Skull + z * K);

    // ───── 口 ─────
    // 頭とあごは 1 枚の皮。口を Gape 度開けた形で面を張り、骨で閉じる。閉じた形で作ると、くちびるの細いすき間が格子でつぶれる。
    // 別の部品にすると、口の角から喉へ切れ目が見える
    const float Gape = 11; static readonly Vector3 Hinge = new(0, Lip(Skull + .075f * K), Skull + .075f * K);
    static Vector3 Swing(Vector3 p, float deg) => Hinge + Vector3.Transform(p - Hinge, Quaternion.CreateFromAxisAngle(Vector3.UnitX, deg * PI / 180));
    /// <summary>あごの骨に付く割合。口の前では上下にきっぱり分け、喉と口の角ではなだらかに混ぜる。</summary>
    static float Jaw(Vector3 p)
    {
        float y = p.Y - Hinge.Y, z = p.Z - Hinge.Z, soft = Mix(.018f, .0006f, Step(.012f, .085f, z)), gap = z <= 0 ? 0 : Lip(p.Z) - Hinge.Y - z * Tan(Gape / 2 * PI / 180);
        return Step(soft, -soft, y - gap) * (y > 0 ? 1 : Step(-168, -78, Atan2(y, z) * 180 / PI));
    }
    /// <summary>張った形の点を、口を閉じた形へ戻す。形も模様も、閉じた形で書く。</summary>
    static Vector3 Shut(Vector3 p) => p.Z < Skull - .08f ? p : Swing(p, -Gape * Jaw(p) * Step(Skull - .06f, Skull + .06f, p.Z));
    static Shape Open(Shape full)
    {
        const float k = .010f; float back = Hinge.Z + .025f * K; var f = full.F;
        var r = Custom(p =>
        {
            if (p.Z < Skull - .08f) return f(p); var q = Swing(p, -Gape); float y = Hinge.Y - p.Y;
            float up = Max(Sdf.SMax(f(p), Lip(p.Z) - p.Y, k), Hinge.Z - p.Z), low = Max(Sdf.SMax(f(q), q.Y - Lip(q.Z), k), Hinge.Z + .2f * Max(0, y) - p.Z); return Min(Max(f(Shut(p)), p.Z - back), Min(up, low));
        }, full.Lo with { Y = full.Lo.Y - .14f }, full.Hi, .03f);
        foreach (var (n, t) in full.Tags) r.Tags[n] = t; return r;
    }
    static Stuff Closed(Stuff a) => new() { Height = s => { var p = s.P; s.P = Shut(p); float h = a.Height(s); s.P = p; return h; }, Paint = s => { var p = s.P; s.P = Shut(p); var t = a.Paint(s); s.P = p; return t; } };

    // ───── 目 ─────
    static readonly Vector3 Eye = H(.0800f, .038f, .268f), Look = Vector3.Normalize(new(1, -.02f, .62f)), Ex = Vector3.Normalize(Vector3.Cross(Vector3.UnitY, Look)), Ey = Vector3.Cross(Look, Ex); const float EyeR = .0200f * K, Lid = EyeR * 1.24f;
    /// <summary>目の中心から見た角度（横は後ろが正、縦は上が正）と、中心からの距離。</summary>
    static (float az, float el, float d) FromEye(Vector3 p) { p.X = Abs(p.X); var v = p - Eye; float d = Max(1e-4f, v.Length()); return (Atan2(Vector3.Dot(v, Ex), Vector3.Dot(v, Look)), Asin(Math.Clamp(Vector3.Dot(v, Ey) / d, -1, 1)), d); }
    /// <summary>まぶたのすき間。正が開いた所（角度）。前下がりで横長、上のまぶたの方が深くかぶる。</summary>
    static float Slit(float az, float el) => .36f * (1 - az * az / 1.25f) - Abs(el + .07f - .20f * az);

    public static Creature Make(int size)
    {
        var s = new Serpent
        {
            Weight = .45f, Strike = .48f, StrikeY = .62f, IdleSec = 3.8f, Cycle = .70f, Amp = .29f, TongueOut = .20f, At = new(.46f, -.10f), Belly = 150, Cheek = 70, JawOpen = 56, Lift = new[] { 0f, 0, 0, 0, 0, 0, .02f, .15f },
            Rest = new[] { 22f, 50, 88, 118, 106, 68, 30, 2, -20 }, Slack = new[] { 34f, 70, 96, 74, 22, -22, -16, 26, 58 }
        };
        var rig = new Rig(); rig.Add("root", null, default); var neck = s.Bones(rig, Y, 0, Tail, 13, Skull, 7, Nose, R); neck.JawBind = Gape;
        neck.Pitch = new[] { 4f, 31, 58, 70, 52, 20, -4 }; neck.Yaw = new[] { 20f, -4, -22, -14 }; neck.Face = new(-10, -2, 0); neck.Fall = -58; neck.WalkPitch = new[] { 4f, 22, 44, 50, 34, 12, 0 };
        rig.Add("jaw", "head", Hinge, .05f, Swing(H(0, -.04f, .48f), Gape)); rig.Add("tongue0", "head", H(0, -.020f, .20f), .02f); rig.Add("tongue1", "tongue0", H(0, -.020f, .33f), .02f, H(0, -.020f, .46f));
        var b = new Builder("Anacondal", rig, 19000) { AoSize = .14f };

        // 胴：背は丸く、腹は平ら。背骨の筋をわずかに立てる
        var tube = Custom(p => { float y = p.Y - Y, r = R(p.Z), end = Tail + Rr[0] - p.Z; if (end > 0) return Sqrt(p.X * p.X + y * y + end * end) - Rr[0]; float a = Atan2(p.X, y), c = Cos(a), k = 1 - .10f * Step(-.45f, -1, c) + .035f * Step(.86f, 1, c) + .02f * Sin(a) * Sin(a); return (Sqrt(p.X * p.X + y * y) - r * k) * .95f; }, new(-.21f, Y - .21f, Tail), new(.21f, Y + .21f, Skull + .16f), .1f).And(Box(new(0, Y, (Tail + Skull + .14f) / 2), new(1, 1, (Skull + .14f - Tail) / 2)), .02f);
        Shape E(float x, float y, float z, float rx, float ry, float rz) => Egg(H(x, y, z), new Vector3(rx, ry, rz) * K); // 頭の部品は、頭の付け根からの位置で書く
        // 頭：平たい三角。後ろであごの筋が張り、目の上に骨のひさしが出る
        var full = Join(.05f, tube, E(0, .030f, .13f, .118f, .074f, .19f), E(.082f, -.006f, .10f, .072f, .072f, .125f).Both(), E(0, .008f, .33f, .080f, .050f, .17f), E(0, .002f, .435f, .060f, .040f, .066f), E(0, -.040f, .25f, .090f, .040f, .215f), E(0, -.040f, .42f, .050f, .026f, .058f));
        // 眉は 1 本ずつ溶かす。管にまとめてから溶かすと、継ぎ目ごとに筋が出る（KIT_snake.md）
        foreach (var (p, q, a, c) in new[] { (H(.036f, .040f, .410f), H(.070f, .058f, .330f), .012f, .020f), (H(.070f, .058f, .330f), H(.101f, .073f, .245f), .020f, .024f), (H(.101f, .073f, .245f), H(.106f, .062f, .14f), .024f, .020f) }) full = full.Add(Limb(p, q, a, c).Both(), .028f);
        full = full.Add(E(.070f, -.014f, .345f, .030f, .018f, .085f).Both(), .02f);
        // 目のくぼみ：元の絵の黒い横長の穴。切れ長に、前下がりに掘り、中にまぶたを置く
        var hollow = Egg(default, new Vector3(.024f, .0185f, .054f) * K).Turn(Vector3.UnitX, 15).Turn(Vector3.UnitY, 21).Move(H(.101f, .040f, .264f)).Both().Tag("eye");
        var lids = Custom(p => { var (az, el, d) = FromEye(p); return Max(d - Lid, Slit(az, el) * d * .8f); }, Eye - new Vector3(Lid), Eye + new Vector3(Lid), .012f); var both = Custom(p => lids.F(p with { X = Abs(p.X) }), lids.Lo with { X = -lids.Hi.X }, lids.Hi, .012f);
        full = full.Cut(hollow, .010f).Add(both, .008f); full.Tags["nose"] = Egg(default, new(.0055f, .0050f, .0105f)).Turn(Vector3.UnitY, 30).Move(H(.036f, .027f, .474f)).Both().F; // 鼻の穴は小さく、削ると角ばるので、画像で掘る
        full = full.Bump(.006f, p => .006f * Sdf.Noise(p * new Vector3(9, 9, 5)) + .0022f * Sdf.Noise(p * 26));
        full = full.Tag("skin"); // 口の空洞は外の皮から 7mm 内側まで広げる。ふちが広いと、くちびるの切り口が板に見える
        var mouth = Join(.02f, E(0, -.018f, .27f, .125f, .030f, .17f), E(0, -.018f, .39f, .080f, .024f, .13f)).And(Custom(p => full.F(p) + .007f, full.Lo, full.Hi), .008f).Tag("mouth");

        // 首と頭のなめらかな割り当てのうち、頭の分をあごと分ける
        var hold = s.Along(); int hd = rig["head"], jw = rig["jaw"]; b.Add("body", Open(full.Cut(mouth, .006f)), Closed(Hide()), "*", .0048f).Weight = p => { float j = Jaw(p); return hold(p).SelectMany(x => x.bone == hd ? new[] { (hd, x.w * (1 - j)), (jw, x.w * j) } : new[] { (x.bone, x.w) }).Where(x => x.Item2 > .001f).ToList(); };
        b.Focus(H(0, -.03f, .27f), .33f, 2.1f); b.Focus(new(0, Y, Tail + .16f), .26f, 1.6f);

        // 目：まぶたの奥の、縦に細い暗い黄緑の目。光るのは瞳のまわりだけ
        foreach (int e in new[] { -1, 1 })
        {
            var at = Eye with { X = Eye.X * e }; b.Eye("eye", at, EyeR, Look with { X = Look.X * e }, default, "head").Max = 320;
            b.Pieces[^1].Stuff = new Stuff { Paint = q => { var d = Vector3.Normalize(q.P - at); d.X *= e; float u = Vector3.Dot(d, Ex), v = Vector3.Dot(d, Ey), a = Sqrt(u * u + v * v), ray = Sdf.Noise(new(Atan2(v, u) * 6, a * 3, 3)), pupil = Step(1.1f, .85f, Sqrt(u * u * 12 + v * v * .9f) / .42f); var c = Mix(new Vector3(.42f, .44f, .10f), new(.07f, .09f, .03f), a * 1.15f - .1f + .3f * ray); return new(Mix(c, new(.02f, .018f, .02f), pupil), .12f, 1, .4f, .16f * Step(.62f, .20f, a) * (1 - pupil)); } };
        }
        // 牙：前に長い 2 本、奥へ短く、どれも後ろへ反る。下の牙は、開けて作ったあごに合わせて回す
        float Side(float t) => (t < .5f ? -1 : 1) * Abs(2 * t - 1); Vector3 Line(float t, float y) { float a = Side(t), m = Abs(a), z = .448f - .27f * Pow(m, 1.25f); return H(Sign(a) * (.022f + .058f * m), 0, z) with { Y = Lip(Skull + z * K) + y }; }
        void Fangs(string name, string bone, float y, float dz, float dir, float len, float r, float front, float curve) { b.Teeth(name, 12, t => Line(t, y) + new Vector3(0, 0, dz), t => new(Side(t) * .11f, dir, -.28f), _ => new(0, .3f, 1), len, r, bone, t => Abs(Side(t)) < .12f ? front : 1 - .15f * Abs(Side(t)), null, curve); b.Pieces[^1].Stuff = Tooth(len); b.Pieces[^1].Max = 70; b.Pieces[^1].Detail = 2.2f; }
        Fangs("fang", "head", .013f, 0, -1, .036f, .0080f, 1.85f, -.34f); Fangs("fang_low", "jaw", -.012f, -.012f, 1, .030f, .0062f, 1.45f, -.30f);
        foreach (var c in b.Pieces[^1].Copies) { c.At = Swing(c.At, Gape); c.Q = Quaternion.CreateFromAxisAngle(Vector3.UnitX, Gape * PI / 180) * c.Q; }
        // 舌：先が二またに分かれる。閉じた口の中に寝ていて、口を細く開けて出す
        var tongue = Tube((H(0, -.020f, .19f), .0145f), (H(0, -.020f, .30f), .0135f), (H(0, -.020f, .385f), .0105f)).Add(Horn(H(.003f, -.020f, .378f), H(.007f, -.020f, .42f), H(.021f, -.017f, .462f), .0088f, .6f).Both(), .006f).Stretch(new(1, .6f, 1), H(0, -.020f, 0));
        b.Add("tongue", tongue, new Stuff { Paint = q => new(Mix(new Vector3(.34f, .08f, .13f), new(.22f, .05f, .10f), Step(Skull + .30f * K, Skull + .42f * K, q.P.Z)) * (.9f + .3f * q.Noise(.01f)), .26f, 1, .6f) }, "tongue*", .0028f, 1);
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("Anacondal", r, m)));
    }

    /// <summary>牙。茶色は根元だけ。暗い口の中で、先が明るく見えるようにする。</summary>
    static Stuff Tooth(float len) => new() { Paint = s => { float k = s.P.Y / len; var c = Mix(new Vector3(.36f, .25f, .17f), new(.86f, .82f, .70f), Step(-.12f, .24f, k + .10f * s.Noise(len * .2f))); return new(c * (.93f + .12f * Streak(s.P, Vector3.UnitY, len * .06f, len, 1)), .27f, 1, .45f); } };
    static Texel Meat(Spot s) { var c = Mix(new Vector3(.40f, .13f, .20f), new(.15f, .04f, .10f), .45f + .7f * s.Fbm(.05f, 3, 4) + .5f * (1 - s.Ao)); c = Mix(c, new(.50f, .20f, .24f), Veins(s.P, .03f, 6, 2) * .4f); return new(c, .36f + .1f * s.Noise(.01f), 1, .7f); }

    /// <summary>うろこ。体に巻いた細長い菱形で、尾の側が次のうろこへかぶさる。背は細かく、わきと腹へ向けて大きい。頭は不ぞろいの小さな板、腹は横長の板。</summary>
    static Stuff Hide()
    {
        const float Dense = .20f; // 背で細かく、腹で大きくする割合
        // 1 枚の中の位置。1 段ごとに半分ずらして並べ、頭の側の段から順に「丸くとがった先」の内かを見る。だから境は直線の格子にならない。
        // tail は尾の側ほど大きい（およそ -.4〜.6）。rim は自分の縁まで、over は上にかぶさる 1 枚の縁からの近さ。at は 1 枚の真ん中（模様の境を、うろこの形に沿わせるのに使う）
        static (float tail, float across, float rim, float over, float id, Vector3 at, float wide) Scale(Vector3 p)
        {
            float r = Max(.008f, R(p.Z)), wide = Wide(p.Z), th = Atan2(p.X, p.Y - Y), turn = (th + Dense * Sin(th)) / (2 * PI), b = Row(p.Z), over = 9; int m = (int)Floor(2 * b) + 2;
            for (; ; m--)
            {
                int n = Rings[Math.Clamp(m, 0, Halves - 1)]; float a = turn * n, half = (m & 1) * .5f, i = MathF.Round(a - half), x = a - half - i, y = m * .5f - b, rim = .58f - 1.1f * Pow(Abs(x), 1.7f) - y; if (rim < 0) { over = Min(over, -rim); continue; }
                float h = Sin((i + 4 * n) % n * 12.9f + (m & 1023) * 78.2f) * 437.6f, w = (i + half) / n * 2 * PI, t = w - Dense * Sin(w - Dense * Sin(w)); return (y, x, rim, over, h - Floor(h), new(Sin(t) * r, Y + Cos(t) * r, p.Z + (y - .15f) * wide * Long), wide);
            }
        }
        // 頭の板。鼻先と額の真ん中は大きく左右対称、ほおと後頭部は小さい
        static (float d, float r) Grain(Vector3 p) { float x = Abs(p.X) / K, y = (p.Y - Y) / K, z = (p.Z - Skull) / K; x = x < .045f ? x / 1.8f : x - .020f; z = z < .15f ? z : .15f + (z - .15f) / 1.65f; var (a, b, _, id) = Cells(new Vector3(x, y / 1.15f, z) * K / .0165f, .55f); return ((b - a) * 1.25f, id); }
        static float Faint(Spot s) => .35f + .65f * Step(-.25f, .30f, s.Noise(.045f, 5)); // 板の境は所々で薄くする
        static float Head(Vector3 p) => Step(-.012f, .012f, p.Z - Skull + .11f * (Grain(p).r - .5f)); // 頭の板と胴のうろこは、板 1 枚ごとに入り交じる
        static float Cosine(Vector3 p) { float y = p.Y - Y; return y / Max(.001f, Sqrt(p.X * p.X + y * y)); }
        // 腹の板。端は、わきのうろこ 1 枚ごとに入り交じる。t は尾の側の縁が 0、頭の側が 1。id は板ごとの乱数
        static float Under(Vector3 p, Vector3 at, float id) => Step(-.70f, -.735f, Mix(Cosine(p), Cosine(at), .8f) + .16f * (id - .5f)) * (1 - Head(p));
        static (float t, float id) Plate(Vector3 p) { float x = p.X / Max(.008f, R(p.Z)), t = Row(p.Z) + .45f * x * x, n = Floor(t), h = Sin(n * 12.9f) * 437.6f; return (t - n, h - Floor(h)); }
        static float Lips(Spot s) => Head(s.P) * Step(1.15f, .95f, Abs(s.P.Y - Lip(s.P.Z)) / LipHalf(s.P.Z)) * Step(Skull + .10f, Skull + .16f, s.P.Z);
        static float LipAt(float z) => z / .036f + .12f * Sin(z * 71) + .07f * Sin(z * 139); // くちびるの板の番号。長さをそろえると、映画のフィルムに見える
        static float LipHalf(float z) { float t = LipAt(z); return .0205f + .0035f * Abs(Sin(PI * t)); }
        static float Seam(Spot s) { float t = LipAt(s.P.Z), d = Abs(t - Floor(t) - .5f); return Max(Step(.43f, .49f, d), Step(.0035f, .001f, Abs(Abs(s.P.Y - Lip(s.P.Z)) - LipHalf(s.P.Z)))) * Faint(s); }
        static float Pit(Spot s) { float t = LipAt(s.P.Z), n = Floor(t), h = Sin(n * 47.3f) * 437.6f; h -= Floor(h); float d = (t - n - .5f) * .036f, y = s.P.Y - Lip(s.P.Z) - .0125f, w = (.0055f + .0035f * h) * Step(Skull + .33f * K, Skull + .42f * K, s.P.Z); return w < .004f ? 0 : Step(1.15f, .5f, Sqrt(d * d / (w * w) + y * y / (w * w * .2f))); }
        // くちびるの切り口（外の皮より内側）。ここには頭の板もくちびるの板も描かず、歯ぐきにする
        static float Gum(Spot s) => Step(-.0012f, -.0042f, s.Dist("skin"));
        // 目を通る暗い帯：元の絵で、頭の横に黒く抜けた所
        static float Band(Spot s, float id) { float hz = (s.P.Z - Skull) / K, hy = (s.P.Y - Y) / K, line = Line(new[] { .02f, .12f, .262f, .36f, .47f }, new[] { .014f, .022f, .040f, .032f, .022f }, hz), half = Line(new[] { .02f, .14f, .25f, .33f, .46f }, new[] { .008f, .018f, .021f, .013f, .003f }, hz) * (1 + .4f * s.Noise(.02f) + .4f * (id - .5f)); return Step(half + .003f, half - .002f, Abs(hy - line)) * Step(.0f, .06f, hz + .05f * (id - .5f)) * Step(.47f, .44f, hz) * Step(.018f, .034f, Abs(s.P.X)) * Head(s.P); }
        static float Fine(Vector3 p) => Step(Tail + .02f, Tail + .15f, p.Z); // 尾の先では、うろこを弱めてなめらかにする
        // まぶた：目のまわりを囲む小さなうろこの輪
        static (float on, float line) Brow(Vector3 p) { var (az, el, d) = FromEye(p); if (d > Lid * 1.25f) return (0, 0); float a = Atan2(el, az) * 18 / (2 * PI), x = Abs(a - Floor(a) - .5f); return (Step(1.20f, 1.06f, d / Lid), Max(Step(.36f, .48f, x), Step(1.02f, 1.10f, d / Lid))); }
        // 古い傷：体の面に沿った、浅い筋
        static float Scars(Vector3 p)
        {
            float th = Atan2(p.X, p.Y - Y), r = R(p.Z), m = 0; foreach (var (z, a, dz, da) in new[] { (.62f, .95f, .10f, .09f), (.57f, .99f, .08f, .07f), (-.33f, 1.05f, .13f, -.10f), (-.40f, .98f, .09f, -.06f), (-.95f, -.8f, -.10f, .12f), (.20f, -1.0f, .07f, .11f), (-1.35f, .7f, .10f, .05f) })
            { var v = new Vector2(p.Z - z, (th - a) * r); var e = new Vector2(dz, da); float t = Math.Clamp(Vector2.Dot(v, e) / e.LengthSquared(), 0, 1), w = .0065f * (1 - (2 * t - 1) * (2 * t - 1)) + .001f; m = Max(m, Step(w, w * .4f, (v - e * t).Length() + .002f * Sdf.Noise(p * 90))); } return m;
        }
        return new()
        {
            Height = s =>
            {
                if (s.Dist("mouth") < .003f) return .0011f * s.Noise(.024f); var k = Scale(s.P); float head = Head(s.P), belly = Under(s.P, k.at, k.id), lips = Lips(s), h = 0;
                if (head < 1 && belly < 1) { h += (1 - head) * (1 - belly) * Mix(.3f, 1, Fine(s.P)) * k.wide * (.30f * k.tail - .10f * Step(.10f, 0, k.rim) - .30f * k.across * k.across) * (1 - .6f * Scars(s.P)); }
                if (belly > 0) { float t = Plate(s.P).t; h += belly * .16f * k.wide * Long * (Step(0, .10f, t) - .85f * t); }
                if (head > 0) { var (lid, line) = Brow(s.P); h += head * (1 - lips) * (1 - lid) * .0021f * Mix(1, .4f, Band(s, Grain(s.P).r)) * Faint(s) * Step(.02f, .26f, Grain(s.P).d) - lid * .0013f * line - lips * (.0018f * Seam(s) + .0036f * Pit(s)) - .004f * s.Near("nose", .003f); }
                return h * (1 - Gum(s)) + .0006f * s.Noise(.004f, 2);
            },
            Paint = s =>
            {
                var m = Meat(s); float lit = Step(Skull + .10f * K, Skull + .24f * K, s.P.Z), flesh = Step(.005f, .001f, s.Dist("mouth")), gum = Gum(s); m = m with { Color = m.Color * (.15f + .85f * lit), Rough = Mix(.7f, m.Rough, lit) }; if (flesh >= 1) return m; // 奥は暗い
                var k = Scale(s.P); var g = Grain(s.P); var (pt, pid) = Plate(s.P); float head = Head(s.P), belly = Under(s.P, k.at, k.id), lips = Lips(s), fine = Fine(s.P), big = s.Fbm(.30f, 3, 1), mid = s.Fbm(.05f, 3, 2), id = head > .5f ? g.r : belly > .5f ? pid : k.id; var q = head > .5f ? s.P : Vector3.Lerp(s.P, k.at, .7f * (1 - belly)); float cq = Cosine(q), band = Band(s, id);
                // 地の色：背は水色、わきは明るい水色、腹は白っぽい青。境はうろこごとにずれる
                Vector3 back = new(.23f, .39f, .59f), side = new(.34f, .53f, .76f), pale = new(.55f, .65f, .72f), green = new(.12f, .175f, .040f), dark = new(.030f, .050f, .060f);
                var t = Mix(side, back, Step(.15f, .95f, cq + .4f * big)); t = Mix(t, pale, Step(-.40f, -.74f, cq + .25f * big + .22f * (id - .5f)) * .85f);
                // 斑点：背の真ん中に 1 列。縁の黒はうろこごとに濃さが違い、所々で切れる。わきには薄く小さな斑
                float r = R(q.Z), size = Math.Clamp(r / .17f, .35f, 1.05f), broad = Mix(1, 1.28f, Step(0, .30f, q.Z)), th = Atan2(q.X, q.Y - Y), row = (Skull - .13f - q.Z) / .365f, z0 = MathF.Round(Math.Clamp(row, 0, 7)), z1 = Floor(Math.Clamp(row, 0, 6.9f)) + .5f; float Spot(float dz, float across, float rz, float rx) => Sqrt(dz * dz / (rz * rz) + across * across / (rx * rx)) / (1 + .20f * Sdf.Noise(q * 13) + .10f * Sdf.Noise(q * 31));
                float d1 = Spot((row - z0) * .365f, th * r, .108f * size, .098f * size * broad), d2 = Spot((row - z1) * .365f, (Abs(th) - 1.45f) * r, .042f * size, .036f * size), torn = Step(-.35f, .15f, Sdf.Noise(q * 17 + new Vector3(5)) + .5f * (id - .5f)), on1 = Step(1.04f, .96f, d1), ring1 = Step(1.18f + .22f * id, 1.10f + .20f * id, d1) * (1 - on1) * torn * (.45f + .40f * id), halo = Step(1.75f, 1.40f, d1) * (1 - on1 - ring1), on2 = Step(1.06f, .9f, d2), ring2 = Step(1.5f, 1.25f, d2) * (1 - on2) * torn;
                t = Mix(t, side * 1.10f + new Vector3(.03f), halo * .4f); t = Mix(t, Mix(green, new(.19f, .26f, .07f), Step(.80f, .1f, d1) * .6f + .5f * mid + .3f * (id - .5f)), on1 * .95f); t = Mix(t, dark, ring1); t = Mix(t, Mix(green, new(.19f, .26f, .07f), .35f + .5f * mid + .3f * (id - .5f)), on2 * .90f); t = Mix(t, dark, ring2 * .4f);
                if (head > 0)
                {
                    t = Mix(t, back * .88f, head * Step(.4f, .9f, s.Up) * .3f); t = Mix(t, pale, lips * .40f * Step(0, .004f, Abs(s.P.Y - Lip(s.P.Z)))); t = Mix(t, dark, lips * Pit(s) * .5f); t = Mix(t, dark * .75f, band * .93f); t = Mix(t, dark * .6f, s.Near("eye", .006f) * .45f); t = Mix(t, dark * .3f, s.Near("nose", .002f));
                    var (lid, seam) = Brow(s.P); t = Mix(t, Mix(new Vector3(.27f, .37f, .45f), dark, seam * .8f), lid * .95f); t = Mix(t, dark * .4f, Step(.0030f, .0010f, Abs(s.P.Y - Lip(s.P.Z))) * Step(Hinge.Z - .01f, Hinge.Z + .02f, s.P.Z) * .9f * (1 - gum)); // 口の合わせ目
                }
                // うろこ 1 枚ごとの濃淡、かぶさった縁の下だけに落ちる影、縁の明るさ
                float body = (1 - head) * (1 - belly), gap = Mix(Step(.17f, .0f, k.over), Step(.13f, .02f, g.d) * .8f * Faint(s), head) * (1 - belly) * Mix(.25f, 1, fine); if (lips > .5f) gap = Seam(s); t *= belly > .5f ? .95f + .10f * pid : 1 + .36f * (id - .5f) * Mix(.35f, 1, fine); t = Mix(t, t * 1.25f + new Vector3(.03f, .035f, .04f), body * Step(.05f, .45f, k.tail) * Step(.02f, .10f, k.rim) * .55f); t = Mix(t, Mix(t * .34f, dark, .35f), gap * Mix(.55f, .45f, head));
                // 腹の板の重なり：後ろの縁は明るく、その下へもぐる次の板の前側にぼけた影が落ちる
                float under = Max(Step(.09f, .01f, pt) * .8f, Pow(Step(.62f, 1, pt), 1.6f) * .62f) * belly; t = Mix(t, t * 1.12f + new Vector3(.015f), belly * Step(.05f, .14f, pt) * Step(.42f, .16f, pt)); t = Mix(t, Mix(t * .34f, dark, .30f), under * .75f); gap = Max(gap, under);
                t *= 1 + .30f * big + .18f * mid; t = Mix(t, t * .35f, s.Cav * Mix(.50f, .22f, body) + (1 - s.Ao) * .55f);
                // 色あせ・古い傷・川底の泥
                float old = Step(.02f, .38f, s.Fbm(.22f, 4, 21) + .25f * (id - .5f)) * (1 - band), scar = Scars(s.P) * (1 - head), mud = belly * (.10f + .9f * under) * Step(-.15f, .5f, s.Fbm(.09f, 4, 9)) * .50f + (1 - belly) * (1 - .6f * head) * Step(.10f, .48f, s.Fbm(.16f, 4, 11) + .2f * gap) * .42f; t = Mix(t, new Vector3(Vector3.Dot(t, new(.3f, .5f, .2f))) * new Vector3(1.05f, 1.08f, 1.05f) + new Vector3(.015f), old * .42f); t = Mix(t, new(.46f, .43f, .42f), scar * .6f); mud *= 1 - band; t = Mix(t, new(.20f, .19f, .12f), mud);
                // 帯は光を返さない。うろこの粒が光ると、元の絵の黒い穴が白いざらつきに見える
                float rough = Mix(Math.Clamp(.36f + .12f * mid + .24f * gap + .08f * on1 + .10f * belly + .30f * mud + .15f * old, .22f, .85f), .74f, band), soft = Mix(.35f, .04f, band);
                var rim = Mix(new Vector3(.27f, .105f, .165f), new(.15f, .06f, .12f), .5f + .8f * s.Fbm(.03f, 3, 6)) * (1 - .5f * s.Cav) * (.30f + .70f * lit); t = Mix(t, Mix(rim, m.Color, flesh), Max(gum, flesh)); gum = Max(gum, flesh); return new(t, Mix(rough, .30f, gum), 1, Mix(soft, .6f, gum));
            }
        };
    }
}
