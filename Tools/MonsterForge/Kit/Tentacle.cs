using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>触手の役目。Foot は床をつかんで歩く足、Air は宙でくねるだけの腕。</summary>
public enum Grip { Foot, Air }
/// <summary>攻撃の型。Lash 1本を鞭のように打ち下ろし、別の1本で巻きつく。Slam 前の触手をまとめて振り上げ、体ごとたたきつける。Spit 袋をふくらませ、しぼって吐く。</summary>
public enum Swat { Lash, Slam, Spit }

/// <summary>触手 1 本。通る点と太さを渡すと、形・骨・吸盤の並びを同じ中心線から作る。根・つる・首にも使える。</summary>
public sealed class Tentacle
{
    /// <summary>中心線を分ける数。少ないと、先の渦が多角形になる。</summary>
    public const int N = 128;
    public readonly string Name; public readonly int Bones;
    /// <summary>中心線を長さで等分した点と、その向き（T 先の方、U 裏の方、S 横）・太さ。</summary>
    public readonly Vector3[] P = new Vector3[N + 1], T = new Vector3[N + 1], U = new Vector3[N + 1], S = new Vector3[N + 1]; public readonly float[] R = new float[N + 1]; public readonly float Length;
    /// <summary>裏の平たさ。1 で丸いまま、.7 でタコの足。</summary>
    public float Flat = .72f;
    /// <summary>吸盤の半径と、列の横位置（どちらも太さに対する割合）。隣どうしの間隔（吸盤の半径に対する割合）。Cup を 0 にすると吸盤なし。</summary>
    public float Cup = .36f, Row = .44f, Pitch = 2.2f;
    public Grip Role = Grip.Foot;
    /// <summary>歩きの順番（0〜1）。</summary>
    public float Phase;
    /// <summary>倒れた時に床で曲がる向きと量（度。節ごとに足す）。</summary>
    public float Lay = 10;
    /// <summary>倒れた時に、弓なりの面をどちら側へ寝かせるか（1 か -1）と、向きを付け根からどれだけずらすか（度）。隣と重なる時に使う。</summary>
    public float Fall = 1, Fan;
    /// <summary>倒れる時に、この触手だけ力の抜けるのを遅らせる秒数（0.35 まで）。1 本ずつ変えると、順に落ちる。</summary>
    public float Late;
    /// <summary>倒れる時に、弓なりの面ごと横へ寝かせる度合い（0〜1）。初めの値は細長さから決まる。太く短い足や首を寝かせると、付け根の体がねじれて裂ける。</summary>
    public float Flop;
    /// <summary>歩く時に、先の節を床と平らに保つ度合い（0〜1）。初めの値は Flop と同じ。先が横へ大きく曲がる足は、下げないと脚が傾いた時に鋭く折れる。</summary>
    public float Sole;
    readonly (Vector3 c, float r)[] far = new (Vector3, float)[N / 8]; float[] cups; internal int[] B; internal int[] At; internal int Hold; internal float Az, Tall; internal Vector3 Chord, Flat2;
    internal Vector3 Lo, Hi;

