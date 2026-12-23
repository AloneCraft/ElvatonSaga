using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>塊の進み方。Ooze 前を伸ばして体を流し込む、Hop 跳ねる、Glide 床すれすれをすべる。</summary>
public enum Ooze { Creep, Hop, Glide }
/// <summary>塊の攻撃。Engulf 上から覆いかぶさる、Slam 体ごと跳びかかる、Lash 先をむちのように振り下ろす、Spit ふくらんで吐き出す。</summary>
public enum Gulp { Engulf, Slam, Lash, Spit }

/// <summary>塊の姿勢を表す数の組。全部 0 が基準の形。長さの単位は体の高さ（0.1 なら高さの 1 割）、角度は度。</summary>
public sealed class Goo
{
    public const int Size = 22; public float[] V = new float[Size];
    Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    /// <summary>体ごとの移動。Y を上げると床から離れる。</summary>
    public Vector3 Move { get => G(0); set => S(0, value); }
    /// <summary>背の伸び。0.3 で 3 割伸び、-0.3 で 3 割縮む。体積が変わらないよう、太さは自動で逆に動く。</summary>
    public float Len { get => V[3]; set => V[3] = value; }
    /// <summary>下・中・上の太さを、さらに変える割合。0.2 で 2 割太い。順にずらすと、ふくらみが体の中を流れて見える。</summary>
    public float Low { get => V[4]; set => V[4] = value; } public float Mid { get => V[5]; set => V[5] = value; } public float Top { get => V[6]; set => V[6] = value; }
    /// <summary>背骨の曲がり。Pitch は前（+Z）、Roll は左（+X）、Twist はひねり。上へ行くほど強く曲がる。</summary>
    public float Pitch { get => V[7]; set => V[7] = value; } public float Roll { get => V[8]; set => V[8] = value; } public float Twist { get => V[9]; set => V[9] = value; }
    /// <summary>いちばん上の先だけを動かす量。</summary>
    public Vector3 Tip { get => G(10); set => S(10, value); }
    /// <summary>床に付いた前の縁・後ろの縁を、前へずらす量。</summary>
    public float Front { get => V[13]; set => V[13] = value; } public float Back { get => V[14]; set => V[14] = value; }
    /// <summary>殴られた所のへこみの深さ。</summary>
    public float Dent { get => V[15]; set => V[15] = value; }
    /// <summary>殴られた所から広がる輪の波。Ring が高さ、Far が輪の半径。</summary>
    public float Ring { get => V[16]; set => V[16] = value; } public float Far { get => V[17]; set => V[17] = value; }
    /// <summary>下から上へ流れる波の高さと、進み（1 で 1 周）。</summary>
    public float Wave { get => V[18]; set => V[18] = value; } public float Flow { get => V[19]; set => V[19] = value; }
    /// <summary>とけ具合。1 で水たまり。</summary>
    public float Melt { get => V[20]; set => V[20] = value; }
    /// <summary>曲がらずに、上ほど前へずれる量。</summary>
    public float Lean { get => V[21]; set => V[21] = value; }
    public Goo With(Action<Goo> f) { var a = new Goo { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>骨の無い塊の 5 つの動き。体のゆがみを「位置 → 位置」の式で書き、その形にいちばん近づく骨の移動と回転を、こまごとに解いて求める。</summary>
public sealed class Blob
{
    public Ooze Move = Ooze.Creep; public Gulp Attack = Gulp.Engulf;
    /// <summary>重さ（0 が軽くはずむ、1 が重くねばる）。Jelly は波と揺れの大きさ、Reach は攻撃で伸びる大きさ（どちらも 1 がふつう）。</summary>
    public float Weight = .5f, Jelly = 1, Reach = 1;
    /// <summary>体の上の方が遅れる秒。大きいほどねばって見える。</summary>
    public float Lag = .05f;
    /// <summary>食らいの時だけの遅れ。打たれた瞬間は体じゅうへ同時に伝わるので、短くする。</summary>
    public float HurtLag = .012f;
    public float IdleSec = 3.2f, Cycle = .9f, AttackSec = 1.05f, HurtSec = .5f, DeathSec = 1.5f;
    /// <summary>とけた時の高さ（元の高さとの比）と広がり（倍）、縁のでこぼこ。広がりは 1.6 を超えると面が伸びて荒れる。</summary>
    public float PuddleHigh = .17f, PuddleWide = 1.52f, PuddleRagged = .09f;
    /// <summary>浮いてすべる敵（Glide）の、床からの高さ（m）。</summary>
    public float Hover = .06f;
    /// <summary>自分で書く決めの姿勢。時刻は秒、姿勢は待機との差で、最初と最後は new Goo()（差が無い）にする。</summary>
    public List<(float t, Goo a)> AttackKeys, HurtKeys, DeathKeys;
    /// <summary>波とへこみの元になる、殴られる所（基準の姿勢）。空なら正面の真ん中。</summary>
    public Vector3? Hit;
    /// <summary>最後にひと手足す。引数は、姿勢・動きの名前・0〜1 の時刻・秒。</summary>
    public Action<Pose, string, float, float> Extra;
    /// <summary>塊に生えた尾・触角・目の柄。骨の親は At(場所) で選ぶ。</summary>
    public List<Chain> Chains = new();
    public string Report = "";

    Rig rig; int body, first, n; float H, R, tuck; Vector2 half; Vector3 mid, hit; readonly Vector3[] spine = new Vector3[13]; // 高さごとの体の真ん中（mid からのずれ）
    readonly List<Vector3> at = new();

    // ───── 骨と割り当て ─────
    /// <summary>体の面の近くへ、骨 goo0〜 をむらなく置く。count は 14〜28。named は必ず置く所（とがった先など）。</summary>
    public void Bones(Rig r, Shape s, int count, params Vector3[] named)
    {
        rig = r; var rnd = new Random(11); var on = new List<Vector3>(); var c = (s.Lo + s.Hi) / 2; r.Add("body", "root", c with { Y = s.Lo.Y + (s.Hi.Y - s.Lo.Y) * .4f }); body = r["body"]; first = r.B.Count;
        for (int i = 0; i < 60000 && on.Count < 2500; i++)
        {
            var q = s.Lo + (s.Hi - s.Lo) * new Vector3(rnd.NextSingle(), rnd.NextSingle(), rnd.NextSingle()); if (Abs(s.F(q)) > .06f * (s.Hi.Y - s.Lo.Y)) continue; for (int k = 0; k < 8; k++) q -= Sdf.Grad(s.F, q) * s.F(q); if (Abs(s.F(q)) > .003f) continue;
            var g = Sdf.Grad(s.F, q); if (g.Y < -.6f && q.Y < s.Lo.Y + .12f * (s.Hi.Y - s.Lo.Y)) continue; if (s.F(q - g * .14f * (s.Hi.Y - s.Lo.Y)) > 0) continue; on.Add(q + g * -.02f * (s.Hi.Y - s.Lo.Y)); // 床に着く裏側と、細い仮足には置かない（細い所を動かしたい時は named で足す）
        }
        at.AddRange(named); if (at.Count == 0) at.Add(on.MaxBy(p => p.Y)); at.Add(c with { Y = s.Lo.Y + .04f * (s.Hi.Y - s.Lo.Y) }); // 底の真ん中が無いと、前後の縁に引かれて底が伸びる
        while (at.Count < count) at.Add(on.MaxBy(p => at.Min(a => Vector3.DistanceSquared(a, p))));
        n = at.Count; for (int i = 0; i < n; i++) r.Add("goo" + i, "body", at[i]);
    }
    /// <summary>体の割り当て。部品の Weight へ入れる。近い 4 本の骨の位置を混ぜると、ちょうど p になる割合を選ぶ。骨を動かすだけで、伸び縮みが段にならずに伝わる。</summary>
    public List<(int bone, float w)> Soft(Vector3 p)
    {
        var l = Enumerable.Range(0, n).Select(i => (i, d: Vector3.Distance(p, at[i]))).OrderBy(x => x.d).Take(5).ToArray(); float far = l[^1].d + 1e-5f; var use = l.Take(4).Where(x => x.d < far * .9999f).ToList(); // 5 本目と入れかわる所で割合が 0 になるので、面の上で途切れない
        while (true)
        {
            int m = use.Count; var a = new double[m, m]; for (int i = 0; i < m; i++) for (int j = 0; j < m; j++) { float near = 1 - use[i].d / far; a[i, j] = Vector3.Dot(at[use[i].i] - p, at[use[j].i] - p) + (i == j ? .02f * far * far / (near * near + 1e-6f) : 0); }
            var v = Invert(a); var w = Enumerable.Range(0, m).Select(i => { double s = 0; for (int j = 0; j < m; j++) s += v[i, j]; return s; }).ToArray(); int low = Enumerable.Range(0, m).MinBy(i => w[i]); double sum = w.Sum(); if (m > 1 && w[low] / sum < 0) { use.RemoveAt(low); continue; } return use.Select((x, i) => (first + x.i, (float)(w[i] / sum))).ToList();
        }
    }
    readonly List<(int bone, Vector3 from, Vector3 dir, float past, float late)> pools = new();
    /// <summary>とけた時に体の下から流れ出る、1 枚につながった水たまり。ふだんは体のいちばん太い所の中（高さ y）に隠す。arms は（向き 度・体の縁より外へ出る長さ m・出る遅れ 0〜1）で、骨を「数＋1」本使う。4〜5 本を、向きも長さも不ぞろいに置く。体の Add の後で呼ぶ。</summary>
    public void Pool(Builder b, Gel gel, Shape body, float y, params (float deg, float past, float late)[] arms)
    {
        var c = new Vector3((body.Lo.X + body.Hi.X) / 2, y, (body.Lo.Z + body.Hi.Z) / 2); var rim = Enumerable.Range(0, 72).Select(i => { var d = new Vector3(Sin(i * PI / 36), 0, Cos(i * PI / 36)); float r = .02f; while (body.F(c + d * r) < 0 && r < 9) r += .004f; return r; }).ToArray(); // 体の面までの長さ
        float Edge(float a) { float x = (a / (2 * PI) + 2) * 72; int i = (int)x; float w = 0; for (int k = -4; k <= 4; k++) w += (rim[(i + k + 72) % 72] * (1 - x + i) + rim[(i + k + 73) % 72] * (x - i)) / 9; return w * (.88f + .025f * Sin(3 * a + 2.6f) + .040f * Sin(5 * a + 1) + .020f * Sin(8 * a + .6f)); }
        var fan = arms.Select((x, i) => (a: (x.deg * PI / 180 + 4 * PI) % (2 * PI), bone: rig.B.Count + 1 + i)).OrderBy(x => x.a).ToArray(); int hub = rig.B.Count; rig.Add("pool", "root", c); pools.Add((hub, c, default, 0, 0)); foreach (var (deg, past, late) in arms) { float a = deg * PI / 180; var d = new Vector3(Sin(a), 0, Cos(a)); var p = c + d * (Edge(a) - .03f); pools.Add((rig.B.Count, p, d, past, late)); rig.Add("pool" + (pools.Count - 2), "root", p); }
        float far = rim.Max(); var s = Shape.Custom(p => { p -= c; float d = new Vector2(p.X, p.Z).Length() - Edge(Atan2(p.X, p.Z)); return Gel.Film(d, p.Y, .011f + .019f * S(-.02f, -.20f, d) + .008f * Sdf.Noise(p * 9) * S(-.01f, -.08f, d)); }, c - new Vector3(far, .04f, far), c + new Vector3(far, .04f, far), .022f).And(Shape.Box(c + new Vector3(0, .492f, 0), new(2, .5f, 2)), .004f); // 縁は薄く丸く、体の下へ行くほど厚い
        var piece = b.Add("pool", s, gel.Thinned().Make(s), detail: .8f); piece.Alone = true;
        // 真ん中の骨と、両どなりの腕の骨で分ける。どこも同じ割合で伸びるので、面が荒れない
        piece.Weight = p =>
        {
            var o = p - c; float a = (Atan2(o.X, o.Z) + 2 * PI) % (2 * PI), k = Math.Clamp(new Vector2(o.X, o.Z).Length() / (Edge(a) - .03f), 0, 1); int i = Array.FindLastIndex(fan, x => x.a <= a); var l = fan[(i + fan.Length) % fan.Length]; var n = fan[(i + 1) % fan.Length]; float wide = (n.a - l.a + 2 * PI) % (2 * PI), t = (a - l.a + 2 * PI) % (2 * PI) / wide; return new() { (hub, 1 - k), (l.bone, k * (1 - t)), (n.bone, k * t) };
        };
    }
    /// <summary>目・石など、ゆがませたくない物の割り当て。p の所の体の動きに、形を保って付いていく。</summary>
    public Func<Vector3, List<(int bone, float w)>> Hold(Vector3 p) { var w = Soft(p); holds.Add((p, Skin.Four(w))); return _ => w; }
    readonly List<(Vector3 p, ((int, int, int, int), Vector4) w)> holds = new();
    /// <summary>p にいちばん近い骨の名前。触角や尾の骨の親にする。</summary>
    public string At(Vector3 p) => rig.B[first + Enumerable.Range(0, n).MinBy(i => Vector3.Distance(p, at[i]))].Name;

    // ───── 体のゆがみ ─────
    static float S(float a, float b, float x) => Sdf.Smooth(a, b, x);
    Vector3 Spine(float h) { float x = h * 12; int i = Math.Min(11, (int)x); return Vector3.Lerp(spine[i], spine[i + 1], x - i); }
    /// <summary>基準の位置 p が、姿勢 g でどこへ行くか。</summary>
    Vector3 Warp(Vector3 p, Goo g)
    {
        float h = Math.Clamp(p.Y / H, 0, 1), len = Max(.1f, 1 + g.Len); var o = new Vector3(p.X - mid.X, 0, p.Z - mid.Z); float r = o.Length(); var dir = r > 1e-5f ? o / r : Vector3.Zero;
        float wide = (1 / Sqrt(len)) * (1 + (h < .45f ? g.Low + (g.Mid - g.Low) * S(0, .45f, h) : g.Mid + (g.Top - g.Mid) * S(.45f, 1, h))); wide = 1 + (wide - 1) * (.35f + .65f * S(.02f, .22f, h)); // 床の膜と仮足は貼り付いて、体ほどは伸び縮みしない
        // 殴られたへこみと、そこから広がる波
        var push = Vector3.Zero; var fromHit = p - hit; float d = fromHit.Length() / H; var outward = Vector3.Normalize(p - mid + new Vector3(0, 1e-4f, 0));
        if (g.Dent != 0) { var into = Vector3.Normalize((mid - hit) with { Y = 0 }); push += into * g.Dent * H * Exp(-d * d / .024f) + (outward + new Vector3(0, .30f, 0)) * g.Dent * H * .36f * Exp(-(d - .36f) * (d - .36f) / .010f); }
        if (g.Ring != 0) push += outward * g.Ring * H * Exp(-(d - g.Far) * (d - g.Far) / .022f);
        if (g.Wave != 0) push += (dir + new Vector3(0, .3f, 0)) * g.Wave * H * Sin(2 * PI * (h * 1.1f - g.Flow) + 1.5f * Sin(Atan2(o.X, o.Z))) * S(0, .15f, h);
        // 背骨を弧に曲げ、体の太さを付け直す。下は床に立ったまま、上ほど強く曲がる
        float tw = g.Twist * h * PI / 180; var side = Vector3.Transform(o * wide, Quaternion.CreateFromAxisAngle(Vector3.UnitY, tw)); var bend = new Vector3(g.Roll, 0, g.Pitch) * (PI / 180); float a = bend.Length(), tall = H * len; Vector3 q;
        if (a < 1e-4f) q = side + new Vector3(0, h * tall, 0); else
        {
            static float Turn(float h) { float x = Math.Clamp((h - .05f) / .45f, 0, 1); return (.45f * (x * x * x - x * x * x * x / 2) + Max(0, h - .5f)) / .725f; }
            var e = bend / a; q = default; for (int i = 0; i < 8; i++) { float u = a * Turn(h * (i + .5f) / 8); q += (e * Sin(u) + new Vector3(0, Cos(u), 0)) * (tall * h / 8); }
            // 曲がる内側は、弧の中心を越えると面が裏返って裂け目に見える。越える前に押し縮める
            var o2 = side + push; float c = Vector3.Dot(o2, e), curve = a * S(.05f, .5f, h) / .725f / tall; if (c > 0 && curve > 0) { float k = c * curve / .70f; o2 += e * (c / Pow(1 + k * k * k * k, .25f) - c); }
            q += Vector3.Transform(o2, Quaternion.CreateFromAxisAngle(Vector3.Cross(Vector3.UnitY, e), a * Turn(h))); push = default;
        }
        q += push + g.Tip * H * Pow(S(.5f, 1, h), 1.3f) + new Vector3(0, 0, g.Lean * H * h * h);
        float low = Exp(-h * h / .10f); q.Z += H * low * (g.Front * S(-.2f * R, .9f * R, o.Z) + g.Back * S(.2f * R, -.9f * R, o.Z));
        if (g.Melt > 0)
        {
            // とける時は、いちばん太い所を縁にして、上は真ん中が高い山へ、下はその内側の床へ、まっすぐ押しつぶす（骨は伸び縮みできないので、面を裏返す形にはしない）。すそ広がりの体（tuck が 0）は、そのまま平たくする
            o -= Spine(Min(h, .8f)) * .25f + (h > .8f ? (Spine(h) - Spine(.8f)) * .6f : default); r = o.Length(); // 張り出した先は、根元の真上へ戻してから沈める。そのまま沈めると、先の下に穴が開いて見える
            float m = Math.Clamp(g.Melt, 0, 1.1f), spread = Math.Clamp(m * (1.35f - .35f * h), 0, 1), fi = Atan2(o.X, o.Z), rr = Min(1, new Vector2(o.X / half.X, o.Z / half.Y).Length()), far = 1 + PuddleRagged * (Sin(3 * fi + 1) + .6f * Sin(2 * fi + 2.6f) + .45f * Sin(7 * fi)) * S(.1f * R, .5f * R, r);
            float over = S(.16f, .40f, h), sheet = Min(p.Y * .7f, .016f * H), hill = H * (.004f + PuddleHigh * (Pow(1 - rr * rr, 1.2f) * .9f + .10f * h * (1 - rr)) * (1 + .15f * Sin(3 * fi + 2)));
            float skirt = PuddleWide * (1 - .33f * S(.12f, .80f, h)), flat = PuddleWide * (1 - .20f * S(.5f, .85f, h)), foot = .95f; // すそ広がりの体は、上ほど細くして、すその上へかぶさらないようにする
            var pool = o * far * (skirt + (foot + (flat - foot) * over - skirt) * tuck); // 足首と床の膜は、厚い所の下へ隠す。縁の近くに置くと、上の面を突き抜ける。縁の外へ流れる分は Pool で作る
            float high = (1 - tuck) * H * PuddleHigh * h + tuck * (sheet + (hill - sheet) * over);
            m = Min(Max(1, m), m * (1 + .9f * tuck * S(.45f, .95f, rr))); // 縁が先に床へ着き、真ん中は後から沈む
            q = new(q.X + (pool.X - q.X) * spread, q.Y + (high - q.Y) * m, q.Z + (pool.Z - q.Z) * spread);
        }
        q += new Vector3(mid.X, 0, mid.Z) + g.Move * H; float floor = Max(0, g.Move.Y * H) - .07f * H * Math.Clamp(g.Melt, 0, 1) * tuck; if (q.Y < floor) q.Y = floor; return q;
    }

    // ───── 動き ─────
    Goo Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, j = Jelly; var a = new Goo { Len = .034f * j * Sin(2 * w), Low = .030f * j * Sin(2 * w + 2.4f), Mid = .034f * j * Sin(2 * w + 1.2f), Top = .05f * j * Sin(2 * w + .1f), Pitch = 4 * Sin(w), Roll = 5 * Sin(w + 1.3f), Twist = 7 * Sin(w - .8f), Wave = .010f * j, Flow = 2 * t / IdleSec };
        a.Tip = new(.055f * Sin(w - .4f) + .022f * Sin(3 * w), .02f * Sin(2 * w - .5f), .055f * Cos(w - .4f) + .02f * Sin(2 * w)); if (Move == Ooze.Glide) a.Move = new(.01f * Sin(w), Hover / H + .025f * (1 + Sin(2 * w)), 0); return a;
    }
    /// <summary>1 周する決めの姿勢。t は 0〜1。</summary>
    static Func<float, float[]> Loop(params (float t, Goo a)[] k) => Track.Of(k.SelectMany(x => new[] { (x.t - 1, x.a.V), (x.t, x.a.V), (x.t + 1, x.a.V) }));
    Func<float, float[]> Walk()
    {
        float u = 1.1f - .3f * Weight, j = Jelly; Goo K(Action<Goo> f) => Idle(0).With(a => { a.Roll = a.Twist = 0; a.Tip = default; a.Wave = .014f * j; f(a); });
        if (Move == Ooze.Hop) return Loop(
            (0, K(a => { a.Len = -.30f * u; a.Low = .08f; a.Pitch = 6; })), (.12f, K(a => { a.Len = -.18f * u; a.Pitch = 14; a.Low = .04f; a.Tip = new(0, 0, -.05f); })), (.24f, K(a => { a.Len = .26f * u; a.Pitch = 14; a.Move = new(0, .05f, .03f); a.Low = -.10f; a.Tip = new(0, -.03f, -.10f); })),
            (.42f, K(a => { a.Len = .06f; a.Move = new(0, .24f * u, .04f); a.Pitch = 2; a.Mid = .05f; a.Low = -.02f; a.Tip = new(0, .04f, -.02f); })), (.60f, K(a => { a.Len = .12f; a.Move = new(0, .10f * u, 0); a.Pitch = -8; a.Tip = new(0, .06f, .04f); a.Low = -.04f; })), (.70f, K(a => { a.Len = -.04f; a.Pitch = -6; a.Low = .10f; a.Tip = new(0, .05f, .05f); })), (.80f, K(a => { a.Len = -.36f * u; a.Low = .14f; a.Pitch = 2; a.Mid = .04f; })), (.90f, K(a => { a.Len = -.22f * u; a.Low = .05f; a.Pitch = 3; })));
        if (Move == Ooze.Glide) return t => K(a => { float w = 2 * PI * t; a.Pitch = 20 + 4 * Sin(w); a.Move = new(.015f * Sin(w), Hover / H + .02f * (1 + Sin(2 * w)), 0); a.Back = -.14f - .05f * Sin(w - 1); a.Wave = .035f * j; a.Flow = t; a.Roll = 5 * Sin(w); a.Tip = new(0, 0, -.10f + .03f * Sin(w)); }).V;
        // 這う：前の縁を投げ出す → 体を流し込む → 後ろの縁を引き寄せる → 起き上がる
        return Loop(
            (0, K(a => { a.Len = .07f * u; a.Low = -.06f; a.Mid = .02f; a.Top = .04f; a.Pitch = 0; a.Back = .06f; a.Tip = new(-.03f, 0, -.05f); a.Move = new(0, 0, -.05f); })),
            (.20f, K(a => { a.Len = .06f * u; a.Low = .02f; a.Mid = -.05f; a.Pitch = 22; a.Front = .20f; a.Back = -.02f; a.Tip = new(.02f, 0, .05f); a.Move = new(0, 0, .0f); a.Roll = 3; })),
            (.40f, K(a => { a.Len = -.17f * u; a.Low = .10f; a.Mid = .03f; a.Pitch = 34; a.Front = .22f; a.Back = -.12f; a.Tip = new(.04f, -.02f, .10f); a.Move = new(0, 0, .04f); a.Roll = 5; })),
            (.60f, K(a => { a.Len = -.20f * u; a.Low = .12f; a.Mid = .09f; a.Pitch = 24; a.Front = .14f; a.Back = -.10f; a.Tip = new(0, -.02f, .10f); a.Move = new(0, 0, .04f); })),
            (.80f, K(a => { a.Len = -.05f * u; a.Low = .02f; a.Mid = .07f; a.Top = .06f; a.Pitch = 6; a.Front = .02f; a.Back = .05f; a.Tip = new(-.04f, 0, 0); a.Move = new(0, 0, -.02f); a.Roll = -3; })));
    }
    List<(float t, Goo a)> Strike()
    {
        float r = Reach; var k = new List<(float t, Goo a)> { (0, new()) }; void Key(float t, Action<Goo> f) => k.Add((t, new Goo().With(f)));
        switch (Attack)
        {
            case Gulp.Slam:
                Key(.10f, a => { a.Len = -.20f; a.Low = .06f; a.Pitch = -6; a.Move = new(0, 0, -.03f); }); Key(.20f, a => { a.Len = -.36f; a.Low = .12f; a.Mid = .05f; a.Pitch = -14; a.Move = new(0, 0, -.08f); a.Tip = new(0, 0, -.06f); });
                Key(.27f, a => { a.Len = .28f; a.Low = -.16f; a.Pitch = 12; a.Move = new(0, .12f * r, .08f); a.Tip = new(0, -.04f, -.14f); }); Key(.34f, a => { a.Len = .10f; a.Pitch = 26; a.Top = .12f; a.Move = new(0, .22f * r, .30f * r); a.Tip = new(0, .02f, .02f); }); Key(.40f, a => { a.Len = -.34f; a.Low = .16f; a.Mid = .06f; a.Pitch = 16; a.Move = new(0, 0, .34f * r); a.Tip = new(0, -.03f, .10f); });
                Key(.50f, a => { a.Len = .08f; a.Low = -.02f; a.Pitch = 0; a.Move = new(0, 0, .32f * r); a.Tip = new(0, .02f, -.03f); }); Key(.60f, a => { a.Len = -.12f; a.Low = .04f; a.Move = new(0, 0, .26f * r); }); Key(.72f, a => { a.Len = .05f; a.Move = new(0, .03f, .13f * r); a.Pitch = -5; }); Key(.84f, a => { a.Len = -.09f; a.Low = .03f; a.Move = new(0, 0, .02f); }); Key(.94f, a => a.Len = .02f); break;
            case Gulp.Lash:
                Key(.10f, a => { a.Len = -.05f; a.Pitch = -12; a.Tip = new(0, .02f, -.08f); }); Key(.20f, a => { a.Len = -.10f; a.Low = .05f; a.Pitch = -34; a.Tip = new(.02f, 0, -.22f); a.Move = new(0, 0, -.04f); });
                Key(.27f, a => { a.Len = .12f; a.Pitch = -6; a.Tip = new(.02f, .10f, -.24f); a.Low = .03f; }); Key(.34f, a => { a.Len = .22f; a.Pitch = 58; a.Tip = new(-.02f, .06f, .30f * r); a.Low = .08f; a.Mid = -.04f; a.Move = new(0, 0, .06f); a.Front = .06f; }); Key(.41f, a => { a.Len = .10f; a.Pitch = 74; a.Tip = new(-.06f, -.20f, .26f * r); a.Low = .10f; a.Move = new(0, 0, .08f); a.Front = .08f; });
                Key(.54f, a => { a.Len = -.02f; a.Pitch = 52; a.Tip = new(-.08f, -.10f, .10f); a.Low = .06f; a.Move = new(0, 0, .06f); }); Key(.72f, a => { a.Pitch = 10; a.Len = -.04f; a.Tip = new(.04f, 0, -.04f); }); Key(.88f, a => { a.Pitch = -5; a.Len = .02f; a.Tip = new(-.01f, 0, .02f); }); break;
            case Gulp.Spit:
                Key(.10f, a => { a.Len = -.10f; a.Low = .10f; a.Pitch = -6; }); Key(.20f, a => { a.Len = -.18f; a.Low = .02f; a.Mid = .16f; a.Top = .05f; a.Pitch = -18; a.Move = new(0, 0, -.05f); }); Key(.28f, a => { a.Len = .02f; a.Low = -.10f; a.Mid = .04f; a.Top = .30f; a.Pitch = 4; });
                Key(.35f, a => { a.Len = .24f * r; a.Low = -.02f; a.Mid = -.10f; a.Top = -.06f; a.Pitch = 34; a.Move = new(0, 0, .08f); a.Tip = new(0, 0, .10f); }); Key(.46f, a => { a.Len = -.14f; a.Low = .10f; a.Pitch = 18; a.Tip = new(0, -.02f, .04f); a.Move = new(0, 0, .03f); }); Key(.60f, a => { a.Len = .07f; a.Pitch = -6; }); Key(.76f, a => { a.Len = -.04f; a.Pitch = 3; }); break;
            default: // 縮んで反る → 伸び上がる → 上半分が前へ流れ、先が獲物の上へ届く → 先が床へしなって落ち、腹が遅れてふくらむ → ずるりと戻る
                Key(.10f, a => { a.Len = -.12f; a.Low = .07f; a.Pitch = -12; a.Tip = new(0, 0, -.06f); a.Move = new(0, 0, -.03f); }); Key(.20f, a => { a.Len = -.22f; a.Low = .13f; a.Mid = .07f; a.Pitch = -18; a.Tip = new(.02f, -.02f, -.13f); a.Move = new(0, 0, -.07f); a.Twist = -10; });
                Key(.245f, a => { a.Len = .24f * r; a.Low = -.03f; a.Mid = -.02f; a.Top = .12f; a.Pitch = 0; a.Tip = new(.02f, .05f, -.12f); a.Front = .05f; a.Move = new(0, 0, .02f); }); Key(.29f, a => { a.Len = .34f * r; a.Low = .02f; a.Mid = .02f; a.Top = .16f; a.Pitch = 40 * r; a.Lean = .10f * r; a.Tip = new(-.02f, .06f, .06f); a.Front = .09f; a.Move = new(0, 0, .05f); a.Twist = 6; });
                Key(.345f, a => { a.Len = .27f * r; a.Low = .07f; a.Mid = .05f; a.Top = .16f; a.Pitch = 60 * r; a.Lean = .20f * r; a.Tip = new(-.05f, -.06f, .18f * r); a.Front = .13f; a.Move = new(0, 0, .05f); a.Twist = 10; }); Key(.40f, a => { a.Len = .15f * r; a.Low = .11f; a.Mid = .07f; a.Top = .11f; a.Pitch = 66 * r; a.Lean = .19f * r; a.Tip = new(-.06f, -.24f, .14f * r); a.Front = .15f; a.Move = new(0, 0, .05f); a.Twist = 9; });
                Key(.48f, a => { a.Len = .02f; a.Low = .11f; a.Mid = .10f; a.Top = .06f; a.Pitch = 62 * r; a.Lean = .17f * r; a.Tip = new(-.06f, -.32f, .12f * r); a.Front = .15f; a.Move = new(0, 0, .06f); a.Twist = 6; }); Key(.61f, a => { a.Len = -.10f; a.Low = .12f; a.Mid = .15f; a.Top = .10f; a.Pitch = 46 * r; a.Lean = .10f; a.Front = .12f; a.Move = new(0, 0, .05f); a.Tip = new(-.04f, -.14f, .06f); }); Key(.76f, a => { a.Len = -.04f; a.Low = .02f; a.Mid = .07f; a.Top = .08f; a.Pitch = 16; a.Front = .06f; a.Move = new(0, 0, .02f); a.Tip = new(.03f, 0, .05f); }); Key(.89f, a => { a.Len = .04f; a.Low = -.02f; a.Pitch = -6; a.Tip = new(-.01f, 0, -.03f); }); break;
        }
        k.Add((1.05f, new())); return k.Select(x => (x.t <= .5f ? x.t : .5f + (x.t - .5f) * (AttackSec - .5f) / .55f, x.a)).ToList();
    }
    List<(float t, Goo a)> Flinch()
    {
        float p = 1.12f - .25f * Weight, T = HurtSec / .5f; var k = new List<(float t, Goo a)> { (0, new()) }; void Key(float t, float dent, float pitch, float len, float mid, float ring, float back, float tip) => k.Add((t * T, new Goo { Dent = dent * p, Pitch = pitch * p, Len = len, Mid = mid, Low = mid * .5f, Ring = ring * Jelly, Far = .25f + t * 3.0f, Move = new(0, 0, -back * p), Tip = new(tip * .3f, 0, tip * Jelly), Twist = pitch * .5f }));
        // 前がへこみ、つぶれて横へふくらむ（先はその場に残る） → 体が後ろへ流れ、先が後からしなる → 波が 1 つ抜けて戻る
        Key(.033f, .20f, -6, -.07f, .04f, .02f, .03f, .05f); Key(.095f, .29f, -24, -.12f, .08f, .04f, .10f, .09f); Key(.165f, .10f, -14, .02f, .02f, .065f, .11f, -.13f); Key(.23f, -.03f, -4, .05f, -.02f, .055f, .05f, -.12f); Key(.31f, .02f, 6, -.04f, .02f, .03f, .01f, .07f); Key(.40f, 0, -2, .012f, 0, .01f, 0, -.03f); k.Add((HurtSec, new() { Far = 1.6f })); return k;
    }
    List<(float t, Goo a)> Dying()
    {
        float s = DeathSec / 1.5f; var k = new List<(float t, Goo a)> { (0, new()) }; void Key(float t, Action<Goo> f) => k.Add((t * s, new Goo().With(f))); float down = -Hover / H * (Move == Ooze.Glide ? 1 : 0);
        Key(.08f, a => { a.Dent = .12f; a.Len = .06f; a.Pitch = -14; a.Ring = .05f; a.Far = .4f; a.Tip = new(.03f, .05f, .05f); a.Move = new(0, 0, -.05f); }); Key(.20f, a => { a.Dent = .03f; a.Len = .12f; a.Low = -.05f; a.Pitch = -10; a.Roll = -6; a.Ring = .05f; a.Far = 1; a.Tip = new(-.06f, .04f, -.08f); a.Move = new(0, down * .3f, -.05f); });
        Key(.36f, a => { a.Len = -.10f; a.Low = .10f; a.Mid = .05f; a.Roll = 7; a.Pitch = 4; a.Far = 1.7f; a.Tip = new(.05f, -.05f, .05f); a.Move = new(0, down, -.03f); a.Melt = .06f; }); Key(.54f, a => { a.Len = -.24f; a.Low = .14f; a.Mid = .12f; a.Top = .08f; a.Roll = 13; a.Pitch = 7; a.Far = 1.7f; a.Tip = new(.05f, -.12f, .05f); a.Move = new(0, down, 0); a.Melt = .34f; });
        Key(.72f, a => { a.Len = -.36f; a.Low = .16f; a.Mid = .14f; a.Roll = 12; a.Pitch = 6; a.Far = 1.7f; a.Tip = new(.02f, -.12f, .03f); a.Move = new(0, down, 0); a.Melt = .80f; }); Key(.88f, a => { a.Len = -.40f; a.Far = 1.7f; a.Move = new(0, down, 0); a.Melt = .94f; }); Key(1.02f, a => { a.Len = -.40f; a.Far = 1.7f; a.Move = new(0, down, 0); a.Melt = .90f; }); Key(1.24f, a => { a.Len = -.40f; a.Far = 1.7f; a.Move = new(0, down, 0); a.Melt = .925f; }); k.Add((DeathSec, k[^1].a)); return k;
    }

    // ───── ゆがみを骨へ ─────
    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        if (n == 0) throw new Exception("Blob: 先に Bones を呼んでください"); rig = r; static float Whole(float s) => Round(s * 30) / 30; (IdleSec, Cycle, AttackSec, HurtSec, DeathSec) = (Whole(IdleSec), Whole(Cycle), Whole(AttackSec), Whole(HurtSec), Whole(DeathSec)); var mine = Enumerable.Range(0, mesh.V.Count).Where(v => { var (a, b, c, d) = mesh.J[v]; return a >= first && a < first + n && b >= first && b < first + n; }).ToArray(); H = mine.Max(v => mesh.V[v].Y); float x0 = mine.Min(v => mesh.V[v].X), x1 = mine.Max(v => mesh.V[v].X), z0 = mine.Min(v => mesh.V[v].Z), z1 = mine.Max(v => mesh.V[v].Z); R = (x1 - x0 + z1 - z0) / 4; var fat = mine.Select(v => mesh.V[v]).Where(p => p.Y > .12f * H).ToArray(); half = new((fat.Max(p => p.X) - fat.Min(p => p.X)) / 2, (fat.Max(p => p.Z) - fat.Min(p => p.Z)) / 2); mid = new((x0 + x1) / 2, H * .42f, (z0 + z1) / 2); var foot = mine.Where(v => mesh.V[v].Y < .07f * H && mesh.N[v].Y > -.4f).Select(v => new Vector2(mesh.V[v].X - mid.X, mesh.V[v].Z - mid.Z).Length()).OrderBy(x => x).ToArray(); tuck = 1 - S(.80f, .97f, foot.Length == 0 ? 0 : foot[foot.Length * 7 / 10] / R); 
        for (int i = 0; i < 13; i++) { var l = mine.Select(v => mesh.V[v]).Where(p => Abs(p.Y / H - i / 12f) < .06f).ToArray(); if (l.Length > 0) spine[i] = new Vector3((l.Min(p => p.X) + l.Max(p => p.X)) / 2 - mid.X, 0, (l.Min(p => p.Z) + l.Max(p => p.Z)) / 2 - mid.Z) * S(.4f, .7f, i / 12f); }
        hit = Hit ?? new Vector3(mid.X, H * .45f, z1 - .04f * H);
        // 解くのに使う点（同じ位置は 1 つにする）。目などの固い物は、体が決まった後で合わせる
        var held = mine.Select(v => (v, k: holds.FindIndex(h => h.w == (mesh.J[v], mesh.Wt[v])))).Where(x => x.k >= 0).ToDictionary(x => x.v, x => x.k); var groups = mine.Where(v => !held.ContainsKey(v)).GroupBy(v => mesh.V[v]).Select(g => g.ToArray()).ToArray(); int m = Math.Min(1500, groups.Length); var pts = Enumerable.Range(0, m).Select(i => groups[(int)((long)i * groups.Length / m)][0]).ToArray();
        float[][] W = null; double keep = .004 * m / n;
        void Weigh() { W = new float[m][]; for (int i = 0; i < m; i++) { W[i] = new float[n]; var (a, b, c, d) = mesh.J[pts[i]]; var w = mesh.Wt[pts[i]]; W[i][a - first] += w.X; if (w.Y > 0) W[i][b - first] += w.Y; if (w.Z > 0) W[i][c - first] += w.Z; if (w.W > 0) W[i][d - first] += w.W; } }
        float worst = 0, sum = 0; int cnt = 0; string worstAt = ""; object gate = new();

        Pose Solve(Func<float, Goo> state, string clip, float sec)
        {
            float e = .012f * H; var to = new Vector3[m]; var tn = new Vector3[m]; for (int i = 0; i < m; i++) { var p = mesh.V[pts[i]]; var nr = mesh.N[pts[i]]; var u = Vector3.Normalize(Vector3.Cross(nr, Abs(nr.Y) < .9f ? Vector3.UnitY : Vector3.UnitX)); var v = Vector3.Cross(nr, u); var g = state(p.Y / H); to[i] = Warp(p, g); var c = Vector3.Cross(Warp(p + u * e, g) - to[i], Warp(p + v * e, g) - to[i]); tn[i] = c.LengthSquared() > 1e-16f ? Vector3.Normalize(c) : nr; }
            var q = new Quaternion[n]; var t0 = new Vector3[n]; float arm = .10f * H, calm = .6f * tuck * S(.1f, .8f, state(.5f).Melt); // 押しつぶす時に骨ごとの回転が食い違うと、面が裂けて見える。とけるほど回さず、移動だけで平たくする
            for (int b = 0; b < n; b++)
            {
                // その骨が受け持つ面の、いちばん合う回転。面の向きも合わせるので、つぶれても光り方が正しい
                Vector3 c0 = default, c1 = default; float s = 0; for (int i = 0; i < m; i++) { float w = W[i][b]; if (w < .1f) continue; s += w; c0 += w * mesh.V[pts[i]]; c1 += w * to[i]; } if (s <= 0) { q[b] = Quaternion.Identity; continue; } c0 /= s; c1 /= s; Vector3 X = default, Y = default, Z = default;
                for (int i = 0; i < m; i++) { float w = W[i][b]; if (w < .1f) continue; var a = mesh.V[pts[i]] - c0; var d = to[i] - c1; X += w * a.X * d; Y += w * a.Y * d; Z += w * a.Z * d; a = mesh.N[pts[i]] * arm; d = tn[i] * arm; X += w * a.X * d; Y += w * a.Y * d; Z += w * a.Z * d; }
                q[b] = Quaternion.Slerp(Quaternion.Identity, Fit(X, Y, Z), at[b].Y < .06f * H ? (1 - calm) * (1 - calm) * .5f : 1 - calm); t0[b] = Warp(at[b], state(at[b].Y / H)) - at[b];
            }
            // 回転を決めた残りを、移動の最小二乗で埋める
            var see = new float[m]; float melt = S(.15f, .7f, state(.5f).Melt); for (int i = 0; i < m; i++) see[i] = mesh.V[pts[i]].Y < .05f * H ? 2 : 1; // 床に着く所は、すべって見えないよう強く合わせる
            var A = new double[n, n]; for (int i = 0; i < m; i++) for (int a = 0; a < n; a++) if (W[i][a] > 0) for (int b = 0; b < n; b++) A[a, b] += see[i] * W[i][a] * W[i][b]; for (int a = 0; a < n; a++) A[a, a] += keep; var inv = Invert(A);
            var rhs = new Vector3[n]; var rest = new Vector3[m]; for (int i = 0; i < m; i++) { var s = to[i]; for (int b = 0; b < n; b++) if (W[i][b] > 0) s -= W[i][b] * (at[b] + Vector3.Transform(mesh.V[pts[i]] - at[b], q[b])); rest[i] = s; for (int b = 0; b < n; b++) if (W[i][b] > 0) rhs[b] += see[i] * W[i][b] * s; } for (int b = 0; b < n; b++) rhs[b] += (float)keep * t0[b];
            var t = new Vector3[n]; for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) t[a] += (float)inv[a, b] * rhs[b];
            // とける時は形が大きく変わるので、骨を 1 本ずつ「ほかの骨が作った残り」へ合わせ直す。1 回で解いただけだと、下の層が上の面を突き抜ける
            if (melt > 0)
            {
                var err = new Vector3[m]; for (int i = 0; i < m; i++) { err[i] = rest[i]; for (int b = 0; b < n; b++) if (W[i][b] > 0) err[i] -= W[i][b] * t[b]; }
                for (int turn = 0; turn < 20; turn++) for (int b = 0; b < n; b++)
                {
                    Vector3 c0 = default, c1 = default, X = default, Y = default, Z = default; float s = 0; var own = new List<(int i, float w, Vector3 a, Vector3 d)>(); for (int i = 0; i < m; i++) { float w = W[i][b]; if (w < .02f) continue; var a = mesh.V[pts[i]] - at[b]; var d = Vector3.Transform(a, q[b]) + t[b] + err[i] / w; float k = see[i] * w * w; own.Add((i, k, a, d)); s += k; c0 += k * a; c1 += k * d; } if (s < 1e-3f) continue; c0 /= s; c1 /= s;
                    foreach (var (i, k, a0, d0) in own) { var a = a0 - c0; var d = d0 - c1; X += k * a.X * d; Y += k * a.Y * d; Z += k * a.Z * d; a = mesh.N[pts[i]] * arm; d = Vector3.Transform(a, q[b]); X += k * a.X * d; Y += k * a.Y * d; Z += k * a.Z * d; }
                    var q1 = Quaternion.Slerp(q[b], Fit(X, Y, Z), melt * .7f); var t1 = Vector3.Lerp(t[b], c1 - Vector3.Transform(c0, q1), melt * .9f); for (int i = 0; i < m; i++) if (W[i][b] > 0) { var a = mesh.V[pts[i]] - at[b]; err[i] += W[i][b] * (Vector3.Transform(a, q[b]) + t[b] - Vector3.Transform(a, q1) - t1); } q[b] = q1; t[b] = t1;
                }
                for (int i = 0; i < m; i++) { rest[i] = err[i]; for (int b = 0; b < n; b++) if (W[i][b] > 0) rest[i] += W[i][b] * t[b]; }
            }
            float big = 0, all = 0; for (int i = 0; i < m; i++) { var s = rest[i]; for (int b = 0; b < n; b++) if (W[i][b] > 0) s -= W[i][b] * t[b]; float l = s.Length() * see[i]; all += l; big = Max(big, l); } lock (gate) { sum += all / m; cnt++; if (big > worst) { worst = big; worstAt = $"{clip} {sec:0.00} 秒"; } }
            var pose = new Pose(rig); var mv = Warp(rig.B[body].Pos, state(.4f)) - rig.B[body].Pos; pose.T[body] = mv; for (int b = 0; b < n; b++) { pose.R[first + b] = q[b]; pose.T[first + b] = t[b] - mv; }
            // 床の当たり
            var got = MonsterForge.Check.Skin(mesh, rig, pose); var ys = got.Select(v => v.Y).Order().ToArray(); float low = Min(ys[ys.Length / 40], ys[0] + .016f), air = Max(0, state(0).Move.Y * H); if (low < 0 || air < .002f) pose.T[body].Y -= low; return pose; // いちばん低い 1 点に合わせると、体じゅうが床から浮いて見える
        }
        var jobs = new List<(string nm, float t, Func<float, Goo> state)>(); void Make(string nm, float sec, Func<float, float, Goo> at01) { for (int i = 0; i <= (int)Round(sec * 30); i++) { float t = i / 30f; jobs.Add((nm, t, h => at01(t, h))); } }
        Goo Of(float[] v) => new() { V = v };
        // 上の方ほど遅れて動く。遅れは終わりに向けて消し、待機の最初のこまへぴったり戻す
        void Once(string nm, float sec, List<(float t, Goo a)> k, float lag) { var tr = Track.Of(k.Select(x => (x.t, x.a.V))); Make(nm, sec, (t, h) => { float fade = Math.Clamp((sec - t) / .2f, 0, 1); var d = tr(Max(0, t - lag * h * fade)); var b = Idle(-Lag * h); float len = tr(Max(0, t - lag * h * fade * .3f))[3]; for (int i = 0; i < Goo.Size; i++) b.V[i] += i == 3 ? len : d[i]; return b; /* 伸び縮みまで大きく遅らせると、上が下へめりこんで首が折れたように見える */ }); }
        var walk = Walk(); int wn = (int)Round(Cycle * 30), dn = (int)Round(IdleSec * 30); // くり返しは、こまの数で割って最後を最初と同じにする
        Make("Idle", IdleSec, (t, h) => Idle((Round(t * 30) % dn) / dn * IdleSec - Lag * h)); Make("Walk", Cycle, (t, h) => { float u = (Round(t * 30) % wn) / wn - Lag * h / Cycle; return Of(walk(u - Floor(u))); }); Once("Attack", AttackSec, AttackKeys ?? Strike(), Lag); Once("Hurt", HurtSec, HurtKeys ?? Flinch(), HurtLag); Once("Death", DeathSec, DeathKeys ?? Dying(), Lag);
        // 骨を解く → できた動きに合わせて割り当てを直す → もう一度、骨を解く
        var par = new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }; var poses = new Pose[jobs.Count]; void All() { worst = sum = cnt = 0; Weigh(); Parallel.For(0, jobs.Count, par, i => poses[i] = Solve(jobs[i].state, jobs[i].nm, jobs[i].t)); }
        for (int round = 0; round < 4; round++) { All(); if (round < 4 - 1) Refine(mesh, groups, Enumerable.Range(0, jobs.Count).Where(i => i % 3 == 0 || jobs[i].nm == "Death" && jobs[i].t > DeathSec * .5f).Select(i => (jobs[i].state, poses[i].World())).ToArray(), par); }
        foreach (var (v, k) in held) { int near = groups.MinBy(g => Vector3.DistanceSquared(mesh.V[g[0]], holds[k].p))[0]; mesh.J[v] = mesh.J[near]; mesh.Wt[v] = mesh.Wt[near]; }
        var all = jobs.Select((j, i) => (j.nm, p: poses[i])).GroupBy(x => x.nm).Select(g => new Clip { Name = $"AS_{name}_{g.Key}", Frames = g.Select(x => x.p).ToList() }).ToList();
        foreach (var c in all) for (int i = 0; i < c.Frames.Count; i++) Extra?.Invoke(c.Frames[i], c.Name.Split('_')[^1], i / (float)(c.Frames.Count - 1), i / 30f);
        // 水たまり：ふだんは体の中身と一緒に動き、体の縁が床に着いた頃に下から流れ出る
        if (pools.Count > 0) for (int i = 0; i < jobs.Count; i++) foreach (var (bone, from, d, past, late) in pools)
        {
            var g = jobs[i].state(from.Y / H); float t = jobs[i].t / DeathSec, melt = jobs[i].nm == "Death" ? S(.10f, .55f, g.Melt) : 0, go = melt > 0 ? S(.36f + .12f * late, .72f + .22f * late, t) : 0; var deep = Vector3.Lerp(new(mid.X, from.Y, mid.Z), from, .15f); var inside = Warp(deep, g) - from; // 隠す間は芯へ縮める。打たれて深くへこんでも、前へ突き出さない
           
            float reach = d == default ? 0 : 1 / new Vector2(d.X / half.X, d.Z / half.Y).Length() * PuddleWide + past; var open = new Vector3(mid.X + d.X * reach, .008f, mid.Z + d.Z * reach) - from; var hide = inside * (1 - melt) + new Vector3(0, .008f - from.Y, 0) * melt; poses[i].T[bone] = hide + (open - hide) * go;
        }
        // 外へ出た点は、真上の面の数が偶数になる。とけた後、下の層の真上に面が無ければ、山を突き抜けている
        var hid = Enumerable.Range(0, mesh.V.Count).Where(v => Pooled(mesh, v)).Where((_, i) => i % 5 == 0).ToArray(); int peek = hid.Length == 0 ? 0 : Above(mesh, r, jobs.Select((j, i) => (j.nm, j.state(.4f).Melt, poses[i])).Where(x => x.nm != "Death" || x.Melt <= .05f).Select(x => x.Item3).Append(new Pose(r)).ToArray(), hid, par).Sum(h => h.Count(x => x % 2 == 0));
        var low = Enumerable.Range(0, mesh.V.Count).Where(v => !Pooled(mesh, v) && mesh.V[v].Y < .28f * H && new Vector2((mesh.V[v].X - mid.X) / half.X, (mesh.V[v].Z - mid.Z) / half.Y).Length() < .75f).ToArray(); int torn = tuck < .5f ? 0 : Above(mesh, r, new[] { poses[^1] }, low, par)[0].Count(x => x == 0);
        Report = $"塊: 骨 {n} 本、折り込み {tuck:0.0}、ねらった形とのずれ ふつう {sum / cnt * 1000:0} mm・最大 {worst * 1000:0} mm（{worstAt}）{(tuck < .5f ? "" : $"、とけた後に山を突き抜けた点 {torn}/{low.Length}")}{(pools.Count > 0 ? $"、隠した水たまりのはみ出し {peek} 点{(peek > 0 ? "（×：Pool の高さを、太い所へ直す）" : "")}" : "")}"; Console.WriteLine(Report); if (Chains.Count > 0) new Dynamics(r, mesh).Run(all, Chains); return all;
    }
    /// <summary>点の真上にある体の面の数を、姿勢ごとに数える。水たまりの面は数えない。</summary>
    int[][] Above(Mesh mesh, Rig r, Pose[] poses, int[] test, ParallelOptions par)
    {
        var tris = Enumerable.Range(0, mesh.I.Count / 3).Where(t => !Pooled(mesh, mesh.I[t * 3])).ToArray(); var all = new int[poses.Length][]; static float X(Vector3 a, Vector3 b, Vector3 q) => (b.X - a.X) * (q.Z - a.Z) - (b.Z - a.Z) * (q.X - a.X);
        Parallel.For(0, poses.Length, par, f =>
        {
            var p = MonsterForge.Check.Skin(mesh, r, poses[f]); var hits = all[f] = new int[test.Length];
            foreach (int t in tris) { Vector3 a = p[mesh.I[t * 3]], b = p[mesh.I[t * 3 + 1]], c = p[mesh.I[t * 3 + 2]]; float x0 = Min(a.X, Min(b.X, c.X)), x1 = Max(a.X, Max(b.X, c.X)), z0 = Min(a.Z, Min(b.Z, c.Z)), z1 = Max(a.Z, Max(b.Z, c.Z)); for (int i = 0; i < test.Length; i++) { var q = p[test[i]]; if (q.X < x0 || q.X > x1 || q.Z < z0 || q.Z > z1) continue; float u = X(a, b, q), v = X(b, c, q), w = X(c, a, q); if (!(u >= 0 && v >= 0 && w >= 0 || u <= 0 && v <= 0 && w <= 0)) continue; float s = u + v + w; if (Abs(s) > 1e-12f && (c.Y * u + a.Y * v + b.Y * w) / s > q.Y + 1e-4f) hits[i]++; } }
        }); return all;
    }
    bool Pooled(Mesh m, int v) => pools.Any(x => x.bone == m.J[v].Item1);
    /// <summary>点ごとに、全部の動きでねらった形にいちばん近づく割合を選び直す。元の割合から離れすぎないようにして、面がでこぼこになるのを防ぐ。</summary>
    void Refine(Mesh mesh, int[][] groups, (Func<float, Goo> state, (Vector3 p, Quaternion q)[] w)[] fr, ParallelOptions par) => Parallel.ForEach(groups, par, g =>
    {
        const int C = 8; var v = mesh.V[g[0]]; var l = Enumerable.Range(0, n).Select(i => (i, d: Vector3.Distance(v, at[i]))).OrderBy(x => x.d).Take(C + 1).ToArray(); float far = l[^1].d + 1e-5f; var now = Soft(v); var G = new double[C, C]; var a = new Vector3[C];
        foreach (var (state, w) in fr) { var to = Warp(v, state(v.Y / H)); for (int i = 0; i < C; i++) { var (p, q) = w[first + l[i].i]; a[i] = p + Vector3.Transform(v - at[l[i].i], q) - to; } for (int i = 0; i < C; i++) for (int j = 0; j < C; j++) G[i, j] += Vector3.Dot(a[i], a[j]); }
        var use = Enumerable.Range(0, C).ToList(); double hold = fr.Length * H * H * .003f;
        while (true)
        {
            int m = use.Count; var A = new double[m, m]; var r = new double[m]; for (int i = 0; i < m; i++) { for (int j = 0; j < m; j++) A[i, j] = G[use[i], use[j]]; double near = 1 - l[use[i]].d / far, k = hold / (near * near + 1e-5); A[i, i] += k; int id = first + l[use[i]].i; r[i] = k * now.Where(x => x.bone == id).Sum(x => x.w); }
            var inv = Invert(A); var x0 = new double[m]; var x1 = new double[m]; for (int i = 0; i < m; i++) for (int j = 0; j < m; j++) { x0[i] += inv[i, j] * r[j]; x1[i] += inv[i, j]; } double mu = (1 - x0.Sum()) / x1.Sum(); var w = x0.Select((x, i) => x + mu * x1[i]).ToArray(); int low = Enumerable.Range(0, m).MinBy(i => w[i]); if (m > 4 || m > 1 && w[low] < 0) { use.RemoveAt(low); continue; }
            var (J, Wt) = Skin.Four(use.Select((x, i) => (first + l[x].i, (float)w[i])).ToList()); foreach (int k in g) { mesh.J[k] = J; mesh.Wt[k] = Wt; } break;
        }
    });
    /// <summary>ずれをいちばん小さくする回転。X・Y・Z は、元の向きと行き先の掛け合わせの和。</summary>
    static Quaternion Fit(Vector3 X, Vector3 Y, Vector3 Z)
    {
        var q = Quaternion.Identity; for (int i = 0; i < 40; i++) { Vector3 a = Vector3.Transform(Vector3.UnitX, q), b = Vector3.Transform(Vector3.UnitY, q), c = Vector3.Transform(Vector3.UnitZ, q); var w = (Vector3.Cross(a, X) + Vector3.Cross(b, Y) + Vector3.Cross(c, Z)) / (Abs(Vector3.Dot(a, X) + Vector3.Dot(b, Y) + Vector3.Dot(c, Z)) + 1e-9f); float l = w.Length(); if (l < 1e-6f) break; q = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(w / l, l) * q); } return q;
    }
    static double[,] Invert(double[,] s)
    {
        int n = s.GetLength(0); var a = (double[,])s.Clone(); var r = new double[n, n]; for (int i = 0; i < n; i++) r[i, i] = 1;
        for (int c = 0; c < n; c++) { double d = a[c, c]; for (int j = 0; j < n; j++) { a[c, j] /= d; r[c, j] /= d; } for (int i = 0; i < n; i++) { if (i == c) continue; double f = a[i, c]; if (f != 0) for (int j = 0; j < n; j++) { a[i, j] -= f * a[c, j]; r[i, j] -= f * r[c, j]; } } } return r;
    }
}

