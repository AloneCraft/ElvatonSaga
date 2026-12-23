using System.Numerics;
using static System.MathF;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>衣の筒の、ある高さでの大きさ（m）。Side は左右、Front・Back は前後の半径。X・Z は筒の中心のずれ。上から下へ並べる。</summary>
public sealed record Ring(float Y, float Z, float Side, float Front, float Back, float X = 0);
/// <summary>ひだ。Count は下での本数、Depth は深さ（m）、From は深くなり始める所（0 上〜1 下）、Swirl は下へ行くほど回り込む角度（度）、Vary は不ぞろいさ。Crisp は折り目の立ち方（0 丸い山と狭い谷、1 細い山と広く平らな谷）。</summary>
public sealed record Pleats(int Count = 12, float Depth = .05f, float From = .2f, float Swirl = 0, float Vary = .6f, int Seed = 1, float Crisp = 0);

/// <summary>ひだと裂けた縁のある布の筒。衣の胴・袖・肩掛けに使う。面は断面の輪を並べて直接張るので、細い裂け目も欠けない。場所は a（ひと回りで 0〜1。0 が正面か下側、.25 が左）と v（0 上〜1 下）で表す。</summary>
public sealed class Drape
{
    const int NA = 768, NV = 200;
    readonly float[] rad = new float[NA * NV], fold = new float[NA * NV], flat = new float[NA * NV], end = new float[NA], endK = new float[NA];
    readonly Func<float, (Vector3 c, Vector3 x, Vector3 z)> sec; readonly Func<Vector3, (float a, float v, float r)> inv; readonly float thick; float round;
    /// <summary>筒の長さ（m）。</summary>
    public readonly float Len; public readonly Shape Shape;