    /// <summary>name は骨の名前の頭（name0、name1…）、bones は骨の数、r0・r1 は付け根と先の太さ（半径）、under は付け根での裏の向き、twist は先までに裏がねじれる角度（度）。pow が大きいほど、先の近くまで太い。</summary>
    public Tentacle(string name, int bones, float r0, float r1, Vector3 under, float twist, float pow, params Vector3[] at)
    {
        Name = name; Bones = bones; int m = (at.Length - 1) * 24; var q = new Vector3[m + 1]; var len = new float[m + 1];
        for (int i = 0; i <= m; i++) { int s = Math.Min(i / 24, at.Length - 2); float t = i / 24f - s, gap = Vector3.Distance(at[s], at[s + 1]), t2 = t * t, t3 = t2 * t; q[i] = (2 * t3 - 3 * t2 + 1) * at[s] + (t3 - 2 * t2 + t) * gap * Slope(s) + (3 * t2 - 2 * t3) * at[s + 1] + (t3 - t2) * gap * Slope(s + 1); if (i > 0) len[i] = len[i - 1] + Vector3.Distance(q[i], q[i - 1]); }
        // 点の間の長さで重みを付けた傾き。付けないと、間の詰まった渦の入り口で線が折れる
        Vector3 Slope(int k) { if (k == 0) return Vector3.Normalize(at[1] - at[0]); if (k == at.Length - 1) return Vector3.Normalize(at[k] - at[k - 1]); float x = Vector3.Distance(at[k], at[k - 1]), y = Vector3.Distance(at[k + 1], at[k]); return ((at[k] - at[k - 1]) / x * y + (at[k + 1] - at[k]) / y * x) / (x + y); }
        Length = len[m]; for (int i = 0, k = 0; i <= N; i++) { float s = Length * i / N; while (k < m - 1 && len[k + 1] < s) k++; P[i] = Vector3.Lerp(q[k], q[k + 1], Math.Clamp((s - len[k]) / Max(1e-6f, len[k + 1] - len[k]), 0, 1)); R[i] = r1 + (r0 - r1) * (1 - Pow(i / (float)N, pow)); P[i].Y = Max(P[i].Y, R[i] * .80f); } // 床に寝る所は、太さの分だけ浮かせる
        for (int i = 0; i <= N; i++) T[i] = Vector3.Normalize(P[Math.Min(N, i + 1)] - P[Math.Max(0, i - 1)]);
        for (int i = 0; i <= N; i++) { var u = i == 0 ? under : U[i - 1]; if (i > 0) u = Vector3.Transform(u, Quaternion.CreateFromAxisAngle(T[i], twist / N * PI / 180)); U[i] = Vector3.Normalize(u - T[i] * Vector3.Dot(u, T[i])); S[i] = Vector3.Cross(U[i], T[i]); }
        for (int g = 0; g < far.Length; g++) { var c = (P[g * 8] + P[g * 8 + 8]) / 2; float r = 0; for (int i = g * 8; i <= g * 8 + 8; i++) r = Max(r, Vector3.Distance(c, P[i]) + R[i]); far[g] = (c, r); }
        Lo = new(1e9f); Hi = -Lo; for (int i = 0; i <= N; i++) { Lo = Vector3.Min(Lo, P[i] - new Vector3(R[i])); Hi = Vector3.Max(Hi, P[i] + new Vector3(R[i])); }
        // 弦と、弓なりの面の横向き。倒れる時は、この面ごと床へ寝かせる
        Chord = Vector3.Normalize(P[N * 7 / 8] - P[0]); var e1 = Vector3.Normalize(Vector3.Cross(Chord, Abs(Chord.Y) < .9f ? Vector3.UnitY : Vector3.UnitX)); var e2 = Vector3.Cross(Chord, e1); float xx = 0, xy = 0, yy = 0; for (int i = 0; i <= N; i++) { var o = P[i] - P[0]; float u = Vector3.Dot(o, e1), v = Vector3.Dot(o, e2); xx += u * u; xy += u * v; yy += v * v; } float th = .5f * Atan2(2 * xy, xx - yy); Flat2 = e1 * Cos(th) + e2 * Sin(th);
        Flop = Sole = Sdf.Smooth(8, 11, Length / r0); var h = P[N * 2 / 3] - P[0]; Az = Atan2(h.X, h.Z); Tall = Atan2(h.Y, Sqrt(h.X * h.X + h.Z * h.Z)) * 180 / PI; var way = new Vector3(Sin(Az), 0, Cos(Az)); if (Abs(Down(way, -1).W) > Abs(Down(way, 1).W)) Flat2 = -Flat2; // ひねりの小さい側へ寝かせる
    }
    /// <summary>まぶた・ひだ・管など、体に溶かす筒。Shape.Tube は内側の値が節の境で跳ぶので、溶かすとその所の皮が裂ける。</summary>
    public static Shape Pipe(params (Vector3 p, float r)[] k)
    {
        var q = new List<Vector4>(); for (int s = 0; s < k.Length - 1; s++) for (int i = 0; i <= 5; i++) { if (i == 5 && s < k.Length - 2) continue; Vector3 b = k[s].p, c = k[s + 1].p, a = s > 0 ? k[s - 1].p : 2 * b - c, d = s < k.Length - 2 ? k[s + 2].p : 2 * c - b; float t = i / 5f; q.Add(new(.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t), k[s].r + (k[s + 1].r - k[s].r) * t)); }
        var at = q.Select(x => new Vector3(x.X, x.Y, x.Z)).ToArray(); var r = new Vector3(k.Max(x => x.r)); return new(p => { float m = 1e9f; for (int i = 0; i + 1 < at.Length; i++) m = Min(m, Sdf.Cap(p, at[i], at[i + 1], q[i].W, q[i + 1].W)); return m; }, at.Aggregate(Vector3.Min) - r, at.Aggregate(Vector3.Max) + r, 2 * k.Min(x => x.r));
    }
    /// <summary>点の列の先に、渦の巻きを足す。toward は巻き込む向き、radius は巻きの大きさ、turns は巻く数。shift は渦が横へずれる量（m。輪どうしが触れないように）。</summary>
    public static Vector3[] Spiral(Vector3[] at, Vector3 toward, float radius, float turns, float shift = 0)
    {
        var e = at[^1]; var d = Vector3.Normalize(e - at[^2]); var n = Vector3.Normalize(toward - d * Vector3.Dot(toward, d)); var c = e + n * radius; var side = Vector3.Cross(n, d); int m = (int)Ceiling(turns * 14);
        return at.Concat(Enumerable.Range(1, m).Select(i => { float k = i / (float)m, a = k * turns * 2 * PI, r = radius * (1 - .55f * k); return c - n * r * Cos(a) + d * r * Sin(a) + side * shift * k; })).ToArray();
    }
    /// <summary>弓なりの面を、way の向きへ床に寝かせる回転。</summary>
    internal Quaternion Down(Vector3 way, float side) => Quaternion.CreateFromRotationMatrix(Matrix4x4.Transpose(Basis(Chord, Flat2)) * Basis(way, Vector3.Cross(Vector3.UnitY, way) * side));
    static Matrix4x4 Basis(Vector3 z, Vector3 x) { x = Vector3.Normalize(x - z * Vector3.Dot(x, z)); var y = Vector3.Cross(z, x); return new(x.X, x.Y, x.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1); }
    public Vector3 Point(float t) { t = Math.Clamp(t, 0, 1) * N; int i = Math.Min(N - 1, (int)t); return Vector3.Lerp(P[i], P[i + 1], t - i); }
    public float Radius(float t) { t = Math.Clamp(t, 0, 1) * N; int i = Math.Min(N - 1, (int)t); return R[i] + (R[i + 1] - R[i]) * (t - i); }

    /// <summary>いちばん近い中心線の場所。t は 0（付け根）〜1（先）、gap は面までの距離、u・s は裏と横へのずれ（太さとの割合）。max より遠ければ gap は max のまま。</summary>
    internal (float t, float gap, float u, float s) Near(Vector3 p, float max = 1e9f)
    {
        float best = max, bt = 0; Vector3 bo = default; int bi = 0;
        for (int g = 0; g < far.Length; g++)
        {
            if (Vector3.Distance(p, far[g].c) - far[g].r > best) continue;
            for (int i = g * 8; i < g * 8 + 8; i++) { var ab = P[i + 1] - P[i]; var ap = p - P[i]; float t = Math.Clamp(Vector3.Dot(ap, ab) / ab.LengthSquared(), 0, 1), d = (ap - ab * t).Length() - (R[i] + (R[i + 1] - R[i]) * t); if (d < best) { best = d; bt = t; bi = i; bo = ap - ab * t; } }
        }
        float r = R[bi] + (R[bi + 1] - R[bi]) * bt; return ((bi + bt) / N, best, Vector3.Dot(bo, Vector3.Lerp(U[bi], U[bi + 1], bt)) / r, Vector3.Dot(bo, Vector3.Lerp(S[bi], S[bi + 1], bt)) / r);
    }
    /// <summary>先細りの形。</summary>
    public Shape Shape() => MonsterForge.Shape.Custom(p => { var (t, gap, u, _) = Near(p); float r = Radius(t); return Sdf.SMax(gap, (u - Flat) * r, r * .5f); }, Lo, Hi, 2.4f * R[N]);

    // ───── 吸盤の並び ─────
    float CupR(int i) => Cup * R[i];
    float[] Cups() { if (cups != null) return cups; var c = new float[N + 1]; for (int i = 1; i <= N; i++) c[i] = c[i - 1] + Length / N / (Pitch * .5f * (CupR(i) + CupR(i - 1))); return cups = c; }
    /// <summary>t・u・s の所から、いちばん近い吸盤の中心までの距離（吸盤の半径が 1）と、その吸盤のある t。吸盤の無い所は 9。</summary>
    internal (float d, float t, float r) CupAt(float t, float u, float s)
    {
        if (Cup <= 0 || u < 0 || t > .97f) return (9, 0, 0); var c = Cups(); float x = t * N; int i = Math.Min(N - 1, (int)x); float n = c[i] + (c[i + 1] - c[i]) * (x - i), r = Radius(t), cr = Cup * r, best = 9, bn = 0;
        foreach (int side in new[] { -1, 1 }) { float o = side > 0 ? .5f : 0, k = Round(n - o) + o, a = (n - k) * Pitch, b = (s - side * Row) / Cup, d = Sqrt(a * a + b * b); if (d < best) { best = d; bn = k; } } return (best, Where(bn), cr);
    }
    float Where(float n) { var c = Cups(); int i = 0; while (i < N - 1 && c[i + 1] < n) i++; return (i + Math.Clamp((n - c[i]) / (c[i + 1] - c[i]), 0, 1)) / N; }
    /// <summary>吸盤の中心（t と、左右の列）を、from〜to の間で全部返す。</summary>
    internal IEnumerable<(float t, int side)> CupList(float from, float to) { var c = Cups(); foreach (int side in new[] { -1, 1 }) for (float n = side > 0 ? .5f : 1; n < c[N]; n++) { float t = Where(n); if (t >= from && t <= to) yield return (t, side); } }
}

/// <summary>触手の敵の姿勢。角度は度、長さは m。決めの姿勢を書く時は「待機からの差」を入れる。</summary>
public sealed class Reach
{
    internal const int H = 17, K = 11; public float[] V; public Reach(int arms) { V = new float[H + K * arms]; } public Reach(float[] v) { V = v; }
    Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    /// <summary>体の移動と回転（X がおじぎ、Y が左向き、Z が右への傾き）。</summary>
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); }
    /// <summary>袋の回転と、ふくらみ（1 で大きくふくらむ、-1 でへこむ、-3 でつぶれる）。</summary>
    public Vector3 Bag { get => G(6); set => S(6, value); } public float Puff { get => V[9]; set => V[9] = value; }
    /// <summary>頭（head の骨がある時）の回転と、あごの開き（1 で大きく）。</summary>
    public Vector3 Head { get => G(10); set => S(10, value); } public float Jaw { get => V[13]; set => V[13] = value; }
    /// <summary>体の力の抜け具合。1 で体の底を床に付ける。</summary>
    public float Limp { get => V[14]; set => V[14] = value; }
    public Arm this[int i] => new(V, H + K * i);
    /// <summary>触手 1 本の曲げ。</summary>
    public readonly struct Arm
    {
        readonly float[] v; readonly int o; public Arm(float[] a, int i) { v = a; o = i; }
        /// <summary>Lift 付け根から上げる。Swing 正面の方へ振る。Curl 節ごとに下・内へ巻く。Side 節ごとに横へ巻く。Tip 先の節だけを巻く。</summary>
        public float Lift { get => v[o]; set => v[o] = value; } public float Swing { get => v[o + 1]; set => v[o + 1] = value; } public float Curl { get => v[o + 2]; set => v[o + 2] = value; } public float Side { get => v[o + 3]; set => v[o + 3] = value; } public float Tip { get => v[o + 4]; set => v[o + 4] = value; }
        /// <summary>床の決まった場所を、つかんでいる強さ（0〜1）。Step はつかむ場所のずれ。</summary>
        public float Hold { get => v[o + 5]; set => v[o + 5] = value; } public Vector3 Step { get => new(v[o + 6], v[o + 7], v[o + 8]); set { v[o + 6] = value.X; v[o + 7] = value.Y; v[o + 8] = value.Z; } }
        /// <summary>力の抜け具合。1 で床に寝る。</summary>
        public float Limp { get => v[o + 9]; set => v[o + 9] = value; }
        /// <summary>1 で、基準の曲がりを消して真っすぐ伸ばす。鞭が伸びきる瞬間に使う。</summary>
        public float Straight { get => v[o + 10]; set => v[o + 10] = value; }
    }
}