/// <summary>体の中に沈んだ物（核・食べた物の袋・骨）。Shape はその形、Bright と Dark は明るい所と奥の色、Glow は光る強さ（0〜1）。Grain は中の粒の大きさ（m）。Fade は、体の色へ溶けて消えていく側の向き。</summary>
public sealed class Core { public Shape Shape; public Vector3 Bright, Dark, Fade = new(.3f, -.9f, 0); public float Glow = .5f, Grain = .03f; }

/// <summary>ぬれて透けて見える粘液。材質は不透明のまま、面から体の奥へ線を伸ばし、途中で当たった核の光と体の厚みを、色と光る強さに焼き込む。</summary>
public sealed class Gel
{
    /// <summary>薄い所・ふつうの所・厚くて暗い所の色。Sheen はぬれた照りの色。</summary>
    public Vector3 Thin, Body, Deep, Sheen;
    /// <summary>奥を見通せる深さ（m。体の高さの 1 割ほど）。Glow は薄い所が自分でぼんやり光る強さ。Bubbles は泡の量（0〜1）。</summary>
    public float Clear = .12f, Glow = .10f, Bubbles = .5f, Unit = 1;
    /// <summary>体の中の、大きなむらの色。Murk は濃さ（0 で無し）。体が 1 色に見える時に足す。</summary>
    public Vector3 Stain; public float Murk = 0;
    public List<Core> Cores = new();
    /// <summary>元の絵の照りの場所を写す、細い筋（太さ m と、面の上の点の列）。色だけでなく面も盛り上げるので、本物の照りと重なる。</summary>
    public List<(float w, Vector3[] line)> Gleams = new();
    /// <summary>細くとがった先の透け（根元・先端・先端の色）。先へ行くほど明るく透かす。これが無いと、先だけ厚い樹脂のつまみに見える。</summary>
    public List<(Vector3 root, Vector3 end, Vector3 color)> Tips = new();
    /// <summary>床から吸い上げた泥の色。0 なら無し。</summary>
    public Vector3 Silt;

