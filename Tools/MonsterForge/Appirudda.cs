using System.Numerics;
using static System.MathF;
using static MonsterForge.Sdf;

namespace MonsterForge;

/// <summary>アッピルッダ（「あっ、ヒルだ」）。血を吸ってふくれ、首をもたげて獲物を探す大きなヒル。床の吸盤から口の奥まで、ひと続きの筒で作る。</summary>
public static class Appirudda
{
    const float Tau = 2 * PI, Cell = .0929f;
    /// <summary>元絵のマス目（左上が 0,0）を実寸へ直す。元絵の左が正面（+Z）。</summary>
    static Vector3 At(float col, float row, float x = 0) => new(x, (14 - row) * Cell, (3.9f - col) * Cell);
    static float S(float a, float b, float x) => Smooth(a, b, x);
    static float Bell(float x) => Exp(-x * x);
    static Vector3 Mix(Vector3 a, Vector3 b, float t) => Vector3.Lerp(a, b, Math.Clamp(t, 0, 1));
    static Vector3 Rgb(int hex) => new Vector3(hex >> 16, hex >> 8 & 255, hex & 255) / 255;
    static float Cr(float a, float b, float c, float d, float t) => .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);

    // ---- 体の筒 ----
    // 口の吸盤の中心と向き。輪は（半径, 中心から前への距離）：外側のふち → 唇 → くぼみ → のど
    static readonly Vector3 Head = new(.04f, 1.160f, -.540f), Face = Vector3.Normalize(new(0, -.10f, 1)), Up = Vector3.Cross(Face, Vector3.UnitX);
    static readonly (float r, float d)[] Cup = { (.070f, 0), (.073f, .024f), (.087f, .046f), (.109f, .067f), (.129f, .087f), (.140f, .109f), (.139f, .131f), (.125f, .146f), (.105f, .140f), (.091f, .116f), (.082f, .086f), (.066f, .062f), (.040f, .050f), (.024f, .030f), (.017f, -.010f), (0, -.040f) };
    // 輪 1 つは、腹側の点 z,y・背側の点 z,y・横の半径。床の吸盤の裏から始まり、後ろの床ぎわを要に扇のように開いて胴を回り込み、首へ長く細っていく。輪を水平に積むと壺や樽に見える
    static readonly float[][] Sac =
    {
        new[] { -.040f, .012f, -.040f, .012f, 0 }, new[] { .080f, .010f, -.160f, .010f, .120f }, new[] { .235f, .004f, -.250f, .004f, .235f }, new[] { .290f, .007f, -.285f, .007f, .282f }, new[] { .282f, .018f, -.280f, .018f, .276f }, new[] { .270f, .030f, -.272f, .028f, .275f },
        new[] { .296f, .042f, -.278f, .036f, .312f }, new[] { .336f, .092f, -.285f, .044f, .344f }, new[] { .356f, .190f, -.290f, .054f, .360f }, new[] { .362f, .295f, -.294f, .066f, .362f }, new[] { .353f, .412f, -.298f, .080f, .350f }, new[] { .327f, .525f, -.304f, .098f, .326f },
        new[] { .277f, .626f, -.314f, .120f, .298f }, new[] { .200f, .706f, -.330f, .148f, .270f }, new[] { .104f, .756f, -.352f, .184f, .247f }, new[] { 0, .768f, -.382f, .228f, .230f }, new[] { -.100f, .747f, -.418f, .278f, .216f }, new[] { -.190f, .716f, -.460f, .330f, .206f },
        new[] { -.264f, .695f, -.506f, .380f, .199f }, new[] { -.324f, .690f, -.556f, .430f, .193f }, new[] { -.372f, .702f, -.604f, .482f, .189f }
    };
    // 首は中心線 z,y と太さで書く。胴から口の手前まで、涙形になめらかに細る。断面はヒルらしく少し平たい
    static readonly Vector3[] Stem = { new(-.488f, .594f, 0), new(-.526f, .628f, .148f), new(-.566f, .670f, .139f), new(-.604f, .723f, .129f), new(-.640f, .785f, .119f), new(-.667f, .853f, .109f), new(-.680f, .926f, .099f), new(-.676f, .998f, .090f), new(-.652f, 1.064f, .083f), new(-.608f, 1.118f, .077f), new(-.540f, 1.160f, 0) };
    static readonly float[][] Keys = Sac
        .Concat(Enumerable.Range(1, 9).Select(i => { var d = Stem[i + 1] - Stem[i - 1]; var n = Vector2.Normalize(new(d.Y, -d.X)) * Stem[i].Z; var c = Stem[i]; return new[] { c.X + n.X, c.Y + n.Y, c.X - n.X, c.Y - n.Y, c.Z * 1.30f }; }))
        .Concat(Cup.Select(c => { var o = Head + Face * c.d; var v = o - Up * c.r; var d = o + Up * c.r + Face * (.034f * S(.09f, .13f, c.r)); return new[] { v.Z, v.Y, d.Z, d.Y, c.r * (1.08f + .16f * S(.10f, .07f, c.r)) }; })).ToArray();
    const float Notch = 20, Neck0 = 20.5f, NeckEnd = 30, Lip = 36, End = 45;          // 胴の画像と首の画像の境、首の骨の始まりと終わり、唇の頂、のどの奥

    // 輪の節の番号：ふくれた胴では引き伸ばされて広く、首へ向かって少しずつ細かい
    static readonly Sum Rings = new(5, Lip, (a, b) => (Vector2.Distance(Edge(a, 0), Edge(b, 0)) + Vector2.Distance(Edge(a, 2), Edge(b, 2))) / 2 / (.0200f + (.0112f - .0200f) * S(11, 24, a)));
    static Vector2 Edge(float k, int j) { int n = Keys.Length - 1, i = Math.Min((int)k, n - 1); float C(int m) => Cr(Keys[Math.Max(i - 1, 0)][m], Keys[i][m], Keys[i + 1][m], Keys[Math.Min(i + 2, n)][m], k - i); return new(C(j), C(j + 1)); }
    /// <summary>体の面での節の番号。胴の正面では、垂れた皮に沿って輪が弓なりに下がる。水平にそろうと樽に見える。</summary>
    static float RingAt(float a, float k) { float s = Sin(a); return Rings[k] + 4.5f * s * s * S(5.2f, 9, k) * S(18, 13, k); }
    /// <summary>体の中心の左右のずれ。胴は片側へもたれ、首は逆へ振れて戻る。左右対称だと壺に見える。</summary>
    static float Lean(float k) => .038f * Bell((k - 9) / 4) - .085f * Bell((k - 21.5f) / 5) + .04f * S(23, 31, k);

    /// <summary>体の面の点。a は 0 が腹、90 度が +X、180 度が背。k は輪の番号（途中は滑らかにつなぐ）。</summary>
    static Vector3 Tube(float a, float k)
    {
        k = Math.Clamp(k, 0, End); int n = Keys.Length - 1, i = Math.Min((int)k, n - 1); Span<float> r = stackalloc float[5]; float[] K(int j) => Keys[Math.Clamp(j, 0, n)]; var (p0, p1, p2, p3) = (K(i - 1), K(i), K(i + 1), K(i + 2)); for (int j = 0; j < 5; j++) r[j] = Cr(p0[j], p1[j], p2[j], p3[j], k - i);
        float c = Cos(a), s = Sin(a), foot = S(1.5f, 3, k) * S(5.3f, 4, k), lip = S(33, 35.5f, k) * S(39, 36.5f, k), f = 1 + foot * (-.02f + .035f * Sin(5 * a + .6f) + .075f * Sin(3 * a + 1.2f) + .015f * Sin(11 * a + 2 * Sin(2 * a))) + lip * (.010f * Sin(7 * a + 1) + .016f * Sin(4 * a)); var v = new Vector3(0, r[1], r[0]); var d = new Vector3(0, r[3], r[2]);
        var o = ((v - d) / 2 * c + new Vector3(Max(0, r[4]) * s, 0, 0)) * f; var p = (v + d) / 2 + o; o = Vector3.Normalize(o + new Vector3(0, 1e-5f, 0)); p.Y = Max(p.Y, .002f);
        if (k > 5 && k < 24)
        {
            // 重さで片側へ垂れたふくらみと、首の付け根でたるんだ浅いひだ
            float slack = S(13, 16, k) * S(23, 20, k) * S(-.6f, .4f, c); p += o * (S(5, 9, k) * S(22, 15, k) * (.046f * Noise(p * 3.1f + new Vector3(3.3f)) + .012f * Noise(p * 8 + new Vector3(7))) + .0055f * slack * Sin((k - 14.6f) / 2.1f * Tau + 1.5f * Noise(p * 6)));
        }
        if (k > 4 && k < 34) p += o * ((.0038f - .0010f * S(14, 23, k)) * S(5.5f, 8, k) * S(34, 32, k) * (1 - .8f * S(.3f, -1, c) * S(19, 12, k)) * (Hill(RingAt(a, k) / 5) - .5f));      // 5 本ごとの溝は、輪郭にも出るように形で付ける
        p.X += Lean(k); return p;
    }
    /// <summary>丸くふくらんだ山と細い谷のくり返し。1 が山、0 が谷。</summary>
    static float Hill(float n) { float x = Abs(2 * (n - Floor(n)) - 1); return 1 - x * x * Sqrt(x); }
    static Vector3 Normal(float a, float k) { k = Math.Clamp(k, .05f, End - .05f); return Vector3.Normalize(Vector3.Cross(Tube(a + .02f, k) - Tube(a - .02f, k), Tube(a, k + .04f) - Tube(a, k - .04f))); }

    /// <summary>k に沿って足し上げた表。長さを等分したり、輪の節の数を決めたりする。</summary>
    sealed class Sum
    {
        readonly float a, b; readonly float[] s = new float[1025]; public float Total => s[1024];
        public Sum(float from, float to, Func<float, float, float> step) { a = from; b = to; for (int i = 1; i <= 1024; i++) s[i] = s[i - 1] + step(a + (b - a) * (i - 1) / 1024, a + (b - a) * i / 1024); }
        public float this[float k] { get { float f = Math.Clamp((k - a) / (b - a), 0, 1) * 1024; int i = Math.Min((int)f, 1023); return s[i] + (s[i + 1] - s[i]) * (f - i); } }
        public float Inv(float v) { v = Math.Clamp(v, 0, 1) * Total; int i = Math.Clamp(Array.BinarySearch(s, v) is var x && x < 0 ? ~x - 1 : x, 0, 1023); return a + (b - a) * (i + (v - s[i]) / Max(1e-9f, s[i + 1] - s[i])) / 1024; }
    }
    static float Step(float a, float b) { float s = 0; for (int i = 0; i < 5; i++) s += Vector3.Distance(Tube(i * PI / 4, a), Tube(i * PI / 4, b)); return s / 5; }
    static Vector3 Mid(float k) => (Tube(0, k) + Tube(PI, k)) / 2;
    static readonly float NeckFrom = Rings.Inv(5 * Floor(Rings[Notch] / 5) / Rings.Total);      // 深い溝から始めると、面の分け目が溝に隠れる
    static readonly Sum SackV = new(0, Notch, (a, b) => Step(a, b) * (1 + .8f * S(8, 6, a) + .8f * S(15, 17, a) - 1.3f * S(3, 2, a))), NeckV = new(NeckFrom, Lip, (a, b) => (Rings[b] - Rings[a]) / 4.2f + (a > 33 ? .8f * (b - a) : 0)), CupV = new(Lip, End, (a, b) => Step(a, b) + .002f * (b - a)), Spine = new(Neck0, NeckEnd, (a, b) => Vector3.Distance(Mid(a), Mid(b)));

    // ---- 白いいぼ ----
    static (float a, float k) Find(float z, float y) { var best = (0f, 0f); float d = 9; for (int i = 1; i < 90; i++) for (int j = 0; j < 130; j++) { float a = i * PI / 90, k = 6 + j * .1f; var p = Tube(a, k); float e = (p.Z - z) * (p.Z - z) + (p.Y - y) * (p.Y - y); if (e < d) { d = e; best = (a, k); } } return best; }
    static (float a, float k) Side(float col, float row) { var p = At(col, row); return Find(p.Z, p.Y); }
    // +X 側の大きい 7 つは元絵の斑点の位置。小さいつれを寄せ、反対側はずらして、並べた飾りに見えないようにする。l は体の長さの向きへの伸び
    static readonly (float a, float k, float r, float l)[] Warts = new[] { (Side(2.5f, 6.5f), .046f, 1.05f), (Side(1.4f, 7.5f), .033f, 1.3f), (Side(4.5f, 7.5f), .039f, .85f), (Side(1.5f, 9.5f), .043f, 1.25f), (Side(5.5f, 10.4f), .034f, 1.1f), (Side(2.6f, 11.4f), .040f, .8f), (Side(4.4f, 12.0f), .029f, 1.2f), (Side(2.95f, 6.95f), .021f, 1), (Side(1.65f, 10.0f), .022f, .9f), (Side(5.0f, 7.6f), .017f, 1.2f) }.Select(w => (w.Item1.a, w.Item1.k, w.Item2, w.Item3))
        .Concat(new[] { (Side(2.1f, 6.9f), .036f, 1.2f), (Side(4.0f, 6.9f), .044f, .85f), (Side(1.3f, 8.6f), .024f, 1), (Side(2.4f, 10.2f), .042f, 1.25f), (Side(2.75f, 10.7f), .021f, 1), (Side(5.2f, 9.6f), .030f, 1.1f), (Side(3.9f, 11.6f), .022f, 1.3f) }.Select(w => (Tau - w.Item1.a, w.Item1.k, w.Item2, w.Item3))).ToArray();
    static readonly (Vector3 p, Vector3 n, Vector3 along)[] WartAt = Warts.Select(w => (Tube(w.a, w.k), Normal(w.a, w.k), Vector3.Normalize(Tube(w.a, w.k + .1f) - Tube(w.a, w.k - .1f)))).ToArray();
    /// <summary>いぼの盛り上がり（0〜1）。縁を不ぞろいに長くぼかして、貼った丸や目玉に見えないようにする。</summary>
    static float Wart(Vector3 p)
    {
        float w = 0; for (int i = 0; i < Warts.Length; i++)
        {
            var o = p - WartAt[i].p; float r = Warts[i].r, l = Warts[i].l; if (o.LengthSquared() > 4 * r * r) continue; float y = Vector3.Dot(o, WartAt[i].along); o -= WartAt[i].along * y; float d = Sqrt(o.LengthSquared() * l + y * y / l) / r;
            w = Max(w, S(1.0f, .22f, d * (1 + .40f * Noise(p * 20 + new Vector3(i * 2.7f)) + .08f * Noise(p * 80))));
        }
        return w;
    }
    static (float a, float k) WartUv(int i, float u, float v)
    {
        var (a, k, r, l) = Warts[i]; float la = Vector3.Distance(Tube(a + .05f, k), Tube(a - .05f, k)) / .1f, lk = Vector3.Distance(Tube(a, k + .1f), Tube(a, k - .1f)) / .2f; return (a + Cos(u * Tau) * v * r / Sqrt(l) / la, k + Sin(u * Tau) * v * r * Sqrt(l) / lk);
    }
    static Vector3 WartPos(int i, float u, float v) { var (a, k) = WartUv(i, u, v); return Tube(a, k) + WartAt[i].n * (Warts[i].r * .20f * Pow(Max(0, 1 - v * v), 1.5f) - .0030f * v * v); }

    // ---- 皮 ----
    static float Rand(int x, int y, int z) { uint h = (uint)x * 374761393u + (uint)y * 668265263u + (uint)z * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (h & 0xffffff) / 16777216f; }
    /// <summary>散らばった粒。いちばん近い粒までの距離と、粒ごとの乱数。</summary>
    static (float near, float id) Grain(Vector3 p)
    {
        int x = (int)Floor(p.X), y = (int)Floor(p.Y), z = (int)Floor(p.Z); float a = 9, id = 0;
        for (int i = x - 1; i <= x + 1; i++) for (int j = y - 1; j <= y + 1; j++) for (int k = z - 1; k <= z + 1; k++) { float d = Vector3.DistanceSquared(p, new(i + Rand(i, j, k), j + Rand(i + 91, j, k), k + Rand(i, j + 57, k))); if (d < a) { a = d; id = Rand(i, j, k + 33); } }
        return (Sqrt(a), id);
    }
    /// <summary>輪の節。1 が節の山、0 が溝の底。溝は凹凸で見せ、色の線にはしない（線にすると木目に見える）。</summary>
    static float Ring(float n, Vector3 p) { n += .10f * Noise(p * 9); return Hill(n) * (.80f + .35f * Noise(p * 11 + new Vector3(3, 8, 1))) + .20f * Hill(n / 5); }
    static float SkinHeight(float n, Vector3 p, float amp, float loose) { var g = Grain(p / .0080f); return amp * Ring(n, p) + (.0007f + .0004f * loose) * S(.62f, .1f, g.near) * g.id + .0004f * Noise(p * 120) + loose * .0022f * Fbm(p * 20, 3); }
    /// <summary>ヒルの皮。side は背から腹への角度（0 が背、π が腹）、n は節の番号、full は血でふくれている度合い、girth はその場所の太さ、blood は皮の下に血が透ける度合い、pair は背の中央以外の筋の濃さ、crown は背でなくても上を向いて暗い度合い。</summary>
    static Texel Hide(float side, float n, Vector3 p, float full, float girth, float blood, float pair, float crown = 0)
    {
        float n1 = Fbm(p * 5, 4), n2 = Fbm(p * 20 + new Vector3(5), 3), n3 = Fbm(p * 60 + new Vector3(2, 9, 4), 2), ring = Math.Clamp(Ring(n, p), 0, 1), belly = S(1.75f, 2.9f, side + .7f * n1);
        // 背は暗い赤茶、わきは橙、腹は黄土。境は雲のようにぼかす
        var c = Mix(Rgb(0xA04A1A), Rgb(0xCA6E26), .5f + 1.5f * n1 + .5f * n2); c = Mix(c, Mix(Rgb(0x8A5430), Rgb(0xAE7444), .5f + 1.4f * n2), belly * .55f); float dorsal = Max(crown, S(1.45f, .45f, side + .9f * n1)); c = Mix(c, Mix(Rgb(0x33200F), Rgb(0x643018), .5f + 1.6f * n2), dorsal * .84f);
        // 透ける血：縁の無い暗い赤の広がりの上に、細く枝分かれする血管
        float Vein(float f, float w) => S(w, 0, Abs(Fbm(p * f + new Vector3(9, 2, 4), 3))); blood *= full; float vein = Max(Vein(5, .022f) * S(-.10f, .15f, n1), .7f * Vein(11, .026f) * S(-.05f, .2f, n2)) * blood;
        c = Mix(c, Mix(Rgb(0x5E1810), Rgb(0x8E2E16), .5f + 1.5f * n2), blood * .66f); c = Mix(c, Rgb(0x3A0A0A), vein * .50f);
        var g = Grain(p / .0135f + new Vector3(n3)); c = Mix(c, Rgb(0x32160C), S(.46f, .16f, g.near) * S(.50f, .75f, g.id) * (.12f + .45f * dorsal));
        // 縦の筋：背の中央と両わきの 3 本だけ。太さが変わり、切れ切れの斑になる
        float blot = S(-.32f, .26f, Noise(new(n * .17f, side * 1.5f, p.X > 0 ? 3 : 8)) + .8f * n2 + .5f * n1), thin = .34f + .66f * S(.05f, .26f, girth), swell = .75f + 1.5f * Fbm(p * 4 + new Vector3(6, 1, 12), 2);
        float Line(float at, float w) => S(1.6f, .2f, Abs(side - at + .16f * n1) * girth / (w * thin * Math.Clamp(swell, .4f, 1.5f)) + 1.0f * n2 + .4f * n3); float band = Max(Line(0, .026f), pair * Line(1.55f, .042f));
        c = Mix(c, Rgb(0x24120B), band * (.25f + .62f * blot)); c = Mix(c, Rgb(0x2E140C), pair * Line(2.36f, .030f) * (.28f + .68f * blot));
        c *= .88f + .12f * S(0, .6f, ring); return new(c, Math.Clamp(.19f + .12f * n2 + .06f * (1 - ring), .13f, .36f), .66f + .34f * S(0, .55f, ring), .46f + .34f * blood);
    }
    static float Flat(float a) { a = Abs(a - PI); return a > PI ? Tau - a : a; }      // 背からの角度
    /// <summary>血が透ける所。皮が張った低い胴まわりに、大きさの違う雲形のたまりがにじむ。</summary>
    static float Blood(Vector3 p)
    {
        var q = new Vector3(.80f * p.X + .60f * p.Y, .80f * p.Y - .48f * p.X + .36f * p.Z, .80f * p.Z - .60f * p.Y) + .07f * new Vector3(Noise(p * 7), Noise(p * 7 + new Vector3(5)), Noise(p * 7 + new Vector3(9))); return S(-.22f, .55f, 1.5f * Fbm(q * 3.4f + new Vector3(4, 1, 6), 4) + .34f - 1.2f * Pow(Abs(p.Y - .36f) / .40f, 1.5f) + .22f * S(.10f, .30f, Abs(p.X)));      // 斜めにして引く。まっすぐだと、むらの升目の辺が水平の線に見える
    }
    static float BodyHeight(float a, float k)
    {
        var p = Tube(a, k); float full = S(6.8f, 9, k) * S(20, 14, k), foot = S(6.4f, 4.6f, k), lip = S(33.8f, 35.5f, k), w = Wart(p);
        float gap = Vector3.Distance(Tube(a, k + .1f), Tube(a, k - .1f)) / Max(.02f, Rings[k + .1f] - Rings[k - .1f]);      // 輪の間が詰まる所では、溝も浅くする
        return SkinHeight(RingAt(a, k), p, Min(.0026f - .0004f * S(14, 24, k), .20f * gap), full) * (1 - Max(.6f * foot, .85f * lip)) * (1 - .55f * w) + Crease(a, p, foot > 0 ? 15 : 18) * Max(.0060f * foot * S(1.2f, 3, k), .0020f * lip) + w * .0016f * Fbm(p * 60, 3);
    }
    /// <summary>吸盤の縁へ走る放射のしわ。</summary>
    static float Crease(float a, Vector3 p, int count) => Pow(.5f + .5f * Cos(count * a + 5 * Noise(p * 10)), 2);
    static Texel BodyPaint(float a, float k)
    {
        var p = Tube(a, k); float foot = S(7.5f, 3.6f, k), lip = S(33.8f, 35.6f, k), n = Fbm(p * 26, 3), crease = Crease(a, p, k < 20 ? 15 : 18), w = Wart(p), full = S(4.6f, 7.6f, k) * S(20, 14, k), girth = Vector3.Distance(Tube(a + .1f, k), Tube(a - .1f, k)) / .2f;
        // 胴の上は、正面からも背の暗い色が回り込んで見える
        var t = Hide(Flat(a), RingAt(a, k), p, full, girth, Blood(p), 1, .78f * S(.36f, .78f, p.Y + .5f * Fbm(p * 5, 3)) * S(26, 16, k));
        t.Color = Mix(t.Color, Mix(Rgb(0x6E3420), Rgb(0x9A5836), .5f + 1.4f * n), foot * .65f) * (1 - .30f * foot * (1 - crease)); if (k < 2.5f) t.Color = Mix(t.Color, Rgb(0x8E4E42), S(2.5f, 1.5f, k));
        t.Color = Mix(t.Color, Mix(Rgb(0xB4602C), Rgb(0xD88C50), .5f + 1.4f * n) * (.76f + .24f * crease), lip * .85f);
        // いぼ：皮が薄くなって乳色が透ける。縁の線も中心の点も作らず、むらにする
        float milk = S(.10f, .95f, w + .5f * n) * (.72f + .5f * Fbm(p * 45 + new Vector3(3), 3)); t.Color = Mix(t.Color, Mix(Rgb(0xA8825A), Rgb(0xD8C6A0), .60f + 1.7f * n), Math.Clamp(milk * 1.1f, 0, .92f));
        // 吻の背側の目：ヒルに特有の、弧に並ぶ小さな黒い点
        foreach (var (ea, ek) in Eyes) { float d = Vector3.Distance(p, Tube(ea, ek)); t.Color = Mix(t.Color, Rgb(0x120A08), S(.0062f, .0042f, d)); if (d < .006f) t.Rough = .12f; }
        t.Rough = Math.Clamp(t.Rough + .08f * foot * (.9f + n), .12f, .5f); t.Soft += .3f * Max(w, lip); return t;
    }
    static readonly (float a, float k)[] Eyes = new[] { .20f, .46f, .74f, 1.02f, 1.28f }.SelectMany((d, i) => new[] { (PI - d, 33.4f - .42f * i), (PI + d, 33.4f - .42f * i) }).ToArray();

    // ---- 口の中 ----
    static readonly (float at, float size, float tilt)[] Jaws = { (PI + .06f, 1, .10f), (PI + Tau / 3 - .05f, .90f, -.12f), (PI - Tau / 3 - .03f, .95f, .06f) };      // 背に 1 枚、腹の左右に 1 枚ずつ。間の切れ目が Y の字になる
    /// <summary>いちばん近い、あごとあごの境（Y の字の 1 本）までの角度。</summary>
    static float SlitNear(float a) { float x = a / (Tau / 3); return Abs(x - Round(x)) * Tau / 3; }
    static float CupHeight(float a, float k) { var p = Tube(a, k); return .0034f * Crease(a, p, 18) * S(43, 39, k) + .0010f * Noise(p * 90); }
    static Texel CupPaint(float a, float k)
    {
        var p = Tube(a, k); float n = Fbm(p * 34, 3), crease = Crease(a, p, 18), r = Vector3.Cross(p - Head, Face).Length(), slit = S(.020f, .006f, SlitNear(a) * r) * S(.098f, .060f, r);
        var c = Mix(Rgb(0xB4602C), Rgb(0xD88C50), .5f + 1.4f * n) * (.72f + .28f * crease); c = Mix(c, Mix(Rgb(0x86281F), Rgb(0xB04A3A), .5f + n) * (.62f + .38f * crease), S(36.2f, 38.3f, k)); c = Mix(c, Rgb(0x5A1614), S(38.5f, 41, k) * .75f); c = Mix(c, Rgb(0x1C0606), Max(S(41.6f, 43, k), .9f * slit));
        return new(c, .15f + .06f * n, .75f + .25f * crease, .75f);
    }
    static float CupFloor(float r) { for (int i = 14; i > 7; i--) if (Cup[i - 1].r >= r) return Cup[i].d + (Cup[i - 1].d - Cup[i].d) * (r - Cup[i].r) / (Cup[i - 1].r - Cup[i].r); return .1f; }
    /// <summary>あご 1 枚。中心で寄り合う半月形の肉で、頂に細かい歯が 1 列に並ぶ。s は中心から外へ、v は根元から刃を越えて反対の根元へ。</summary>
    static Vector3 JawPos((float at, float size, float tilt) j, float s, float v)
    {
        float r = .003f + .080f * j.size * s, up = Pow(Max(0, Sin(PI * v)), .75f), edge = CupFloor(r) - .008f, top = .070f + .010f * s + .026f * j.size * Sin(PI * s); var ax = -Up * Cos(j.at) + Vector3.UnitX * Sin(j.at); var side = Vector3.Cross(Face, ax);
        return Head + ax * r + Face * (edge + (top - edge) * up) + side * (.040f * Pow(Max(0, Sin(PI * Pow(s, .72f))), .75f) * Cos(PI * v) * (1 - .25f * up) + j.tilt * .10f * up * r);
    }
    /// <summary>歯の列。1 が歯、0 が肉。細かいのこぎり形で、根元は肉に溶け込む。</summary>
    static float Tooth(float s, float v) { float x = s * 24, saw = 1 - Abs(2 * (x - Floor(x)) - 1), high = .058f * Pow(Max(0, Sin(PI * s)), .5f); return S(high * (saw + .12f), high * (saw - .35f), Abs(v - .5f)); }
    static Texel JawPaint(float s, float v) { float up = Max(0, Sin(PI * v)), n = Fbm(new(s * 9, v * 6, 2), 3), tooth = Tooth(s, v); var c = Mix(Mix(Rgb(0x4A1210), Rgb(0x94382C), up * up + .6f * n), Mix(Rgb(0xD8C294), Rgb(0xA87A4E), Abs(v - .5f) * 14 + n), tooth * .92f); return new(c, .16f, .45f + .55f * up, .7f); }

    // ---- 尾の先 ----
    /// <summary>点を通るなめらかな線。t は長さの割合。</summary>
    sealed class Curve
    {
        readonly Vector3[] p = new Vector3[257]; public readonly float Length;
        public Curve(params Vector3[] k)
        {
            int n = k.Length - 1; Vector3 K(int i) => i < 0 ? 2 * k[0] - k[1] : i > n ? 2 * k[n] - k[n - 1] : k[i]; var raw = Enumerable.Range(0, 1001).Select(i => { float f = i / 1000f * n; int a = Math.Min((int)f, n - 1); var (q, r, s, t) = (K(a - 1), K(a), K(a + 1), K(a + 2)); f -= a; return new Vector3(Cr(q.X, r.X, s.X, t.X, f), Cr(q.Y, r.Y, s.Y, t.Y, f), Cr(q.Z, r.Z, s.Z, t.Z, f)); }).ToArray();
            var len = new float[1001]; for (int i = 1; i <= 1000; i++) len[i] = len[i - 1] + Vector3.Distance(raw[i], raw[i - 1]);
            Length = len[1000]; for (int i = 0, j = 0; i <= 256; i++) { float d = len[1000] * i / 256; while (j < 999 && len[j + 1] < d) j++; p[i] = Vector3.Lerp(raw[j], raw[j + 1], (d - len[j]) / Max(1e-6f, len[j + 1] - len[j])); }
        }
        public Vector3 this[float t] { get { float f = Math.Clamp(t, 0, 1) * 256; int i = Math.Min((int)f, 255); return Vector3.Lerp(p[i], p[i + 1], f - i); } }
        public Vector3 Dir(float t) => Vector3.Normalize(this[Min(1, t + .012f)] - this[Max(0, t - .012f)]);
    }
    static readonly float RootK = Enumerable.Range(0, 600).Select(i => 6 + i * .01f).MinBy(k => Abs(Tube(PI, k).Y - At(0, 11.1f).Y));
    static readonly Vector3 TailRoot = Tube(PI, RootK), TailOut = Vector3.Normalize(new(-.05f, .22f, -1));
    static readonly Curve Tail = new(TailRoot, TailRoot + TailOut * .10f, At(10.4f, 10.45f, .004f), At(11.2f, 9.95f, -.012f), At(11.9f, 9.3f, -.022f), At(12.4f, 8.7f, -.010f), At(12.85f, 8.15f, .020f));
    const float Fillet = .24f;      // 尾の根元の、胴の皮がなめらかに持ち上がる範囲（長さの割合）
    /// <summary>尾の根元を囲む胴の面の場所。s が進むほど内側へ寄る。</summary>
    static (float a, float k) TailFoot(float a, float s) { float r = .112f - .050f * s, la = Vector3.Distance(Tube(PI + .05f, RootK), Tube(PI - .05f, RootK)) / .1f, lk = Vector3.Distance(Tube(PI, RootK + .1f), Tube(PI, RootK - .1f)) / .2f; return (PI - Cos(a) * r / la, RootK + Sin(a) * r * .8f / lk); }
    static Vector3 TailPos(float a, float t)
    {
        Vector3 Pipe(float t) { var d = Tail.Dir(t); var x = Vector3.Normalize(Vector3.UnitX - d * d.X); float r = (.056f * Pow(1 - t, .85f) + .0055f) * Sqrt(Max(0, 1 - Pow(S(.96f, 1, t), 2))); return Tail[t] + x * (Cos(a) * r * 1.2f) + Vector3.Cross(x, d) * (Sin(a) * r * .86f); }
        if (t >= Fillet) return Pipe(t); var (fa, fk) = TailFoot(a, 0); var from = Tube(fa, fk); var o = Pipe(Fillet) - from; var axis = Tail.Dir(Fillet); var along = axis * Vector3.Dot(o, axis); float s = t / Fillet * PI / 2; return from + (o - along) * Sin(s) + along * (1 - Cos(s)) - Normal(fa, fk) * (.007f * S(.10f, 0, t / Fillet));
    }
    static Vector3 TailNormal(float a, float t)
    {
        t = Math.Clamp(t, .004f, .985f); var n = Vector3.Normalize(Vector3.Cross(TailPos(a, t + .004f) - TailPos(a, t - .004f), TailPos(a + .05f, t) - TailPos(a - .05f, t))); var (fa, fk) = TailFoot(a, 0); return Vector3.Normalize(Vector3.Lerp(Normal(fa, fk), n, S(.02f, .40f, t / Fillet)));
    }
    static Texel TailPaint(float a, float t)
    {
        float up = Abs(a - PI / 2), s = t / Fillet; if (up > PI) up = Tau - up; var p = TailPos(a, t); var c = Hide(up, t * Tail.Length / .0125f, p, 0, .10f * (1 - t) + .02f * t, 0, 0); c.Color = Mix(c.Color, Mix(Rgb(0xC26428), Rgb(0xD98440), .5f + 1.5f * Fbm(p * 18, 3)), .45f * S(.2f, 1.3f, up)); if (s >= 1) return c;
        var (fa, fk) = TailFoot(a, s); var b = BodyPaint(fa, fk); float m = S(.10f, 1, s); return new(Mix(b.Color, c.Color, m), b.Rough + (c.Rough - b.Rough) * m, b.Ao + (c.Ao - b.Ao) * m, b.Soft + (c.Soft - b.Soft) * m);
    }
    static float TailHeight(float a, float t) { float s = t / Fillet, h = SkinHeight(t * Tail.Length / .0125f, TailPos(a, t), .0022f * (1 - .6f * t), 0); if (s >= 1) return h; var (fa, fk) = TailFoot(a, s); float b = BodyHeight(fa, fk); return b + (h - b) * S(.3f, 1, s); }

    // ---- 骨 ----
    const int Links = 8;      // 首の骨の数
    static readonly Vector3 Core = new(0, .46f, .03f);
    static readonly Vector3[] Rest = Enumerable.Range(0, Links + 1).Select(i => i == Links ? Head : Mid(Spine.Inv(i / (float)Links))).ToArray();      // 首の骨の位置。最後が吸盤
    static readonly Vector3 Swell = Vector3.Normalize(Tube(PI, Spine.Inv(.5f)) - Tube(0, Spine.Inv(.5f)));      // 首の中ほどの、背の向き
    sealed class Bones
    {
        public Rig Rig = new(); public int Root, Foot, Body, Core, Front, Back, Left, Right, Top, Head, GulpUp, GulpLow, Low, High, LipL, LipR; public int[] Neck = new int[Links], Tail = new int[2];
        public Bones()
        {
            var c = Appirudda.Core; var h = Appirudda.Head + Face * .11f; Root = Rig.Add("root", -1, Vector3.Zero); Foot = Rig.Add("foot", Root, new(0, .03f, -.056f)); Body = Rig.Add("body", Root, new(0, .10f, -.056f)); Core = Rig.Add("core", Body, c);
            Front = Rig.Add("front", Core, c + new Vector3(0, 0, .22f)); Back = Rig.Add("back", Core, c - new Vector3(0, 0, .22f)); Left = Rig.Add("left", Core, c + new Vector3(.2f, 0, 0)); Right = Rig.Add("right", Core, c - new Vector3(.2f, 0, 0)); Top = Rig.Add("top", Core, c + new Vector3(0, .25f, 0));
            for (int i = 0; i < Links; i++) Neck[i] = Rig.Add("neck" + (i + 1), i == 0 ? Core : Neck[i - 1], Rest[i]); Head = Rig.Add("head", Neck[^1], Rest[Links]); GulpUp = Rig.Add("gulp_up", Neck[4], Rest[4] + Swell * .08f); GulpLow = Rig.Add("gulp_low", Neck[4], Rest[4] - Swell * .08f);
            Low = Rig.Add("lip_low", Head, h - Up * .12f); High = Rig.Add("lip_high", Head, h + Up * .12f); LipL = Rig.Add("lip_left", Head, h + Vector3.UnitX * .12f); LipR = Rig.Add("lip_right", Head, h - Vector3.UnitX * .12f);
            for (int i = 0; i < 2; i++) Tail[i] = Rig.Add("tail" + (i + 1), i == 0 ? Body : Tail[i - 1], Appirudda.Tail[.16f + i * .36f]);
        }
        /// <summary>1 点に効く骨は 4 本まで。5 本目が消える所で段が出ないよう、5 番目の分を全体から引いておく。</summary>
        static List<(int, float)> Trim(List<(int b, float w)> l) { var s = l.Select(x => x.w).OrderByDescending(x => x).ToList(); float cut = s.Count > 4 ? s[4] : 0; return l.Select(x => (x.b, Max(0, x.w - cut))).ToList(); }
        public static List<(int, float)> Blend(List<(int, float)> a, List<(int, float)> b, float t) => a.Select(x => (x.Item1, x.Item2 * (1 - t))).Concat(b.Select(x => (x.Item1, x.Item2 * t))).ToList();
        /// <summary>胴の割り当て。高さは床（body）と上（top）の 2 本でまっすぐ按分するので、上を沈めるだけで折れ重ならずに平たくなる。まわりの骨は、中ほどを外へふくらませる。首の付け根には効かせない。</summary>
        List<(int, float)> Sack(Vector3 p)
        {
            float foot = S(.24f, .03f, p.Y), h = Math.Clamp((p.Y - .04f) / .74f, 0, 1), x = p.X / .31f, z = p.Z / .34f, far = x * x + z * z, side = (1 - foot) * .95f * Bell((h - .72f) / .42f) * S(.1f, .8f, far) * S(-.36f, 0, p.Z), rest = 1 - foot - side; far = Max(far, 1e-4f); float nx = side * x * x / far, nz = side * z * z / far; x = S(-.5f, .5f, x); z = S(-.5f, .5f, z);
            return new() { (Foot, foot), (Body, rest * (1 - h)), (Top, rest * h), (Left, nx * x), (Right, nx * (1 - x)), (Front, nz * z), (Back, nz * (1 - z)) };
        }
        List<(int, float)> Link(float t) { float f = Math.Clamp(t * Links - .5f, 0, Links); int i = Math.Min((int)f, Links - 1); int B(int j) => j < Links ? Neck[j] : Head; return new() { (B(i), 1 - S(.02f, .98f, f - i)), (B(i + 1), S(.02f, .98f, f - i)) }; }
        public List<(int, float)> Skin(float a, float k)
        {
            if (k < 13) return Trim(Sack(Tube(a, k))); var neck = Link(k < NeckEnd ? Spine[k] / Spine.Total : 1 + (k - NeckEnd) * .03f); if (k < 25) return Trim(Blend(Trim(Sack(Tube(a, k))), neck, S(13, 25, k)));
            float lip = S(31.5f, 35.5f, k) * S(41, 37.5f, k), c = Cos(a), s = Sin(a), gulp = k < NeckEnd ? .7f * Bell((Spine[k] / Spine.Total - .5f) / .125f) * c * c : 0; if (gulp > .01f) return Blend(neck, new() { (c > 0 ? GulpLow : GulpUp, 1) }, gulp); return lip <= 0 ? neck : Blend(neck, new() { (c > 0 ? Low : High, c * c), (s > 0 ? LipL : LipR, s * s) }, .9f * lip);
        }
        /// <summary>尾の根元は、付いている胴の皮と同じ割り当てから始める。</summary>
        public List<(int, float)> Tip(float a, float t) { float f = S(.36f, .74f, t); var (fa, fk) = TailFoot(a, 0); return Trim(Blend(Trim(Skin(fa, fk)), new() { (Tail[0], 1 - f), (Tail[1], f) }, S(.03f, .34f, t))); }
    }

    // ---- 動き ----
    /// <summary>時刻と値の組を、行き過ぎない曲線でつなぐ。</summary>
    static float Key(float t, params float[] k)
    {
        int n = k.Length / 2; if (t <= k[0]) return k[1]; if (t >= k[2 * n - 2]) return k[2 * n - 1]; int i = 0; while (t > k[2 * i + 2]) i++;
        float Slope(int a) => (k[2 * a + 3] - k[2 * a + 1]) / (k[2 * a + 2] - k[2 * a]); float Tan(int a) { if (a == 0 || a == n - 1) return 0; float p = Slope(a - 1), q = Slope(a); return p * q <= 0 ? 0 : 2 * p * q / (p + q); }
        float h = k[2 * i + 2] - k[2 * i], x = (t - k[2 * i]) / h; return k[2 * i + 1] * (1 + 2 * x) * (1 - x) * (1 - x) + k[2 * i + 3] * x * x * (3 - 2 * x) + h * (Tan(i) * x * (1 - x) * (1 - x) - Tan(i + 1) * x * x * (1 - x));
    }
    /// <summary>同じ事を、1 周（0〜1）でくり返す組で行う。</summary>
    static float Loop(float t, params float[] k) { var all = new List<float>(); for (int c = -1; c <= 1; c++) for (int i = 0; i < k.Length; i += 2) { all.Add(k[i] + c); all.Add(k[i + 1]); } return Key(t - Floor(t), all.ToArray()); }
    static void Puff(Pose p, Bones b, float wide, float tall)
    {
        wide *= 1.2f; p.T[b.Front].Z += wide; p.T[b.Back].Z -= wide; p.T[b.Left].X += wide; p.T[b.Right].X -= wide; p.T[b.Body].Y += tall * .20f; p.T[b.Core].Y += tall * .40f; p.T[b.Top].Y += tall * .40f;
    }
    /// <summary>吸盤を開く（正）、すぼめる（負）。</summary>
    static void Open(Pose p, Bones b, float k, float twitch = 0) { void L(int i, Vector3 o, float e) => p.T[i] += (o * .034f + Face * .010f) * (k + e); L(b.Low, -Up, twitch); L(b.High, Up, twitch); L(b.LipL, Vector3.UnitX, -twitch); L(b.LipR, -Vector3.UnitX, -twitch); }
    static void Wag(Pose p, Bones b, Func<float, float> lift, Func<float, float> side) { float l0 = 0, s0 = 0; for (int i = 0; i < 2; i++) { float l = lift(i), s = side(i); p.Rot(b.Tail[i], Vector3.UnitX, l - l0); p.Rot(b.Tail[i], Vector3.UnitY, s - s0); l0 = l; s0 = s; } }
    /// <summary>首の形を、骨が通る点で決める。左右は、立ち姿の振れからのずれで書く。点の間が伸び縮みすれば、骨の間を離したり寄せたりする。</summary>
    static Vector3[] Shape(params Vector3[] k) { var c = new Curve(k); return Enumerable.Range(0, Links + 1).Select(i => c[Even(i / (float)Links, c.Length)] + Vector3.UnitX * Rest[i].X).ToArray(); }
    /// <summary>長く伸びた首では、口のすぐ後ろ（曲がりの内側の面が縮んでいる所）を伸ばさず、首の中ほどを伸ばす。</summary>
    static float Even(float x, float length) => 1 - (1 - x) * (1 - .6f * Math.Clamp(length / Spine.Total - 1.1f, 0, 1) * x * x * x);
    /// <summary>首が短く縮む形では、横の振れも減らす。そのままだと付け根が折れる。</summary>
    static Vector3[] Slim(Vector3[] s) => s.Select((v, i) => v - Vector3.UnitX * (.7f * (Rest[i].X - Rest[0].X))).ToArray();
    static Vector3[] To(Vector3[] a, Vector3[] b, float t) => a.Zip(b, (x, y) => x + (y - x) * t).ToArray();
    static Vector3[] OnBody(Pose p, Bones b, Vector3[] at) { var (o, q) = p.World()[b.Core]; return at.Select(x => o + Vector3.Transform(x - Core, q)).ToArray(); }
    /// <summary>首の骨を順に点へ向ける。前の骨からの最小の回転だけを足すので、ねじれない。root は付け根も点へ動かす割合。動かさない分は、付け根のずれを首の先へ向かって消していき、段を作らない。</summary>
    static void Neck(Pose p, Bones b, Vector3[] at, Vector3 face, float root = 0)
    {
        var w = p.World()[b.Core]; var q = w.q; var o = w.p + Vector3.Transform(Rest[0] - Core, q); var low = (at[0] - o) * root; p.T[b.Neck[0]] = Vector3.Transform(low, Quaternion.Inverse(q)); o += low; var slip = o - at[0]; at = at.Select((v, i) => v + slip * Pow(1 - i / (float)Links, 2)).ToArray();
        for (int i = 0; i < Links; i++) { var rest = Rest[i + 1] - Rest[i]; var to = at[i + 1] - o; var now = Quaternion.Normalize(Ik.Aim(Vector3.Transform(rest, q), to) * q); p.R[b.Neck[i]] = Quaternion.Normalize(Quaternion.Inverse(q) * now); p.T[i + 1 < Links ? b.Neck[i + 1] : b.Head] = Vector3.Normalize(rest) * (to.Length() - rest.Length()); q = now; o = at[i + 1]; }
        p.R[b.Head] = Quaternion.Normalize(Quaternion.Inverse(q) * Ik.Aim(Vector3.Transform(Face, q), face) * q);
        // 首をふくらませる骨は、前後の首の骨の真ん中に置く。片方だけに付けると、首が伸びた時に節が寄る
        var all = p.World(); var (pa, qa) = all[b.Neck[3]]; var (pb, qb) = all[b.Neck[4]]; var mid = (pa + Vector3.Transform(Rest[4] - Rest[3], qa) + pb) / 2; var turn = Quaternion.Slerp(qa, qb, .5f); var inv = Quaternion.Inverse(qb);
        foreach (var (g, o2) in new[] { (b.GulpUp, Swell * .08f), (b.GulpLow, Swell * -.08f) }) { p.R[g] = Quaternion.Normalize(inv * turn); p.T[g] = Vector3.Transform(mid + Vector3.Transform(o2, turn) - pb, inv) - o2; }
    }
    /// <summary>首の形の流れ。1 周の中の時刻ごとの形を、点ごとになめらかにつなぐ。近道で胴を突き抜けないよう、途中の形をはさむ。</summary>
    static Vector3[] Flow(float t, params (float at, Vector3[] s)[] k) => Enumerable.Range(0, Links + 1).Select(i => { float C(Func<Vector3, float> f) => Loop(t, k.SelectMany(x => new[] { x.at, f(x.s[i]) }).ToArray()); return new Vector3(C(v => v.X), C(v => v.Y), C(v => v.Z)); }).ToArray();
    /// <summary>胴の中心の場所と前への傾きから、胴と床の吸盤を置く。air は吸盤が床を離れて胴にぶら下がる度合い、foot は床に付く場所。</summary>
    static void Carry(Pose p, Bones b, Vector3 core, float pitch, float air, float foot)
    {
        var q = Quaternion.CreateFromAxisAngle(Vector3.UnitX, pitch); Vector3 body = b.Rig.B[b.Body].Pos, sole = b.Rig.B[b.Foot].Pos; p.R[b.Body] = q; p.T[b.Body] = core + Vector3.Transform(body - Core, q) - body;
        p.T[b.Foot] = Vector3.Lerp(new(0, sole.Y, foot), core + Vector3.Transform(sole - Core, q), air) - sole; p.R[b.Foot] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, pitch * air);
    }
    /// <summary>待つ姿。首が匂いを探してさまよい、胴の血が脈打つ。首の点と、吸盤の向きを返す。</summary>
    static (Vector3[] at, Vector3 face) Wait(Pose p, Bones b, float t)
    {
        float w = Tau * t, beat = Pow(.5f + .5f * Sin(3 * w - .6f), 2) - .19f; Puff(p, b, .013f * beat, .020f * beat); p.Rot(b.Body, Vector3.UnitZ, -.025f * Sin(w)); p.Rot(b.Body, Vector3.UnitX, .02f * Sin(w + 1.4f)); Open(p, b, .30f * Sin(3 * w), .28f * Sin(2 * w + 1));
        Wag(p, b, x => (.05f + .22f * x) * Sin(2 * w - 1.6f * x), x => (.10f + .40f * x) * Sin(w - 1.5f * x));
        return (Rest.Select((r, i) => { float s = i / (float)Links, e = Pow(s, 1.4f); return r + new Vector3(e * (.19f * Sin(w - .9f * s) + .05f * Sin(2 * w - 1.4f * s + 1)), s * .075f * Sin(2 * w - .7f * s + .4f), e * .10f * Sin(w + 1.9f - .9f * s)); }).ToArray(), new(.55f * Sin(w - .5f), -.12f + .22f * Sin(2 * w + .2f), 1));
    }

    static List<Clip> Clips(Bones b)
    {
        var clips = new List<Clip>(); void Make(string name, float sec, bool loop, Action<Pose, float> f) => clips.Add(Creature.Clip(b.Rig, "AS_Appirudda_" + name, sec, loop, f)); Vector3 X = Vector3.UnitX, Y = Vector3.UnitY, Z = Vector3.UnitZ;
        Make("Idle", 3.6f, true, (p, t) => { var (at, face) = Wait(p, b, t); Neck(p, b, OnBody(p, b, at), face); });

        // 尺取り：首を前へ投げて口で床に吸い付き、体に対して後ろへ流れる口の上を越えて胴を送り、後ろの吸盤で床を押して跳ぶ。
        // ゲームは秒速約 3.8 m で進むので、床に付いている間は吸盤を後ろへ流し、間に短い跳ねを入れて、すべりを減らす
        Vector3[] plant = Shape(new(0, .96f, -.10f), new(0, 1.10f, -.02f), new(0, 1.18f, .16f), new(0, 1.13f, .38f), new(0, .94f, .61f), new(0, .67f, .80f), new(0, .38f, .93f), new(0, .158f, 1.00f)), over = Shape(new(0, .94f, -.27f), new(0, 1.11f, -.27f), new(0, 1.25f, -.12f), new(0, 1.30f, .13f), new(0, 1.18f, .39f), new(0, .88f, .60f), new(0, .50f, .72f), new(0, .158f, .76f));
        Vector3[] pull = Shape(new(0, .70f, -.46f), new(0, .88f, -.52f), new(0, 1.07f, -.45f), new(0, 1.21f, -.23f), new(0, 1.23f, .07f), new(0, 1.09f, .34f), new(0, .80f, .50f), new(0, .46f, .545f), new(0, .158f, .54f)), peel = Shape(new(0, .47f, -.46f), new(0, .64f, -.57f), new(0, .85f, -.56f), new(0, 1.02f, -.40f), new(0, 1.11f, -.14f), new(0, 1.10f, .16f), new(0, .95f, .40f), new(0, .70f, .53f));
        Vector3[] rise = Shape(new(0, .59f, -.52f), new(0, .74f, -.60f), new(0, .91f, -.59f), new(0, 1.07f, -.47f), new(0, 1.17f, -.27f), new(0, 1.18f, -.02f), new(0, 1.11f, .20f), new(0, .99f, .38f)), push = Shape(new(0, .80f, -.49f), new(0, .95f, -.50f), new(0, 1.10f, -.42f), new(0, 1.21f, -.23f), new(0, 1.24f, .03f), new(0, 1.18f, .31f), new(0, 1.05f, .56f)), leap = Shape(new(0, 1.00f, -.22f), new(0, 1.14f, -.14f), new(0, 1.23f, .03f), new(0, 1.21f, .27f), new(0, 1.05f, .53f), new(0, .82f, .75f), new(0, .57f, .91f));
        Make("Walk", .6f, true, (p, t) =>
        {
            float C(params float[] k) => Loop(t, k); Wait(p, b, 0); float sq = C(.02f, .5f, .14f, -.7f, .30f, -.4f, .42f, 1, .60f, -.2f, .72f, -.6f, .90f, .1f), air = C(.27f, 1, .34f, 0, .63f, 0, .70f, 1);
            Carry(p, b, new(0, C(.02f, .49f, .14f, .61f, .25f, .62f, .37f, .47f, .50f, .44f, .63f, .48f, .72f, .57f, .86f, .56f), C(.02f, .10f, .16f, .15f, .36f, .08f, .50f, .00f, .64f, -.06f, .82f, .02f)), C(.0f, .95f, .14f, .45f, .25f, -.02f, .36f, -.32f, .50f, .02f, .64f, .48f, .82f, .86f), air, Math.Clamp(.17f - 1.93f * (t - .35f), -.38f, .19f)); Puff(p, b, .034f * sq, -.110f * sq);
            var at = Flow(t, (0, plant), (.13f, over), (.25f, pull), (.37f, peel), (.50f, rise), (.64f, push), (.82f, leap));
            float down = C(.0f, 1, .25f, 1, .38f, .45f, .50f, .1f, .64f, 0, .82f, .35f); Neck(p, b, at, Vector3.Lerp(new(0, .02f, 1), new(0, -1, .10f), down)); Open(p, b, C(.0f, .7f, .12f, .4f, .25f, .3f, .38f, -.4f, .6f, .1f, .85f, 1)); Wag(p, b, x => .05f - .15f * x + (.14f + .40f * x) * Sin(Tau * t - 1.5f * x + 2), x => (.06f + .2f * x) * Sin(Tau * t - 1.2f * x));
        });

        var root = Rest[0] with { X = 0 };
        // 襲う：首を縮めて溜め、頭越しに伸びて吸い付き、血を吸い上げる。溜めと伸びの間に、胴の上を越える形をはさむ
        var coil = Slim(Shape(root, new(0, .660f, -.548f), new(0, .755f, -.600f), new(0, .865f, -.612f), new(0, .960f, -.565f), new(0, 1.005f, -.475f), new(0, .990f, -.375f))); var arc = Shape(new(0, .64f, -.47f), new(0, .77f, -.57f), new(0, .93f, -.60f), new(0, 1.09f, -.52f), new(0, 1.19f, -.34f), new(0, 1.21f, -.11f), new(0, 1.13f, .10f)); var bite = new Curve(new(0, .69f, -.45f), new(0, .83f, -.525f), new(0, .98f, -.515f), new(0, 1.10f, -.39f), new(0, 1.15f, -.17f), new(0, 1.10f, .08f), new(0, .96f, .31f), new(0, .755f, .50f));
        Make("Attack", 1, false, (p, t) =>
        {
            var (at, face) = Wait(p, b, 0); float load = Key(t, 0, 0, .17f, .92f, .24f, 1, .335f, 0), hit = Key(t, .235f, 0, .335f, 1, .72f, 1, .86f, 0), sq = Key(t, 0, 0, .18f, .75f, .26f, 1, .34f, .15f, .46f, .2f, .72f, .1f, .84f, .25f, .97f, 0), go = Key(t, 0, 0, .2f, -.08f, .26f, -.09f, .34f, .02f, .68f, .00f, .86f, -.02f, .97f, 0);
            // 血の脈：口から首、胴へと走る。通る所へ骨を寄せて節を縮め、胴に着くと胴がふくれる
            float g1 = Key(t, .355f, 1.3f, .55f, -.25f), g2 = Key(t, .475f, 1.3f, .67f, -.25f), gulp = Bell((t - .555f) / .045f) + Bell((t - .675f) / .045f), rock = Key(t, .335f, 0, .40f, 1, .47f, 0, .53f, 1, .60f, 0); float Squeeze(float x) { float d = 0; foreach (float g in new[] { g1, g2 }) { float u = (x - g) / .17f; d -= .105f * u * Bell(u); } return x + d * Sin(PI * x); }
            Puff(p, b, .040f * sq + .050f * gulp, -.180f * sq + .045f * gulp); p.T[b.Body].Z += go; p.Rot(b.Body, X, Key(t, 0, 0, .2f, -.17f, .26f, -.20f, .345f, .20f, .66f, .16f, .87f, -.05f, .97f, 0)); at = To(at, coil, load); var world = OnBody(p, b, at);
            float lift = Key(t, .225f, 0, .285f, 1, .80f, 1, .95f, 0), reach = Key(t, .265f, 0, .335f, 1, .70f, 1, .83f, 0); var tip = bite; world = To(world, arc, lift); for (int i = 0; i <= Links; i++) { float x = i / (float)Links; world[i] = Vector3.Lerp(world[i], tip[Squeeze(Even(x, tip.Length))] + new Vector3(Rest[i].X, .02f * rock * x, -.03f * rock * x), reach); }
            float suck = Bell((t - .39f) / .03f) + Bell((t - .51f) / .03f); Neck(p, b, world, Vector3.Lerp(face + new Vector3(0, .25f, 0) * load, new(0, -.38f, .93f), hit)); Open(p, b, Key(t, 0, 0, .18f, -.55f, .26f, -.6f, .325f, 1.25f, .37f, .5f, .66f, .5f, .75f, -.3f, .88f, .1f, .96f, 0) + .7f * suck); float swell = Bell((g1 - .5f) / .26f) + Bell((g2 - .5f) / .26f); p.T[b.GulpUp] += Swell * (.075f * swell); p.T[b.GulpLow] -= Swell * (.075f * swell);
            Wag(p, b, x => (.2f + .7f * x) * Key(t - .04f * x, 0, 0, .2f, -.6f, .34f, .7f, .5f, -.2f, .7f, .2f, .92f, 0), x => 0);
        });

        // 食らい：触られたヒルのように全身が縮み、首をたたんで後ろへのけぞる
        var shrink = Slim(Shape(root, new(0, .655f, -.538f), new(0, .735f, -.575f), new(0, .820f, -.580f), new(0, .895f, -.540f), new(0, .930f, -.465f), new(0, .920f, -.385f)));
        Make("Hurt", .5f, false, (p, u) =>
        {
            float t = u * .5f; var (at, face) = Wait(p, b, 0); float hit = Key(t, 0, 0, .085f, 1, .16f, .85f, .33f, -.15f, .42f, .03f, .5f, 0), sq = Key(t, 0, 0, .07f, 1, .17f, .75f, .30f, -.30f, .40f, .08f, .5f, 0);
            Puff(p, b, .045f * sq, -.250f * sq); p.T[b.Front].Z -= .06f * Max(0, hit); p.T[b.Body] += new Vector3(-.03f, 0, -.17f) * hit; p.T[b.Foot].Z -= .06f * hit; p.Rot(b.Body, X, -.36f * hit); p.Rot(b.Body, Z, .12f * hit); p.Rot(b.Core, Y, .22f * hit);
            for (int i = 0; i <= Links; i++) { float x = i / (float)Links; at[i] = Vector3.Lerp(at[i], shrink[i], Key(t - .03f * (1 - x), 0, 0, .075f, 1, .19f, .92f, .38f, -.06f, .46f, 0)); }
            Neck(p, b, OnBody(p, b, at), Vector3.Lerp(face, new(-.35f, .10f, .8f), hit)); Open(p, b, -1.0f * Key(t, 0, 0, .06f, 1, .18f, .8f, .33f, -.4f, .45f, 0)); Wag(p, b, x => (.18f + .85f * x) * Key(t - .03f * x, 0, 0, .10f, 1, .24f, -.4f, .36f, .15f, .46f, 0), x => 0);
        });

        // 力尽きる：首がのたうって床へ落ち、胴の血が抜けて、低い水たまりのように平たくなる
        var floor = Shape(new(-.02f, .112f, -.53f), new(.01f, .175f, -.65f), new(.10f, .160f, -.76f), new(.25f, .118f, -.80f), new(.41f, .105f, -.74f), new(.53f, .100f, -.60f), new(.60f, .096f, -.43f), new(.66f, .100f, -.26f), new(.73f, .128f, -.10f)); var lash = Shape(root, new(-.05f, .70f, -.58f), new(-.17f, .86f, -.63f), new(-.29f, 1.01f, -.55f), new(-.36f, 1.12f, -.38f), new(-.34f, 1.19f, -.22f)); var lash2 = Shape(root, new(.05f, .72f, -.55f), new(.20f, .90f, -.54f), new(.40f, 1.02f, -.42f), new(.56f, 1.02f, -.22f), new(.63f, .94f, -.04f));
        Make("Death", 1.4f, false, (p, u) =>
        {
            float t = u * 1.4f; var (at, face) = Wait(p, b, 0); float jolt = Key(t, 0, 0, .10f, 1, .30f, 0), l1 = Key(t, .02f, 0, .22f, 1, .44f, 0), l2 = Key(t, .20f, 0, .46f, 1), fall = Key(t, .42f, 0, .68f, 1, .75f, .94f, .83f, 1), slap = Bell((t - .74f) / .05f);
            // しぼむ：先にわきが床へ流れ、遅れて上の皮が沈み、1 度だけ小さく揺れて止まる
            float melt = Key(t, .26f, 0, .50f, .45f, .74f, .92f, .92f, 1), sink = Key(t, .30f, 0, .58f, .45f, .80f, .85f, 1.02f, 1.03f, 1.15f, .98f, 1.28f, 1);
            Puff(p, b, -.03f * jolt, .05f * jolt); p.Rot(b.Body, X, -.15f * jolt); p.Rot(b.Body, Z, .10f * l1 - .10f * l2 * (1 - melt));
            p.T[b.Top] += new Vector3(0, -.50f, 0) * sink - Y * (.02f * slap); foreach (var (i, o, far, tip) in new[] { (b.Left, X, .10f, 1.2f), (b.Right, -X, .12f, 1.2f), (b.Front, Z, .08f, 1.0f), (b.Back, -Z, .03f, .3f) }) { p.T[i] += o * (far * melt) - Y * (.28f * sink); p.Rot(i, Vector3.Cross(o, Y), tip * sink); }      // わきの皮は、上が内へ倒れ込む向きに寝かせる。沈めるだけだと皮の向きが横のまま残り、上から見て黒くなる
            var world = To(OnBody(p, b, To(To(at, lash, l1), lash2, l2)), floor, fall); for (int i = 1; i <= Links; i++) world[i] += new Vector3(0, .03f * Bell((t - .77f - .012f * i) / .035f), 0);
            Neck(p, b, world, Vector3.Lerp(Vector3.Lerp(face, new(-.3f, .5f, .8f), jolt), new(.35f, .30f, .85f), fall), fall); Open(p, b, .9f * jolt + .4f * fall * S(1.3f, .8f, t) - .25f * S(.9f, 1.3f, t));
            Wag(p, b, x => .4f * x * Sin(16 * t - 2 * x) * S(0, .08f, t) * S(.6f, .3f, t) - (.55f + .40f * x) * S(.45f, .85f, t), x => (.3f + .8f * x) * (l1 - .8f * l2) * S(1.0f, .5f, t) - .4f * x * S(.6f, 1, t));
        });
        return clips;
    }

    // ---- 組み立て ----
    public static Creature Make(int size)
    {
        var b = new Bones(); var patches = new List<Patch>(); var normals = new List<Func<float, float, Vector3>>(); Vector2 V(float x, float y) => new(x, y); static float A(float v) => v >= 1 ? 0 : v * Tau;
        void Add(Patch p, Func<float, float, Vector3> normal = null) { patches.Add(p); normals.Add(normal); }
        var sack = new Patch { Name = "sack", Lo = V(0, .005f), Hi = V(1, .56f), Nu = 72, Nv = 54, Pos = (u, v) => Tube(u * Tau, SackV.Inv(v)), Paint = (u, v) => BodyPaint(u * Tau, SackV.Inv(v)), Height = (u, v) => BodyHeight(u * Tau, SackV.Inv(v)), Weight = (u, v, _) => b.Skin(u * Tau, SackV.Inv(v)) }; Add(sack, (u, v) => Normal(u * Tau, SackV.Inv(v)));
        // 細長い部品は、画像では横に寝かせる（u が長さ、v がまわり）。節の細かさが足りるようにするため
        Add(new Patch { Name = "neck", Lo = V(.005f, .575f), Hi = V(.995f, .815f), Nu = (int)Round(5 * NeckV.Total), Nv = 48, Wrap = false, Flip = true, Pos = (u, v) => Tube(A(v), NeckV.Inv(u)), Paint = (u, v) => BodyPaint(A(v), NeckV.Inv(u)), Height = (u, v) => BodyHeight(A(v), NeckV.Inv(u)), Weight = (u, v, _) => b.Skin(A(v), NeckV.Inv(u)) }, (u, v) => Normal(A(v), NeckV.Inv(u)));
        Add(new Patch { Name = "cup", Lo = V(.005f, .83f), Hi = V(.44f, .995f), Nu = 48, Nv = 16, Pos = (u, v) => Tube(u * Tau, CupV.Inv(v)), Paint = (u, v) => CupPaint(u * Tau, CupV.Inv(v)), Height = (u, v) => CupHeight(u * Tau, CupV.Inv(v)), Weight = (u, v, _) => b.Skin(u * Tau, CupV.Inv(v)) }, (u, v) => Normal(u * Tau, CupV.Inv(v)));
        Add(new Patch { Name = "tail", Lo = V(.455f, .83f), Hi = V(.995f, .905f), Nu = 44, Nv = 12, Wrap = false, Pos = (u, v) => TailPos(A(v), u), Paint = (u, v) => TailPaint(A(v), u), Height = (u, v) => TailHeight(A(v), u), Weight = (u, v, _) => b.Tip(A(v), u) }, (u, v) => TailNormal(A(v), u));
        foreach (var j in Jaws) Add(new Patch { Name = "jaw", Lo = V(.455f, .92f), Hi = V(.70f, .995f), Nu = 22, Nv = 10, Wrap = false, Flip = true, Pos = (u, v) => JawPos(j, u, v), Paint = JawPaint, Height = (u, v) => .0016f * Tooth(u, v), Weight = (_, _, _) => new() { (b.Head, 1) } }, (u, v) => { u = Math.Clamp(u, .04f, .96f); v = Math.Clamp(v, .04f, .96f); return Vector3.Normalize(Vector3.Cross(JawPos(j, u, v + .02f) - JawPos(j, u, v - .02f), JawPos(j, u + .02f, v) - JawPos(j, u - .02f, v))); });
        int painted = patches.Count - 2;      // あごの画像は 3 枚で共用し、いぼは胴の画像をそのまま使う
        for (int i = 0; i < Warts.Length; i++)
        {
            int n = i; var w = b.Skin(Warts[n].a, Warts[n].k); Add(new Patch { Name = "wart", Nu = 12, Nv = 4, Flip = true, Pos = (u, v) => WartPos(n, u, v), Weight = (u, v, _) => { var (a, k) = WartUv(n, u, v); return b.Skin(a, k); } });
        }
        var (color, normal, rm) = Skin.Bake(patches.Take(painted), size); var mat = new Mat { Name = "Body", Base = color, Normal = normal, Rough = rm }; var all = new Mesh { Name = "Appirudda", Mat = mat };
        for (int n = 0; n < patches.Count; n++)
        {
            var p = patches[n]; var m = Skin.Grid(p, mat); int wart = n - painted - 2;
            for (int j = 0, i = 0; j <= p.Nv; j++) for (int k = 0; k <= p.Nu; k++, i++)
            {
                float u = k / (float)p.Nu, v = j / (float)p.Nv; if (normals[n] != null) m.N[i] = normals[n](u, v);      // 面の継ぎ目で光り方が切れないよう、式から直に求める
                if (wart >= 0) { var (a, r) = WartUv(wart, u, v); a -= Tau * Floor(a / Tau); m.T[i] = sack.Lo + (sack.Hi - sack.Lo) * V(a / Tau, SackV[r] / SackV.Total); if (j == p.Nv) m.N[i] = Normal(a, r); }
            }
            int o = all.V.Count; all.V.AddRange(m.V); all.N.AddRange(m.N); all.T.AddRange(m.T); all.J.AddRange(m.J); all.Wt.AddRange(m.Wt); all.I.AddRange(m.I.Select(i => i + o));
        }
        return new Creature { Name = "Appirudda", Rig = b.Rig, Clips = Clips(b), Base = color, Normal = normal, Rm = rm, Parts = new() { all } };
    }
}