/// <summary>触手の敵 1 体分。触手を足していくと、形・骨・割り当て・吸盤・5 つの動きができる。</summary>
public sealed class Kraken
{
    public readonly List<Tentacle> Arms = new();
    public Swat Attack = Swat.Lash;
    /// <summary>打つ触手と、巻きつく触手の番号（足した順）。負なら自動で選ぶ。</summary>
    public int Whip = -1, Wrap = -1;
    /// <summary>重さ（0 が軽く素早い、1 が重く鈍い）。攻撃で体が前へ出る長さ（m。0.5 まで）。</summary>
    public float Weight = .5f, Lunge = .30f;
    public float IdleSec = 3.4f, Cycle = .8f, AttackSec = 1.0667f, HurtSec = .5f, DeathSec = 1.6f, Speed = 3.8f;
    /// <summary>くねりの大きさ（倍率）と、波が節から節へ伝わる時間（秒。待機）。</summary>
    public float Wave = 1, Travel = .30f;
    /// <summary>歩く時に触手を上げる高さと、1 歩の長さの上限（m。0 なら触手の長さから決める）。</summary>
    public float StepUp = .12f, Stride = 0;
    /// <summary>袋がふくらむ量（m）。袋の高さは、つぶれる時に使う。</summary>
    public float Breath = .035f;
    /// <summary>倒れた時の体の傾きと、袋の倒れる向き。茎や首の長い敵は、FallTurn の X を 75 前後にして前へ寝かせる。</summary>
    public Vector3 FallTurn = new(6, 10, 8), FallBag = new(-80, 0, 34); public float Flatten = 2.5f;
    /// <summary>倒れた時に、袋の左右のふちが余分に垂れる量（m）。</summary>
    public float Droop = .12f;
    /// <summary>倒れて袋がつぶれる時に、袋がずり落ちる量（m）。顔と反対の側へずらすと、つぶれた皮が目にかぶさらない。</summary>
    public Vector3 FallSlip;
    /// <summary>決めの姿勢を自分で書く時に使う。待機からの差を、時刻（秒）と一緒に返す。引数は空の姿勢を作る式。</summary>
    public Func<Func<Action<Reach>, Reach>, List<(float t, Reach a)>> AttackKeys;
    public List<Chain> Chains = new(); public Action<Pose, string, float, float> Extra;
    Rig rig; int body, bag, bagL, bagR, head, jaw; float H, bagH; Dynamics floor; int[] solid, soft; int[][] edge; Mesh skin;

    public Tentacle Add(Tentacle t) { Arms.Add(t); return t; }

    // ───── 形と割り当て ─────
    /// <summary>触手を全部、体 trunk へ溶かす。web は溶け合う幅（水かきの広さ）。</summary>
    public Shape Skin(Shape trunk, float web = .10f) => Shape.Join(web, Arms.Select(a => a.Shape()).Prepend(trunk).ToArray());
    /// <summary>触手の骨を足す。節は、先へ行くほど短い。</summary>
    public void Bones(Rig r, string parent = "body")
    {
        foreach (var a in Arms)
        {
            a.B = new int[a.Bones]; a.At = new int[a.Bones + 1]; for (int i = 0; i <= a.Bones; i++) { float x = i / (float)a.Bones; a.At[i] = (int)Round(Tentacle.N * (x * 1.18f - .18f * x * x)); }
            for (int i = 0; i < a.Bones; i++) a.B[i] = r.Add(a.Name + i, i == 0 ? parent : a.Name + (i - 1), a.P[a.At[i]], a.R[a.At[i]], i == a.Bones - 1 ? a.P[Tentacle.N] : null);
        }
    }
    /// <summary>割り当て。触手の上は中心線に沿ってなめらかに混ぜ、体との境は root（m）の長さで移す。残りは trunk の割り当てへ渡す。hull は触手を除いた体の形で、触手のすぐ横にある袋などの皮を、触手が引っ張るのを防ぐ。</summary>
    public Func<Vector3, List<(int bone, float w)>> Weights(Func<Vector3, List<(int bone, float w)>> trunk, Shape hull, float root = .30f)
    {
        return p =>
        {
            float skin = hull.F(p); var l = new List<(int, float)>(); var hit = new List<(Tentacle a, float t, float w)>(); float sum = 0;
            foreach (var a in Arms) { var (t, gap, _, _) = a.Near(p, .16f); if (gap >= .16f) continue; float w = (1 - Sdf.Smooth(.01f, .05f + .5f * a.Radius(t), gap)) * Sdf.Smooth(0, root, t * a.Length) * Sdf.Smooth(-.045f, .065f, skin - gap); if (w < .002f) continue; hit.Add((a, t, w)); sum += w; }
            float all = Min(1, sum); foreach (var (a, t, w0) in hit)
            {
                float w = w0 / sum * all, x = t * Tentacle.N; for (int i = 0; i < a.Bones; i++) l.Add((a.B[i], w * (Rise(a, i, x) - Rise(a, i + 1, x))));
            }
            if (all < 1) foreach (var (b, w) in trunk(p)) l.Add((b, w * (1 - all))); return l;
        };
        // 節の境の前後を、隣の節の真ん中まで使って混ぜる。狭く混ぜると、曲げた所が折れた管に見える
        static float Rise(Tentacle a, int i, float x) { if (i == 0) return 1; if (i == a.Bones) return 0; int j = a.At[i]; float w = .5f * Math.Min(j - a.At[i - 1], a.At[i + 1] - j); return Sdf.Smooth(j - w, j + w, x); }
    }
    /// <summary>ふくらむ袋の骨（bag・bag_l・bag_r）を足し、体の割り当てを返す。袋は low（くびれ）から top（頂上）まで、half は横の半径。drape（0〜1）は、横や後ろへ張り出したふちも頂上と一緒に落とす度合い。0 だと、つぶれた時にふちが宙に残り、固い帽子に見える。hold は、つぶれても頭と一緒に残す所を 0〜1 で返す式。管や角のまわりを止めないと、皮を突き抜けて見える。</summary>
    public Func<Vector3, List<(int bone, float w)>> Sack(Rig r, Vector3 low, Vector3 top, float half, float drape = 0, Func<Vector3, float> hold = null)
    {
        var mid = Vector3.Lerp(low, top, .5f); float foot = Arms.Count > 0 ? Arms.Min(a => a.P[0].Y - a.R[0]) : 0; r.Add("bag", "body", low, half); foreach (int s in new[] { 1, -1 }) r.Add(s > 0 ? "bag_l" : "bag_r", "body", mid + new Vector3(half * s, 0, 0), half * .5f); int b0 = r["body"], b1 = r["bag"], l = r["bag_l"], q = r["bag_r"]; var up = top - low; float h2 = up.LengthSquared();
        return p => { float y = Math.Clamp(Vector3.Dot(p - low, up) / h2, 0, 1); y += (Math.Clamp((p - low).Length() / up.Length(), y, 1) - y) * drape * Sdf.Smooth(.02f, .30f, y); float stay = 1 - (hold?.Invoke(p) ?? 0), w = stay * (1 - Pow(1 - y, 1.35f - .25f * drape)), c = low.X + up.X * y; if (drape > 0) w = Sdf.SMin(w, Max(0, (p.Y - foot) / (up.Y * .80f)), .12f); /* 低い所は床までの分しか落とさない */ float side = Min(Math.Clamp(Abs(p.X - c) / half, 0, 1) * .75f, 1.3f * Min(w, 1 - w)); return new() { (b0, 1 - w - side / 2), (b1, w - side / 2), (p.X > c ? l : q, side) }; };
    }

    // ───── 色の式で使う場所 ─────
    /// <summary>面の点が、どの触手のどこにあるか。T は 0（付け根）〜1（先）、Down は 1 が裏の真ん中・-1 が背、On は触手の上で 1・離れると 0、R は太さ。Cup は吸盤の中心までの距離（半径が 1）、CupT はその吸盤の T、CupR はその半径。</summary>
    public (int Arm, float T, float Down, float Side, float On, float R, float Cup, float CupT, float CupR) Where(Vector3 p, float soft = .05f)
    {
        int k = -1; float best = soft; (float t, float gap, float u, float s) q = default; for (int i = 0; i < Arms.Count; i++) { var a = Arms[i]; if (Vector3.Max(Vector3.Max(a.Lo - p, p - a.Hi), Vector3.Zero).Length() > best) continue; var x = a.Near(p, best); if (x.gap < best) { best = x.gap; q = x; k = i; } }
        if (k < 0) return (-1, 0, -1, 0, 0, 1, 9, 0, 0); float r = Arms[k].Radius(q.t), l = Max(.2f, Sqrt(q.u * q.u + q.s * q.s)); var (d, ct, cr) = Arms[k].CupAt(q.t, q.u, q.s); return (k, q.t, q.u / l, q.s / l, 1 - Sdf.Smooth(0, soft, best), r, d, ct, cr);
    }
    /// <summary>画像だけで描く吸盤の盛り上がり（m）。形のある吸盤を置いた所（t が to まで）は、数に入れない。</summary>
    public static float CupHeight(float d, float r) => d > 1.15f ? 0 : r * (.34f * Sdf.Smooth(1.12f, .80f, d) - .30f * Sdf.Smooth(.62f, .18f, d));