    /// <summary>膜にたまった水ぶくれ（中心・半径）。形は自分で足し、ここへ同じ数字を入れると、下側に光が集まって透けて見える。</summary>
    public List<(Vector3 at, float r)> Domes = new();

    static float S(float a, float b, float x) => Stuffs.Step(a, b, x);
    static Vector3 Mix(Vector3 a, Vector3 b, float k) => Stuffs.Mix(a, b, k);
    /// <summary>照りの筋の強さ。先へ行くほど細く、縁を筋状にちぎる。</summary>
    float Gleam(Vector3 p)
    {
        float g = 0; foreach (var (w, l) in Gleams)
        {
            float best = 9, along = 0; for (int i = 0; i + 1 < l.Length; i++) { var ab = l[i + 1] - l[i]; float t = Math.Clamp(Vector3.Dot(p - l[i], ab) / ab.LengthSquared(), 0, 1), d = Vector3.Distance(p, l[i] + ab * t); if (d < best) { best = d; along = (i + t) / (l.Length - 1); } }
            if (best > w * 2) continue; float wide = w * (.45f + .55f * Sin(PI * Math.Clamp(along * .9f + .08f, 0, 1))) * (1 + .5f * Sdf.Noise(p / .035f)); g = Max(g, S(1.05f, .05f, best / wide + .30f * Sdf.Noise(new Vector3(along * l.Length * 1.3f, best / w * 2.2f, 4))) * (.78f + .55f * Sdf.Noise(p / .040f)));
        }
        return Math.Clamp(g, 0, 1);
    }