    internal Drape(float len, float thick, Func<float, (Vector3 c, Vector3 x, Vector3 z)> sec, Func<Vector3, (float, float, float)> inv, Func<float, float, (float r, float fold)> size, Func<float, float> stop)
    {
        Len = len; this.thick = thick; this.sec = sec; this.inv = inv;
        for (int i = 0; i < NA; i++) { end[i] = Math.Clamp(stop(i / (float)NA), .05f, 1); for (int j = 0; j < NV; j++) (rad[j * NA + i], fold[j * NA + i]) = size(i / (float)NA, j / (NV - 1f)); }
        // 半径の差を面までの距離へ直す割合。面が筒の軸に対して斜めなほど小さい
        Vector3 lo = new(9), hi = new(-9); for (int j = 0; j < NV; j++) for (int i = 0; i < NA; i++) { float a = i / (float)NA, v = j / (NV - 1f), ea = 1f / NA, ev = .5f / NV; var p = At(a, v); var n = Vector3.Cross(At(a + ea, v) - At(a - ea, v), At(a, v + ev) - At(a, v - ev)); var o = Vector3.Normalize(p - sec(v).c); flat[j * NA + i] = Math.Clamp(Abs(Vector3.Dot(n, o)) / Max(1e-12f, n.Length()), .25f, 1); if (v <= end[i] + .01f) { lo = Vector3.Min(lo, p); hi = Vector3.Max(hi, p); } }
        for (int i = 0; i < NA; i++) { float a = i / (float)NA, s = Vector3.Distance(At(a + 1f / NA, end[i]), At(a - 1f / NA, end[i])), d = (end[(i + 1) % NA] - end[(i + NA - 1) % NA]) * len / Max(1e-5f, s); endK[i] = Max(.12f, 1 / Sqrt(1 + d * d)); }
        for (int j = 0; j < NV; j += 8) { float c = 0; for (int i = 0; i < NA; i += 4) c += Vector3.Distance(At(i / (float)NA, j / (NV - 1f)), At((i + 4) / (float)NA, j / (NV - 1f))); round = Max(round, c); }
        Shape = new Shape(F, lo - new Vector3(thick), hi + new Vector3(thick), thick) { Need = 1e3f, Net = Net };
    }
    // 2 次の曲線でつなぐ。直線でつなぐと、焼いた凹凸に升目が見える
    static float Read(float[] t, float a, float v)
    {
        float x = (a - Floor(a)) * NA, y = Math.Clamp(v, 0, 1) * (NV - 1); int i = (int)Floor(x + .5f), j = (int)Floor(y + .5f); float u = x - i, w = y - j; float s = 0;
        for (int n = -1; n <= 1; n++) { float q = n == 0 ? .75f - w * w : .5f * (.5f + n * w) * (.5f + n * w); int J = Math.Clamp(j + n, 0, NV - 1) * NA; for (int m = -1; m <= 1; m++) s += q * (m == 0 ? .75f - u * u : .5f * (.5f + m * u) * (.5f + m * u)) * t[J + ((i + m) % NA + NA) % NA]; } return s;
    }
    static float Read(float[] t, float a) { float x = (a - Floor(a)) * NA; int i = (int)x; return t[i % NA] + (t[(i + 1) % NA] - t[i % NA]) * (x - i); }
    /// <summary>筒の上の位置。off は外（正）か内（負）へのずれ。</summary>
    public Vector3 At(float a, float v, float off = 0) { var (c, x, z) = sec(v); float t = a * 2 * PI; return c + (x * Sin(t) + z * Cos(t)) * (Read(rad, a, v) + off); }
    float Wall(float left) => thick * (.45f + .55f * Sdf.Smooth(0, .05f, left));
    float F(Vector3 p)
    {
        var (a, v, r) = inv(p); float left = (Read(end, a) - v) * Len, k = Read(flat, a, v); return Max(Abs(r - Read(rad, a, v)) * k - Wall(left) * .5f, Max(-left * Read(endK, a), -v * Len));
    }
    /// <summary>場所を読む。a・v のほか、内側なら In が 1、縁までの距離 Edge（m）、ひだの山なら Fold が 1・谷なら 0。</summary>
    public (float a, float v, bool In, float Edge, float Fold) Read(Vector3 p) { var (a, v, r) = inv(p); return (a, v, r < Read(rad, a, v), (Read(end, a) - v) * Len, Read(fold, a, v)); }
    /// <summary>布に沿った縦の筋（およそ -1〜1）。筒を平らにならした場所で測るので、ひだの上でも途切れず、ぎざぎざにならない。q は Lay の戻り値、thin は太さ、len は長さ（m）。</summary>
    public float Strand((Vector3 at, float narrow) q, float thin, float len, float seed = 0, float px = 0) { thin = Max(thin, px * 2.2f / q.narrow); float k = Min(1, 15 * thin / len); return Streak(q.at with { Y = q.at.Y * k }, Vector3.UnitY, thin, len * k, seed); } // 長い筋は、縦に縮めた場所で読む。Streak は太さの 17 倍より長いと、はしごの段が出る
    /// <summary>筒を同じ太さにならした場所と、そこがならす前にどれだけ細いか（1 で同じ）。</summary>
    public (Vector3 at, float narrow) Lay(Vector3 p) { var (a, v, r) = inv(p); float t = a * 2 * PI, k = round / (2 * PI); return (new(Cos(t) * k, v * Len, Sin(t) * k), Math.Clamp(r / k, .1f, 1)); }
    Solid Net(float cell, List<string> said)
    {
        float fine = Max(.0075f, round / 460); int n = (int)(round / fine), m = (int)(Len / (fine * 1.15f)); var s = new Solid { Cell = fine }; // 外の面を上から下へ、中の面を下から上へ張り、輪の輪にして閉じる
        for (int j = 0; j <= m; j++) for (int i = 0; i < n; i++) { float a = i / (float)n, v = j / (float)m * Read(end, a); s.V.Add(At(a, v, Wall((Read(end, a) - v) * Len) * .5f / Read(flat, a, v))); }
        for (int j = m; j >= 0; j--) for (int i = 0; i < n; i++) { float a = i / (float)n, v = j / (float)m * Read(end, a); s.V.Add(At(a, v, -Wall((Read(end, a) - v) * Len) * .5f / Read(flat, a, v))); }
        int k = 2 * m + 2; void T(int a, int b, int c) { s.I.Add(a); s.I.Add(b); s.I.Add(c); } for (int j = 0; j < k; j++) for (int i = 0; i < n; i++) { int a = j * n + i, b = j * n + (i + 1) % n, c = (j + 1) % k * n + i, d = (j + 1) % k * n + (i + 1) % n; T(a, c, b); T(b, c, d); }
        double vol = 0; for (int i = 0; i < s.I.Count; i += 3) vol += Vector3.Dot(s.V[s.I[i]], Vector3.Cross(s.V[s.I[i + 1]], s.V[s.I[i + 2]])); if (vol < 0) for (int i = 0; i < s.I.Count; i += 3) (s.I[i + 1], s.I[i + 2]) = (s.I[i + 2], s.I[i + 1]); return s;
    }
}

