using System.Numerics;
using static System.MathF;
using static MonsterForge.Sdf;
namespace MonsterForge;

/// <summary>アイレスワーム（目の無い虫）。喉の奥から唇を回って尻尾の先まで、ひと続きの筒で作る。</summary>
public static class EyelessWorm
{
    const float Tau = 2 * PI;
    static readonly Vector3 M = new(0, .845f, .565f), F = Vector3.Normalize(new(0, .174f, .985f)), U = Vector3.Normalize(new(0, .985f, -.174f)); // 口の中心・向き・上

    // 口の輪（半径, 口の面から前への距離）。喉の奥 → 丸い土手になった白い歯ぐき → 濃い青の歯ぐき → 唇。内側ほど前へ盛り上げ、真横からも縞が見えるようにする
    static readonly (float r, float d)[] Oral = { (0, -.205f), (.048f, -.188f), (.066f, -.130f), (.067f, -.072f), (.067f, -.022f), (.074f, .024f), (.088f, .047f), (.106f, .046f), (.121f, .021f), (.139f, .027f), (.162f, .028f), (.186f, .002f), (.203f, -.012f), (.227f, -.007f), (.247f, -.030f) };
    // 胴の輪：腹側の z,y・背側の z,y・横の半径。元絵の外形をなぞる
    static readonly float[][] Trunk =
    {
        new[] { .562f, .597f, .452f, 1.076f, .240f }, new[] { .536f, .592f, .345f, 1.100f, .238f }, new[] { .513f, .580f, .205f, 1.095f, .247f }, new[] { .490f, .552f, .075f, 1.020f, .248f }, new[] { .478f, .515f, .000f, .900f, .238f },
        new[] { .484f, .474f, -.020f, .775f, .224f }, new[] { .500f, .430f, -.010f, .665f, .215f }, new[] { .505f, .340f, .018f, .570f, .215f }, new[] { .490f, .235f, .042f, .505f, .224f }, new[] { .445f, .120f, .050f, .458f, .234f },
        new[] { .360f, .026f, .040f, .436f, .240f }, new[] { .240f, -.012f, .020f, .436f, .238f }, new[] { .120f, -.014f, -.010f, .456f, .226f }, new[] { .010f, .010f, -.048f, .496f, .208f }, new[] { -.075f, .100f, -.086f, .546f, .190f },
        new[] { -.150f, .220f, -.128f, .605f, .175f }, new[] { -.215f, .340f, -.182f, .674f, .163f }, new[] { -.290f, .438f, -.258f, .745f, .154f }, new[] { -.375f, .498f, -.352f, .796f, .149f }, new[] { -.450f, .518f, -.446f, .806f, .143f },
        new[] { -.515f, .524f, -.519f, .786f, .131f }, new[] { -.555f, .548f, -.560f, .762f, .107f }, new[] { -.585f, .583f, -.589f, .727f, .072f }, new[] { -.600f, .618f, -.602f, .692f, .037f }, new[] { -.606f, .655f, -.606f, .655f, 0 }
    };
    static readonly int Lip = Oral.Length;                                                   // 胴の輪の番号が始まる所
    static readonly float[] Groove = { -1.4f, 1.3f, 2.45f, 3.5f, 4.5f, 6.15f, 7.75f, 9.3f, 10.8f, 12.1f, 13.5f, 15.1f, 16.6f, 18.05f, 19.55f, 26.5f }; // 節の境目（胴の輪の番号）
    static readonly (Vector2 b, Vector2 d, float w)[] Rings = Oral.Select(o => { var c = M + F * o.d; var h = U * o.r; return (new Vector2(c.Z - h.Z, c.Y - h.Y), new Vector2(c.Z + h.Z, c.Y + h.Y), o.r * 1.03f); }).Concat(Trunk.Select(a => (new Vector2(a[0], a[1]), new Vector2(a[2], a[3]), a[4]))).ToArray();
    static float Size; static readonly float[] Along = Measure(); static readonly (float b, float d)[] SegLen = Groove.Zip(Groove.Skip(1), (a, b) => { var p = At(Lip + a); var q = At(Lip + b); return (Vector2.Distance(p.b, q.b), Vector2.Distance(p.d, q.d)); }).ToArray();

    static (Vector2 b, Vector2 d, float w) At(float t)
    {
        t = Math.Clamp(t, 0, Rings.Length - 1.0001f); int i = (int)t; float f = t - i; (Vector2 b, Vector2 d, float w) R(int k) => Rings[Math.Clamp(k, 0, Rings.Length - 1)]; var (a, b, c, e) = (R(i - 1), R(i), R(i + 1), R(i + 2));
        float k0 = f * (-.5f + f * (1 - .5f * f)), k1 = 1 + f * f * (-2.5f + 1.5f * f), k2 = f * (.5f + f * (2 - 1.5f * f)), k3 = f * f * (-.5f + .5f * f);
        return (a.b * k0 + b.b * k1 + c.b * k2 + e.b * k3, a.d * k0 + b.d * k1 + c.d * k2 + e.d * k3, Max(0, a.w * k0 + b.w * k1 + c.w * k2 + e.w * k3));
    }
    // 画像の細かさがそろうように、v を面の上の長さに合わせる。見えない喉の奥は減らし、丸みの要る口の縁へ回す
    static float[] Measure()
    {
        const int n = 4000; var s = new float[n + 1]; var p = At(0); for (int i = 1; i <= n; i++) { var q = At(i * (Rings.Length - 1f) / n); float t = i * (Rings.Length - 1f) / n; s[i] = s[i - 1] + (Vector2.Distance(p.b, q.b) + Vector2.Distance(p.d, q.d)) / 2 * (.40f + 1.1f * Smooth(2.8f, 4.4f, t) - .5f * Smooth(11.5f, 14, t)); p = q; } Size = s[n]; for (int i = 0; i <= n; i++) s[i] /= Size; return s;
    }
    static float T(float v) { int i = Array.BinarySearch(Along, v); if (i < 0) i = Math.Clamp(~i, 1, Along.Length - 1); else return i * (Rings.Length - 1f) / (Along.Length - 1); return (i - 1 + (v - Along[i - 1]) / (Along[i] - Along[i - 1])) * (Rings.Length - 1f) / (Along.Length - 1); }
    static float V(float t) { float x = t / (Rings.Length - 1) * (Along.Length - 1); int i = Math.Clamp((int)x, 0, Along.Length - 2); return Along[i] + (Along[i + 1] - Along[i]) * (x - i); }
    static Vector3 Mix(Vector3 a, Vector3 b, float t) => Vector3.Lerp(a, b, Math.Clamp(t, 0, 1));