    /// <summary>核の所だけ、膜を外へ押し上げた形。質感を作る前に、体をこれで包む。</summary>
    public Shape Swell(Shape s, float high) { var f = Cores.Select(c => (c.Shape.F, r: c.Shape.Thin * .5f)).ToArray(); return s.Bump(high, p => { float k = 0; foreach (var (g, r) in f) { float d = g(p); k = Max(k, S(high * 1.2f + r * .55f, -r * .35f, d) - .18f * Exp(-Pow((d - high - r * .8f) / (r * .28f), 2))); } return high * k; }); }

    /// <summary>薄く広がった所の質感。中身の核が無く、床が透けて暗く沈む。</summary>
    public Gel Thinned() { var g = (Gel)MemberwiseClone(); g.Cores = new(); g.Gleams = new(); g.Domes = new(); g.Thin = Mix(Thin * .62f, Body, .45f); g.Glow *= .3f; g.Murk = Max(Murk, .7f); g.Stain = Mix(Stain, Deep, .45f); return g; }
    static readonly float[] Depths = { .02f, .045f, .08f, .12f, .17f, .23f, .30f, .40f };
    public Stuff Make(Shape body)
    {
        var f = body.F; float u = Unit; return new Stuff
        {
            Height = s =>
            {
                var b = Stuffs.Cells(s.P / (.055f * u)); var b2 = Stuffs.Cells(s.P / (.021f * u) + new Vector3(9)); float blister = S(.42f, .10f, b.d1) * S(1 - .4f * Bubbles, 1 - .25f * Bubbles, b.id) * .0060f * u, bead = S(.42f, .12f, b2.d1) * S(1 - .35f * Bubbles, 1 - .25f * Bubbles, b2.id) * .0020f * u;
                float fold = 1 - Abs(Sdf.Noise(new Vector3(s.P.X * 4, s.P.Y * 10 + 1.8f * Sdf.Noise(s.P * 3 / u), s.P.Z * 4) / u)); return .0095f * u * s.Noise(.19f * u) + .0034f * u * Pow(Max(0, fold), 2.2f) * S(-.1f, .4f, s.Noise(.3f * u, 12)) + .0005f * u * s.Noise(.03f * u, 3) + blister + bead + (Gleams.Count > 0 ? .0022f * u * Gleam(s.P) : 0); // 膜の浅いしわと、ふくれた泡
            },
            Paint = s =>
            {
                // 決まった深さで見るので、形の継ぎ目で値が飛ばず、弧の線が出ない
                var into = -s.N; float thick = 0, was = 0; foreach (float t in Depths) { float d = t * u; thick += (d - was) * Math.Clamp(-f(s.P + into * d) / (.4f * d), 0, 1); was = d; } float thin = Exp(-thick / (Clear * 2.5f)), cloud = s.Fbm(.24f * u, 3, 1), deepCloud = Sdf.Fbm((s.P + into * .05f * u) / (.10f * u), 3);
                var c = Mix(Mix(Body, Deep, .36f + 1.15f * cloud + .75f * deepCloud), Thin, Math.Clamp(thin * 1.15f - .10f - .35f * cloud, 0, .58f)); c = Mix(c, Deep * .55f, (1 - s.Ao) * .75f + s.Cav * .5f);
                if (Murk > 0) c = Mix(c, Stain * (.85f + .5f * deepCloud), Murk * S(-.12f, .28f, Sdf.Fbm((s.P + into * .06f * u) / (.34f * u) + new Vector3(5, 2, 9), 3)));
                float under = S(.05f, -.75f, s.Up + .25f * s.Noise(.2f * u, 4)) * S(.10f, .45f, s.Ao); c = Mix(c, Thin, .55f * under); // 上から入った光は、反対側の下腹に集まって抜ける。これが無いと、石や陶器に見える
                // 奥に浮く細い筋・泡・ごみ。面より少し奥の位置で模様を引くと、斜めから見た時に浮いて見える
                var q = s.P + into * .022f * u; float vein = Stuffs.Veins(q, .15f * u, 4, 3); c = Mix(c, Mix(Thin, Body, .5f), vein * .22f); foreach (var (sz, sd) in new[] { (.046f, 3f), (.019f, 7f) }) { var foam = Stuffs.Cells(q / (sz * u) + new Vector3(sd)); float crowd = S(-.05f, .35f, s.Noise(.22f * u, sd)), r0 = .12f + .16f * (foam.id * 37 % 1), bub = S(1 - .60f * Bubbles, 1 - .50f * Bubbles, foam.id) * crowd; var toLight = Vector3.Normalize(foam.c - q / (sz * u) - new Vector3(sd) + new Vector3(1e-4f)); c = Mix(c, Mix(Thin, Vector3.One, .18f), bub * S(.07f, .01f, Abs(foam.d1 - r0)) * (.30f + .30f * Vector3.Dot(toLight, new(.5f, -.8f, 0)))); c = Mix(c, Deep * .6f, bub * S(r0, r0 * .4f, foam.d1) * .4f); }
                var dirt = Stuffs.Cells(q / (.027f * u) + new Vector3(17)); c = Mix(c, Deep * .35f, S(.90f, .95f, dirt.id) * S(.30f, .12f, dirt.d1) * .8f);
                float glow = Glow * (.18f + thin + .9f * under) * s.Ao;
                foreach (var (root, end, color) in Tips)
                {
                    var ab = end - root; float len = ab.Length(), t = Vector3.Dot(s.P - root, ab) / (len * len), side = Vector3.Distance(s.P, root + ab * Math.Clamp(t, 0, 1)) / len; if (t < -.2f || side > .75f) continue; float on = S(.70f, .45f, side);
                    float fiber = 1 - Abs(Sdf.Noise(new Vector3(t * 2.2f, 0, 0) + (q - ab * t) / (.026f * u))); // 先へ向かって流れる、細い筋
                    c = Mix(c, Mix(Deep, Body, .45f), on * S(-.15f, .25f, t) * S(.75f, .35f, t) * .55f); c = Mix(c, color, on * S(.25f, 1.15f, t + .5f * cloud + .3f * deepCloud) * .55f); c = Mix(c, Mix(color, Vector3.One, .25f), on * S(.10f, .5f, t) * Pow(Max(0, fiber), 6) * .30f); glow += on * S(.45f, 1.05f, t) * .10f;
                }
                // 核：奥へ 16 歩進み、当たった所の色を、手前の粘液が吸う分だけ弱めて重ねる。まわりには光がにじむ
                foreach (var k in Cores)
                {
                    if (k.Shape.F(s.P) > Clear * 2.2f) continue; float near = 9, seen = 0, sum = 0, step = Clear * 1.8f / 18, soft = Clear * .26f; Vector3 hit = default; for (int i = 0; i < 18; i++) { var x = s.P + into * (i + .5f) * step; float d = k.Shape.F(x); if (d < near) near = d; float a = S(soft, -soft, d) * Exp(-(i + .5f) * step / Clear); hit += x * (a * a); sum += a * a; seen = Max(seen, a); }
                    float halo = Exp(-Max(0, near) / (Clear * .30f)), on = seen > 0 ? S(.03f, .80f, seen) * .95f : 0; if (on > 0)
                    {
                        // 芯だけが明るい。外側は暗い色へ落とし、Fade の側は体の色へ溶かす。中の粒と小さな核も描く
                        hit /= sum; var g = Stuffs.Cells(hit / k.Grain); var face = Sdf.Grad(k.Shape.F, hit, .004f); float lump = Sdf.Fbm(hit / (k.Grain * 2.6f), 3), deep = S(soft * .2f, -Max(soft * 1.3f, k.Shape.Thin * .62f), near + .4f * soft * lump), lit = Vector3.Dot(face, new(-.30f, .80f, .35f)), lose = S(-.1f, .9f, Vector3.Dot(face, Vector3.Normalize(k.Fade)) + .5f * lump) * (1 - .7f * deep);
                        var core = Mix(k.Dark, k.Bright, .90f * deep * deep + .06f + .16f * lit + .95f * lump); float r0 = .16f + .30f * (g.id * 53 % 1); core = Mix(core, k.Dark * .7f, S(r0, r0 * .35f, g.d1) * S(.58f, .66f, g.id) * .75f); core = Mix(core, Mix(k.Bright, Vector3.One, .3f), S(.07f, .0f, Abs(g.d1 - r0)) * S(.58f, .66f, g.id) * .30f); core += k.Bright * .22f * Sdf.Fbm(hit / (k.Grain * .55f), 2); core = Mix(core, c, .12f + .30f * vein); on *= 1 - .75f * lose;
                        c = Mix(c, core, on); glow = Max(glow, k.Glow * on * (.08f + .92f * deep * deep) * Math.Clamp(.65f + .9f * lump + .15f * lit, .10f, 1.2f));
                    }
                    c = Mix(c, Mix(Body, k.Bright, .30f), halo * .50f * (1 - on)); glow = Max(glow, k.Glow * .14f * halo * (1 - on));
                }
                foreach (var (at, r) in Domes) { var o = (s.P - at) / r; float l = o.Length(); if (l > 1.5f) continue; float inn = S(1.35f, .95f, l) * S(-.1f, .5f, Vector3.Dot(o / l, s.N)), low = Vector3.Dot(o / l, new(.35f, -.80f, .20f)); c = Mix(c, Deep, inn * .30f); c = Mix(c, Mix(Thin, Sheen, .5f), inn * S(-.15f, .75f, low) * .75f); glow += Glow * inn * S(0, .8f, low); }
                // ぬれた照り：上を向いた所の、とぎれた映り込み
                float gleam = Gleams.Count > 0 ? Gleam(s.P) : 0; float sky = S(.10f, 1f, s.Up + .3f * s.Noise(.20f * u, 7)) * (.07f + .17f * S(.0f, .4f, s.Noise(.14f * u, 8))); float wet = Max(gleam, sky); c = Mix(c, Mix(Mix(Sheen, Body, .35f), Vector3.One, .35f * S(.62f, 1, gleam)), wet); glow *= 1 - .6f * wet;
                if (Silt != default) { float y = s.P.Y / u, mud = S(.42f, .02f, y + .16f * s.Noise(.13f * u, 6)) * S(-.25f, .35f, Sdf.Fbm(new Vector3(s.P.X * 1.6f, s.P.Y * .5f, s.P.Z * 1.6f) / (.12f * u) + new Vector3(7), 3)); c = Mix(c, Silt, mud * .55f); } // 腹の下ほど濃い、たてに流れた泥
                c = Mix(c, Mix(c, Thin, .5f), s.Edge * .45f); return new(c, Math.Clamp(.21f + .16f * s.Noise(.16f * u, 9) + .08f * s.Noise(.035f * u, 10) + .06f * cloud - .16f * gleam, .07f, .46f), 1, .95f, glow);
            }
        };
    }
    /// <summary>何個でも、継ぎ目の線を残さずに溶け合わせる。k は溶け合う幅（Join の 3 分の 1 ほど）。Join は、つなぎ目で曲がり方が急に変わり、ぬれた照りの中に弧の線が出る。</summary>
    public static Shape Fuse(float k, params Shape[] s) { var f = s.Select(x => x.F).ToArray(); return Shape.Custom(p => { float lo = 1e9f; Span<float> d = stackalloc float[f.Length]; for (int i = 0; i < d.Length; i++) lo = Min(lo, d[i] = f[i](p)); float e = 0; foreach (float x in d) e += Exp((lo - x) / k); return lo - k * Log(e); }, s.Select(x => x.Lo).Aggregate(Vector3.Min) - new Vector3(k), s.Select(x => x.Hi).Aggregate(Vector3.Max) + new Vector3(k), s.Min(x => x.Thin)); }
    /// <summary>床に広がる薄い膜と、枝分かれした仮足。edge は（角度 → 膜の半径）、feet は床の上の線（根元・先・根元の幅・先の幅）。間は膜でつながり、縁へ行くほど薄く、縁だけ小さなしずくの厚みを残す。</summary>
    public static Shape Apron(Vector3 c, Func<float, float> edge, float high, float web, params (Vector2 a, Vector2 b, float ra, float rb)[] feet)
    {
        float far = Enumerable.Range(0, 64).Max(i => edge(i * PI / 32)); foreach (var x in feet) far = Max(far, x.b.Length() + x.rb); return Shape.Custom(p =>
        {
            p -= c; var q = new Vector2(p.X, p.Z); float d = q.Length() - edge(Atan2(q.X, q.Y)); foreach (var (a, b, ra, rb) in feet) { var ab = b - a; float t = Math.Clamp(Vector2.Dot(q - a, ab) / ab.LengthSquared(), 0, 1); d = Sdf.SMin(d, Vector2.Distance(q, a + ab * t) - (ra + (rb - ra) * t), web); }
            return Film(d, p.Y, high * (.34f + .66f * S(-.02f, -.17f, d) + .16f * Exp(-(d + .020f) * (d + .020f) / .00018f)));
        }, c - new Vector3(far + .03f, high, far + .03f), c + new Vector3(far + .03f, high + .01f, far + .03f), high * .9f);
    }
    /// <summary>床の膜の断面。d は縁までの長さ（内が負）、top はそこでの厚みの半分。縁は丸い。</summary>
    public static float Film(float d, float y, float top) { float e = Max(0, d + top); return (Sqrt(e * e + y * y) - top) * .8f; }
    /// <summary>点をつないだ、太さの大きく変わる管。しずく・仮足・とがった先に使う。太い所から急に細くしても、面がちぎれない（Tube は、太さの変わりが急だと式に段ができる）。</summary>
    public static Shape Drip(float k, params (Vector3 p, float r)[] c)
    {
        static float Round(Vector3 p, Vector3 a, Vector3 b, float r1, float r2) { var ba = b - a; float l2 = ba.LengthSquared(), rr = r1 - r2, a2 = l2 - rr * rr, il2 = 1 / l2; if (a2 <= 0) return Min(Vector3.Distance(p, a) - r1, Vector3.Distance(p, b) - r2); var pa = p - a; float y = Vector3.Dot(pa, ba), z = y - l2, x2 = (pa * l2 - ba * y).LengthSquared(), y2 = y * y * l2, z2 = z * z * l2, kk = Sign(rr) * rr * rr * x2; if (Sign(z) * a2 * z2 > kk) return Sqrt(x2 + z2) * il2 - r2; if (Sign(y) * a2 * y2 < kk) return Sqrt(x2 + y2) * il2 - r1; return (Sqrt(x2 * a2 * il2) + y * rr) * il2 - r1; }
        var lo = c.Select(q => q.p - new Vector3(q.r + k)).Aggregate(Vector3.Min); var hi = c.Select(q => q.p + new Vector3(q.r + k)).Aggregate(Vector3.Max); return Shape.Custom(p => { float d = 1e9f; for (int i = 0; i + 1 < c.Length; i++) { float e = Round(p, c[i].p, c[i + 1].p, c[i].r, c[i + 1].r); d = i == 0 ? e : Sdf.SMin(d, e, k); } return d; }, lo, hi, 2 * c.Min(q => q.r));
    }
    /// <summary>正面（または後ろ）から見て (x, y) にある、体の面の位置。元の絵のマスから、核や照りの場所を決めるのに使う。depth は面から奥へ沈める深さ。</summary>
    public static Vector3 On(Shape s, float x, float y, bool back = false, float depth = 0) => On(s, new(x, y, back ? s.Lo.Z - .05f : s.Hi.Z + .05f), back ? Vector3.UnitZ : -Vector3.UnitZ, depth);
    /// <summary>from から dir の向きへ進んで、最初に当たる面の位置。</summary>
    public static Vector3 On(Shape s, Vector3 from, Vector3 dir, float depth = 0) { var p = from; for (int i = 0; i < 500; i++) { float d = s.F(p); if (d < .001f) return p - Sdf.Grad(s.F, p) * depth; p += dir * Max(.002f, d * .6f); if (Vector3.Distance(p, from) > 9) break; } throw new Exception($"Gel.On: {from:0.00} から進んでも体に当たりません"); }
}

