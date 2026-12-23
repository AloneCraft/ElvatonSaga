using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>進み方。Walk 脚で歩く（四つ足・虫）、Crawl 体をくねらせる蛇、Inch 尺取り虫、Float 浮く、Hop 跳ねる塊。</summary>
public enum Gait { Walk, Crawl, Inch, Float, Hop }
/// <summary>攻撃の型。Bite かみつき、Claw 前足で払う、Ram 頭から突っ込む、Slam 体ごと跳びかかる、Cast その場で力をためて放つ。</summary>
public enum Hit { Bite, Claw, Ram, Slam, Cast }
/// <summary>倒れ方。Side 横倒し、Belly 腹ばい、Back 仰向け（虫）、Melt つぶれて広がる（塊）。</summary>
public enum Drop { Side, Belly, Back, Melt }

/// <summary>人型でない敵の姿勢を表す数の組。長さは m、角度は度（X がおじぎ、Y が左向き、Z が右への傾き）。</summary>
public sealed class Act
{
    public const int Size = 27; public float[] V = new float[Size]; Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    /// <summary>体の移動と回転。節のある体では、回転の Z が体の軸まわりのひねりになる。</summary>
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); }
    /// <summary>首（何本あっても全部で）と頭の回転。Jaw は 1 で大きく開く。</summary>
    public Vector3 Neck { get => G(6); set => S(6, value); } public Vector3 Head { get => G(9); set => S(9, value); } public float Jaw { get => V[12]; set => V[12] = value; }
    /// <summary>塊のつぶれ。1 でぺしゃんこ、負で伸びる。</summary>
    public float Squash { get => V[13]; set => V[13] = value; }
    /// <summary>力の抜け具合。1 で脚も節も床に投げ出す。</summary>
    public float Limp { get => V[14]; set => V[14] = value; }
    /// <summary>前足（右・左）を動かす量。</summary>
    public Vector3 PawR { get => G(15); set => S(15, value); } public Vector3 PawL { get => G(18); set => S(18, value); }
    /// <summary>節のある体の、前の部分を起こす角度と、縮めて S 字にする角度。</summary>
    public float Rear { get => V[21]; set => V[21] = value; } public float Coil { get => V[22]; set => V[22] = value; }
    /// <summary>床から浮かせる高さ。</summary>
    public float Air { get => V[23]; set => V[23] = value; }
    public Act With(Action<Act> f) { var a = new Act { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>人型でない敵の 5 つの動き。骨の名前を渡すと、脚の歩き・体のくねり・浮き・跳ねを作り、床の当たりを取る。尾・触角・翼は Chains に足す。</summary>
public sealed class Critter
{
    public Gait Move = Gait.Walk; public Hit Attack = Hit.Bite; public Drop Fall = Drop.Side;
    /// <summary>重さ（0 が軽く素早い、1 が重く鈍い）。攻撃で前へ出る長さ（m。0.5 まで）。</summary>
    public float Weight = .4f, Reach = .35f;
    public float IdleSec = 3, Cycle = .7f, AttackSec = 1, HurtSec = .5f, DeathSec = 1.4f, Speed = 3.8f, Lift = .12f;
    /// <summary>浮く高さ（m。形の y=0 からさらに上げる分）。くねりの角度（度）と、体の中の波の数。起こせる前の節の割合。</summary>
    public float Hover = .25f, Wave = 26, Waves = 1.1f, Front = .4f;
    /// <summary>骨の名前。Neck は「neck*」のように何本でもよい。無い骨は飛ばす。</summary>
    public string Body = "body", Neck = "neck*", Head = "head", Jaw = "jaw";
    /// <summary>節のある体（Crawl・Inch）の骨。頭の側から尾の先へ順に並べる。</summary>
    public string[] Spine = Array.Empty<string>();
    public List<Chain> Chains = new();
    /// <summary>攻撃の決めの姿勢を自分で書く。渡されるのは待機の最初の姿勢。</summary>
    public Func<Act, List<(float t, Act a)>> AttackKeys;
    /// <summary>最後にひと手足す。引数は、姿勢・動きの名前・0〜1 の時刻・秒。</summary>
    public Action<Pose, string, float, float> Extra;
    sealed class Leg { public int Hip, Knee, Foot; public float Phase; public bool Fore; public Vector3 H, K, F, Tip; }
    readonly List<(string name, float phase, bool fore)> legs = new(); readonly List<Leg> L = new(); Rig rig; Mesh skin; int body, top; int[] neck, sides, spine; float[] rad; int[] solid; float H, R;

    /// <summary>左右 1 組の脚を足す。骨は thigh_名前l・shin_・foot_ と、右の ～r。位置は左（X が正）で書く。phase は歩きの順番（0〜1。右は半分ずれる）。fore は攻撃で使う前足。</summary>
    public void Legs(Rig r, string name, string parent, Vector3 hip, Vector3 knee, Vector3 foot, Vector3 toe, float radius, float phase, bool fore = false, float split = .5f)
    {
        r.B[r[parent]].Under = Max(r.B[r[parent]].Under, 1.5f); foreach (int s in new[] { 1, -1 }) { Vector3 F(Vector3 v) => v with { X = v.X * s }; string x = name + (s > 0 ? "l" : "r"); r.Add("thigh_" + x, parent, F(hip), radius); r.B[^1].Loose = true; r.Add("shin_" + x, "thigh_" + x, F(knee), radius * .8f); r.Add("foot_" + x, "shin_" + x, F(foot), radius * .8f, F(toe)); legs.Add((x, phase + (s > 0 ? 0 : split), fore)); }
    }
    /// <summary>節のある体の骨を、頭の側から尾の先へ足す（seg0、seg1、…）。最後の点は尾の先で、骨にはならない。</summary>
    public void Segments(Rig r, float radius, params Vector3[] at) { for (int i = 0; i < at.Length - 1; i++) r.Add("seg" + i, i == 0 ? "root" : "seg" + (i - 1), at[i], radius, at[i + 1]); Spine = Enumerable.Range(0, at.Length - 1).Select(i => "seg" + i).ToArray(); }
    /// <summary>つぶれる塊の骨を足す（body・top と、まわりの side0〜3）。center は底の真ん中。戻り値は塊用の割り当てで、部品の Weight へ入れる（目などの固い物は、中心の位置で 1 度だけ求めて使う）。</summary>
    public Func<Vector3, List<(int bone, float w)>> Blob(Rig r, Vector3 center, float radius, float height)
    {
        r.Add("body", "root", center + new Vector3(0, height * .12f, 0), radius * .15f); r.Add("top", "body", center + new Vector3(0, height * .78f, 0), radius * .7f); for (int i = 0; i < 4; i++) r.Add("side" + i, "body", center + new Vector3(Sin(i * PI / 2) * radius * .72f, height * .12f, Cos(i * PI / 2) * radius * .72f), radius * .5f);
        int b0 = r["body"], t0 = r["top"], s0 = r["side0"]; return p => { var q = p - center; float up = Math.Clamp((q.Y / height - .10f) / .75f, 0, 1), d = Sqrt(q.X * q.X + q.Z * q.Z), o = (1 - up) * Sdf.Smooth(0, radius * .8f, d); var l = new List<(int, float)> { (t0, up), (b0, (1 - up) - o) }; if (d > 1e-5f) for (int i = 0; i < 4; i++) { float c = Max(0, (q.X * Sin(i * PI / 2) + q.Z * Cos(i * PI / 2)) / d); l.Add((s0 + i, o * c * c)); } return l; };
    }

    static Quaternion Euler(Vector3 d) => Biped.Euler(d);
    static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;

    // ───── 姿勢 ─────
    /// <summary>phase は歩きの進み（0〜1）。歩いていない時は負。</summary>
    Pose Solve(Act a, float phase, float wave)
    {
        var p = new Pose(rig); float limp = Math.Clamp(a.Limp, 0, 1);
        if (spine.Length > 0) Bend(p, a, wave, limp); else { p.T[body] = a.Move; p.R[body] = Euler(a.Turn); }
        if (top >= 0) { float q = Math.Clamp(a.Squash, -.6f, .9f), h = rig.B[top].Pos.Y - rig.B[body].Pos.Y, wide = 1 / Sqrt(1 - q * .75f) - 1; p.T[top] = new(0, -q * h * 1.25f, 0); foreach (int s in sides) { var o = rig.B[s].Pos - rig.B[body].Pos; p.T[s] = new(o.X * wide, -Max(0, q) * h * .22f, o.Z * wide); } p.T[body] += new Vector3(0, -Max(0, q) * h * .30f, 0); }
        foreach (int n in neck) p.R[n] = Euler(a.Neck / neck.Length); int hd = rig[Head], jw = rig[Jaw]; if (hd >= 0) p.R[hd] = Euler(a.Head); if (jw >= 0) p.R[jw] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, a.Jaw * 28 * PI / 180);
        var w = p.World();
        foreach (var l in L)
        {
            int up = rig.B[l.Hip].Parent; var (pp, pq) = w[up]; var hip = pp + Vector3.Transform(l.H - rig.B[up].Pos, pq); float len = Vector3.Distance(l.H, l.K) + Vector3.Distance(l.K, l.F), side = l.H.X < 0 ? -1 : 1, pitch = 0; var to = l.F; if (spine.Length > 0) to += new Vector3(hip.X - l.H.X, 0, hip.Z - l.H.Z);
            if (phase >= 0) { var (z, y, r) = Step(phase + l.Phase, len); to += new Vector3(0, y, z); pitch = r; }
            if (l.Fore) { var paw = side > 0 ? a.PawL : a.PawR; to += paw; pitch += Math.Clamp(paw.Y / len * 70, 0, 60); } to.Y += a.Air;
            // 力が抜けた脚は、体に付いたまま投げ出す
            var rel = l.F - l.H; var loose = hip + Vector3.Transform(Fall == Drop.Belly ? new Vector3(side * Max(Abs(rel.X), len * .62f), rel.Y * .35f, rel.Z + (l.H.Z > rig.B[Math.Max(0, body)].Pos.Z ? .28f : -.28f) * len) : Fall == Drop.Back ? new Vector3(rel.X * .22f, -len * .42f, rel.Z * .25f) : new Vector3(rel.X, rel.Y * .84f, rel.Z + (side * .10f + (l.H.Z > 0 ? .16f : -.10f)) * len), pq); if (limp > 0) { loose.Y = Max(loose.Y, l.F.Y * .6f); to = Vector3.Lerp(to, loose, limp); }
            var bend = l.K - l.H; var line = Vector3.Normalize(rel); bend = Nz(bend - line * Vector3.Dot(bend, line), Vector3.UnitZ); if (Fall == Drop.Back) bend = Vector3.Lerp(bend, Nz(rel with { Y = 0 }, bend), limp); // 虫は、死ぬと脚を腹の上で縮める
            var (q1, q2, mid, end) = Biped.Two(l.H, l.K, l.F, hip, to, Vector3.Transform(bend, Quaternion.Slerp(Quaternion.Identity, pq, .5f + .5f * limp))); p.R[l.Hip] = Quaternion.Normalize(Quaternion.Conjugate(pq) * q1); p.R[l.Knee] = Quaternion.Normalize(Quaternion.Conjugate(q1) * q2);
            var sole = Nz(l.Tip - l.F, Vector3.UnitZ); var flat = Quaternion.CreateFromAxisAngle(Vector3.UnitX, pitch * (1 - Abs(sole.Y)) * PI / 180); /* とがった足先は、起こさない */ var fq = Quaternion.Slerp(flat, q2, limp); p.R[l.Foot] = Quaternion.Normalize(Quaternion.Conjugate(q2) * fq);
        }
        // 床の当たり。倒れる時は、浮いた分も下ろす
        w = p.World(); float low = 1e9f; foreach (int v in solid) low = Min(low, At(v, w).Y); float want = Max(0, a.Air); p.T[0] += new Vector3(0, low < 0 || limp > 0 ? (low < 0 ? -low : -(low - want) * limp) : 0, 0); return p;
    }
    Vector3 At(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; var s = Vector3.Zero; void A(int i, float x) { if (x > 0) s += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }
    /// <summary>1 歩の中の足の位置。床に付いている間は、進む速さで真っすぐ後ろへ流す。</summary>
    (float z, float y, float pitch) Step(float u, float len)
    {
        u -= Floor(u); float duty = Math.Clamp(.95f * len / (Speed * Cycle), .22f, .72f), span = Min(Speed * Cycle * duty, len * .95f); if (u < duty) { float k = u / duty; return (span * (.5f - k), 0, 30 * Sdf.Smooth(.6f, 1, k)); }
        float g = (u - duty) / (1 - duty), v = -span * (1 - duty) / duty, g2 = g * g, g3 = g2 * g; return (-.5f * span * (2 * g3 - 3 * g2 + 1) + v * (g3 - 2 * g2 + g) + .5f * span * (3 * g2 - 2 * g3) + v * (g3 - g2), Lift * Pow(Sin(PI * g), 1.2f), 30 + 25 * Sdf.Smooth(0, .3f, g) - 65 * Sdf.Smooth(.3f, .95f, g) + 10 * Sdf.Smooth(.95f, 1, g));
    }
    /// <summary>節のある体。節ごとの向きを決めて順につなぎ、重心はその場、いちばん低い所は床に置く。</summary>
    void Bend(Pose p, Act a, float wave, float limp)
    {
        int n = spine.Length; var pos = new Vector3[n + 1]; var q = new Quaternion[n]; Vector3 P(int i) => i < n ? rig.B[spine[i]].Pos : rig.B[spine[n - 1]].Tip.Value; float m = Max(1, Front * n), amp = Wave * (wave >= 0 ? 1 : .35f); if (wave < 0) wave = -wave - 1;
        for (int i = 0; i < n; i++)
        {
            var d = P(i + 1) - P(i); float s = i / (float)n, f = Max(0, 1 - i / m), c = 2 * PI * (s * Waves - wave), hold = Move == Gait.Float ? 1 : .35f + .65f * Sdf.Smooth(0, .3f, s), up = f > 0 ? Sin(PI * Math.Clamp((i + .8f) / (m + .8f), 0, 1)) : 0;
            float yaw = (Move == Gait.Inch ? .25f : 1) * amp * hold * Sin(c) + a.Coil * Sin(2 * PI * i / m) * (f > 0 ? 1 : 0) + a.Turn.Y * f, pitch = a.Rear * up + (Move == Gait.Inch ? amp * Sin(c + 1) : 0) * (1 - limp) + a.Turn.X * f;
            q[i] = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.UnitY, yaw * PI / 180) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, -pitch * PI / 180)); var dir = Vector3.Transform(d, q[i]);
            if (limp > 0) { float l = d.Length(), dy = Math.Clamp(((i + 1 < n ? rad[i + 1] : rad[i] * .5f) - rad[i]) / l, -.9f, .9f); var h = Nz(dir with { Y = 0 }, -Vector3.UnitZ) * Sqrt(1 - dy * dy) + new Vector3(0, dy, 0); var x = Vector3.Normalize(Vector3.Lerp(dir / l, h, limp)) * l; q[i] = Quaternion.Normalize(Ik.Aim(dir, x) * q[i]); dir = x; }
            pos[i + 1] = pos[i] + dir; q[i] = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.Normalize(dir), -a.Turn.Z * Max(limp, .3f + .7f * f) * PI / 180) * q[i]);
        }
        var c0 = Vector3.Zero; var c1 = c0; float low = 1e9f; for (int i = 0; i <= n; i++) { c0 += P(i) / (n + 1); c1 += pos[i] / (n + 1); low = Min(low, pos[i].Y - (P(i).Y * (1 - limp) + (i < n ? rad[i] : rad[n - 1] * .5f) * limp)); } var o = new Vector3(c0.X - c1.X, -low, c0.Z - c1.Z) + a.Move; p.T[spine[0]] = pos[0] + o - P(0); for (int i = 0; i < n; i++) p.R[spine[i]] = i == 0 ? q[0] : Quaternion.Normalize(Quaternion.Conjugate(q[i - 1]) * q[i]);
    }

    // ───── 動き ─────
    float M => .7f + .5f * Weight;
    Act Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, br = Sin(w + .6f), sl = Sin(w - .3f); var a = new Act { Air = Move == Gait.Float ? Hover : 0 }; if (Move == Gait.Float) { a.Move = new(.012f * H * Sin(w), .035f * H * Sin(w * 2 - .5f), 0); a.Turn = new(2.5f * Sin(2 * w + .6f), 4 * Sin(w - .8f), 3 * Sin(w)); }
        else { a.Move = new(.008f * H * sl * M, (-.010f + .008f * br) * H, 0); a.Turn = new(1.0f * br, 1.6f * sl, 1.2f * sl); } a.Squash = .045f + .045f * Sin(2 * w); a.Neck = new(2.2f * br, 5 * Sin(w - .9f), 0); a.Head = new(2 * Sin(w - .4f), 5 * Sin(w - 1.3f), 2 * sl); a.Jaw = .18f + .14f * Sin(2 * w); a.Rear = 3 * br; a.Coil = 6 * Sin(w - .5f); return a;
    }
    Act Walk(float t)
    {
        float ph = t / Cycle, w = 2 * PI * ph; var a = Idle(0).With(x => { x.Squash = 0; x.Jaw = .4f; });
        switch (Move)
        {
            case Gait.Float: a.Move = new(.015f * H * Sin(w), .03f * H * Sin(2 * w), .02f * H * Sin(2 * w + 1)); a.Turn = new(13 + 3 * Sin(2 * w + .5f), 4 * Sin(w), 5 * Sin(w + .5f)); a.Head = new(-9, 0, 0); break;
            case Gait.Hop: break;
            case Gait.Walk: a.Move = new(.012f * H * Cos(w) * M, (-.05f - .022f * M * Cos(2 * w - .8f)) * H, 0); a.Turn = new(3 * Sin(2 * w), 4 * Sin(w), 3.2f * Cos(w) * M); a.Neck = new(5 + 4 * Cos(2 * w - 1.4f), -3 * Sin(w), 0); a.Head = new(-4 * Cos(2 * w - 2), -3 * Sin(w), 0); break;
            default: a.Rear = 4 + 3 * Cos(2 * w); a.Coil = 0; a.Head = new(0, -Wave * .3f * Sin(-w), 0); break;
        }
        return a;
    }
    List<(float, Act)> Hops(Act o)
    {
        float c = Cycle, h = .16f * H + .06f; var k = new List<(float, Act)>(); void Key(float t, float squash, float air, float pitch) => k.Add((t * c, o.With(a => { a.Squash = squash; a.Air = air; a.Turn = new(pitch, 0, 0); a.Head = new(-pitch * .5f, 0, 0); }))); Key(0, .30f, 0, 5); Key(.10f, .20f, 0, 10); Key(.20f, -.20f, .10f * h, 12); Key(.40f, -.08f, h, 2); Key(.60f, -.12f, .55f * h, -8); Key(.70f, -.02f, 0, -6); Key(.80f, .34f, 0, 0); Key(.90f, .24f, 0, 2); Key(1, .30f, 0, 5); return k;
    }
    List<(float, Act)> Strikes(Act o)
    {
        float r = Reach, h = H; var k = new List<(float, Act)> { (0, o) }; void Key(float t, Action<Act> f) => k.Add((t, o.With(f))); bool legs = L.Count > 0, back = Attack == Hit.Claw; float hop = Move == Gait.Hop ? 1 : 0, sn = spine.Length > 0 ? 1 : 0;
        // move 前後と上下、x おじぎ、n 首、hd 頭、jaw あご、paw 前足の高さと前後、q つぶれ、rear 前を起こす
        void Pose(float t, float z, float y, float x, float n, float hd, float jaw, float paw = 0, float pz = 0, float q = 0, float air = 0, float rear = 0, float coil = 0, float yaw = 0) => Key(t, a => { a.Move += new Vector3(0, y * h, z * r); a.Turn += new Vector3(x, yaw, 0); a.Neck += new Vector3(n, -yaw * .5f, 0); a.Head += new Vector3(hd, -yaw * .4f, 0); a.Jaw = jaw; float l = legs ? Max(L[0].H.Y, .6f * (Vector3.Distance(L[0].H, L[0].K) + Vector3.Distance(L[0].K, L[0].F))) : 0; a.PawR = new(0, paw * l, pz * l); a.PawL = new(0, 0, Max(0, pz) * l * .35f); a.Squash = q; a.Air += air * h; a.Rear += rear; a.Coil += coil; });
        switch (Attack)
        {
            case Hit.Claw:
                Pose(.10f, -.20f, -.05f, -5, -6, 0, .4f, .12f, .0f); Pose(.20f, -.35f, .02f, -17, -4, 10, .9f, .75f, .10f, yaw: -14); Pose(.29f, -.10f, .03f, -14, 0, 8, 1.1f, .95f, .55f, yaw: -12); Pose(.36f, .90f, -.05f, 5, 4, -2, .9f, .15f, .60f, yaw: 14); Pose(.44f, 1, -.08f, 8, 6, -4, .6f, .0f, .35f, yaw: 18); Pose(.56f, .8f, -.06f, 5, 4, -2, .4f, 0, .28f, yaw: 12); Pose(.78f, .2f, -.02f, 1, 0, 0, .2f); break;
            case Hit.Ram:
                Pose(.10f, -.30f, -.05f, -3, 10, 4, .2f); Pose(.20f, -.60f, -.10f, -6, 26, 8, .1f, q: .2f, rear: 10, coil: 14); Pose(.29f, .30f, -.04f, 5, 30, 6, .1f, .10f, .3f, q: -.1f); Pose(.36f, 1.1f, .0f, 4, 14, -6, .3f, .0f, .4f, q: -.05f); Pose(.43f, 1, .02f, -5, -16, -12, .6f, 0, .4f, q: .15f); Pose(.56f, .75f, -.03f, 0, -4, -3, .4f, 0, .28f); Pose(.78f, .2f, 0, 0, 0, 0, .2f); break;
            case Hit.Slam:
                Pose(.10f, -.10f, -.03f * (1 - hop), -4, -4, 0, .3f, q: .28f); Pose(.20f, -.25f, -.06f * (1 - hop), -12, -8, -4, .6f, q: .42f, rear: 24, coil: 18); Pose(.29f, .35f, .0f, -4, -6, 4, 1, .3f, .4f, q: -.34f, air: .26f, rear: 16); Pose(.36f, 1, 0, 14, 10, 0, .8f, .1f, .5f, q: -.05f, air: .02f); Pose(.42f, 1.05f, -.05f * (1 - hop), 8, 12, 4, .4f, 0, .4f, q: .48f); Pose(.54f, .9f, 0, 3, 6, 0, .3f, 0, .3f, q: .12f); Pose(.66f, .55f, 0, 0, 0, 0, .2f, q: .20f, air: 0); Pose(.82f, .15f, 0, 0, 0, 0, .2f, q: .03f); break;
            case Hit.Cast:
                Pose(.10f, -.10f, -.03f, 5, 8, 6, .2f, q: .16f, rear: 8); Pose(.20f, -.25f, -.05f, 9, 14, 9, .1f, q: .28f, rear: 26, coil: 14); Pose(.30f, -.1f, .03f, -14, -12, -9, 1.2f, q: -.20f, rear: 34); Pose(.36f, .28f, .02f, 7, 2, -5, 1.4f, q: -.10f, rear: 18); Pose(.52f, .24f, .0f, 5, 2, -4, 1.2f, q: -.03f, rear: 14); Pose(.76f, .05f, 0, 1, 0, 0, .3f, q: .05f); break;
            default:
                Pose(.10f, -.25f, -.04f, -4, -9, 2, .5f, q: .16f, rear: 14, coil: 14); Pose(.20f, -.45f, -.06f, -6, -14, 5, 1, q: .26f, rear: 23, coil: 20); Pose(.28f, .15f, -.01f, -2, -6, 4, 1.45f, .10f, .25f, q: -.12f, rear: 16, coil: 10); Pose(.34f, 1, -.02f, 6, 16, -7, 1.5f, 0, .38f, q: -.18f, rear: -4); Pose(.385f, 1.06f, -.05f, 8, 21, -5, 0, 0, .38f, rear: -8); Pose(.45f, .95f, -.04f, 5, 14, 5, .05f, 0, .34f, q: .10f, yaw: 9); Pose(.53f, .8f, -.03f, 3, 8, -2, .05f, 0, .28f, q: .05f, yaw: -7); Pose(.76f, .2f, -.01f, 0, 0, 0, .2f, coil: 4); break;
        }
        k = k.Select(x => (x.Item1 <= .6f ? x.Item1 : .6f + (x.Item1 - .6f) * (AttackSec - .6f) / .4f, x.Item2)).ToList(); k.Add((AttackSec, o)); return k;
    }
    List<(float, Act)> Hurts(Act o)
    {
        float p = 1.15f - .3f * Weight, T = HurtSec / .5f; var k = new List<(float, Act)> { (0, o) }; void Key(float t, float a, float n) => k.Add((t * T, o.With(x => { x.Move += new Vector3(-.03f, -.05f * (Move == Gait.Hop ? 0 : 1), -.13f) * a * p * H; x.Turn += new Vector3(-10, 11, 6) * a * p; x.Neck += new Vector3(-16, 12, 0) * n * p; x.Head += new Vector3(-14, 9, 7) * n * p; x.Jaw += 1.1f * Max(0, a); x.Squash += .24f * a; x.Rear += 26 * a; x.Coil += 16 * n; float l = L.Count > 0 ? L[0].H.Y : 0; x.PawR = new Vector3(0, .12f, -.10f) * l * Max(0, a); })));
        Key(.035f, .72f, .1f); Key(.085f, 1, .8f); Key(.15f, .72f, 1.1f); Key(.23f, .22f, .55f); Key(.32f, -.16f, -.1f); Key(.41f, .05f, -.06f); k.Add((HurtSec, o)); return k;
    }
    List<(float, Act)> Deaths(Act o)
    {
        float s = DeathSec / 1.4f, h = H, leg = L.Count > 0 ? L.Average(x => x.H.Y) : 0; var k = new List<(float, Act)> { (0, o) }; void Key(float t, Vector3 move, Vector3 turn, float limp, Action<Act> f = null) => k.Add((t * s, o.With(a => { a.Move += move; a.Turn += turn; a.Limp = limp; a.Neck = new(18 * limp, 14 * limp, 0); a.Head = new(12 * limp, 16 * limp, 0); a.Jaw = .7f; a.Rear *= 1 - limp; f?.Invoke(a); })));
        Key(.09f, new(0, .01f * h, -.12f * h), new(-10, 9, -5), 0, a => { a.Neck = new(-20, 8, 0); a.Head = new(-12, 0, 0); a.Jaw = 1.3f; a.Squash = -.16f; a.Rear = 34; a.Coil = 20; });
        if (spine.Length > 0) { Key(.28f, new(.02f * h, 0, -.10f * h), new(0, 22, 25), .12f, a => { a.Rear = 40; a.Coil = -26; }); Key(.46f, new(.04f * h, 0, 0), new(0, -8, 55), .75f, a => { a.Rear = 8; a.Coil = 24; }); Key(.60f, new(.05f * h, 0, .04f * h), new(0, 12, 84), 1, a => a.Coil = 12); Key(.78f, new(.05f * h, 0, .04f * h), new(0, 4, 98), 1, a => a.Coil = 20); Key(1.0f, new(.05f * h, 0, .04f * h), new(0, 8, 92), 1, a => a.Coil = 17); }
        else if (Fall == Drop.Melt) { Key(.26f, default, new(6, 0, 5), 0, a => a.Squash = .30f); Key(.42f, default, new(-3, 0, -3), .1f, a => a.Squash = .12f); Key(.68f, default, new(4, 0, 3), .8f, a => { a.Squash = .66f; a.Air = 0; }); Key(.82f, default, default, 1, a => { a.Squash = .60f; a.Air = 0; }); Key(1.05f, default, default, 1, a => { a.Squash = .76f; a.Air = 0; }); }
        else
        {
            var end = Fall == Drop.Side ? new Vector3(4, 8, 88) : Fall == Drop.Back ? new Vector3(0, 14, 176) : new Vector3(3, 6, 5); float air = o.Air; bool fly = Move == Gait.Float;
            if (fly) { Key(.22f, new(0, .03f * h, -.12f * h), new(8, 4, 8), 0, a => a.Air = air * 1.05f); Key(.44f, new(.05f * h, 0, -.05f * h), end * .55f, .55f, a => a.Air = air * .30f); Key(.54f, new(.08f * h, 0, 0), end * .8f, 1, a => a.Air = 0); Key(.64f, new(.10f * h, 0, .02f * h), end * .92f, 1, a => a.Air = .07f * h); Key(.76f, new(.12f * h, 0, .03f * h), end, 1, a => a.Air = 0); }
            else { Key(.26f, new(.02f * h, -.30f * leg, -.04f * h), new(7, 6, end.Z * .08f), .10f); Key(.42f, new(-.10f * h, Fall == Drop.Belly ? -.62f * leg : -.42f * leg, 0), new(8, 8, end.Z * .42f), .5f); Key(.56f, new(-.20f * h, -leg * .8f, 0), end * .92f, 1); Key(.64f, new(-.21f * h, -leg * .8f, 0), end * .97f, 1, a => { a.Air = .035f * h; a.Neck = new(4, 10, 0); a.Head = new(2, 12, 0); }); Key(.76f, new(-.22f * h, -leg * .8f, 0), end, 1, a => { a.Air = 0; a.Neck = new(24, 14, 0); }); }
            Key(.96f, k[^1].Item2.Move - o.Move, end, 1, a => a.Air = 0);
        }
        var z = k[^1].Item2; if (k[^1].Item1 < 1.12f * s) k.Add((1.12f * s, z)); k.Add((DeathSec, z)); return k;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        rig = r; skin = mesh; var use = Dynamics.Solid(r, mesh, Chains); solid = Enumerable.Range(0, mesh.V.Count).Where(v => use[v]).ToArray(); int Must(string n) => r[n] >= 0 ? r[n] : throw new Exception($"Critter: 骨「{n}」がありません"); spine = Spine.Select(Must).ToArray(); if (Move is Gait.Crawl or Gait.Inch && spine.Length == 0) throw new Exception("Critter: Crawl と Inch には Spine（または Segments）が要ります"); body = spine.Length > 0 ? spine[0] : Must(Body); top = r["top"]; sides = Enumerable.Range(0, 4).Select(i => r["side" + i]).Where(i => i >= 0).ToArray(); neck = Enumerable.Range(0, r.B.Count).Where(i => Neck.EndsWith('*') ? r.B[i].Name.StartsWith(Neck[..^1]) : r.B[i].Name == Neck).ToArray();
        H = mesh.V.Max(v => v.Y) - mesh.V.Min(v => v.Y); if (spine.Length > 0) H = Min(H * 1.5f, .7f); L.Clear(); foreach (var (n, ph, fore) in legs) { int a = r["thigh_" + n], b = r["shin_" + n], c = r["foot_" + n]; L.Add(new Leg { Hip = a, Knee = b, Foot = c, Phase = ph, Fore = fore, H = r.B[a].Pos, K = r.B[b].Pos, F = r.B[c].Pos, Tip = r.B[c].Tip ?? r.B[c].Pos }); }
        rad = spine.Select((b, i) => { var u = Vector3.Normalize((i + 1 < spine.Length ? r.B[spine[i + 1]].Pos : r.B[b].Tip ?? r.B[b].Pos - Vector3.UnitZ) - r.B[b].Pos); var d = Enumerable.Range(0, mesh.V.Count).Where(v => mesh.J[v].a == b).Select(v => { var q = mesh.V[v] - r.B[b].Pos; return (q - u * Vector3.Dot(q, u)).Length(); }).OrderBy(x => x).ToArray(); return d.Length == 0 ? .02f : d[d.Length * 3 / 4]; }).ToArray();
        var still = Idle(0); Act Of(float[] v) => new() { V = v };
        Clip Make(string n, float sec, bool loop, Func<float, Act> at) { int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; Parallel.For(0, c + 1, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => { float u = loop && i == c ? 0 : i / (float)c; bool walk = n == "Walk"; fr[i] = Solve(at(u * sec), walk && Move == Gait.Walk ? u : -1, walk ? u : -1 - (n == "Idle" ? u : 0)); }); for (int i = 0; i <= c; i++) Extra?.Invoke(fr[i], n, loop && i == c ? 0 : i / (float)c, i / 30f); return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() }; }
        // 首と頭は、体より少し遅れて動く
        Clip Keys(string n, float sec, List<(float t, Act a)> k) { var tr = Track.Of(k.Select(x => (x.t, x.a.V))); return Make(n, sec, false, t => { float fade = Math.Clamp((sec - t) / .18f, 0, 1) * (n == "Hurt" ? .5f : 1); var v = (float[])tr(t).Clone(); Array.Copy(tr(Max(0, t - .018f * fade)), 6, v, 6, 3); Array.Copy(tr(Max(0, t - .034f * fade)), 9, v, 9, 3); return Of(v); }); }
        var hop = Move == Gait.Hop ? Track.Of(Hops(still).Select(x => (x.Item1, x.Item2.V))) : null; var all = new List<Clip> { Make("Idle", IdleSec, true, Idle), Make("Walk", Cycle, true, t => hop == null ? Walk(t) : Of(hop(t))), Keys("Attack", AttackSec, AttackKeys?.Invoke(still) ?? Strikes(still)), Keys("Hurt", HurtSec, Hurts(still)), Keys("Death", DeathSec, Deaths(still)) }; if (Chains.Count > 0) new Dynamics(r, mesh).Run(all, Chains); return all;
    }
}