    /// <summary>なめらかな筒（節の無い形）の点と外向き。u=0 は腹の真ん中。</summary>
    static (Vector3 p, Vector3 n) Tube(float u, float t)
    {
        var (b, d, w) = At(t); float a = u * Tau, c = Cos(a), s = Sin(a); var h = (d - b) / 2; var m = (b + d) / 2; float l = Max(h.Length(), 1e-4f); var k = h / l; w = Max(w, 1e-4f);
        var n = new Vector3(s / w, -k.Y * c / l, -k.X * c / l); return (new(w * s, m.Y - h.Y * c, m.X - h.X * c), n.LengthSquared() > 1e-6f ? Vector3.Normalize(n) : default);
    }
    /// <summary>節の番号と、節の中の位置（0 と 1 が境目）。境目を少し波打たせて、機械の蛇腹に見せない。</summary>
    static (int i, float f) Seg(Vector3 p, float t) { t = t - Lip + .16f * Noise(p * 5 + new Vector3(3)); int i = Math.Clamp(Array.FindLastIndex(Groove, g => g <= t), 0, Groove.Length - 2); return (i, Math.Clamp((t - Groove[i]) / (Groove[i + 1] - Groove[i]), 0, 1)); }
    static float Roll(float f) => Pow(Max(0, 1 - Pow(Abs(2 * f - 1), 2.4f)), .62f);

    static float Len(int i, float u) => SegLen[i].b + (SegLen[i].d - SegLen[i].b) * (1 - Cos(u * Tau)) / 2;

    static Vector3 Pos(float u, float v)
    {
        float t = T(v); var (p, n) = Tube(u, t); float body = Smooth(Lip - 1.2f, Lip + .4f, t), tip = 1 - Smooth(Lip + 21, Lip + 24, t), a = u * Tau;
        if (body > 0) { var (i, f) = Seg(p, t); p += n * body * tip * (Math.Clamp(Len(i, u) * .26f, .006f, .036f) * Roll(f) - .020f + .012f * Noise(p * 4.5f)); }
        float lip = Smooth(11, 13, t) * (1 - Smooth(Lip, Lip + 1.4f, t)); if (lip > 0) p += n * lip * (.003f * Sin(a * 8 + 2 * Noise(p * 6)) + .010f * Noise(p * 6));    // 唇のふちの大きな波
        float gum = Smooth(5, 6.4f, t) * (1 - Smooth(9.8f, 11, t)); p += n * gum * .0035f * Cos(a * 5 + 2 * Noise(p * 6));    // 歯ぐきのゆるい波。細かいひだは Height に任せる
        p.Y = SMax(p.Y, 0, .07f); p.Y -= .0055f * (1 - Smooth(0, .25f, p.Y)); return p;
    }

    // 歯の列（本数・輪の番号・長さ・太さ・ずらし・前への傾き）。まばらに傾け、所々を短い欠けた歯にする
    static readonly (int n, float t, float len, float rad, float turn, float fore)[] Rows = { (18, 9.8f, .056f, .0108f, 0, .55f), (15, 6.7f, .062f, .0108f, .5f, .30f), (10, 4.5f, .052f, .0100f, .25f, .10f) };
    static float ToothU(int row, int i) => (i + Rows[row].turn + .22f * Sin(i * 2.3f + row * 1.9f) + 1) / Rows[row].n % 1;
    static float ToothSize(int row, int i) => (i * 5 + row * 3) % 13 == 4 ? .52f : 1 + .26f * Sin(i * 3.7f + row);
    static readonly (Vector3 p, float t)[] Roots = Rows.SelectMany((r, k) => Enumerable.Range(0, r.n).Select(i => (Tube(ToothU(k, i), r.t).p, r.t))).ToArray();
    /// <summary>いちばん近い歯の中心までの距離（m）。歯ぐきの盛り上がりと暗さに使う。</summary>
    static float Root(Vector3 p, float t) { float best = 1; if (t < 13) foreach (var (q, k) in Roots) if (Abs(k - t) < 2.5f) best = Min(best, Vector3.DistanceSquared(p, q)); return Sqrt(best); }
    // 古い傷（始まりの u・節の位置、終わりの u・節の位置）
    static readonly Vector4[] Scars = { new(.20f, 7.2f, .33f, 8.9f), new(.73f, 1.9f, .64f, 3.6f), new(.80f, 9.2f, .71f, 10.6f), new(.40f, 2.2f, .30f, 3.3f), new(.66f, 16.2f, .75f, 17.4f) };
    /// <summary>傷の芯からの離れ（0 が芯、1 で消える）。両端は細くなって皮へ溶ける。</summary>
    static float Scar(float u, float r, Vector3 p)
    {
        float best = 9; foreach (var s in Scars) { if (r < s.Y - 1 || r > s.W + 1) continue; var k = new Vector2(1.35f, .055f); var a = new Vector2(s.X, s.Y) * k; var d = new Vector2(s.Z, s.W) * k - a; var q = new Vector2(u, r) * k - a; q += new Vector2(.014f, .010f) * Noise(p * 14); float f = Vector2.Dot(q, d) / d.LengthSquared(); if (f <= .01f || f >= .99f) continue; best = Min(best, (q - d * f).Length() / (.013f * Pow(Sin(PI * f), .8f) * (1 + .4f * Noise(p * 9)))); } return best;
    }