/// <summary>塊の見本：骨を飲みこんだ、低く平たい粘液。跳ねて進み、体ごと跳びかかる。目は Hold で形を保つ。</summary>
public static class KitGoo
{
    public static Creature Make(int size)
    {
        var body = Shape.Join(.12f, Shape.Egg(new(0, .24f, 0), new(.42f, .26f, .38f)), Shape.Egg(new(.08f, .38f, -.03f), new(.24f, .18f, .22f)), Shape.Cone(new(0, -.05f, 0), new(0, .045f, 0), .44f, .40f, .03f)).Bump(.02f, p => .018f * Sdf.Noise(p * 6));
        var gel = new Gel { Thin = new(.80f, .55f, .20f), Body = new(.46f, .22f, .06f), Deep = new(.16f, .06f, .02f), Sheen = new(.95f, .85f, .65f), Clear = .10f, Glow = .06f, Unit = .7f };
        gel.Cores.Add(new() { Shape = Gel.Drip(.01f, (new(-.20f, .24f, .24f), .028f), (new(-.16f, .23f, .27f), .016f), (new(.02f, .17f, .30f), .015f), (new(.06f, .16f, .28f), .028f)), Bright = new(.78f, .72f, .58f), Dark = new(.35f, .24f, .14f), Glow = .04f, Grain = .02f }); // 飲みこんだ骨
        body = gel.Swell(body, .008f).And(Shape.Box(new(0, 2, 0), new(3, 2, 3)), .02f);
        var rig = new Rig(); rig.Add("root", null, default); var goo = new Blob { Move = Ooze.Hop, Attack = Gulp.Slam, Weight = .4f, Cycle = .7f, Lag = .035f, PuddleWide = 1.34f, PuddleHigh = .20f }; goo.Bones(rig, body, 18); var b = new Builder("KitGoo", rig, 7000); b.Add("body", body, gel.Make(body)).Weight = goo.Soft;
        foreach (float x in new[] { -.11f, .13f }) { var at = Gel.On(body, x, .40f, false, .022f); b.Eye("eye", at, .042f, new(x, .1f, 1), new(.75f, .75f, .25f), "body").Weight = goo.Hold(at); }
        return b.Make(size, (r, m) => goo.Clips("KitGoo", r, m));
    }
}
