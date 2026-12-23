using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>
/// イド。煙の線で描いた獣の顔。原作のドット絵（32×32、黒地にクリーム色の線・赤い目・赤い口・白い牙）を立体の上へ写す。
/// 画面に出る煙は UE の Niagara が作る。ここで作るのは、煙が湧く線・暗い煙が湧く頭の面・光る目と口・牙。
/// </summary>
public static class Ido
{
    // 線の座標は、ドット絵を 25 倍に拡大した画素で書く（1 ドット＝約 23 画素）。1 ドットを 3.4cm にする。
    const float Unit = .034f / 23.1f, MidX = 372, MidY = 400, Lift = .95f;
    static Vector2 At(float px, float py) => new((px - MidX) * Unit, Lift + (MidY - py) * Unit);
    static readonly Vector2 EyeL = At(204, 238), EyeR = At(506, 238), MouthC = At(378, 584);

    static float Bell(float x, float w) => Exp(-x * x / (w * w));
    /// <summary>顔の面の奥行き。鼻先と口が前へ出て、目はくぼむ。</summary>
    static float Depth(float x, float y)
    {
        float u = x / .62f, v = (y - .96f) / .64f, d = .36f * Sqrt(Max(.02f, 1 - u * u - v * v)); d += .17f * Bell(x, .27f) * Bell(y - .76f, .22f) + .075f * Bell(x, .075f) * Sdf.Smooth(.76f, .90f, y) * Sdf.Smooth(1.36f, 1.16f, y);
        foreach (var e in new[] { EyeL, EyeR }) { float dx = x - e.X, dy = y - e.Y; d -= .055f * Bell(dx, .12f) * Bell(dy, .07f); d += .055f * Bell(dx, .15f) * Bell(dy - .085f, .05f); } return d - .05f;
    }
    static Vector3 On(Vector2 p, float lift = 0) => new(p.X, p.Y, Depth(p.X, p.Y) + lift);
    static Vector3 Spline(IReadOnlyList<Vector3> k, float t) { t *= k.Count - 1; int i = Math.Clamp((int)t, 0, k.Count - 2); t -= i; var a = k[Math.Max(i - 1, 0)]; var b = k[i]; var c = k[i + 1]; var d = k[Math.Min(i + 2, k.Count - 1)]; return .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t); }

    /// <summary>
    /// 煙が湧く線。細い管にして、面から点を選ぶと線の上に散るようにする。
    /// 法線には「線の向き」を入れる（粒を線に沿って流すため）。UV の U＝粒の大きさ、V＝ほどけやすさ（0 顔〜1 たてがみ）。
    /// </summary>
    public static Mesh Lines()
    {
        var m = new Mesh { Name = "Lines", Mat = new Mat { Name = "IdoLines", Fn = p => new Look { Color = new(.02f, .02f, .02f), Emissive = new Vector3(.75f, .66f, .36f) * (1 - .45f * p.Uv.Y), Alpha = 1 } } }; var rnd = new Random(8); float R(float a, float b) => a + (b - a) * rnd.NextSingle();
        void Tube(IReadOnlyList<Vector3> k, float r, float size, float loose, int n = 14)
        {
            int o = m.V.Count; for (int i = 0; i <= n; i++) { float t = i / (float)n; var c = Spline(k, t); var tg = Vector3.Normalize(Spline(k, Min(1, t + .02f)) - Spline(k, Max(0, t - .02f))); var a = Vector3.Normalize(Vector3.Cross(tg, Abs(tg.Z) < .8f ? Vector3.UnitZ : Vector3.UnitX)); var b = Vector3.Cross(tg, a); float rr = r * (loose > .5f ? 1 - .65f * t : .55f + .45f * Sin(PI * Math.Clamp(t * .9f + .05f, 0, 1))); for (int s = 0; s < 3; s++) { float an = s * 2 * PI / 3; m.V.Add(c + (a * Cos(an) + b * Sin(an)) * rr); m.N.Add(tg); m.T.Add(new(size, loose)); m.C.Add(new(t, 0, 0, 1)); } }
            for (int i = 0; i < n; i++) for (int s = 0; s < 3; s++) { int a = o + i * 3 + s, b = o + i * 3 + (s + 1) % 3; m.Tri(a, b, a + 3); m.Tri(b, b + 3, a + 3); }
        }
        void Face(bool both, float r, float size, params float[] px) { foreach (float s in both ? new[] { 1f, -1 } : new[] { 1f }) { var k = new List<Vector3>(); for (int i = 0; i < px.Length; i += 2) k.Add(On(At(s > 0 ? px[i] : 710 + (both ? R(-5, 5) : 0) - px[i], px[i + 1] + (s > 0 ? 0 : R(-6, 6))), .012f)); Tube(k, r, size, 0); } }
        // 顔の線。左半分を書き、右は少しずらして写す
        Face(true, .0125f, .62f, 318, 292, 300, 246, 264, 212, 214, 176, 156, 158, 96, 164);                                  // 怒った眉（いちばん太い線）
        Face(true, .0070f, .42f, 296, 214, 268, 172, 224, 142, 176, 128);                                                    // 眉の上のしわ
        Face(true, .0080f, .42f, 306, 300, 258, 318, 210, 304, 160, 270, 108, 250, 62, 246);                                 // 下まぶた
        Face(true, .0065f, .40f, 62, 246, 52, 214, 70, 190, 104, 178); Face(true, .0060f, .38f, 250, 344, 204, 342, 150, 322, 112, 288);   // 目尻・目の下のしわ
        Face(true, .0080f, .42f, 326, 236, 316, 290, 312, 336, 276, 372, 236, 392, 216, 416, 232, 444, 268, 440);             // 鼻すじから小鼻
        Face(false, .0085f, .42f, 240, 408, 300, 400, 355, 396, 412, 400, 474, 408); Face(false, .0070f, .40f, 308, 424, 326, 458, 355, 474, 386, 458, 402, 424); // 鼻の頭
        Face(true, .0075f, .42f, 78, 338, 120, 356, 156, 380, 160, 430, 156, 482, 172, 520); Face(true, .0065f, .40f, 212, 446, 196, 480, 180, 516);              // ほおのしわ
        Face(false, .0135f, .60f, 172, 536, 226, 500, 284, 474, 330, 480, 374, 490, 424, 480, 478, 482, 536, 504, 588, 534);  // 上くちびる
        Face(false, .0115f, .56f, 172, 536, 180, 580, 200, 630, 224, 680); Face(false, .0115f, .56f, 588, 534, 584, 580, 562, 636, 530, 682); Face(false, .0125f, .58f, 224, 680, 290, 692, 372, 676, 456, 694, 530, 682);           // 口の横と下くちびる
        Face(true, .0070f, .42f, 236, 724, 282, 742, 330, 734); Face(true, .0065f, .40f, 128, 560, 140, 610, 168, 660, 196, 706);                                // あご
        Face(false, .0070f, .40f, 312, 128, 340, 134, 366, 128, 400, 134); Face(false, .0065f, .38f, 352, 134, 356, 170, 350, 206, 356, 238);                    // ひたいの縦じわ
        Face(true, .0070f, .42f, 292, 104, 288, 70, 318, 58, 350, 74, 356, 104); Face(true, .0060f, .40f, 236, 104, 208, 84, 168, 76);
        // ドット絵のまわりの線（たてがみ）。顔のふちから外と後ろへ流れる
        void Mane(float z0, float z1, float r, params float[] px) { var k = new List<Vector3>(); int n = px.Length / 2; for (int i = 0; i < n; i++) { var p = At(px[i * 2], px[i * 2 + 1]); float t = i / (n - 1f); k.Add(new(p.X, p.Y, z0 + (z1 - z0) * t + .015f * Sin(i * 2.1f))); } Tube(k, r, .62f, .55f + .35f * rnd.NextSingle(), 18); }
        Mane(.14f, .00f, .0085f, 176, 124, 130, 108, 68, 112, 58, 80, 110, 58, 190, 46, 236, 40); Mane(.10f, -.02f, .0075f, 84, 296, 96, 340, 70, 372, 62, 416); Mane(.08f, -.06f, .0075f, 108, 404, 92, 440, 56, 456, 30, 486); Mane(.08f, -.04f, .0075f, 118, 500, 96, 546, 62, 572, 60, 626); Mane(.10f, -.02f, .0075f, 160, 596, 130, 634, 104, 650, 98, 676); Mane(.05f, -.05f, .0070f, 44, 660, 84, 686, 66, 720);
        Mane(.14f, .02f, .0080f, 394, 34, 390, 70, 448, 66, 462, 96); Mane(.12f, -.02f, .0085f, 480, 44, 546, 42, 566, 70, 620, 66, 700, 62); Mane(.12f, .00f, .0080f, 548, 150, 580, 104, 610, 132, 656, 134); Mane(.08f, -.05f, .0075f, 612, 208, 650, 156, 700, 156, 748, 186); Mane(.10f, -.04f, .0080f, 660, 214, 668, 290, 636, 334, 566, 346); Mane(.05f, -.08f, .0070f, 700, 268, 736, 270, 768, 304);
        Mane(.08f, -.05f, .0075f, 680, 360, 722, 372, 738, 418); Mane(.10f, .00f, .0075f, 566, 362, 600, 394, 602, 470, 572, 462); Mane(.06f, -.08f, .0075f, 646, 470, 690, 506, 736, 476, 712, 448); Mane(.08f, -.04f, .0075f, 610, 520, 650, 552, 700, 572, 736, 624); Mane(.06f, -.06f, .0080f, 590, 664, 660, 660, 672, 712, 694, 742); Mane(.10f, .02f, .0070f, 152, 700, 162, 744); Mane(.12f, .04f, .0070f, 308, 706, 330, 738, 356, 742); Mane(.12f, .02f, .0070f, 402, 730, 436, 736, 440, 768); Mane(.10f, .00f, .0070f, 516, 752, 588, 762);
        // 横と後ろのたてがみ。正面の絵には無いので、放射状に足す
        for (int i = 0; i < 74; i++)
        {
            float a = i * 2.39996f, back = i / 74f; var d = new Vector2(Cos(a), Sin(a)); if (d.Y < -.55f && i % 3 != 0) continue; float rim = Lerp(.98f, .30f, back * back); var p = new Vector3(d.X * .40f * rim, .98f + d.Y * .43f * rim, Lerp(.06f, -.36f, back)); var v = Vector3.Normalize(new Vector3(d.X * (1 - .4f * back), d.Y * .8f + .45f, -.35f - .9f * back)); var side = Vector3.Normalize(Vector3.Cross(v, Vector3.UnitZ + v * .3f)); float len = R(.22f, .42f), ph = R(0, 6), am = R(.02f, .045f); var k = new List<Vector3>(); for (int j = 0; j < 7; j++) { float t = j / 6f; k.Add(p + v * (len * t) + side * (am * Sin(ph + t * 6.5f) * (.3f + t)) + Vector3.UnitY * (.09f * t * t)); } Tube(k, R(.007f, .0105f), R(.62f, .9f), R(.75f, 1f), 16);
        }
        return m;
        static float Lerp(float a, float b, float t) => a + (b - a) * t;
    }

    /// <summary>暗い煙が湧く頭の面。線の少し奥にあり、向こうの景色を隠して線と目を読みやすくする。</summary>
    public static Mesh Body()
    {
        var m = Sdf.Surface(p => { float front = Depth(p.X, p.Y) - .085f; float head = Sdf.Ell(p, new(0, .97f, -.10f), new(.42f, .46f, .40f)), jaw = Sdf.Ell(p, new(0, .74f, .08f), new(.30f, .27f, .26f)); return Sdf.SMax(Sdf.SMax(Sdf.SMin(head, jaw, .12f), p.Z - front, .05f), -Sdf.Ell(p, new(MouthC.X, MouthC.Y, .42f), new(.33f, .215f, .42f)), .04f); }, new(-.6f, .3f, -.6f), new(.6f, 1.6f, .5f), .04f); m.Name = "Body"; m.Mat = new Mat { Name = "IdoBody", Color = new(.03f, .028f, .03f, 1), Roughness = 1 }; foreach (var v in m.V) { m.T.Add(new(v.X, v.Y)); m.C.Add(new(.02f, .02f, .025f, 1)); } return m;
    }

    // 口の形。左右の端は下がり、上下のくちびるは中央がうねる
    const float MouthW = .238f; static float Close(float s) => Pow(Max(0, 1 - Pow(Abs(s), 3.2f)), .55f);
    static float MouthTop(float s) => MouthC.Y - .010f + (.118f + .020f * Cos(s * 5.2f)) * Close(s) * (1 - .18f * s * s); static float MouthLow(float s) => MouthC.Y - .010f - (.122f + .012f * Cos(s * 6)) * Close(s) * (1 - .10f * s * s);

    /// <summary>光る所。目と口の中だけ。頂点色 R＝光の強さ、G＝口、B＝目。UV は炎の模様を流す向き。</summary>
    public static Mesh Fire()
    {
        var m = new Mesh { Name = "Fire", Mat = new Mat { Name = "IdoFire", TwoSided = true, Fn = p => new Look { Emissive = Vector3.Lerp(new(.35f, .018f, .001f), new(3.2f, .62f, .05f), p.C.X), Alpha = 1 } } };
        void Grid(int nu, int nv, Func<float, float, (Vector3 p, Vector4 c, Vector2 t)> f) { int o = m.V.Count; for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) { var (p, c, t) = f(i / (float)nu, j / (float)nv); m.V.Add(p); m.C.Add(c); m.T.Add(t); } for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) { int a = o + j * (nu + 1) + i; m.Tri(a, a + 1, a + nu + 1); m.Tri(a + 1, a + nu + 2, a + nu + 1); } }
        Grid(40, 24, (u, v) => { float s = (u * 2 - 1) * .999f, x = MouthC.X + s * MouthW, y = MouthLow(s) + (MouthTop(s) - MouthLow(s)) * v, bowl = Sqrt(Max(0, 4 * v * (1 - v))) * Sqrt(Max(0, 1 - s * s)); return (new(x, y, Depth(x, y) - .012f - .20f * bowl), new(Pow(bowl, 1.6f) * (.55f + .45f * (1 - v)), 1, 0, 1), new(x * 3, y * 3)); });
        foreach (var (e, side) in new[] { (EyeL, 1f), (EyeR, -1f) })
        {
            const float L = .096f, H = .037f; float an = -.66f * side; var ax = new Vector2(Cos(an), Sin(an)); var ay = new Vector2(-ax.Y, ax.X);
            Grid(16, 12, (u, v) => { float a = u * 2 * PI, r = v, lx = Cos(a) * r * L, ly = Sin(a) * r * H * (1 + .25f * Cos(a) * -side) * Sqrt(Max(.05f, 1 - .55f * Cos(a) * Cos(a) * r)); if (ly > 0) ly *= .72f; var p = e + ax * lx + ay * ly; return (new(p.X, p.Y, Depth(e.X, e.Y) + .012f + .022f * (1 - r * r) + (p.X - e.X) * (Depth(e.X + .03f, e.Y) - Depth(e.X - .03f, e.Y)) / .06f), new(1 - r, 0, 1, 1), new(lx * 6, ly * 6)); });
        }
        m.SmoothNormals(); return m;
    }

    /// <summary>牙。上下のくちびるの内側に、大きさをそろえずに並べる。頂点色 R＝根元 0〜先 1。</summary>
    public static Mesh Teeth()
    {
        var m = new Mesh { Name = "Teeth", Mat = new Mat { Name = "IdoTeeth", Fn = p => new Look { Color = Vector3.Lerp(new(.42f, .20f, .10f), new(.72f, .66f, .54f), Sdf.Smooth(0, .4f, p.C.X)), Alpha = 1 } } };
        void Tooth(float s, bool up, float len, float r)
        {
            const int S = 9, H = 8; float x = MouthC.X + s * MouthW, y = up ? MouthTop(s) + .012f : MouthLow(s) - .012f, z = Depth(x, up ? MouthTop(s) : MouthLow(s)) - .024f; var b = new Vector3(x, y, z); var t = new Vector3(x * .97f, y + (up ? -len : len), z + .012f); var ax = Vector3.Normalize(t - b); var u = Vector3.Normalize(Vector3.Cross(ax, Vector3.UnitZ)); var v = Vector3.Cross(ax, u); int o = m.V.Count;
            for (int i = 0; i <= H; i++) { float k = i / (float)H, rr = r * Pow(1 - k, .62f) * (1 + .16f * Sin(k * PI)); var c = Vector3.Lerp(b, t, k) - Vector3.UnitZ * (.20f * len * k * k); for (int j = 0; j < S; j++) { float a = 2 * PI * j / S; var n = u * Cos(a) + v * Sin(a) * .8f; m.V.Add(c + n * rr); m.N.Add(Vector3.Normalize(n + ax * .35f)); m.T.Add(new(j / (float)S, k)); m.C.Add(new(k, 0, 0, 1)); } }
            for (int i = 0; i < H; i++) for (int j = 0; j < S; j++) { int a = o + i * S + j, b2 = o + i * S + (j + 1) % S; m.Tri(a, b2, a + S); m.Tri(b2, b2 + S, a + S); }
        }
        foreach (var (s, l, r) in new[] { (-.80f, .052f, .020f), (-.60f, .108f, .029f), (-.40f, .058f, .022f), (-.22f, .046f, .021f), (-.04f, .050f, .021f), (.14f, .044f, .021f), (.32f, .058f, .022f), (.52f, .112f, .030f), (.72f, .060f, .022f), (.87f, .040f, .017f) }) Tooth(s, true, l, r);
        foreach (var (s, l, r) in new[] { (-.70f, .058f, .021f), (-.48f, .098f, .028f), (-.29f, .046f, .021f), (-.11f, .040f, .021f), (.06f, .044f, .021f), (.23f, .042f, .021f), (.41f, .100f, .028f), (.61f, .056f, .021f), (.78f, .044f, .018f) }) Tooth(s, false, l, r);
        return m;
    }

    /// <summary>つなぎ目の無い煙の筋の絵。R=細い筋、G=濃さ、B=大きなむら。目と口の炎のゆらぎに使う。</summary>
    public static Img SmokeTile(int size)
    {
        var im = new Img(size, size); Parallel.For(0, size, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, y =>
        {
            for (int x = 0; x < size; x++)
            {
                var p = new Vector3(x / (float)size, y / (float)size, 0); float N(Vector3 v, int f, int o, float z) => Sdf.Fbm(new(v.X * f, v.Y * f, z), o, f);
                var w1 = new Vector3(N(p, 3, 3, 1.3f), N(p, 3, 3, 7.7f), 0); var q = p + w1 * .30f; var w2 = new Vector3(N(q, 5, 3, 3.1f), N(q, 5, 3, 9.2f), 0); var r = q + w2 * .16f; float a = N(r, 4, 5, 5.5f), b = N(r, 7, 4, 2.2f);
                float fil = Pow(Max(0, 1 - Abs(a) * 4.2f), 2.2f) * .7f + Pow(Max(0, 1 - Abs(b) * 4.6f), 3f) * .5f, den = Sdf.Smooth(-.32f, .38f, a + w1.X * .6f); im[x, y] = new(Math.Clamp(fil, 0, 1), den, Math.Clamp(.5f + N(p, 3, 4, 11.5f) * 1.3f, 0, 1), 1);
            }
        }); return im;
    }
    /// <summary>煙の粒の絵。4×4 に並べる。上の 8 枚は横へ流れる細い筋、下の 8 枚は丸くふくらむ煙。R=明るさ、A=濃さ。</summary>
    public static Img Puffs(int size)
    {
        var im = new Img(size, size); int c = size / 4; Parallel.For(0, 16, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, k =>
        {
            bool streak = k < 8; for (int y = 0; y < c; y++) for (int x = 0; x < c; x++)
            {
                float u = (x + .5f) / c * 2 - 1, v = (y + .5f) / c * 2 - 1, z = k * 7.3f, a, l;
                if (streak)
                {
                    float w = v + .30f * Sdf.Fbm(new(u * 1.3f, 0, z), 2) + .16f * Sdf.Fbm(new(u * 3, v * 3, z + 3), 3), wide = .30f + .12f * Sin(u * 2.2f + k), body = Bell(w, wide), fil = Pow(Max(0, 1 - Abs(Sdf.Fbm(new(u * 1.1f, w * 5.5f, z + 9), 4)) * 2.7f), 1.7f); float ends = Sdf.Smooth(1f, .35f, Abs(u)) * Sdf.Smooth(1f, .75f, Abs(v)); a = body * (.25f + .95f * fil) * ends; l = .45f + .55f * fil * body;
                }
                else
                {
                    float r = Sqrt(u * u + v * v), f = Sdf.Fbm(new(u * 1.7f, v * 1.7f, z), 5), g = Sdf.Fbm(new(u * 3.1f + f, v * 3.1f - f, z + 5), 4); a = Sdf.Smooth(.98f, .20f, r + f * .75f) * Sdf.Smooth(1f, .72f, r) * Math.Clamp(.72f + g * 1.1f, 0, 1); l = Math.Clamp(.62f + g * .9f - v * .12f, 0, 1);
                }
                im[k % 4 * c + x, k / 4 * c + y] = new(l, l, l, Math.Clamp(a, 0, 1));
            }
        }); return im;
    }
}