    /// <summary>吸盤を、形のある部品として並べる。1 個は 30 面ほどなので、太い所（t が from〜to）だけに置き、先は画像で描く。on は体の形。</summary>
    public void Cups(Builder b, Shape on, Stuff stuff, Func<Vector3, List<(int bone, float w)>> weight, float from = .10f, float to = .55f, int sides = 10, Func<Tentacle, float> until = null)
    {
        var each = Arms.Where(a => a.Cup > 0).SelectMany(a => a.CupList(from, until?.Invoke(a) ?? to).Select(c => (a, c.t, c.side, r: a.Cup * a.Radius(c.t)))).ToArray(); if (each.Length == 0) return; float big = each.Max(e => e.r);
        for (int part = 0; part < 2; part++)
        {
            var l = each.Where(e => e.r > big * .66f == (part == 0)).ToArray(); if (l.Length == 0) continue; float unit = l.Max(e => e.r); var cs = new List<Copy>();
            foreach (var e in l) { int i = Math.Min(Tentacle.N, (int)Round(e.t * Tentacle.N)); var p = e.a.Point(e.t) + (e.a.S[i] * e.side * e.a.Row + e.a.U[i] * .6f) * e.a.Radius(e.t); for (int k = 0; k < 6; k++) p -= Sdf.Grad(on.F, p) * on.F(p); var n = Sdf.Grad(on.F, p, .006f); if (Vector3.Dot(n, e.a.U[i]) < .2f) continue; cs.Add(new Copy { At = p, Q = Shape.Frame(n, e.a.T[i]), Scale = e.r / unit }); }
            if (cs.Count == 0) continue; var x = b.Add(part == 0 ? "cup" : "cup2", CupShape(unit, part == 0 ? sides : sides - 3), stuff); x.Copies = cs; x.Weight = weight; x.Hard = 80; x.Min = x.Max = (part == 0 ? sides : sides - 3) * 4;
        }
    }
    /// <summary>吸盤 1 個（+Y が口）。輪の数を決めて張るので、面が増えない。</summary>
    static Shape CupShape(float r, int m)
    {
        var pr = new[] { new Vector2(1, -.14f), new(.84f, .38f), new(0, .04f) }; var f = Shape.Lathe(default, .04f * r, new Vector2(.80f, -.22f) * r, new Vector2(.95f, .10f) * r, new Vector2(.94f, .24f) * r, new Vector2(.80f, .36f) * r, new Vector2(.66f, .32f) * r, new Vector2(.42f, .12f) * r, new Vector2(.14f, .02f) * r, new Vector2(.001f, .02f) * r).F;
        return new Shape(f, new Vector3(-1.05f, -.3f, -1.05f) * r, new Vector3(1.05f, .5f, 1.05f) * r, r * .3f)
        {
            Net = (_, _) => { var s = new Solid { Cell = r * .2f }; for (int j = 0; j < 2; j++) for (int i = 0; i < m; i++) { float a = 2 * PI * (i + j * .5f) / m; s.V.Add(new(pr[j].X * r * Sin(a), pr[j].Y * r, pr[j].X * r * Cos(a))); } s.V.Add(new(0, pr[2].Y * r, 0)); for (int i = 0; i < m; i++) { int a = i, b = (i + 1) % m, c = a + m, d = b + m; s.I.AddRange(new[] { a, b, c, b, d, c, c, d, 2 * m }); } return Close(s, m); }
        };
        static Solid Close(Solid s, int m) { for (int i = 1; i + 1 < m; i++) s.I.AddRange(new[] { 0, i + 1, i }); return s; } // 底は体の中に隠れるが、閉じた形でないと検査に落ちる
    }