    static float Ridge(Vector3 p) => 1 - Min(1, Abs(Noise(p)) * 9);                            // 細い筋（血管・しわ）
    static (float cross, float grain, float vein, float pore) Detail(float u, float t, Vector3 p, float f, int i)
    {
        float a = u * Tau, near = Pow(Abs(2 * f - 1), 2), end = 1 - Smooth(Lip + 20.5f, Lip + 22.5f, t); var ring = new Vector3(Cos(a) * 2.2f, Sin(a) * 2.2f, V(t) * 75);
        float cross = (.5f + .5f * Noise(ring + p * 3) * end) * (.35f + .65f * near), grain = Max(0, Noise(p * 95) + .15f) + .5f * Max(0, Noise(p * 210)), vein = Ridge(p * 7.5f + .35f * new Vector3(Noise(p * 14), Noise(p * 14 + new Vector3(9)), Noise(p * 14 + new Vector3(17)))) * Smooth(-.15f, .3f, Noise(p * 3.1f + new Vector3(40)));
        foreach (var (at, k) in new[] { (.34f, 0f), (.66f, 20f) }) { var w = p * 6 + new Vector3(k); cross -= .75f * end * Smooth(-.25f, .25f, Noise(w)) * (1 - Smooth(.015f, .075f, Abs(f - at - .10f * Noise(p * 11 + new Vector3(k))))); }    // 節の中の浅いしわ。所々で途切れる
        cross *= Math.Clamp((Len(i, u) - .015f) / .06f, .12f, 1); float side = Min(Abs(u - .29f), Abs(u - .71f)) * 1.35f, q = new Vector2(side / .017f, (f - .5f) * .11f / .010f).Length(); return (cross, grain, vein, i > 1 && i < Groove.Length - 3 ? 1 - Smooth(.35f, 1.25f, q) : 0);
    }
    static float Height(float u, float v)
    {
        float t = T(v), a = u * Tau; var (p, _) = Tube(u, t); float body = Smooth(Lip - 1.2f, Lip + .3f, t), h = 0;
        if (body > 0) { var (i, f) = Seg(p, t); var (cr, gr, ve, po) = Detail(u, t, p, f, i); float s = Scar(u, t - Lip, p); h += body * (.0021f * cr + .0004f * gr + .0016f * Noise(p * 38) + .0011f * ve - .005f * po + .0007f * (1 - Smooth(0, .45f, s)) - .0015f * (1 - Smooth(.25f, 1, s))); }
        float rim = 1 - Smooth(Lip + .2f, Lip + 1.5f, t); if (rim > 0) h += rim * ((.0010f + .0020f * Smooth(10.5f, 12, t)) * Fold(a, t) + .0008f * Noise(p * 90) + .0016f * Noise(p * 28)) - (t < 4.8f ? .003f * Smooth(.8f, 2, t) * Sin(t * 9) : 0);
        float d = Root(p, t); h += .0055f * (1 - Smooth(.012f, .026f, d));    // 歯の周りの歯ぐきの盛り上がり
        return h;
    }
    /// <summary>口のまわりの放射状のしわ（1 が山、0 が谷）。唇から最初の節まで続ける。</summary>
    static float Fold(float a, float t) => 1 - Min(1, Abs(Noise(new(Cos(a) * 8, Sin(a) * 8, t * .32f)) + .3f * Noise(new(Cos(a) * 19, Sin(a) * 19, t * .5f + 9))) * 2.2f);
    static Texel Paint(float u, float v)
    {
        float t = T(v), a = u * Tau, r = t - Lip; var (p, _) = Tube(u, t); var (i, f) = Seg(p, t); var (cr, gr, ve, po) = Detail(u, t, p, f, i); float N(float s, float o) => Noise(p * s + new Vector3(o));
        float back = .5f - .5f * Cos(a) * (1 - Smooth(20.5f, 23.5f, r)), big = Fbm(p * 5, 3), mid = Fbm(p * 17 + new Vector3(5), 3), pit = 1 - Smooth(0, .20f, Min(f, 1 - f)), fine = N(60, 11);
        // 皮：背は水色、腹は白っぽい。灰緑と紫のむらを混ぜて、色を落ち着かせる
        float pale = 1 - Smooth(.10f, .36f, back + .22f * big); var c = Mix(new(.49f, .73f, .85f), new(.33f, .58f, .77f), Smooth(.55f, 1.05f, back + .5f * big));
        c = Mix(c, new(.40f, .57f, .55f), .55f * Smooth(.02f, .38f, N(4.3f, 30) + .4f * mid)); c = Mix(c, new(.80f, .81f, .75f), pale * .88f); c = Mix(c, new(.45f, .38f, .60f), (.48f - .14f * pale) * Smooth(.05f, .42f, N(5.7f, 70) + .5f * mid));
        c = Mix(c, new(.62f, .82f, .87f), .5f * Smooth(.05f, .35f, mid) * (1 - .5f * pale)); c = Mix(c, new(.23f, .39f, .56f), .60f * Smooth(.06f, .4f, -mid) * (1 - .7f * pale));
        float spot = Smooth(.02f, .42f, Noise(p * 19 + new Vector3(60) + 1.2f * new Vector3(mid, Noise(p * 31), big)) + .5f * big + .25f * mid) * Smooth(.35f, .8f, back); c = Mix(c, new(.15f, .25f, .45f), .52f * spot); c = Mix(c, new(.20f, .33f, .55f), .45f * (1 - Smooth(.012f, .035f, Abs(u - .5f + .02f * mid))) * Smooth(1, 2, r) * (1 - Smooth(19, 21, r)));    // 背の斑点と、透ける背の管
        float freckle = Smooth(.04f, .60f, N(52, 21) + .4f * big + .3f * N(110, 2)); c = Mix(c, new(.22f, .27f, .42f), freckle * (.42f - .22f * pale));                              // 細かいしみ
        c = Mix(c, new(.87f, .91f, .90f), .62f * Smooth(.70f, .95f, back + .25f * mid) * Smooth(14, 16, r) * (1 - Smooth(19.5f, 21.5f, r)));                      // 尻尾の上の白い照り
        // 濃い青の帯：藍・紺・紫のまだら。縁はかすれさせ、まわりへにじませる
        float w0 = r + .22f * mid + .16f * big + .16f * N(34, 3) + .10f * fine, wide = r + .5f * mid + .3f * big; float Bar(float x, float s) => Smooth(4.55f - s, 4.55f + s, x) * (1 - Smooth(6.12f - s, 6.12f + s, x)) + Smooth(12.1f - s, 12.1f + s, x) * (1 - Smooth(13.45f - s, 13.45f + s, x));
        float band = Bar(w0, .11f), halo = Bar(wide, .75f); var ink = Mix(new(.065f, .075f, .24f), new(.17f, .20f, .56f), Smooth(-.28f, .30f, N(11, 80) + .7f * mid + .25f * (back - .4f))); ink = Mix(ink, new(.29f, .16f, .47f), .75f * Smooth(.05f, .42f, N(8, 44) + .5f * mid)); ink = Mix(ink, new(.30f, .38f, .72f), .42f * Smooth(.05f, .55f, N(27, 52) + .5f * fine + .3f * mid));
        ink = Mix(ink, new(.36f, .39f, .70f), .42f * Max(ve, Ridge(p * 15 + .3f * new Vector3(mid, fine, big)) * Smooth(0, .3f, N(6, 15)))); c = Mix(c, new(.24f, .27f, .52f), .42f * halo * (1 - band)); c = Mix(c, ink, band * (.97f - .12f * Smooth(0, .6f, fine + .5f * mid)));
        c = Mix(c, new(.30f, .26f, .54f), ve * (.38f + .16f * pale) * (1 - band)); c = Mix(c, c * new Vector3(.40f, .42f, .58f), pit * .88f); c *= .90f + .13f * cr + .07f * gr; c = Mix(c, new(.10f, .09f, .20f), po * .85f);
        float s = Scar(u, r, p); c = Mix(c, c * new Vector3(.66f, .52f, .66f), .65f * (1 - Smooth(.2f, 1, s))); c = Mix(c, new(.66f, .61f, .68f), .5f * (1 - Smooth(0, .5f, s)));
        float dirt = (1 - Smooth(.0f, .17f, p.Y)) * Smooth(-.3f, .3f, big + .5f * mid); c = Mix(c, new(.36f, .32f, .26f), dirt * .62f);
        float slime = Smooth(.12f, .34f, Noise(new Vector3(p.X * 13, p.Y * 2.2f, p.Z * 13) + new Vector3(33))) * (1 - .7f * dirt); c = Mix(c, c * 1.12f + new Vector3(.02f, .03f, .01f), slime * .5f);    // 垂れた粘液の筋
        float rough = .37f + .10f * big + .07f * mid + .03f * gr + .20f * dirt - .05f * band; rough += (.21f - rough) * Max(.9f * pit, .75f * slime); var x = new Texel(c, Math.Clamp(rough, .18f, .75f), 1 - .55f * pit - .4f * po, .55f + .25f * pale);
        // 口：水色から白へは、放射状のしわに沿って不ぞろいに変わる
        float fold = 1 - Fold(a, t), streak = Noise(new(Cos(a) * 11, Sin(a) * 11, t * .25f)) + .5f * Noise(new(Cos(a) * 27, Sin(a) * 27, t * .4f)), mouth = 1 - Smooth(Lip - .75f, Lip + .85f, t + 1.5f * streak + .5f * mid); if (mouth <= 0) return x;
        var lip = Mix(new(.84f, .83f, .78f), new(.55f, .55f, .68f), .85f * fold + .8f * Max(0, mid)); lip = Mix(lip, new(.44f, .33f, .56f), .55f * Ridge(p * 13) + .30f * Smooth(.1f, .4f, streak)); lip = Mix(lip, new(.42f, .27f, .50f), .70f * (1 - Smooth(11.1f, 12.2f, t + .8f * mid)));
        var gum = Mix(new(.07f, .075f, .27f), new(.20f, .22f, .62f), .55f + 1.6f * mid + .8f * N(9, 80)); gum = Mix(gum, new(.33f, .15f, .47f), .7f * Smooth(.08f, .4f, N(13, 44))); gum = Mix(gum, new(.42f, .46f, .84f), .35f * Ridge(p * 17)) * (1.05f - .30f * fold);
        var inner = Mix(new(.84f, .82f, .79f), new(.58f, .47f, .62f), .45f * fold + 1.4f * Max(0, mid)); inner = Mix(inner, new(.50f, .26f, .44f), .35f * Ridge(p * 21) + .16f * Smooth(0, .4f, N(17, 90))); var gullet = Mix(new(.24f, .20f, .56f), new(.46f, .28f, .62f), Smooth(1.5f, 4.8f, t)) * (.92f + .30f * Sin(t * 9) + .6f * mid);
        float w = t + .5f * mid; var k = Mix(gullet, inner, Smooth(4.7f, 5.5f, w)); k = Mix(k, gum, Smooth(7.0f, 7.9f, w)); k = Mix(k, lip, Smooth(11.0f, 11.6f, w)); float root = 1 - Smooth(.011f, .021f, Root(p, t)); k = Mix(k, k * new Vector3(.42f, .27f, .42f), .85f * root);
        float ao = (.35f + .65f * Smooth(1.0f, 5.6f, t)) * (1 - .30f * root) * (1 - .28f * (1 - Smooth(.2f, .9f, Abs(t - 8.2f)))) * (1 - .28f * (1 - Smooth(.2f, .9f, Abs(t - 11.0f))));
        return new(Mix(x.Color, k, mouth), x.Rough + (.20f + .14f * Smooth(11.5f, 13, t) + .10f * mid - x.Rough) * mouth, 1 + (ao - 1) * mouth, .7f);
    }