/// <summary>衣の裾の骨。ひと回りに並べた列ごとに、上下 2 本。Robe.Columns で作り、動きの型 Floater へ渡す。</summary>
public sealed class Skirt
{
    public sealed record Col(string A, string B, Vector3 J0, Vector3 J1, Vector3 Tip, Vector3 Out);
    public List<Col> Cols = new(); internal string Up, Mid; internal float Waist, Knee, Chest; internal Drape Cloth;
    /// <summary>衣の胴の割り当て。高さで胸・腰・裾の上・裾の下へ、向きで隣り合う 2 列へ、なだらかに配る。</summary>
    public Func<Vector3, List<(int bone, float w)>> Weight(Rig r) => p =>
    {
        float low = Sdf.Smooth(Waist + .16f, Waist - .16f, p.Y), tip = Sdf.Smooth(Knee + .20f, Knee - .16f, p.Y), up = Up == null ? 0 : Sdf.Smooth(Waist + .02f, Chest + .06f, p.Y) * (1 - low); var l = new List<(int, float)> { (r[Mid], (1 - low) * (1 - up)) }; if (up > 0) l.Add((r[Up], (1 - low) * up)); if (low <= 0) return l;
        float a = Cloth.Read(p).a; a = (a - Floor(a)) * Cols.Count; int i = (int)Floor(a); float k = Sdf.Smooth(.08f, .92f, a - i); foreach (var (c, w) in new[] { (Cols[i % Cols.Count], 1 - k), (Cols[(i + 1) % Cols.Count], k) }) { l.Add((r[c.A], low * w * (1 - tip))); l.Add((r[c.B], low * w * tip)); } return l;
    };
}

/// <summary>衣の部品：胴・肩掛け・袖・頭巾と、布の質感。</summary>
public static class Robe
{
    static float Wave(float a, float v, float fa, float fv, float seed) => Sdf.Noise(new(Cos(a * 2 * PI) * fa + seed * 7.1f, v * fv + seed * 3.3f, Sin(a * 2 * PI) * fa + seed));
    static float Lerp(float a, float b, float t) => a + (b - a) * t;
    static Vector4 Cat(Vector4 a, Vector4 b, Vector4 c, Vector4 d, float t) => .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
    /// <summary>ひだの高さ（平均 0）と、山 1〜谷 0。太いひだの間に、途中で消える細いひだが混ざる。</summary>
    static (float h, float g) Pleat(float a, float v, Pleats f)
    {
        float turn = a + f.Swirl / 360 * v, warp = f.Vary * (1.5f * Wave(a, v, .9f, 1.3f, f.Seed) + .55f * Wave(a, v, 2.6f, 2.6f, f.Seed + 3)); float R(float ph) => Lerp(Sqrt(Pow(Cos(ph), 2) + .012f) - .62f, 1.25f * (.67f - Sqrt(Pow(Sin(ph), 2) + .010f)), f.Crisp);
        float big = R(turn * f.Count * PI + warp * 2.2f), small = R(turn * (f.Count * 2 + 1) * PI + warp * 3 + 1), mix = Sdf.Smooth(-.1f, .45f, Wave(a, v, 1.5f, 1.6f, f.Seed + 7) + .35f * (.5f - v)); float k = .45f * mix, h = big * (1 - k) + small * k; return (h, Math.Clamp(Lerp(h + .62f, .38f + .95f * h, f.Crisp), 0, 1));
    }
    /// <summary>裂けた縁。1 が裂け目の底、0 が残った布の先。大きな裂け目と、細かいほつれを重ねる。</summary>
    static float Torn(float a, int count, int seed)
    {
        float s = 0; foreach (var (n, k) in new[] { (count, 1f), (count * 3 + 1, .26f) }) { float x = a * n; int c = (int)Floor(x); for (int i = c - 1; i <= c + 1; i++) { int q = (i % n + n) % n; float R(int e) { float h = Sin(q * 127.1f + e * 311.7f + seed * 74.7f) * 43758.5f; return h - Floor(h); } float mid = i + .3f + .4f * R(1), w = .22f + .34f * R(2), d = .25f + .75f * R(3) * R(3) + (R(5) > .8f ? .35f : 0), y = 1 - Abs(x - mid) / w; if (y > 0) s = Max(s, 0) + k * d * Pow(y, 1.25f); } } return s;
    }
    /// <summary>縁の形。low は一周の向き（度。0 正面、90 左、180 後ろ）→ 筒の下端から縁までの長さ（m）。</summary>
    static Func<float, float> Stop(float len, Func<float, float> low, float tear, int count, int seed) => a => 1 - ((low?.Invoke(a * 360) ?? 0) + tear * Torn(a, count, seed) + tear * .22f * (.5f + Wave(a, 0, 6, 0, seed + 5))) / len;