    // ───── 姿勢 ─────
    static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;
    static Quaternion Q(Vector3 axis, float deg) => Quaternion.CreateFromAxisAngle(axis, deg * PI / 180);
    /// <summary>a(i) は、付け根から i 番目の節に渡す姿勢。節ごとに少し前の時刻を渡すと、波が先へ伝わる。</summary>
    Pose Solve(Func<int, Reach> a, Vector3 jig)
    {
        var p = new Pose(rig); var o = a(0); p.T[body] = o.Move; var B = Biped.Euler(o.Turn); p.R[body] = B;
        // 床に当たる時は、体を持ち上げずに、ふちの垂れ（droop）、袋の倒れ方（k）、つぶれ方（flat）の順に小さくする
        var droop = new[] { 1f, 1f }; void Sag(float k, float flat = 1)
        {
            if (bag < 0) return; float up = o.Puff > 0 ? o.Puff * Breath : o.Puff * bagH * .26f * flat, wide = o.Puff > 0 ? o.Puff * Breath * .9f : -o.Puff * bagH * .055f; var t = o.Bag * k + jig; p.R[bag] = Biped.Euler(t); var slip = o.Puff < 0 ? FallSlip * MathF.Min(1, -o.Puff / Flatten) * o.Limp : default; p.T[bag] = new Vector3(0, up, 0) + slip; var down = Vector3.Transform(-Vector3.UnitY, Quaternion.Conjugate(Quaternion.Normalize(B * p.R[bag]))); // 袋が倒れると、袋から見た下は横を向く
            foreach (int s in new[] { 1, -1 }) { int c = s > 0 ? bagL : bagR; if (c < 0) continue; var r = rig.B[c].Pos - rig.B[bag].Pos; var h = Biped.Euler(t * (.5f + .35f * o.Limp)); p.R[c] = h; p.T[c] = Vector3.Transform(r, h) - r + new Vector3(s * wide, up * (o.Puff > 0 ? .5f : .62f), 0) + slip * .8f + down * Droop * o.Limp * droop[s > 0 ? 0 : 1]; } // しぼむ時は、横の縁が先に垂れる
        }
        Sag(1); if (head >= 0) p.R[head] = Biped.Euler(o.Head); if (jaw >= 0) p.R[jaw] = Q(Vector3.UnitX, o.Jaw * 30);
        // 体の底の当たり
        float low = 1e9f; var w = p.World(); foreach (int v in solid) low = Min(low, At(v, w).Y); if (low < 0) p.T[body].Y -= low; else if (o.Limp > 0) p.T[body].Y -= low * Math.Clamp(o.Limp, 0, 1); if (soft.Length > 0) { if (o.Limp > 0) foreach (int c in new[] { 0, 1 }) { Fit(edge[c], m => { droop[c] = m; Sag(1); }); } if (!Fit(soft, m => Sag(m))) Fit(soft, m => Sag(0, m)); }
        bool Under(int[] at) { var x = p.World(); foreach (int v in at) if (At(v, x).Y < -.002f) return true; return false; }
        bool Fit(int[] at, Action<float> set) { if (!Under(at)) return true; float a0 = 0, a1 = 1; for (int k = 0; k < 8; k++) { float m = (a0 + a1) / 2; set(m); if (Under(at)) a1 = m; else a0 = m; } set(a0); return !Under(at); }
        var bp = rig.B[body].Pos + p.T[body];
        for (int k = 0; k < Arms.Count; k++)
        {
            var t = Arms[k]; int n = t.Bones; var j = t.B.Select(b => rig.B[b].Pos).Append(t.P[Tentacle.N]).ToArray(); var root = bp + Vector3.Transform(j[0] - rig.B[body].Pos, B); var h = new Vector3(Sin(t.Az), 0, Cos(t.Az)); var axis = Vector3.Cross(h, Vector3.UnitY); float front = t.Az >= 0 ? -1 : 1;
            var line = new Quaternion[n]; var mean = h * Cos(t.Tall * PI / 180) + new Vector3(0, Sin(t.Tall * PI / 180), 0); var yaw = new float[n]; var el = new float[n]; float curl = 0, side = 0; for (int i = 0; i < n; i++) { var m = a(i)[k]; if (i > 0) { curl += m.Curl; side += m.Side; } yaw[i] = front * (m.Swing + side); el[i] = m.Lift - curl - m.Curl * .4f - (i == n - 1 ? m.Tip : 0); int i2 = i == n - 1 ? t.At[i] + (Tentacle.N - t.At[i]) * 2 / 5 : t.At[i + 1]; line[i] = m.Straight > 0 ? Quaternion.Slerp(Quaternion.Identity, Ik.Aim(t.P[i2] - j[i], mean), Math.Clamp(m.Straight, 0, 1)) : Quaternion.Identity; } // 先の節は、渦を除いて向きを測る
            int hb = n - 1; while (hb > 0 && t.At[hb] > t.Hold) hb--; var me = o[k]; float grip = Math.Clamp(me.Hold, 0, 1), sole = hb >= n - 2 ? grip * t.Sole * (1 - .6f * Math.Clamp(me.Step.Y / Max(.01f, StepUp), 0, 1)) : 0; // つかむ所とその先の節は、足の裏のように床と平らに保つ。脚と一緒に傾けると、先が床へ刺さり、足ごと浮く。横の向きも、付け根の振りをそのまま受けると先が振り回される
            var q = new Quaternion[n]; void Turn(float y, float l, float c) { for (int i = 0; i < n; i++) { float share = i == 0 ? .60f : 1, s = i == n - 1 ? sole : 0; q[i] = Quaternion.Normalize(Quaternion.Slerp(B, Quaternion.Identity, s) * Q(Vector3.UnitY, (yaw[i] + y) * share * (1 - .7f * s)) * Q(axis, ((el[i] + l) * share - c * (i < n - 1 || n < 3 ? i : n - 2 + t.Sole)) * (1 - s) - a(i)[k].Tip * .3f * s) * line[i]); } } // 付け根の 1 節だけに負わせると、体との境の皮が破れて見える
            // 床をつかむ点。横・上下・巻きの 3 つを少しずつ直して合わせる
            var hold = t.P[t.Hold]; Vector3 Grab(float y, float l, float c) { Turn(y, l, c); var x = root; for (int i = 0; i < hb; i++) x += Vector3.Transform(j[i + 1] - j[i], q[i]); return x + Vector3.Transform(hold - j[hb], q[hb]); }
            float y0 = 0, l0 = 0, c0 = 0;
            if (grip > .001f)
            {
                var free = Grab(0, 0, 0); var want = Vector3.Lerp(free, new Vector3(hold.X, t.R[t.Hold] * .8f, hold.Z) + me.Step, grip); float far = Vector3.Distance(hold, j[hb]); for (int i = 0; i < hb; i++) far += Vector3.Distance(j[i + 1], j[i]); var gap = want - root; float g = gap.Length(), max = far * (.90f + .05f * t.Flop); if (g > max) want = root + gap / g * (max + .035f * far * (1 - Exp(-(g - max) / (.035f * far)))); // 伸びきると解が暴れるので、届く手前でやわらかく止める
                for (int it = 0; it < 16; it++)
                {
                    var x = Grab(y0, l0, c0); var e = want - x; if (e.Length() < .0008f) break; Vector3 a1 = (Grab(y0 + 1, l0, c0) - x), a2 = Grab(y0, l0 + 1, c0) - x, a3 = Grab(y0, l0, c0 + 1) - x; const float mu = 2e-6f; // 届かない時も暴れないように、ゆるく解く
                    var M = new Matrix4x4(Vector3.Dot(a1, a1) + mu, Vector3.Dot(a1, a2), Vector3.Dot(a1, a3), 0, Vector3.Dot(a1, a2), Vector3.Dot(a2, a2) + mu, Vector3.Dot(a2, a3), 0, Vector3.Dot(a1, a3), Vector3.Dot(a2, a3), Vector3.Dot(a3, a3) + mu * 2, 0, 0, 0, 0, 1); if (!Matrix4x4.Invert(M, out var I)) break; var d = Vector3.Transform(new Vector3(Vector3.Dot(a1, e), Vector3.Dot(a2, e), Vector3.Dot(a3, e)), I);
                    float cut = Min(1, 22 / Max(Abs(d.X), Max(Abs(d.Y), Max(Abs(d.Z), 1e-6f)))); y0 = Math.Clamp(y0 + d.X * cut, -75, 75); l0 = Math.Clamp(l0 + d.Y * cut, -85, 85); c0 = Math.Clamp(c0 + d.Z * cut, -80, 80);
                }
            }
            Turn(y0, l0, c0); var at = root;
            for (int i = 0; i < n; i++)
            {
                float limp = Sdf.Smooth(0, 1, a(i)[k].Limp);
                if (limp > 0)
                {
                    // 力が抜けた節：弓なりの形を保ったまま、その面ごと床へ寝かせる。節の折れだけで床に沿わせると、1 か所が急に折れて、カニの足に見える
                    float az = t.Az + t.Fan * PI / 180 + o.Turn.Y * PI / 180, y1 = t.R[t.At[i + 1]] * 1.05f; var way = new Vector3(Sin(az), 0, Cos(az)); 
                    var whole = t.Down(way, t.Fall); float share = (i + 1f) / n; share = i == n - 1 ? 1 : 1 - (1 - share) * (1 - share) * 1.25f; // ひねりは節ごとに分けて受け持つ
                    var lay = Quaternion.Slerp(B, whole, share * t.Flop); var d = Vector3.Normalize(Vector3.Transform(j[i + 1] - j[i], lay)); float l = Vector3.Distance(j[i + 1], j[i]), dy = Math.Clamp((y1 - at.Y) / l, -.9f, .5f); var flat = Nz(d with { Y = 0 }, way) * Sqrt(1 - dy * dy); lay = Quaternion.Normalize(Ik.Aim(d, flat + new Vector3(0, dy, 0)) * lay); lay = Quaternion.Normalize(Q(Vector3.UnitY, t.Lay * i * t.Fall) * lay);
                    if (i > 0) lay = Rest(t, at, j[i], i, lay, flat);
                    q[i] = Quaternion.Slerp(q[i], lay, limp);
                }
                at += Vector3.Transform(j[i + 1] - j[i], q[i]);
            }
            if (grip > .5f && hb < n - 1) Raise(t, root, j, q, hb + 1); Raise(t, root, j, q, 0); for (int i = 0; i < n; i++) p.R[t.B[i]] = Quaternion.Normalize(Quaternion.Conjugate(i == 0 ? B : q[i - 1]) * q[i]); floor.Floor(p, t.B);
        }
        return p;
    }
    /// <summary>力の抜けた節を、面がちょうど床に触れ、全体がいちばん低くなる傾きとひねりへ直す。節の端の高さだけで決めると、渦や弓なりの先が浮く。</summary>
    static Quaternion Rest(Tentacle t, Vector3 at, Vector3 pivot, int seg, Quaternion q, Vector3 way)
    {
        var axis = Vector3.Cross(Vector3.Normalize(way), Vector3.UnitY); int a = t.At[seg], b = t.At[seg + 1], from = a + (b - a) / 3; var x = Enumerable.Range(from, b - from + 1).Select(i => (p: Vector3.Transform(t.P[i] - pivot, q), r: t.R[i] * 1.05f)).ToArray(); var chord = Vector3.Normalize(x[^1].p);
        (Quaternion q, float cost) Try(float roll)
        {
            var twist = Q(chord, roll); var y = x.Select(e => (p: Vector3.Transform(e.p, twist), e.r)).ToArray(); float lo = -50, hi = 50; for (int k = 0; k < 11; k++) { float m = (lo + hi) / 2; var r = Q(axis, m); if (y.Min(e => at.Y + Vector3.Transform(e.p, r).Y - e.r) > .002f) hi = m; else lo = m; }
            var tip = Q(axis, hi); return (tip * twist, y.Average(e => at.Y + Vector3.Transform(e.p, tip).Y - e.r) + (t.Flop < .5f && seg < t.Bones - 1 ? 4e-5f : 3e-6f) * roll * roll); // ひねりが同じくらい低ければ、小さいほうを選ぶ
        }
        float best = 0, step = 12, cost = Try(0).cost; for (float r = -96; r <= 96; r += step) { float c = Try(r).cost; if (c < cost) { cost = c; best = r; } } for (; step > .5f; step /= 2) foreach (float r in new[] { best - step / 2, best + step / 2 }) { float c = Try(r).cost; if (c < cost) { cost = c; best = r; } }
        return Quaternion.Normalize(Try(best).q * q);
    }
    /// <summary>床の下へ出た触手を、from 番目の節から先をまとめて起こして戻す。節ごとに直すと、触れた瞬間に急に回る。</summary>
    static void Raise(Tentacle t, Vector3 root, Vector3[] j, Quaternion[] q, int from)
    {
        int n = q.Length; var x = new Vector3[n + 1]; x[0] = root; for (int i = 0; i < n; i++) x[i + 1] = x[i] + Vector3.Transform(j[i + 1] - j[i], q[i]); var o = x[from]; var at = new List<(Vector3 p, float r)>(); for (int b = from; b < n; b++) for (int i = Math.Max(t.At[b], Tentacle.N / 8); i <= t.At[b + 1]; i++) at.Add((x[b] + Vector3.Transform(t.P[i] - j[b], q[b]) - o, t.R[i] * .8f));
        if (at.Min(a => o.Y + a.p.Y - a.r) > -.002f) return; var d = at.Aggregate(Vector3.Zero, (a, b) => a + b.p) with { Y = 0 }; if (d.Length() < 1e-4f) return; var axis = Vector3.Cross(Vector3.Normalize(d), Vector3.UnitY); float Low(float m) { var r = Q(axis, m); return at.Min(a => o.Y + Vector3.Transform(a.p, r).Y - a.r); }
        // 床に寝た渦は、どちらへ傾けてもどこかが床に当たる。直らない時に限界まで起こすと、先が急に跳ね上がるので、いちばんましな傾きで止める
        float lo = 0, hi = 0, best = Low(0); for (float m = 3; m <= 75; m += 3) { float y = Low(m); if (y > best + .0005f) { best = y; hi = m; } if (y > -.001f) { lo = m - 3; hi = m; break; } } if (best > -.001f) for (int k = 0; k < 8; k++) { float m = (lo + hi) / 2; if (Low(m) > -.001f) hi = m; else lo = m; }
        var turn = Q(axis, hi); for (int i = from; i < n; i++) q[i] = Quaternion.Normalize(turn * q[i]);
    }
    Vector3 At(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; var s = Vector3.Zero; void A(int i, float x) { if (x > 0) s += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }

    // ───── 動き ─────
    Reach New(Action<Reach> f = null) { var r = new Reach(Arms.Count); f?.Invoke(r); return r; }
    bool Down(Tentacle t) => t.Role == Grip.Foot && t.P[t.Hold].Y < t.R[t.Hold] * 1.6f;
    Reach Idle(float t) => New(r =>
    {
        float w = 2 * PI * t / IdleSec, br = Sin(w), m = .8f + .5f * Weight; r.Move = new Vector3(.010f * Sin(w - .6f), .014f * Sin(w - .9f), .006f * Sin(w)) * H * .5f * m; r.Turn = new(1.6f * Sin(w + .5f), 1.8f * Sin(w - 1.1f), 1.4f * Sin(w - .4f)); r.Bag = new(2.5f * Sin(w - .8f), 0, 2.2f * Sin(w - 1.6f)); r.Puff = .15f + .85f * br; r.Head = new(2 * Sin(w), 5 * Sin(w - 1), 0); r.Jaw = .2f + .15f * br;
        for (int i = 0; i < Arms.Count; i++) { var a = r[i]; float f = i * 2.4f, k = Wave * (Arms[i].Role == Grip.Air ? 1.25f : .8f); a.Lift = 3.5f * k * Sin(w + f); a.Swing = 5.5f * k * Sin(w + f + 1.4f); a.Curl = 6 * k * Sin(w + f + .7f) + 2.5f * k * Sin(2 * w + f); a.Side = 7 * k * Sin(w + f + 2.6f); a.Tip = 9 * k * Sin(2 * w + f * 1.7f); a.Hold = Down(Arms[i]) ? 1 : 0; }
    });
    /// <summary>1 歩の中のつかむ場所。つかんでいる間は進む速さで後ろへ流し、離したら前へ投げ出す。</summary>
    (float z, float y) Foot(float u, float most)
    {
        u -= Floor(u); float duty = Math.Clamp(most / (Speed * Cycle), .16f, .62f), span = Min(Speed * Cycle * duty, most); if (u < duty) return (span * (.5f - u / duty), 0);
        float g = (u - duty) / (1 - duty), v = -Min(span * (1 - duty) / duty, Max(span * .5f, .17f * H)), g2 = g * g, g3 = g2 * g; return (-.5f * span * (2 * g3 - 3 * g2 + 1) + v * (g3 - 2 * g2 + g) + .5f * span * (3 * g2 - 2 * g3) + v * (g3 - g2), StepUp * Pow(Sin(PI * Pow(g, .72f)), .85f) * (.8f + .3f * g));
    }
    /// <summary>歩く時に足をつく範囲の真ん中（z）と長さ。付け根の真下を通らず、触手が届く所に収める。真下を通ると向きが裏返って暴れ、届かないと足が浮いて滑る。</summary>
    (float mid, float span) Stroke(Tentacle m)
    {
        float len = m.Length * m.Hold / Tentacle.N, z0 = m.P[0].Z, dx = .94f * m.P[m.Hold].X - m.P[0].X, h = m.P[0].Y - .10f * H, far = Sqrt(Max(.01f, len * len * (.80f + .06f * m.Flop) - h * h - dx * dx)), at = m.P[m.Hold].Z, lo = -far, hi = far, want = Stride > 0 ? Stride : len * .70f; if (Abs(m.Az) < 1.2f) lo = Min(.19f * H, far * .55f); else if (Abs(m.Az) > 1.95f) hi = -Min(.19f * H, far * .55f); else want = Min(want, .38f * H); // 横の足は、前後の隣とぶつからない歩幅にする
        float span = Min(want, hi - lo); return (Max(z0 + lo + span / 2, Min(z0 + hi - span / 2, at)), span);
    }
    Reach Walk(float t) => New(r =>
    {
        // 前の触手がつかんで引く時に体が沈んで前へ出て、離す時に浮く
        float u = t / Cycle, w = 2 * PI * u; r.Move = new Vector3(.010f * Sin(w), -.070f + .020f * Cos(w + 2.2f), .035f * Sin(w - .4f)) * H; r.Turn = new(10 + 5 * Sin(w - .2f), 3.5f * Sin(w), 3 * Sin(w + 1)); r.Bag = new(-9 + 6 * Sin(w - 1.5f), 0, 4 * Sin(w - .5f)); r.Puff = .1f + .6f * Sin(w - 1.2f); r.Head = new(-8, 0, 0); r.Jaw = .35f;
        for (int i = 0; i < Arms.Count; i++)
        {
            var a = r[i]; var m = Arms[i]; float f = i * 2.4f; if (m.Role == Grip.Foot) { var (mid, span) = Stroke(m); var (z, y) = Foot(u + m.Phase, span); z += mid - m.P[m.Hold].Z; a.Hold = 1; a.Step = new(-.06f * m.P[m.Hold].X, y, z); a.Tip = -10 * Sin(2 * PI * (u + m.Phase)) + 34 * (1 - m.Sole) * Math.Clamp(y / Max(.01f, StepUp), 0, 1); /* 浮いた足の先は垂れて、後から付いて来る */ a.Side = 5 * Sin(w + f); }
            else { a.Swing = -22 + 9 * Sin(w + f); a.Lift = -4 + 8 * Sin(w + f + .8f); a.Curl = 9 * Sin(w + f + 1.6f); a.Side = 8 * Sin(w + f + 2.4f); }
        }
    });

    /// <summary>いちばん前にある触手から順に並べた番号。</summary>
    int[] Front => Enumerable.Range(0, Arms.Count).OrderBy(i => Abs(Arms[i].Az)).ToArray();
    List<(float, Reach)> Strikes()
    {
        var k = new List<(float, Reach)> { (0, New()) }; void Key(float t, Action<Reach> f) => k.Add((t, New(f))); void Body(Reach r, float z, float y, float pitch, float yaw, float puff, float bag, float jaw = 0) { r.Move = new(0, y * H, z * Lunge); r.Turn = new(pitch, yaw, 0); r.Puff = puff; r.Bag = new(bag, 0, 0); r.Head = new(-pitch * .5f, -yaw * .5f, 0); r.Jaw = jaw; }
        int wh = Whip, wr = Wrap; if (wh < 0) wh = Enumerable.Range(0, Arms.Count).FirstOrDefault(i => Arms[i].Role == Grip.Air, Front[0]); if (wr < 0) wr = Front.First(i => i != wh); float az = Abs(Arms[wh].Az) * 180 / PI, bz = Abs(Arms[wr].Az) * 180 / PI, sg = Arms[wh].Az >= 0 ? 1 : -1; float tall = Arms[wh].Tall; // 打つ触手が、待機でどれだけ立っているか
        if (Attack == Swat.Lash)
        {
            // 振りかぶり：体ごとひねって後ろへ引く。打つ時は付け根から先へ、しなって伸びる。path は、打つ道にいる足をよける量
            float line = Arms[wh].Az * .2f; void Clear(Reach r, float path) { for (int i = 0; i < Arms.Count; i++) if (i != wh && i != wr && Down(Arms[i]) && Abs(Arms[i].Az) < 1.6f) { var a = r[i]; bool between = (Arms[i].Az - line) * (Arms[i].Az - Arms[wr].Az) < 0; a.Step = new Vector3((Arms[i].Az > line ? 1 : -1) * (between ? .25f : 1), 0, -.4f) * path * Arms[i].Length * .11f; /* 巻きつく触手の側へは、あまり寄せない */ } }
            void W(Reach r, float swing, float up, float curl, float side, float straight) { var a = r[wh]; a.Straight = straight; a.Hold = -1; a.Swing = az * swing; a.Lift = up - tall; a.Curl = curl; a.Side = side; } void G(Reach r, float swing, float lift, float curl, float side, float hold, float straight = 0) { var a = r[wr]; a.Straight = straight; /* 伸ばして水平に近づけないと、横へ巻いても垂れた先がねじれるだけになる */ a.Hold = Down(Arms[wr]) ? hold - 1 : 0; a.Swing = bz * swing; a.Lift = lift - straight * Arms[wr].Tall; a.Curl = curl; a.Side = side; }
            Key(.10f, r => { Body(r, -.30f, -.015f, -5, sg * 7, .8f, -4, .4f); W(r, -.12f, tall + 8, -3, -6, 0); G(r, 0, 4, 0, 0, .8f); Clear(r, .3f); });
            Key(.20f, r => { Body(r, -.62f, -.03f, -11, sg * 15, 1.7f, -9, .8f); W(r, -.32f, 80, -5, -17, .1f); G(r, -.1f, 14, -6, -6, .3f); Clear(r, .8f); });
            Key(.26f, r => { Body(r, -.20f, -.01f, -6, sg * 9, 1.2f, -10, 1); W(r, .30f, 74, -14, -14, .5f); G(r, -.1f, 22, -9, -10, 0); Clear(r, 1); });
            Key(.32f, r => { Body(r, .85f, -.03f, 9, -sg * 8, -.5f, 3, 1.2f); W(r, .82f, 12, -7, 0, .95f); G(r, 0, 36, -8, -4, 0, .4f); Clear(r, 1); });
            Key(.37f, r => { Body(r, 1, -.045f, 12, -sg * 7, -.7f, 9, 1); W(r, .86f, -16, 1, 2, 1); G(r, .08f, 34, -4, 30, 0, .7f); Clear(r, 1); });
            Key(.52f, r => { Body(r, .92f, -.04f, 10, -sg * 5, -.2f, 5, .8f); W(r, .82f, -20, 3, 4, .8f); G(r, .24f, 26, 2, 80, 0, .7f); Clear(r, 1); });
            Key(.68f, r => { Body(r, .45f, -.03f, 2, sg * 2, .5f, -4, .5f); W(r, .62f, 6, 12, 6, .4f); G(r, .20f, 22, 6, 62, .02f, .6f); Clear(r, .6f); });
            Key(.84f, r => { Body(r, .12f, -.01f, -2, sg * 2, .3f, -2, .2f); W(r, .22f, tall * .8f, 9, 2, .1f); G(r, .06f, 8, 8, 12, .5f, .1f); Clear(r, .2f); });
        }
        else if (Attack == Swat.Slam)
        {
            var f = Front.Where(i => Abs(Arms[i].Az) < 1.4f).ToArray(); void All(Reach r, float lift, float curl, float z, float hold) { foreach (int i in f) { var a = r[i]; bool d = Down(Arms[i]); a.Hold = d ? hold - 1 : 0; float up = lift * (.85f + .15f * Cos(i * 2.1f)); a.Lift = d ? up : Min(up, Max(12, 96 - Arms[i].Tall)) * .8f - Max(0, z) * Arms[i].Tall * .75f; /* もう立っている首は、真上を越えない所で止め、打つ時は倒し込む */ a.Curl = d || curl > 0 ? curl : curl * .4f; a.Swing = Abs(Arms[i].Az) * 20 * z; a.Step = new(0, 0, z * Lunge); } }
            Key(.10f, r => { Body(r, -.25f, -.03f, -4, 0, .8f, -3, .4f); All(r, 14, 0, 0, .6f); }); Key(.20f, r => { Body(r, -.55f, .01f, -13, 0, 1.6f, -8, .9f); All(r, 44, -8, 0, 0); }); Key(.28f, r => { Body(r, -.10f, .06f, -17, 0, 1.2f, -10, 1.1f); All(r, 74, -16, .3f, 0); }); Key(.36f, r => { Body(r, .95f, -.06f, 14, 0, -.8f, 8, 1.2f); All(r, 12, 0, 1, .7f); }); Key(.42f, r => { Body(r, 1, -.09f, 17, 0, -1, 13, .9f); All(r, 0, 2, 1, 1); }); Key(.56f, r => { Body(r, .85f, -.05f, 10, 0, .4f, 2, .5f); All(r, 0, 4, .9f, 1); }); Key(.78f, r => { Body(r, .25f, -.02f, 1, 0, .2f, -2, .2f); All(r, 8, 2, .3f, .7f); });
        }
        else
        {
            void All(Reach r, float spread, float curl) { for (int i = 0; i < Arms.Count; i++) { var a = r[i]; if (Down(Arms[i])) { a.Step = Nz(Arms[i].P[Arms[i].Hold] with { Y = 0 }, default) * spread; a.Tip = curl; } else { a.Curl = curl; a.Lift = -curl; } } }
            Key(.10f, r => { Body(r, -.2f, -.03f, -4, 0, 1.4f, -4, .1f); All(r, .02f, 6); }); Key(.20f, r => { Body(r, -.5f, -.06f, -12, 0, 2.6f, -10, .1f); All(r, .05f, 14); }); Key(.28f, r => { Body(r, -.4f, -.05f, -13, 0, 2.8f, -11, .3f); All(r, .05f, 16); }); Key(.35f, r => { Body(r, .7f, .01f, 13, 0, -1.4f, 12, 1.4f); All(r, .02f, -16); }); Key(.46f, r => { Body(r, .75f, -.01f, 10, 0, -1.6f, 8, 1.4f); All(r, .02f, -12); }); Key(.72f, r => { Body(r, .15f, -.01f, 1, 0, .2f, -2, .4f); All(r, 0, 2); });
        }
        k = k.Select(x => (x.Item1 <= .6f ? x.Item1 : .6f + (x.Item1 - .6f) * (AttackSec - .6f) / .4f, x.Item2)).ToList(); k.Add((AttackSec, New())); return k;
    }
    List<(float, Reach)> Hurts()
    {
        float p = 1.15f - .3f * Weight, s = HurtSec / .5f; var k = new List<(float, Reach)> { (0, New()) };
        void Key(float t, float a, float n) => k.Add((t * s, New(r =>
        {
            r.Move = new Vector3(-.02f, -.05f, -.11f) * a * p * H; r.Turn = new Vector3(-13, 9, 7) * a * p; r.Bag = new Vector3(-20, 0, 12) * n * p; r.Puff = -1.15f * a - .3f * n; r.Head = new Vector3(-16, 9, 0) * n; r.Jaw = Max(0, a);
            for (int i = 0; i < Arms.Count; i++) { var m = Arms[i]; var q = r[i]; float c = i % 3 * .18f; if (Down(m)) { q.Hold = -.25f * Max(0, a); q.Step = Nz(m.P[m.Hold] with { Y = 0 }, default) * -.11f * a * (m.Length + .3f) + new Vector3(0, .05f * Max(0, a) * (i % 2), 0); q.Tip = (24 + 20 * c) * n; q.Side = 9 * n; } else { q.Lift = (m.P[Tentacle.N].Y > m.P[0].Y ? -14 : 12) * a; q.Curl = (24 + 16 * c) * n; q.Swing = -10 * n; q.Tip = 26 * n; } }
        })));
        Key(.034f, .70f, .15f); Key(.085f, 1, .75f); Key(.14f, .78f, 1.1f); Key(.23f, .28f, .62f); Key(.32f, -.14f, -.10f); Key(.41f, .04f, -.05f); k.Add((HurtSec, New())); return k;
    }
    List<(float, Reach)> Deaths()
    {
        float s = DeathSec / 1.6f, drop = (solid.Length == 0 ? 0 : solid.Min(v => skin.V[v].Y)) / H; var k = new List<(float, Reach)> { (0, New()) };
        // fall は 0（立つ）〜1（床）。order は触手ごとの力の抜ける順番
        void Key(float t, float z, float fall, float turn, float puff, float bagK, float limp, float curl, float hop = 0, float jaw = .8f) => k.Add((t * s, New(r =>
        {
            r.Move = new(.02f * fall * H, -fall * drop * H, z * H); r.Turn = FallTurn * turn; r.Bag = FallBag * bagK; r.Puff = puff; r.Limp = Max(0, fall - .9f) * 10; r.Jaw = jaw; r.Head = new(20 * fall, 12 * fall, 0);
            for (int i = 0; i < Arms.Count; i++) { var q = r[i]; float order = .5f + .5f * Sin(i * 2.7f), l = Math.Clamp(limp * 1.9f - order * .9f, 0, 1) * (1 - hop); q.Limp = l; q.Hold = Down(Arms[i]) ? -l : 0; q.Curl = curl * (.6f + .8f * order); q.Tip = curl * 1.2f; if (Down(Arms[i])) q.Step = Nz(Arms[i].P[Arms[i].Hold] with { Y = 0 }, default) * .18f * fall; else q.Lift = -18 * fall; }
        })));
        Key(.09f, -.07f, .02f, -1.1f, -.9f, -.25f, 0, 20, 0, 1.3f); Key(.24f, -.05f, .10f, .5f, 1.2f, .10f, .05f, -10); Key(.40f, -.03f, .40f, -.5f, .4f, .15f, .30f, 6); // 体が落ちると袋は一度深く沈み、少し戻ってから、空気が抜けるようにゆっくり平たくなる
        Key(.60f, 0, 1, .8f, -.5f, .35f, .72f, 0); Key(.72f, 0, .95f, .9f, -Flatten * .52f, .62f, .92f, 0); Key(.83f, 0, 1, 1, -Flatten * .44f, .66f, 1, 0); Key(.91f, 0, 1, 1, -Flatten * .56f, .76f, 1, 0, .16f); Key(1.0f, 0, 1, 1, -Flatten * .71f, .86f, 1, 0); Key(1.20f, 0, 1, 1, -Flatten * .93f, .97f, 1, 0); Key(1.40f, 0, 1, 1, -Flatten, 1, 1, 0); k.Add((DeathSec, k[^1].Item2)); return k;
    }

    /// <summary>袋の遅れ。体の速さが変わると、後から揺れて戻る。</summary>
    Vector3[] Jiggle(Func<float, Reach> at, int n, bool loop)
    {
        var res = new Vector3[n + 1]; if (bag < 0) return res; Vector3 x = default, v = default; const int sub = 8; float h = 1 / 30f / sub, om = 15 - 4 * Weight; Vector3 P(float t) { var a = at(t); return a.Move + new Vector3(-a.Turn.Z, 0, a.Turn.X) * (bagH * .5f * PI / 180); }
        for (int turn = loop ? -3 : 0; turn <= 0; turn++) for (int f = 0; f < n; f++) { if (turn == 0) res[f] = x; for (int s = 0; s < sub; s++) { float t = f / 30f + s * h, e = 1 / 60f; if (!loop) t = Max(e, t); var acc = (P(t + e) - 2 * P(t) + P(t - e)) / (e * e); v += (-om * om * x - 2 * .28f * om * v + new Vector3(-acc.Z, 0, acc.X) * (22 / Max(.3f, bagH))) * h; x += v * h; x = Vector3.Clamp(x, new(-16), new(16)); } }
        res[n] = loop ? res[0] : x; if (!loop) for (int f = 0; f <= n; f++) res[f] *= Sdf.Smooth(n, n - 7, f); return res;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        rig = r; skin = mesh; body = r["body"]; bag = r["bag"]; bagL = r["bag_l"]; bagR = r["bag_r"]; head = r["head"]; jaw = r["jaw"]; if (body < 0 || Arms.Any(a => a.B == null)) throw new Exception("Kraken: 骨「body」と、Bones() で足した触手の骨が要ります"); H = mesh.V.Max(v => v.Y); bagH = bag < 0 ? 0 : H - r.B[bag].Pos.Y; floor = new Dynamics(r, mesh);
        var mine = Arms.SelectMany(a => a.B).ToHashSet(); var hang = Dynamics.Solid(r, mesh, Chains); solid = Enumerable.Range(0, mesh.V.Count).Where(v => hang[v] && !mine.Contains(mesh.J[v].a) && (mesh.Wt[v].X > .97f || !mine.Contains(mesh.J[v].b))).ToArray(); var pouch = new[] { bag, bagL, bagR }.Where(b => b >= 0).ToHashSet(); float Loose(int v) { var (a, b, c, d) = mesh.J[v]; var w = mesh.Wt[v]; return (pouch.Contains(a) ? w.X : 0) + (pouch.Contains(b) ? w.Y : 0) + (pouch.Contains(c) ? w.Z : 0) + (pouch.Contains(d) ? w.W : 0); } soft = solid.Where(v => Loose(v) > .25f).ToArray(); solid = solid.Where(v => Loose(v) <= .25f).ToArray(); edge = new[] { bagL, bagR }.Select(b => soft.Where(v => { var (x, y, z, q) = mesh.J[v]; var w = mesh.Wt[v]; return (x == b ? w.X : 0) + (y == b ? w.Y : 0) + (z == b ? w.Z : 0) + (q == b ? w.W : 0) > .25f; }).ToArray()).ToArray(); foreach (int b in mine) r.B[b].Hang = true;
        foreach (var a in Arms) { int b = Tentacle.N * 2 / 5; for (int i = b; i <= Tentacle.N * 9 / 10; i++) if (a.P[i].Y - a.R[i] * .8f < a.P[b].Y - a.R[b] * .8f - .002f) b = i; a.Hold = b; }
        var par = new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads };
        Clip Make(string n, float sec, bool loop, Func<float, int, Reach> at) { int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; var jig = Jiggle(t => at(t, 0), c, loop); if (n == "Idle") Array.Clear(jig); Parallel.For(0, c + 1, par, f => { float t = loop && f == c ? 0 : f / 30f; var memo = new Dictionary<int, Reach>(); fr[f] = Solve(i => memo.TryGetValue(i, out var x) ? x : memo[i] = at(t, i), jig[f]); }); for (int f = 0; f <= c; f++) Extra?.Invoke(fr[f], n, loop && f == c ? 0 : f / (float)c, f / 30f); return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() }; }
        // 節ごとに少し前の姿勢を使う。先ほど遅れて動き、鞭のようにしなる
        Clip Keys(string n, float sec, float lag, List<(float t, Reach a)> k) { var tr = Track.Of(k.Select(x => (x.t, x.a.V))); return Make(n, sec, false, (t, i) => { var b = (float[])Idle(-Travel * i).V.Clone(); var d = tr(Max(0, t - lag * i * (n == "Death" ? 1 : Math.Clamp((sec - t) / .2f, 0, 1)))); for (int c = 0; c < b.Length; c++) b[c] += d[c]; if (n == "Death") for (int m = 0; m < Arms.Count; m++) if (Arms[m].Late > 0) { var x = tr(Max(0, t - lag * i - Arms[m].Late)); for (int c = 0; c < Reach.K; c++) b[Reach.H + Reach.K * m + c] += x[Reach.H + Reach.K * m + c] - d[Reach.H + Reach.K * m + c]; } return new Reach(b); }); }
        var all = new List<Clip> { Make("Idle", IdleSec, true, (t, i) => Idle(t - Travel * i)), Make("Walk", Cycle, true, (t, i) => Walk(t - Cycle * .10f * i)), Keys("Attack", AttackSec, .022f, AttackKeys?.Invoke(New) ?? Strikes()), Keys("Hurt", HurtSec, .016f, Hurts()), Keys("Death", DeathSec, .08f, Deaths()) };
        if (Chains.Count > 0) new Dynamics(r, mesh).Run(all, Chains); return all;
    }
}