    public static Creature Make(int size)
    {
        // 骨：胴の輪の中心に置く。床に付く base から、前（foot）と後ろ（hip）へ分かれる。口は喉（gullet）・内側の歯ぐき（jaw）・唇（lip）が別々に開く
        var rig = new Rig(); int root = rig.Add("root", -1, Vector3.Zero); Vector3 C(float r) { var (b, d, _) = At(Lip + r); var m = (b + d) / 2; return new(0, m.Y, m.X); }
        float[] at = { 3.4f, 5.7f, 7.8f, 9.4f, 10.8f, 12.2f, 13.6f, 15.3f, 16.9f, 18.3f, 19.6f }; int bas = rig.Add("base", root, C(11.5f)), foot = rig.Add("foot", bas, C(at[4])), hip = rig.Add("hip", bas, C(at[5])), sp1 = rig.Add("spine1", foot, C(at[3])), sp2 = rig.Add("spine2", sp1, C(at[2])), neck = rig.Add("neck", sp2, C(at[1])), head = rig.Add("head", neck, C(at[0]));
        var tail = new int[5]; for (int i = 0; i < 5; i++) tail[i] = rig.Add("tail" + (i + 1), i == 0 ? hip : tail[i - 1], C(at[6 + i])); int gul = rig.Add("gullet", head, M - F * .15f);
        var rho = Enumerable.Range(0, 8).Select(i => Vector3.UnitX * Sin(i * Tau / 8) - U * Cos(i * Tau / 8)).ToArray(); var lips = rho.Select((o, i) => rig.Add("lip" + (i + 1), head, M - F * .13f + o * .17f)).ToArray(); var jaws = Enumerable.Range(0, 4).Select(i => rig.Add("jaw" + (i + 1), head, M + rho[i * 2] * .085f)).ToArray();
        var chain = new[] { head, neck, sp2, sp1, foot, bas, hip }.Concat(tail).ToArray(); var vj = at.Select(r => V(Lip + r)).ToArray();
        List<(int, float)> Weight(float u, float v, Vector3 _)
        {
            float t = T(v), gum = Smooth(1.6f, 4.4f, t), rim = Smooth(7.0f, 11.2f, t), open = rim * (1 - Smooth(Lip - .5f, Lip + 1.9f, t)), rest = rim - open; var l = new List<(int, float)>(); int e = at.Length;
            float S(int i) { float h = .78f * Min(i > 0 ? vj[i] - vj[i - 1] : 1, i < e - 1 ? vj[i + 1] - vj[i] : 1); return Smooth(vj[i] - h, vj[i] + h, v); }
            if (t < Lip) l.Add((head, rest)); else for (int i = 0; i <= e; i++) l.Add((chain[i], rest * Max(0, (i == 0 ? 1 : S(i - 1)) - (i == e ? 0 : S(i)))));
            void Ring(int[] b, float k) { if (k <= 0) return; float x = u * b.Length; int i = (int)x % b.Length; float f = x - (int)x; f = f * f * (3 - 2 * f); l.Add((b[i], k * (1 - f))); l.Add((b[(i + 1) % b.Length], k * f)); }
            // 内側の骨は4本なので、間の角度では開きが足りず穴がひし形になる。そこへ唇の骨を少し混ぜて丸くする
            float side = Pow(Sin(u * 4 * PI), 2), mix = .17f * side * side * gum * (1 - rim); l.Add((gul, 1 - gum)); Ring(jaws, gum * (1 - rim) - mix); Ring(lips, open); l.Add((lips[(int)(u * 4) % 4 * 2 + 1], mix));
            return l;
        }
        var skin = new Patch { Name = "body", Nu = 64, Nv = 156, Lo = new(.002f, .002f), Hi = new(.998f, .92f), Pos = Pos, Height = Height, Paint = Paint, Weight = Weight, Flip = true };

        // 歯：太さを変えずに面へ刺す。付け根の面と同じ割り当てにして、口と一緒に動かす
        var teeth = new List<Patch>();
        for (int row = 0; row < 3; row++) for (int i = 0; i < Rows[row].n; i++)
        {
            var (_, t, len, rad, _, fore) = Rows[row]; float u = ToothU(row, i), v = V(t), z = ToothSize(row, i), e = i * 1.7f + row, q = (z < .6f ? 1.0f : .72f + .28f * z) * rad; var o = Pos(u, v); var ax = Vector3.UnitX * Sin(u * Tau) - U * Cos(u * Tau); var sd = Vector3.Normalize(Vector3.Cross(F, ax)); var w = Weight(u, v, o); var nrm = Vector3.Normalize(Vector3.Cross(Pos(u, v + .004f) - o, sd));
            len *= z; var b0 = o - nrm * .012f; var b1 = o + nrm * (.004f + len * .42f); var b2 = o + nrm * len * .45f + Vector3.Normalize(F * (fore + .2f * Sin(e * 2.9f)) - ax + sd * .30f * Sin(e * 4.1f)) * len * .85f; Vector3 Line(float k) => (b0 * (1 - k) + b1 * k) * (1 - k) + (b1 * (1 - k) + b2 * k) * k;    // 面から真っすぐ生えて、内側へ曲がるかぎ形
            float Thick(float k) => k < .30f ? 1.06f : 1.06f * Pow((1 - k) / .70f, z < .6f ? .42f : .85f);
            teeth.Add(new Patch { Name = "tooth", Nu = 10, Nv = 6, Lo = new(.02f, .935f), Hi = new(.98f, .996f), Weight = (_, _, _) => w, Pos = (a, s) => { float k = s < .5f ? s * .64f : .32f + (s - .5f) * 1.36f; var dir = Vector3.Normalize(Line(k + .01f) - Line(k - .01f)); var up = Vector3.Cross(dir, sd); return Line(k) + (sd * Cos(a * Tau) + up * Sin(a * Tau)) * q * Thick(k); },
                Height = (a, s) => { var g = new Vector3(Cos(a * Tau) * 3, Sin(a * Tau) * 3, s * 2); return .0005f * Noise(g); },
                Paint = (a, s) => { var g = new Vector3(Cos(a * Tau) * 3, Sin(a * Tau) * 3, s * 2); float n = Noise(g), m = Noise(new Vector3(g.X * 3, g.Y * 3, s * 3)), k = s + .05f * n; var c = Mix(Mix(new(.24f, .15f, .16f), new(.60f, .48f, .32f), Smooth(.16f, .36f, k + .05f * m)), new(.90f, .87f, .77f), Smooth(.34f, .72f, k + .08f * m));  return new(c * (.95f + .12f * m), .24f + .08f * m, .45f + .55f * Smooth(.16f, .42f, k), .5f); } });
        }

        var (cl, nm, rm) = Skin.Bake(new[] { skin, teeth[0] }, size); var mat = new Mat { Name = "Body", Base = cl, Normal = nm, Rough = rm }; var mesh = Skin.Grid(skin, mat);
        foreach (var p in teeth) { var k = Skin.Grid(p, mat); int o = mesh.V.Count; mesh.V.AddRange(k.V); mesh.N.AddRange(k.N); mesh.T.AddRange(k.T); mesh.J.AddRange(k.J); mesh.Wt.AddRange(k.Wt); mesh.I.AddRange(k.I.Select(i => i + o)); }
        var clips = Clips(rig, mesh, new[] { sp1, sp2, neck, head }, tail, lips, jaws, rho, gul, bas, foot, hip);
        return new Creature { Name = "EyelessWorm", Rig = rig, Clips = clips, Base = cl, Normal = nm, Rm = rm, Parts = new() { mesh } };
    }