    /// <summary>衣の胴や肩掛け。rings は上から下へ。low は裾を持ち上げる量、tear は裂け目の深さ（m）、tears はその数。more は大きさへの足し引き（a・v → m）。</summary>
    public static Drape Body(Ring[] rings, Pleats folds, Func<float, float> low = null, float tear = .14f, int tears = 15, float thick = .011f, Func<float, float, float> more = null)
    {
        const int N = 240; var y = new float[N]; var k = new Vector4[N]; var x = new float[N]; Vector4 G(int i) { var r = rings[Math.Clamp(i, 0, rings.Length - 1)]; return new(r.Z, r.Side, r.Front, r.Back); } Vector4 H(int i) { var r = rings[Math.Clamp(i, 0, rings.Length - 1)]; return new(r.Y, r.X, 0, 0); }
        for (int i = 0; i < N; i++) { float u = i / (N - 1f) * (rings.Length - 1); int s = Math.Min((int)u, rings.Length - 2); k[i] = Cat(s == 0 ? 2 * G(0) - G(1) : G(s - 1), G(s), G(s + 1), s == rings.Length - 2 ? 2 * G(s + 1) - G(s) : G(s + 2), u - s); var h = Cat(s == 0 ? 2 * H(0) - H(1) : H(s - 1), H(s), H(s + 1), s == rings.Length - 2 ? 2 * H(s + 1) - H(s) : H(s + 2), u - s); y[i] = i == 0 ? h.X : Min(h.X, y[i - 1] - 1e-5f); x[i] = h.Y; }
        var at = new float[N]; for (int i = 1; i < N; i++) at[i] = at[i - 1] + new Vector2(y[i] - y[i - 1], k[i].Y - k[i - 1].Y).Length(); float len = at[^1]; for (int i = 0; i < N; i++) at[i] /= len;
        static (int, float) Find(float[] t, float v, bool down) { int lo = 0, hi = N - 1; while (hi - lo > 1) { int m = (lo + hi) / 2; if (down ? t[m] > v : t[m] < v) lo = m; else hi = m; } return (lo, (v - t[lo]) / (t[hi] - t[lo])); }
        (float y, float x, Vector4 k) Of(float v) { var (i, t) = Find(at, v, false); return (y[i] + (y[i + 1] - y[i]) * t, x[i] + (x[i + 1] - x[i]) * t, Vector4.Lerp(k[i], k[i + 1], Math.Clamp(t, 0, 1))); }
        return new Drape(len, thick, v => { var q = Of(v); return (new(q.x, q.y, q.k.X), Vector3.UnitX, Vector3.UnitZ); }, p => { var (i, t) = Find(y, p.Y, true); float v = at[i] + (at[i + 1] - at[i]) * t; var q = Of(v); float X = p.X - q.x, Z = p.Z - q.k.X; return (Atan2(X, Z) / (2 * PI), v, Sqrt(X * X + Z * Z)); },
            (a, v) => { var q = Of(v).k; float s = Sin(a * 2 * PI), c = Cos(a * 2 * PI), f = c > 0 ? q.Z : q.W, r = 1 / Sqrt(s * s / (q.Y * q.Y) + c * c / (f * f)), flat = .18f * (1 - .8f * folds.Crisp); var (h, g) = Pleat(a, v, folds); float deep = folds.Depth * (flat + (1 - flat) * Sdf.Smooth(folds.From, 1, v)) * (1 + folds.Vary * .8f * Wave(a, v, 1.2f, .8f, folds.Seed + 11)); return (r + deep * h * 1.6f + .10f * r * folds.Vary * Wave(a, v, 1.1f, 1.7f, folds.Seed + 13) + (more?.Invoke(a, v) ?? 0), g); }, Stop(len, low, tear, tears, folds.Seed));
    }
    /// <summary>袖。path は肩から袖口までの点と太さ。a = 0 が下側。droop は袖口の下側がたれる長さ（m）、back は上側の袖口を引っこめる長さ。</summary>
    public static Drape Sleeve((Vector3 p, float r)[] path, Pleats folds, float droop = .12f, float back = .05f, float tear = .05f, int tears = 6, float thick = .010f, Vector3? down = null)
    {
        const int N = 96; var c = new Vector3[N]; var r = new float[N]; var X = new Vector3[N]; var Z = new Vector3[N]; var T = new Vector3[N]; Vector4 G(int i) { var q = path[Math.Clamp(i, 0, path.Length - 1)]; return new(q.p, q.r); }
        for (int i = 0; i < N; i++) { float u = i / (N - 1f) * (path.Length - 1); int s = Math.Min((int)u, path.Length - 2); var q = Cat(s == 0 ? 2 * G(0) - G(1) : G(s - 1), G(s), G(s + 1), s == path.Length - 2 ? 2 * G(s + 1) - G(s) : G(s + 2), u - s); c[i] = new(q.X, q.Y, q.Z); r[i] = q.W; }
        float len = 0; for (int i = 1; i < N; i++) len += Vector3.Distance(c[i], c[i - 1]); var g = down ?? -Vector3.UnitY; for (int i = 0; i < N; i++) { T[i] = Vector3.Normalize(c[Math.Min(N - 1, i + 1)] - c[Math.Max(0, i - 1)]); Z[i] = Vector3.Normalize(g - T[i] * Vector3.Dot(g, T[i])); X[i] = Vector3.Cross(Z[i], T[i]); }
        // 曲がったひじの内側は、曲がりの中心より手前で止める。越えると布が自分に突き刺さる
        var K = new Vector3[N]; float h = len / (N - 1); for (int i = 0; i < N; i++) { int lo = Math.Max(0, i - 7), hi = Math.Min(N - 1, i + 7); K[i] = (T[hi] - T[lo]) / ((hi - lo) * h); } float Room(int i, float a, float R) { float k = Vector3.Dot(K[i], X[i] * Sin(a * 2 * PI) + Z[i] * Cos(a * 2 * PI)); if (k < .5f) return R; float m = .60f / k; return Sdf.SMin(R, m, .03f); }
        (Vector3, Vector3, Vector3) Sec(float v) { float u = v * (N - 1); int i = Math.Clamp((int)Floor(u), 0, N - 2); float t = u - i; return (Vector3.Lerp(c[i], c[i + 1], t), Vector3.Normalize(Vector3.Lerp(X[i], X[i + 1], Math.Clamp(t, 0, 1))), Vector3.Normalize(Vector3.Lerp(Z[i], Z[i + 1], Math.Clamp(t, 0, 1)))); }
        return new Drape(len, thick, Sec, p =>
        {
            int b = 0; float d = 1e9f; for (int i = 0; i < N; i++) { float e = Vector3.DistanceSquared(p, c[i]); if (e < d) { d = e; b = i; } } b = Math.Min(b, N - 2); float s0 = Vector3.Dot(p - c[b], T[b]); if (s0 < 0 && b > 0) { b--; s0 = Vector3.Dot(p - c[b], T[b]); } float s1 = Vector3.Dot(p - c[b + 1], T[b + 1]), t = Abs(s0 - s1) < 1e-7f ? 0 : s0 / (s0 - s1); t = Math.Clamp(t, b == 0 ? -20 : 0, b == N - 2 ? 20 : 1); float v = (b + t) / (N - 1); var (o, x, z) = Sec(v); var q = p - o; float A = Vector3.Dot(q, x), B = Vector3.Dot(q, z); return (Atan2(A, B) / (2 * PI), v, Sqrt(A * A + B * B));
        }, (a, v) => { float u = v * (N - 1); int i = Math.Min((int)u, N - 2); float R = r[i] + (r[i + 1] - r[i]) * (u - i), k = Cos(a * 2 * PI), tight = Sdf.Smooth(-.5f, 2.5f, Vector3.Dot(K[i], X[i] * Sin(a * 2 * PI) + Z[i] * k)); R *= 1 - .30f * tight; var (up, f) = Pleat(a, v, folds); float deep = folds.Depth * (.45f + .55f * Sdf.Smooth(folds.From, 1, v)) * (1 - .92f * tight); float full = R + deep * up * 1.6f + droop * Pow(Max(0, k), 1.5f) * v * v + .12f * R * folds.Vary * Wave(a, v, 1.2f, 3.5f, folds.Seed + 13) * (1 - .8f * tight); return (Max(.02f, Room(i, a, full) * (1 - (u - i)) + Room(i + 1, a, full) * (u - i)), f); }, Stop(len, a => back * (.5f - .5f * Cos(a * PI / 180)), tear, tears, folds.Seed));
    }
    /// <summary>頭巾。head は頭の中心、size は頭巾の半径、peak はとがりの先、nape は背へ流れる先、open は顔の口の中心、mouth はその半径、blunt はとがりの先の太さ（size.X との比）、cowl は肩にかかる広がり（中心と半径。半径の Y は厚み）。side は口の左右を後ろへ引く切り口の半径（上のふちは前に残り、横からも顔が見える）。口のふちには名札「rim」が付く。droop は、丸い頂上の後ろへ小さく倒れるとがりの先（blunt を .7 ほどに太くした時に使う）。sunk は、下のふちを肩掛けの中まで沈める（ふちが肩掛けとすれすれに重なって裂けて見えるのを防ぐ）。cowl の半径は、肩掛けのその高さの半径より細くする。</summary>
    public static Shape Hood(Vector3 head, Vector3 size, Vector3 peak, Vector3 nape, Vector3 open, Vector3 mouth, (Vector3 at, Vector3 r) cowl, float tilt = 8, float blunt = .16f, float thick = .012f, int seed = 1, Vector3? side = null, bool sunk = false, Vector3? droop = null)
    {
        var top = head + new Vector3(0, size.Y * .35f, -size.Z * .15f); float low = cowl.at.Y - (sunk ? .10f : 0); var solid = Shape.Join(size.X * .7f, Shape.Egg(head, size), Shape.Limb(top, peak, size.X * .74f, size.X * blunt), Shape.Limb(head - new Vector3(0, size.Y * .3f, size.Z * .35f), nape, size.X * .85f, size.X * .5f), Shape.Egg(cowl.at - new Vector3(0, cowl.r.Y * .2f, 0), cowl.r));
        if (droop is Vector3 back) solid = Shape.Join(size.X * .45f, solid, Shape.Limb(Vector3.Lerp(top, peak, .5f), back, size.X * .50f, size.X * .10f));
        var hole = Shape.Egg(default, mouth).Turn(Vector3.UnitX, tilt).Move(open); if (side is Vector3 cut) hole = Shape.Join(.03f, hole, Shape.Egg(open - new Vector3(0, mouth.Y * .22f, 0), cut)); hole = hole.Tag("rim");
        // 頭のてっぺんから下へ流れる浅いひだと、のど元とうなじでたるむ弧。口のふちは、折り返した布の厚みで少しふくらむ
        float Fold(Vector3 p)
        {
            var q = p - head; float a = Atan2(q.X, q.Z), w = Sdf.Noise(p * 5 + new Vector3(seed * 3)), h = Sdf.Smooth(size.Y * .9f, -size.Y * 1.3f, q.Y), out1 = Sdf.Smooth(.02f, .10f, Sqrt(q.X * q.X + q.Z * q.Z)), ray = Sqrt(Pow(Cos(a * 5 + 2.2f * w + q.Y * 2), 2) + .015f) - .62f, thin = Sqrt(Pow(Cos(a * 11 + 3 * w), 2) + .02f) - .62f;
            float throat = Sdf.Smooth(open.Y - mouth.Y * .75f, open.Y - mouth.Y * 1.15f, p.Y) * Sdf.Smooth(.0f, .10f, q.Z), sag = Sqrt(Pow(Cos((p.Y + 1.3f * Abs(p.X) * Abs(p.X) / size.X) * 46 + 1.6f * w), 2) + .02f) - .62f, e = hole.F(p); float nape1 = Sdf.Smooth(.02f, -size.Z * .7f, q.Z) * Sdf.Smooth(size.Y * .15f, -size.Y * .35f, q.Y) * Sdf.Smooth(cowl.at.Y - .02f, cowl.at.Y + .08f, p.Y), roll = .5f * Cos((q.Y + 1.1f * q.X * q.X / size.X) * 44 + 2.6f * w); float seam = droop == null ? 0 : Sdf.Smooth(-size.Y * .5f, size.Y * .2f, q.Y) * (.008f * Exp(-Pow((q.X + .012f * w) / .010f, 2)) + .010f * (Sqrt(Pow(Sin((q.Z + .9f * Abs(q.X)) * 21 + 2.5f * w), 2) + .03f) - .6f) * Sdf.Smooth(.01f, .05f, Abs(q.X))); /* てっぺんの縫い目と、そこから左右へ落ちるしわ */ return seam + ((.006f + .020f * h) * ray + .006f * h * thin) * out1 * (1 - .8f * Max(throat, nape1 * .8f)) + .017f * sag * throat + .013f * roll * nape1 + .006f * w + .007f * Exp(-Pow((e - .012f) / .011f, 2));
        }
        return solid.Bump(.032f, Fold).Shell(thick).Cut(hole, thick * .7f).Cut(Shape.Custom(p => { float g = Atan2(p.X, p.Z - cowl.at.Z) / (2 * PI); return (p.Y - low - (sunk ? 0 : .03f * Sdf.Noise(p * 9) + .055f * Torn(g - Floor(g), 13, seed))) * .5f; }, new(head.X - 2, low - 1, head.Z - 2), new(head.X + 2, low + .12f, head.Z + 2)));
    }
    /// <summary>裾の骨を足す。cols は列の数（骨は 2 倍）。waist で腰から分かれ、下の節は裾までの半分から。名前は hem0a・hem0b…（0 が正面、左回り）。胴の部品の Weight に、戻り値の Weight(rig) を渡す。</summary>
    public static Skirt Columns(Rig r, Drape cloth, string body, float waist, int cols = 6, string chest = "chest")
    {
        float V(float a, float y) { float lo = 0, hi = 1; for (int i = 0; i < 24; i++) { float m = (lo + hi) / 2; if (cloth.At(a, m).Y > y) lo = m; else hi = m; } return lo; } float bottom = Enumerable.Range(0, 24).Min(i => { float a = i / 24f, y = 9; for (float v = 0; v <= 1; v += .02f) { var p = cloth.At(a, v); if (cloth.Read(p).Edge > 0) y = p.Y; } return y; });
        var s = new Skirt { Up = r[chest] >= 0 ? chest : null, Mid = body, Waist = waist, Knee = waist * .5f + bottom * .5f, Chest = r[chest] >= 0 ? r.B[r[chest]].Pos.Y : waist + .3f, Cloth = cloth };
        for (int i = 0; i < cols; i++) { float a = i / (float)cols; var j0 = cloth.At(a, V(a, waist)); var j1 = cloth.At(a, V(a, s.Knee)); var tip = cloth.At(a, V(a, bottom + .02f)); string A = $"hem{i}a", B = $"hem{i}b"; r.Add(A, body, j0, .05f); r.B[^1].Own = true; r.Add(B, A, j1, .05f, tip); r.B[^1].Own = true; s.Cols.Add(new(A, B, j0, j1, tip, new(Sin(a * 2 * PI), 0, Cos(a * 2 * PI)))); } return s;
    }
    /// <summary>袖の割り当て。肩からひじ、ひじから先を、骨の向きの平面で分ける（筒の v で分けると、曲がったひじの内側で飛んで破れる）。袖口の下側は cuff（揺れる骨）へ付ける。fore の骨には先（子の手、または Tip）が要る。</summary>
    public static Func<Vector3, List<(int bone, float w)>> SleeveWeight(Rig r, Drape d, string chest, string arm, string fore, string cuff = null)
    {
        int c = r[chest], a = r[arm], f = r[fore], k = cuff == null ? -1 : r[cuff]; var S = r.B[a].Pos; var E = r.B[f].Pos; var W = r.B[f].Tip ?? r.B[r.B.FindIndex(b => b.Parent == f)].Pos; Vector3 u = Vector3.Normalize(E - S), n = Vector3.Normalize(W - E), mid = Vector3.Normalize(u + n); float la = Vector3.Distance(S, E), lf = Vector3.Distance(E, W);
        return p => { float up = Sdf.Smooth(.50f, -.10f, Vector3.Dot(p - S, u) / la) * .6f, low = Sdf.Smooth(-.12f, .12f, Vector3.Dot(p - E, mid)), t = Vector3.Dot(p - E, n) / lf, hang = k < 0 ? 0 : .9f * Sdf.Smooth(.35f, 1.05f, t) * Sdf.Smooth(-.25f, .8f, Cos(d.Read(p).a * 2 * PI)); return new() { (c, up), (a, (1 - up) * (1 - low)), (f, (1 - up) * low * (1 - hang)), (Math.Max(k, 0), k < 0 ? 0 : (1 - up) * low * hang) }; };
    }
    /// <summary>衣の布。main は表、shade は奥、lining は裏地と裾。at は場所の読み方で、（内側か, 縁までの m, ひだの山 0〜1）を返す。glow は裏地の光、fade0 は裏地の色が表へ回る幅（m）、streak はその色がひだの谷をさかのぼる長さ（m）。</summary>
    public static Stuff Fabric(Vector3 main, Vector3 shade, Vector3 lining, Func<Spot, (bool In, float edge, float fold)> at, float glow = .12f, float fade0 = .16f, float streak = .1f, float worn = .5f, Drape drape = null)
    {
        // 筒の布は布の場所で、ほかは面の向きで、縦の筋を測る
        Func<float, float, float, float> Lines(Spot s) { if (drape == null) { var d = Down(s); return (thin, len, seed) => Streak(s.P, d, thin, len, seed); } var q = drape.Lay(s.P); return (thin, len, seed) => drape.Strand(q, thin, len, seed, s.Px); }
        return new()
        {
            Height = s => { var (_, e, _) = at(s); var line = Lines(s); float near = Step(.05f, .0f, e); return .0038f * line(.024f, .20f, 2) + .0022f * s.Noise(.035f, 3) + .0010f * s.Noise(.011f, 8) + .0007f * line(.0035f, .05f, 6) * (1 + 2.5f * near) + .0004f * Twill(s) - .0016f * Veins(s.P, .09f, 7, 5) * worn - .0022f * Step(.004f, 0, Abs(e - .022f)) * Step(-.2f, .3f, s.Noise(.05f, 9)); }, // 縁の内側に、ほつれかけた縫い目
            Paint = s =>
            {
                var (inside, e, f) = at(s); var line = Lines(s); float fade = fade0, wide = Step(.08f, .22f, fade0); /* 広い縁取りは、先ほど暗い青緑へ沈める */ float big = s.Fbm(.26f, 4, 1), mid = s.Fbm(.04f, 3, 2), thread = line(.0035f, .05f, 6), rag = .10f * s.Fbm(.10f, drape == null ? 3 : 1, 4) + (drape == null ? .02f * thread : 0), some = Step(-.16f, .26f, s.Fbm(.10f, 2, 51)), tongue = drape == null ? line(.013f, .22f, 8) : .8f * line(.018f, .55f, 8); fade *= .35f + .95f * some; // 縁の色は所々で途切れ、布目に沿ってほどける
                var c = Mix(shade, main, .30f + .62f * f + .55f * big + .25f * mid); c = Mix(c, main * 1.35f + new Vector3(.035f, .04f, .06f), Step(.70f, 1, f) * (.30f + .5f * mid) + s.Edge * .30f); c = Mix(c, shade * .55f, s.Cav * .45f + (1 - s.Ao) * .55f); // 山はすれて明るく、谷は沈む
                float dust = worn * (Step(.06f, .36f, s.Fbm(.13f, 4, 14)) + .5f * Step(.3f, 1, s.Edge)); c = Mix(c, Vector3.Lerp(c, new Vector3(Vector3.Dot(c, new(.3f, .5f, .2f))) * new Vector3(1.9f, 1.75f, 1.9f), .62f), dust); c = Mix(c, shade * .5f, Step(.12f, .42f, s.Fbm(.07f, 4, 23)) * .45f * worn); c *= 1 + .05f * Twill(s);
                float teal = inside ? .80f + .3f * big : Step(fade, 0, e + (rag * 4 + .95f * tongue) * fade - streak * Step(.75f, .25f, f) * (drape == null ? Step(-.25f, .45f, Sdf.Noise(new Vector3(s.P.X, s.P.Y * .12f, s.P.Z) * 5.5f + new Vector3(17))) : Step(-.5f, .6f, line(.09f, 1.6f, 17)))); if (inside) c = Mix(shade, c, .5f); var t = Mix(lining * .28f, lining, .16f + .80f * f + (drape == null ? .35f : .20f) * mid + (drape == null ? .5f : .25f) * thread) * (.55f + .45f * s.Ao); t = Mix(t, lining * new Vector3(.16f, .20f, .22f), Step(.10f, .01f, e + .05f * tongue) * wide * (inside ? .35f : .8f)); c = Mix(c, t, teal * .92f);
                c = Mix(c, lining * 1.3f + new Vector3(.08f), Step(.002f + .010f * some, 0, e) * .45f * some * (1 - .8f * wide) * (inside ? .5f : 1)); return new(c * (1 + .10f * thread), Math.Clamp(.80f + .10f * mid - .10f * Step(.7f, 1, f), .5f, .95f), 1, .45f, glow * teal * Max(Step(.12f, 0, e) * some * (1 - .7f * wide * Step(.06f, 0, e)), inside ? .42f * Step(.60f, .10f, e) : 0) * (.5f + .8f * Math.Clamp(.5f + mid + thread * .5f, 0, 1)));
            }
        };
    }
    // 目の粗い綾織り。画像の点より細かい所では消す
    static float Twill(Spot s) { const float W = .0075f; float k = Step(2.0f, 3.5f, W / s.Px); if (k <= 0) return 0; var w = s.N * s.N; w *= w; w /= w.X + w.Y + w.Z; float q = 2 * PI / W; return k * (w.X * Sin((s.P.Y + s.P.Z) * q) + w.Y * Sin((s.P.X + s.P.Z) * q) + w.Z * Sin((s.P.Y + s.P.X) * q)); }
    static Vector3 Down(Spot s) { var d = new Vector3(0, -1, -.08f); d -= s.N * Vector3.Dot(d, s.N); return d.LengthSquared() > 1e-6f ? Vector3.Normalize(d) : Vector3.UnitX; }
    /// <summary>筒の布の場所の読み方（Fabric の at へ渡す）。</summary>
    public static Func<Spot, (bool, float, float)> On(Drape d) => s => { var q = d.Read(s.P); return (q.In, q.Edge, q.Fold); };
}