    /// <summary>時刻と値の組をなめらかにつなぐ。</summary>
    static float Key(float t, params float[] k) { if (t <= k[0]) return k[1]; for (int i = 2; i < k.Length; i += 2) if (t < k[i]) return k[i - 1] + (k[i + 1] - k[i - 1]) * Smooth(k[i - 2], k[i], t); return k[^1]; }

    static readonly float[] Drape = { -.349f, .328f, -.080f, -.455f, -.058f, -.096f, .124f, .257f, .446f, -.008f, .026f, -.175f };    // 横倒しの体を床へ沿わせる曲げ（背中側の骨 4・尻尾 5・foot・hip・腰）。輪ごとの最低点が 0 に近くなるように求めた値
    static List<Clip> Clips(Rig rig, Mesh mesh, int[] front, int[] tail, int[] lips, int[] jaws, Vector3[] rho, int gul, int bas, int foot, int hip)
    {
        var X = Vector3.UnitX; var Y = Vector3.UnitY; var Z = Vector3.UnitZ; float[] share = { .36f, .36f, .28f };
        void Lean(Pose p, float a, float head) { for (int i = 0; i < 3; i++) p.Rot(front[i], X, a * share[i]); p.Rot(front[2], X, head * .45f); p.Rot(front[3], X, head * .55f); }    // 頭の曲げは首と分け合い、のどの皮を伸ばしすぎない
        void Stretch(Pose p, int b, float k) => p.T[b] += (rig.B[b].Pos - rig.B[rig.B[b].Parent].Pos) * k;    // 骨の間を伸び縮みさせる
        // open：唇の反り。gape：中の歯ぐきと喉の開き（1 で穴が広がって奥へ引っ込み、じょうごになる。-1 で歯ごと閉じて前へ出る）
        void Mouth(Pose p, Func<int, float> open, float gape, float reach = 0)
        {
            for (int i = 0; i < 8; i++) { float o = open(i); p.Rot(lips[i], Vector3.Cross(F, rho[i]), o); p.T[lips[i]] += rho[i] * (.07f * o) + F * reach; }
            for (int i = 0; i < 4; i++) { p.Rot(jaws[i], Vector3.Cross(F, rho[i * 2]), .35f * gape); p.T[jaws[i]] += rho[i * 2] * (gape > 0 ? .058f : .034f) * gape + F * (reach - (gape > 0 ? .085f : .02f) * gape); }
            p.T[gul] += F * (reach - .07f * gape);
        }
        void Belly(Pose p, float k) { p.T[foot].Z += k; p.T[hip].Z -= k; }    // 床に付いた所を前後に伸ばす
        // いちばん低い点を床に合わせる。lift は床から浮かせる高さ
        void Ground(Pose p, float lift = 0)
        {
            var w = p.World(); float lo = 1e9f; for (int i = 0; i < mesh.V.Count; i += 2) { var (j, k, y) = (mesh.J[i], mesh.Wt[i], 0f); void A(int b, float s) { if (s > 0) y += (w[b].p + Vector3.Transform(mesh.V[i] - rig.B[b].Pos, w[b].q)).Y * s; } A(j.a, k.X); A(j.b, k.Y); A(j.c, k.Z); A(j.d, k.W); lo = Min(lo, y); }
            p.T[bas].Y += lift - lo;
        }
        // look：頭を横へ向ける強さ。待つ間は口の輪を横からも見せる。始まりのこまを、頭がいちばん横を向く頃に合わせる
        void Rest(Pose p, float t, float amp = 1, float look = 1)
        {
            float w = Tau * (t + .32f); Lean(p, amp * .06f * Sin(w + 1.2f), amp * (.05f * Sin(w + .4f) + .05f * Sin(2 * w + 2)));
            for (int i = 0; i < 4; i++) { float l = w - .35f * i; Stretch(p, front[i], amp * .045f * Sin(2 * w - .5f * i)); p.Rot(front[i], Y, look * (.028f + .036f * i) * (Sin(l) + .35f * Sin(3 * l) + 1)); p.Rot(front[i], Z, amp * .035f * Sin(l + 1.3f)); }
            for (int i = 0; i < 5; i++) { float l = w - .55f * i; p.Rot(tail[i], Y, amp * (.05f + .045f * i) * Sin(2 * l + .8f)); p.Rot(tail[i], X, amp * (.03f + .035f * i) * Sin(l)); Stretch(p, tail[i], amp * .03f * Sin(2 * l)); }
            Mouth(p, i => amp * (.03f + .09f * Sin(2 * w) + .06f * Sin(2 * w - i * Tau / 8)), amp * (.05f + .30f * Sin(2 * w - .7f)), amp * .006f * Sin(2 * w + .6f)); Belly(p, amp * .006f * Sin(2 * w));
        }
        // calm：待機の揺れを消していく割合（0〜1）
        Clip Act(string name, float sec, Func<float, float> calm, Action<Pose, float> f) => Creature.Clip(rig, "AS_EyelessWorm_" + name, sec, false, (p, t) => { float k = 1 - calm(t * sec); Rest(p, 0, k, k); f(p, t * sec); });
        // 倒れる：のたうち、頭から横倒しになり、1 本ずつ床へ沿って、最後に力が抜けて縮む
        void Die(Pose p, float s)
        {
            float roll = Key(s, .34f, 0, .74f, 1.62f, .84f, 1.50f, .96f, 1.57f), down = Smooth(.38f, .80f, s), limp = Key(s, .48f, 0, .82f, .80f, .92f, .92f, 1.10f, 1), sag = Smooth(.82f, 1.20f, s);
            Lean(p, Key(s, 0, 0, .13f, -.42f, .30f, .16f, .44f, -.14f, .78f, 1.38f, .92f, 1.32f, 1.18f, 1.44f), Key(s, 0, 0, .13f, -.44f, .30f, .32f, .46f, -.45f, .80f, -.70f, .94f, -1.30f, 1.20f, -1.18f));
            p.Rot(front[1], Y, Key(s, 0, 0, .14f, .22f, .30f, -.32f, .46f, .20f, .80f, 0)); p.Rot(front[3], Y, Key(s, 0, 0, .18f, .36f, .35f, -.42f, .52f, .22f, .84f, -.10f, .95f, .02f, 1.1f, 0)); p.Rot(front[3], Z, -.30f * Smooth(.6f, 1.05f, s));
            for (int i = 0; i < 4; i++) Stretch(p, front[i], Key(s - .02f * i, 0, 0, .12f, -.18f, .30f, .13f, .46f, -.10f, .80f, .14f, 1.0f, .08f, 1.28f, -.05f));
            float[] flat = { -.48f, -.52f, -.10f, .62f, .85f }; p.Rot(hip, X, -.30f * down); for (int i = 0; i < 5; i++) { float q = s - .03f * i; p.Rot(tail[i], X, Key(q, 0, 0, .13f, i < 2 ? -.20f : -.06f, .30f, .10f, .46f, i < 2 ? -.12f : .16f, .82f, flat[i], .95f, flat[i] * 1.12f, 1.14f, flat[i])); p.Rot(tail[i], Y, Key(q, 0, 0, .16f, .16f, .32f, -.18f, .48f, .14f, .72f, 0)); Stretch(p, tail[i], .10f * down - .15f * Smooth(.95f, 1.25f, q)); }
            Mouth(p, i => Key(s, 0, 0, .12f, .45f, .30f, -.30f, .48f, .40f, .85f, -.10f, 1.2f, .12f) + .06f * down * Sin(i * 2.4f), Key(s, 0, 0, .12f, .9f, .30f, -.5f, .48f, .9f, .85f, .1f, 1.2f, .45f));
            for (int i = 0; i < 8; i++) p.T[lips[i]] += (X * (rho[i].X > 0 ? -.022f : -.044f) * rho[i].X + U * (.03f * Vector3.Dot(rho[i], U))) * sag; for (int i = 0; i < 4; i++) p.T[jaws[i]] += X * (-.022f * rho[i * 2].X) * sag;    // 横倒しの口を、重みで上下につぶす
            p.Rot(bas, Z, roll); int[] lie = { front[0], front[1], front[2], front[3], tail[0], tail[1], tail[2], tail[3], tail[4], foot, hip }; for (int i = 0; i < 11; i++) p.Rot(lie[i], Y, limp * Drape[i]); p.Rot(bas, X, limp * Drape[11]); p.Rot(bas, Y, .55f * down); p.T[bas].X += .10f * down; p.T[bas].Z += -.12f * down; Ground(p, Key(s, .76f, 0, .81f, .018f, .87f, 0));
        }
        return new()
        {
            Creature.Clip(rig, "AS_EyelessWorm_Idle", 3, true, (p, t) => { Rest(p, t); Ground(p); }),
            // 移動：尻から頭へ縮みと伸びの波を送り、伸びる時に少し跳ねる
            Creature.Clip(rig, "AS_EyelessWorm_Walk", 16 / 30f, true, (p, t) =>
            {
                float w = Tau * t; for (int i = 4; i >= 0; i--) { float l = w + .45f * (i + 1); Stretch(p, tail[i], .20f * Sin(l)); p.Rot(tail[i], X, (i < 2 ? -.10f : -.02f) + (.12f + .008f * i) * Sin(l - 1.2f)); p.Rot(tail[i], Y, .06f * (1 + i * .4f) * Sin(w + .6f * i)); }
                for (int i = 0; i < 4; i++) Stretch(p, front[i], .17f * Sin(w - .5f * (i + 1)));
                p.Rot(bas, X, .08f * Sin(w + .6f)); Lean(p, .26f + .36f * Sin(w - .9f), -.20f - .30f * Sin(w - 1.5f)); p.Rot(front[1], Y, .07f * Sin(w)); p.Rot(front[3], Y, -.10f * Sin(w - .6f)); p.Rot(front[2], Z, .06f * Sin(w - .5f));
                Mouth(p, i => .04f + .14f * Sin(w - 1.4f), .15f + .45f * Sin(w - 1.6f), .012f * Sin(w - 1));
                // 底：伸びる時は前を浮かせて後ろで、縮む時は真ん中を持ち上げて前で、床をつかむ
                float hump = Max(0, -Sin(w - .2f)); Belly(p, .018f + .048f * Sin(w - .2f)); p.T[bas].Z += .05f * Sin(w - .3f); p.T[foot].Y += -.088f * hump + .050f * Max(0, Sin(w + .5f)); p.T[hip].Y += -.062f * hump + .060f * Max(0, Sin(w - 2.1f)); Ground(p, .035f * Pow(Max(0, Sin(w + .1f)), 1.5f));
            }),
            Act("Attack", 29 / 30f, s => Key(s, .06f, 0, .29f, 1, .62f, 1, .93f, 0), (p, s) =>
            {
                Lean(p, Key(s, 0, 0, .19f, -.27f, .22f, -.28f, .335f, .74f, .43f, .80f, .62f, .38f, .80f, -.07f, .967f, 0), Key(s, 0, 0, .20f, .16f, .32f, -.70f, .40f, -.56f, .46f, -.48f, .64f, -.32f, .82f, .07f, .967f, 0)); p.T[bas].Z += Key(s, 0, 0, .20f, -.09f, .335f, .03f, .48f, .04f, .80f, -.01f, .967f, 0);
                for (int i = 0; i < 4; i++) Stretch(p, front[i], Key(s - .012f * i, 0, 0, .19f, -.15f, .32f, .20f, .42f, .17f, .62f, -.07f, .80f, .03f, .93f, 0));
                float[] coil = { -.10f, -.12f, .04f, .13f, .16f }, whip = { -.10f, -.15f, -.16f, -.11f, -.06f };    // 溜めは尻尾を背中から離し、先だけ巻く。飛び出しは弧を描いて後ろへ伸ばす
                for (int i = 0; i < 5; i++) { float q = s - .022f * i; p.Rot(tail[i], X, Key(q, 0, 0, .19f, coil[i], .32f, whip[i], .44f, whip[i] * .8f, .60f, .13f, .76f, -.03f, .87f, 0)); Stretch(p, tail[i], Key(q, 0, 0, .19f, -.13f, .33f, .13f, .60f, -.05f, .85f, 0)); }
                // 口：すぼめて溜め、当たる前に喉まで開ききり、当たった直後に歯ごと閉じる
                Mouth(p, i => Key(s, 0, 0, .15f, -.14f, .20f, -.05f, .285f, .52f, .335f, .55f, .40f, -.34f, .50f, -.28f, .70f, .12f, .90f, 0), Key(s, 0, 0, .14f, -.45f, .20f, .05f, .285f, 1, .34f, 1, .40f, -1, .52f, -.80f, .72f, .20f, .90f, 0), Key(s, 0, 0, .19f, -.005f, .33f, .035f, .42f, .02f, .7f, 0)); Belly(p, Key(s, 0, 0, .19f, -.035f, .33f, .04f, .60f, -.01f, .8f, 0));
                float shake = Key(s, .40f, 0, .45f, 1, .56f, 1, .66f, 0); p.Rot(front[3], Z, .16f * shake * Sin((s - .40f) * 48)); p.Rot(front[2], Y, .10f * shake * Sin((s - .40f) * 48)); Ground(p);
            }),
            // 食らい：のけぞりは体ごとの後退とつぶれで見せ、尻尾はいったん背中から逃げてから遅れて跳ねる
            Act("Hurt", .5f, s => Key(s, 0, 0, .10f, .55f, .30f, .4f, .47f, 0), (p, s) =>
            {
                Lean(p, Key(s, 0, 0, .09f, -.41f, .15f, -.37f, .33f, .17f, .42f, -.04f, .5f, 0), Key(s, 0, 0, .05f, .20f, .12f, -.52f, .30f, .21f, .40f, -.07f, .5f, 0)); p.T[bas].Z += Key(s, 0, 0, .09f, -.24f, .17f, -.22f, .36f, .02f, .48f, 0);
                p.Rot(bas, X, Key(s, 0, 0, .09f, -.17f, .17f, -.12f, .30f, .06f, .44f, 0)); p.Rot(bas, Y, Key(s, 0, 0, .10f, .20f, .30f, -.06f, .46f, 0)); p.Rot(front[2], Z, Key(s, 0, 0, .10f, -.26f, .28f, .12f, .46f, 0)); p.Rot(front[3], Y, Key(s, 0, 0, .12f, .30f, .31f, -.12f, .47f, 0));
                for (int i = 0; i < 4; i++) Stretch(p, front[i], Key(s, 0, 0, .08f, -.17f, .15f, -.14f, .27f, .14f, .38f, -.05f, .5f, 0));
                for (int i = 0; i < 5; i++) { float q = s - .018f * i; p.Rot(tail[i], X, Key(q, 0, 0, .07f, i < 2 ? -.27f : -.13f, .14f, i < 2 ? -.20f : .02f, .28f, .20f, .36f, -.07f, .42f, 0)); p.Rot(tail[i], Y, Key(q, 0, 0, .11f, -.13f, .27f, .13f, .36f, -.04f, .42f, 0)); Stretch(p, tail[i], Key(q, 0, 0, .08f, -.18f, .24f, .08f, .42f, 0)); }
                Mouth(p, i => Key(s, 0, 0, .07f, .46f, .15f, .34f, .27f, -.26f, .40f, .06f, .5f, 0) + Cos(i * Tau / 4) * Key(s, 0, 0, .10f, .14f, .25f, 0), Key(s, 0, 0, .08f, 1, .16f, .75f, .27f, -.7f, .40f, .1f, .5f, 0)); Belly(p, Key(s, 0, 0, .08f, -.04f, .17f, -.03f, .30f, .02f, .44f, 0)); Ground(p);
            }),
            Act("Death", 1.4f, s => Smooth(.1f, .6f, s), Die),
        };
    }
}
