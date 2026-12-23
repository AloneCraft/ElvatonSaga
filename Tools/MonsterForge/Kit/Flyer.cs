using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>飛ぶ敵の攻撃。Bite 急降下して足でつかみ、かみつく。Claw 足の爪で蹴る。Sting 尻の針で刺す。Gust その場で翼を打ち下ろす（風・粉・魔法）。</summary>
public enum Dive { Bite, Claw, Sting, Gust }
/// <summary>落ち方。Belly うつぶせで翼を広げて伏す、Back あお向け（虫や軽い鳥）。</summary>
public enum Crash { Belly, Back }

/// <summary>飛ぶ敵の姿勢を表す数の組。長さは m、角度は度（X が前へ倒す、Y が左向き、Z が左肩を上げる）。</summary>
public sealed class Air
{
    public const int Size = 25; public float[] V = new float[Size]; Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; } Vector4 H(int i) => new(G(i), V[i + 3]); void S(int i, Vector4 v) { S(i, new Vector3(v.X, v.Y, v.Z)); V[i + 3] = v.W; }
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); } public Vector3 Head { get => G(6); set => S(6, value); }
    /// <summary>あごの開き（1 で大きく）。足を前へ突き出す量（0 が基準、1 で突き出す、負で縮める）。</summary>
    public float Jaw { get => V[9]; set => V[9] = value; } public float KickL { get => V[10]; set => V[10] = value; } public float KickR { get => V[11]; set => V[11] = value; }
    /// <summary>力の抜け具合。体の高さを、浮く高さでなく床から Gap（m）で決める。Lie は翼が床へ寝る割合。</summary>
    public float Limp { get => V[12]; set => V[12] = value; } public float Lie { get => V[13]; set => V[13] = value; } public float Gap { get => V[14]; set => V[14] = value; }
    /// <summary>左右の翼。X 上げ（度。0 が基準の形）、Y 前へ、Z 前の縁を前へひねる、W たたみ（0〜1）。</summary>
    public Vector4 WL { get => H(15); set => S(15, value); } public Vector4 WR { get => H(19); set => S(19, value); }
    /// <summary>尻・尾を前へ曲げる角度。</summary>
    public float Tail { get => V[23]; set => V[23] = value; }
    public Air With(Action<Air> f) { var a = new Air { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>
/// 翼で飛ぶ敵の 5 つの動き。翼は Wing.Bones で作った骨を使う。翼の先は、腕の速さに押されて遅れてしなる（数式で決まるので、どの動きでも同じ重さに見える）。
/// 体の骨は body。あれば head・jaw・hip（腰）・leg_l1 leg_l2 leg_r1 leg_r2（足）・tail1 tail2 … を動かす。耳や触角は Chains に足す。
/// </summary>
public sealed class Flyer
{
    /// <summary>浮く高さ（m。形の y=0 からさらに上げる分）。攻撃で前へ出る長さと、下がる高さ（m）。</summary>
    public float Hover = .9f, Reach = .45f, Plunge = .40f;
    /// <summary>秒数。1 周で羽ばたく回数（待機・移動）。</summary>
    public float IdleSec = 3, Cycle = .9f, AttackSec = 1, HurtSec = .5f, DeathSec = 1.5f; public int IdleBeats = 3, WalkBeats = 2;
    /// <summary>いちばん上げた時の角度と、そこから打ち下ろす角度。前後に振る角度、打ち下ろしのひねり、引き上げる時のたたみ（0〜1）。</summary>
    public float Top = 6, Flap = 62, Sweep = 34, Pitch = 24, Tuck = .42f;
    /// <summary>1 回の羽ばたきのうち、打ち下ろしの割合。小さいほど鋭く打つ。</summary>
    public float Down = .42f;
    /// <summary>羽ばたきで体が上下する高さ（m）、進む時の前かがみ（度）、左右へのふらつき（m）。</summary>
    public float Bob = .07f, Lean = 24, Drift = .10f;
    /// <summary>足を前へ出す時、付け根ごと前へ送る長さ（m）。足の短いコウモリは .06 ほどにすると、爪が毛の前へ出る。</summary>
    public float LegReach = 0;
    /// <summary>翼の先のしなやかさ。0 で板、1 で普通、2 で布。</summary>
    public float Whip = 1;
    /// <summary>倒れて止まった時の、頭の向き（度）。鼻づらの長い頭は X を -60 ほどにして、あごを床へ付ける。書かないと顔が下敷きになり、体が浮く。</summary>
    public Vector3 Rest = new(-6, 34, 9);
    public Dive Attack = Dive.Bite; public Crash Fall = Crash.Belly;
    public string Body = "body"; public List<Chain> Chains = new();
    /// <summary>攻撃の決めの姿勢を自分で書く時。渡されるのは待機の最初の姿勢。</summary>
    public Func<Air, List<(float t, Air a)>> AttackKeys;
    /// <summary>最後にひと手足す。引数は、姿勢・動きの名前・0〜1 の時刻・秒。</summary>
    public Action<Pose, string, float, float> Extra;
    readonly List<(Wing l, Wing r, float amp, float delay)> pairs = new(); Rig rig; Mesh skin; int body, head, jaw, hip; int[] legs, tail; int[] solid; float H; Dynamics dyn;

    /// <summary>左右 1 組の翼を足す。amp は羽ばたきの大きさの倍率、delay は前の組から遅れる秒（4 枚羽の後ろの組など）。</summary>
    public void Wings(Wing l, Wing r, float amp = 1, float delay = 0) => pairs.Add((l, r, amp, delay));

    static float Rad(float d) => d * PI / 180; static Quaternion Q(Vector3 axis, float deg) => Quaternion.CreateFromAxisAngle(axis, Rad(deg)); static Quaternion Mir(Quaternion q) => new(q.X, -q.Y, -q.Z, q.W);
    static float Smooth(float a, float b, float x) => Sdf.Smooth(a, b, x);

    // ───── 羽ばたき ─────
    /// <summary>phase は 0 がいちばん上。打ち下ろしは速く前へ、引き上げはたたみながらゆっくり。</summary>
    Vector4 Beat(float phase, float amp = 1) { phase -= Floor(phase); float s = phase < Down ? .5f * phase / Down : .5f + .5f * (phase - Down) / (1 - Down), low = .5f - .5f * Cos(2 * PI * s), v = Sin(2 * PI * s); return new(Top - Flap * amp * low, -Sweep * .4f + Sweep * 1.4f * amp * low, Pitch * (v > 0 ? v : v * .4f) * amp, v < 0 ? Tuck * -v : 0); }
    /// <summary>肩の回転。左の翼で考えて、右は鏡に写す。</summary>
    static Quaternion Shoulder(Wing w, Vector4 a, float amp) { var q = Q(Vector3.UnitZ, a.X * amp) * Q(Vector3.UnitY, -a.Y * amp) * Q(w.Span, a.Z * amp) * Q(w.Normal, w.FoldOf(w.Arm) * a.W); return Quaternion.Normalize(q); }
    void Spread(Pose p, Func<float, Air> at, float t)
    {
        foreach (var (l, r, amp, delay) in pairs) foreach (var w in new[] { l, r })
        {
            Vector4 A(float x) { var a = at(x - delay); return w.Right ? a.WR : a.WL; } const float h = 1 / 90f;
            // 骨の先が、面の向きへ動く速さを求め、その逆へしならせる。先の節ほど遅れる
            Quaternion Arm(float x) => Shoulder(w, A(x), amp); float[] lag = { 0, .020f, .040f, .070f }, soft = { 0, 3.2f, 5.2f, 8.5f };
            foreach (var (bone, _, from, to, step) in w.Links())
            {
                Quaternion q; if (step == 0) q = Arm(t); else
                {
                    float x = t - lag[step], fold = A(x).W; var o = w.Dir(to - w.Shoulder); var q0 = Arm(x); var v = (Vector3.Transform(o, Arm(x + h)) - Vector3.Transform(o, Arm(x - h))) / (2 * h); var n = Vector3.Transform(w.Normal, q0); float push = Vector3.Dot(v, n), bend = 34 * Tanh(-push * soft[step] * Whip / 34); var dir = Vector3.Normalize(w.Dir(to - from)); var axis = Vector3.Normalize(Vector3.Cross(dir, w.Normal)); q = Q(w.Normal, w.FoldOf(bone) * fold) * Q(axis, bend);
                }
                p.R[bone] = Quaternion.Normalize(w.Right ? Mir(q) : q);
            }
        }
    }
    /// <summary>落ちた翼を床へ寝かせる。肩から順に、骨の先を床の近くへ下ろし、面を床に平行にする。</summary>
    void Drape(Pose p, float k)
    {
        foreach (var (l, r, _, _) in pairs) foreach (var w in new[] { l, r })
        {
            var lines = new List<List<int>>(); foreach (var (bone, parent, from, to, step) in w.Links())
            {
                var line = lines.FirstOrDefault(x => x[^1] == parent && step != 2); if (line == null) lines.Add(line = new()); line.Add(bone); if (k <= 0) continue; // まだ寝かせない間も、床より下へは出さない
                var W = p.World(); var (x, q) = W[bone]; Vector3 M(Vector3 v) => w.Right ? v with { X = -v.X } : v; var d = Vector3.Transform(M(w.Dir(to - from)), q); float len = d.Length(), goal = step switch { 0 => Max(.05f, x.Y * .92f), 1 => .035f, 2 => .022f, _ => .010f }, dy = Math.Clamp(goal - x.Y, -len * .8f, len * .5f); var flat = d with { Y = 0 }; if (flat.Length() < len * .15f) continue;
                var e = Vector3.Normalize(flat) * Sqrt(len * len - dy * dy) + new Vector3(0, dy, 0); var q1 = Quaternion.Normalize(Ik.Aim(d, e) * q); var n = Vector3.Transform(M(w.Normal), q1); var u = e / len; if (n.Y < 0) n = -n; var up = Vector3.UnitY - u * u.Y; q1 = Quaternion.Normalize(Ik.Aim(Vector3.Normalize(n - u * Vector3.Dot(n, u)), Vector3.Normalize(up)) * q1);
                p.R[bone] = Quaternion.Normalize(Quaternion.Conjugate(W[parent].q) * Quaternion.Slerp(q, q1, step == 0 ? k * .55f : k)); /* 腕まで真っ平らに寝かせると、体から床へ下りる膜とねじれて黒い筋が出る */
            }
            foreach (var line in lines) dyn.Floor(p, line.ToArray(), false);
        }
    }

    // ───── 体 ─────
    Pose Solve(Func<float, Air> at, float t)
    {
        var p = new Pose(rig); var a = at(t); float limp = Math.Clamp(a.Limp, 0, 1); p.T[body] = a.Move + new Vector3(0, Hover * (1 - limp), 0); p.R[body] = Biped.Euler(a.Turn);
        var late = at(t - .07f); if (head >= 0) p.R[head] = Biped.Euler(at(t - .03f).Head); if (jaw >= 0) p.R[jaw] = Q(Vector3.UnitX, a.Jaw * 30);
        // 腰と足と尾は、体の傾きに遅れて付いてくる
        var drag = (late.Turn - a.Turn) * .55f + new Vector3((late.Move.Z - a.Move.Z) * 60, 0, 0); drag.Y = Math.Clamp(drag.Y, -14, 14); drag = Vector3.Clamp(drag, new(-24), new(24)); if (hip >= 0) p.R[hip] = Biped.Euler(drag * .6f + new Vector3(-a.Tail * .5f, 0, 0));
        for (int s = 0; s < 2; s++) if (legs[s * 2] >= 0) { float k = s == 0 ? a.KickL : a.KickR, dead = limp * (Fall == Crash.Belly ? 34 : -20); p.R[legs[s * 2]] = Biped.Euler(new Vector3(-62 * k + drag.X * .5f + dead, 0, (s == 0 ? 1 : -1) * (7 * Max(0, k) + 24 * limp))); p.T[legs[s * 2]] = new Vector3(0, -.3f, 1) * LegReach * Max(0, k) * (1 - limp); if (legs[s * 2 + 1] >= 0) p.R[legs[s * 2 + 1]] = Q(Vector3.UnitX, k > 0 ? 22 * k : 40 * -k); }
        for (int i = 0; i < tail.Length; i++) { var b = at(t - .05f * (i + 1)); p.R[tail[i]] = Biped.Euler((b.Turn - a.Turn) * .3f + new Vector3(-a.Tail / tail.Length, 0, 0)); }
        Spread(p, at, t);
        if (limp > 0) { var w = p.World(); float low = 1e9f; foreach (int v in solid) low = Min(low, Y(v, w)); p.T[0] = new(0, -(low - Max(0, a.Gap)) * limp, 0); } return p;
    }
    float Y(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; float s = 0; void A(int i, float x) { if (x > 0) s += x * (w[i].p.Y + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q).Y); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }

    Air Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, ph = t / IdleSec * IdleBeats, sw = Sin(w), a = 1 + .10f * Sin(w + 1.1f); var o = new Air { WL = Beat(ph, a), WR = Beat(ph, a * (1 + .03f * sw)) };
        o.Move = new(Drift * .5f * Sin(w + .3f), Lift(ph) * a + .025f * Sin(w * 2 + 1), .03f * Sin(w + 2)); o.Turn = new(3 + 3.5f * Sin(2 * PI * ph - 1.2f), 4 * Sin(w - .2f), -5 * Sin(w)); o.Head = new(-3 - 3 * Sin(2 * PI * ph - 1.7f), 7 * Sin(w - .15f), 4 * Sin(w + .1f)); o.Jaw = .16f + .14f * Sin(w * 2 - .5f); o.KickL = -.06f + .08f * Sin(2 * PI * ph - .6f); o.KickR = -.06f + .08f * Sin(2 * PI * ph - 1.1f); return o;
    }
    // 打ち下ろす間に上へ押され、引き上げる間に沈む
    float Lift(float ph) => -Bob * Sin(2 * PI * ph - .25f);
    Air Walk(float t)
    {
        float w = 2 * PI * t / Cycle, ph = t / Cycle * WalkBeats, side = .7f * Sin(w) + .3f * Sin(3 * w + 1), roll = .7f * Cos(w) + .5f * Cos(3 * w + 1), a = .86f + .10f * Sin(w + .8f); var o = new Air { WL = Beat(ph, a + .10f * roll), WR = Beat(ph, a - .10f * roll) };
        o.Move = new(Drift * side, Lift(ph) * .8f + .035f * Sin(w + 2.2f), .02f * Sin(2 * PI * ph)); o.Turn = new(Lean + 4 * Sin(2 * PI * ph - 1.2f), 7 * roll, -11 * roll); o.Head = new(-Lean * .72f - 3 * Sin(2 * PI * ph - 1.7f), -5 * roll, 7 * roll); o.Jaw = .3f; o.KickL = o.KickR = -.30f; return o;
    }

    // ───── 決めの姿勢 ─────
    /// <summary>翼は待機のいちばん上の形からの差で書く。up 上げ、fwd 前へ、tw ひねり、fold たたみ。</summary>
    static Vector4 W(float up, float fwd, float tw = 0, float fold = 0) => new(up, fwd, tw, fold);
    List<(float, Air)> Strikes(Air o)
    {
        float r = Reach, d = Plunge, T = AttackSec; var k = new List<(float, Air)> { (0, o) };
        float small = Min(1, H / 1.3f); void Key(float t, float z, float y, float pitch, Vector4 wing, float jaw, float kick, float head = 0, float tail = 0, float yaw = 0, float roll = 0) => k.Add((t <= .6f ? t : .6f + (t - .6f) * (T - .6f) / .4f, o.With(a => { a.Move = new Vector3(0, y, z * r) * (t < .25f ? small : 1); /* 小さな体は、溜めの引きも小さくする */ a.Turn = new(pitch, yaw, roll); a.WL = a.WR = wing; a.Jaw = jaw; a.KickL = kick; a.KickR = kick * .85f; a.Head = new(head, -yaw * .4f, 0); a.Tail = tail; })));
        switch (Attack)
        {
            case Dive.Gust:
                Key(.10f, -.15f, .05f, -8, W(12, -22, -8), .4f, 0, -4); Key(.20f, -.30f, .10f, -17, W(20, -36, -12, .12f), .9f, -.2f, -6); Key(.27f, -.05f, .05f, -2, W(-18, 10, 26, 0), 1.2f, -.2f, 2); Key(.34f, .30f, .02f, 15, W(-52, 46, 22, .05f), 1.3f, -.3f, 4); Key(.42f, .28f, .06f, 12, W(-58, 52, 4, .15f), .9f, -.3f); Key(.56f, .10f, .10f, 0, W(4, -14, -10, .45f), .5f, 0); Key(.72f, .02f, .03f, 4, W(-44, 22, 18, 0), .3f, 0); break;
            case Dive.Claw: // 足を前へ伸ばし、体を後ろへ倒して蹴る
                Key(.10f, -.20f, .06f, 6, W(12, -20, -6), .4f, -.3f, -6); Key(.20f, -.42f, .12f, 14, W(20, -34, -10, .10f), .9f, -.55f, -14); Key(.27f, .30f, -.10f * d, -6, W(-14, 4, 16, .20f), 1.2f, .5f, 0); Key(.33f, .95f, -.70f * d, -34, W(6, -20, -6, .15f), 1.2f, 1.25f, 22); Key(.39f, 1, -d, -38, W(10, -26, -8, .10f), .9f, 1.15f, 26); Key(.48f, .85f, -.85f * d, -22, W(-34, 24, 14, .05f), .5f, .6f, 14); Key(.62f, .55f, -.35f * d, 0, W(10, -16, -6, .30f), .3f, .2f, 0); Key(.78f, .15f, .04f, 4, W(-44, 22, 16, 0), .2f, 0, -2); break;
            case Dive.Sting:
                Key(.10f, -.20f, .06f, 8, W(10, -14), .4f, 0, -4, -10); Key(.20f, -.42f, .14f, 20, W(16, -22), .7f, -.2f, -14, -22); Key(.27f, .35f, .0f, -12, W(-10, 6), .9f, .3f, 6, 20); Key(.33f, 1, -.60f * d, -40, W(8, -10), .7f, .7f, 20, 58); Key(.39f, 1.02f, -.72f * d, -44, W(4, -14), .5f, .7f, 24, 64); Key(.50f, .80f, -.4f * d, -22, W(-6, 0), .3f, .3f, 10, 24); Key(.66f, .35f, .02f, 2, W(6, -8), .2f, 0, 0, -8); Key(.82f, .08f, .02f, 5, W(-4, 0), .2f, 0, 0, 2); break;
            default: // 足の爪で押さえ、すぐに首を振り下ろしてかみつく
                Key(.10f, -.18f, .06f, -5, W(12, -20, -6), .5f, .10f, -4); Key(.20f, -.38f, .13f, -13, W(20, -34, -10, .10f), 1.0f, .35f, -10); Key(.27f, .30f, -.10f * d, 0, W(-18, 4, 20, .30f), 1.35f, .75f, -10); Key(.33f, .95f, -.80f * d, -14, W(-44, 4, 12, .48f), 1.45f, 1.0f, -16); Key(.38f, 1.02f, -d, 20, W(-38, -20, 0, .52f), .15f, .90f, 18); Key(.44f, .98f, -1.02f * d, 22, W(-20, -20, -6, .50f), 0, .55f, 13, yaw: 9, roll: 7); Key(.51f, .90f, -.92f * d, 14, W(4, -26, -10, .38f), .05f, .35f, 6, yaw: -8, roll: -6); Key(.60f, .75f, -.70f * d, 2, W(14, -24, -6, .12f), .1f, .2f, 0); Key(.74f, .30f, -.10f * d, -5, W(-48, 22, 18, 0), .3f, .1f, 4); Key(.88f, .05f, .05f, 4, W(-22, 4, -8, .38f), .2f, 0, -3); break;
        }
        k.Add((T, o)); return k;
    }
    List<(float, Air)> Hurts(Air o)
    {
        float s = HurtSec / .5f, h = H; var k = new List<(float, Air)> { (0, o) }; void Key(float t, Vector3 move, Vector3 turn, Vector4 l, Vector4 r, Vector3 head, float jaw, float kick) => k.Add((t * s, o.With(a => { a.Move = o.Move + move * h; a.Turn = o.Turn + turn; a.WL = l; a.WR = r; a.Head = o.Head + head; a.Jaw = jaw; a.KickL = kick; a.KickR = -kick * .4f; })));
        // 翼が乱れて片側へ落ちかけ、2 回あわてて打って立て直す
        Key(.035f, new(-.01f, -.01f, -.08f), new(-13, 7, 7), W(2, 24, 6, .22f), W(-22, 26, 4, .32f), new(-4, 2, 0), .8f, .3f); Key(.09f, new(.03f, -.05f, -.14f), new(-24, 12, 17), W(12, 34, 0, .42f), W(-44, 34, -8, .55f), new(-18, 10, 8), 1.3f, .6f); Key(.16f, new(.06f, -.12f, -.12f), new(-14, 9, 20), W(20, -8, -8, .30f), W(-14, 8, -8, .50f), new(-20, 12, 6), 1.1f, .4f); Key(.23f, new(.06f, -.14f, -.08f), new(-2, 4, 12), W(4, -12, 8, .10f), W(16, -20, 6, .15f), new(-4, 2, -2), .8f, 0); Key(.31f, new(.04f, -.06f, -.04f), new(7, -2, 0), W(-46, 26, 18, 0), W(-52, 30, 18, 0), new(3, -5, -4), .5f, -.2f); Key(.41f, new(.01f, .02f, -.01f), new(3, -1, -4), W(-20, 4, -10, .42f), W(-16, 2, -10, .42f), new(-2, 0, 0), .3f, 0); k.Add((HurtSec, o)); return k;
    }
    List<(float, Air)> Deaths(Air o)
    {
        float s = DeathSec / 1.5f; bool belly = Fall == Crash.Belly; float end = belly ? 84 : -88, g = Hover; var k = new List<(float, Air)> { (0, o) }; void Key(float t, float gap, float limp, float lie, Vector3 move, Vector3 turn, Vector4 l, Vector4 r, Vector3 head, float jaw = .6f, float kick = 0) => k.Add((t * s, o.With(a => { a.Gap = gap; a.Limp = limp; a.Lie = lie; a.Move = move * H; a.Turn = turn; a.WL = l; a.WR = r; a.Head = head; a.Jaw = jaw; a.KickL = kick; a.KickR = kick * .5f; a.Tail = 0; })));
        // 打たれてのけぞり、翼が閉じて回りながら落ち、床で弾んでから翼が広がって力なく伏す
        var open = W(belly ? 0 : -14, 0, 0, .06f); var half = W(belly ? -6 : -20, 0, 0, .30f);
        Key(.07f, g * 1.02f, .15f, 0, new(0, .02f, -.10f), new(-22, 10, 9), W(10, 30, 0, .35f), W(-20, 32, 0, .42f), new(-20, 8, 6), 1.3f, .5f); Key(.18f, g * .98f, .6f, 0, new(.02f, 0, -.12f), new(-8, 50, 22), W(16, 6, -10, .62f), W(4, 14, -8, .72f), new(-12, 14, 8), 1.1f, .3f); Key(.34f, g * .66f, 1, 0, new(.03f, 0, -.08f), new(end * .35f, 165, 26), W(24, -14, -6, .70f), W(18, -10, -6, .76f), new(-8, 10, 8), .9f, .1f);
        Key(.50f, g * .22f, 1, 0, new(.04f, 0, -.04f), new(end * .74f, 285, -14), W(20, -22, 0, .64f), W(26, -18, 0, .70f), new(-10, -8, -6), .8f); Key(.58f, 0, 1, 0, new(.04f, 0, 0), new(end * .96f, 330, -9), W(18, -26, 0, .50f), W(22, -26, 0, .58f), Rest * .55f, .4f); Key(.66f, .035f * H, 1, .15f, new(.05f, 0, .02f), new(end * 1.02f, 350, -3), W(8, -14, 0, .30f), W(12, -18, 0, .44f), Rest * .75f + new Vector3(8, 0, 0), .9f); Key(.76f, 0, 1, .40f, new(.05f, 0, .03f), new(end, 358, 5), W(8, -4, 0, .10f), W(10, -8, 0, .36f), Rest * .85f + new Vector3(-8, 0, 0), .7f);
        // 1 度だけ小さく弾み、翼と首は遅れて沈む
        Key(.85f, .014f * H, 1, .62f, new(.05f, 0, .03f), new(end - 2, 360, 3), W(9, -2, 0, .08f), W(8, -4, 0, .33f), Rest * 1.12f, .5f); Key(.95f, 0, 1, .74f, new(.05f, 0, .03f), new(end, 362, 5), W(6, 0, 0, .07f), W(5, 0, 0, .31f), Rest * new Vector3(.92f, .8f, .8f), .75f); Key(1.12f, 0, 1, .90f, new(.05f, 0, .03f), new(end, 362, 4), W(2, 0, 0, .06f), half, Rest * new Vector3(1.04f, .95f, .95f), .5f); Key(1.34f, 0, 1, 1, new(.05f, 0, .03f), new(end, 362, 4), open, half, Rest, .62f);
        k.Add((DeathSec, k[^1].Item2)); return k;
    }

    // ───── まとめ ─────
    static Func<float, Air> Read(List<(float t, Air a)> keys) { var tr = Track.Of(keys.Select(x => (x.t, x.a.V))); return t => new Air { V = tr(t) }; }
    static Func<float, Air> Loop(Func<float, Air> f, float sec) => t => f(t - Floor(t / sec) * sec);
    (string n, float sec, bool loop, Func<float, Air> at)[] Plan() { var still = Idle(0); return new (string, float, bool, Func<float, Air>)[] { ("Idle", IdleSec, true, Loop(Idle, IdleSec)), ("Walk", Cycle, true, Loop(Walk, Cycle)), ("Attack", AttackSec, false, Read(AttackKeys?.Invoke(still) ?? Strikes(still))), ("Hurt", HurtSec, false, Read(Hurts(still))), ("Death", DeathSec, false, Read(Deaths(still))) }; }
    void Bind(Rig r, Mesh mesh) { rig = r; skin = mesh; dyn = new Dynamics(r, mesh); H = mesh.V.Max(v => v.Y) - mesh.V.Min(v => v.Y); foreach (var (l, q, _, _) in pairs) foreach (var w in new[] { l, q }) foreach (var x in w.Links()) r.B[x.bone].Hang = true; }
    static ParallelOptions Par => new() { MaxDegreeOfParallelism = Tracer.Threads };

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        Dynamics.Solid(r, mesh, Chains); Bind(r, mesh); solid = Enumerable.Range(0, mesh.V.Count).Where(v => !r.B[mesh.J[v].a].Hang).ToArray(); body = r[Body] >= 0 ? r[Body] : throw new Exception($"Flyer: 骨「{Body}」がありません"); head = r["head"]; jaw = r["jaw"]; hip = r["hip"]; legs = new[] { "leg_l1", "leg_l2", "leg_r1", "leg_r2" }.Select(n => r[n]).ToArray(); tail = Enumerable.Range(1, 6).Select(i => r["tail" + i]).Where(i => i >= 0).ToArray();
        Pose first = null; var all = new List<Clip>();
        foreach (var (n, sec, loop, at) in Plan())
        {
            int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; Parallel.For(0, c + 1, Par, i => { float t = (loop && i == c ? 0 : i) * sec / c; var p = fr[i] = Solve(at, t); var a = at(t); if (a.Limp > 0) Drape(p, a.Lie * Math.Clamp(a.Limp, 0, 1)); });
            for (int i = 0; i <= c; i++) { float t = i / 30f; Extra?.Invoke(fr[i], n, loop && i == c ? 0 : i / (float)c, t); if (!loop) Blend(fr[i], first, 1 - Smooth(-.001f, .05f, t) + (n == "Death" ? 0 : Smooth(sec - .15f, sec, t))); } first ??= fr[0]; all.Add(new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() });
        }
        if (Chains.Count > 0) dyn.Run(all, Chains); return all;
    }
    /// <summary>
    /// 人型や四つ足の型（Biped・Critter）で作った動きに、翼だけを重ねる。型の Chains にも Chain.Wings("wing_*", 0) を入れておく（倒れた体の高さを決める時に、翼を数えないため）。
    /// 使い方：return b.Make(size, (r, m) =&gt; f.Overlay(j.Clips("Name", r, m), r, m)); 秒数は型の方に合わせる。
    /// </summary>
    public List<Clip> Overlay(List<Clip> clips, Rig r, Mesh mesh)
    {
        Bind(r, mesh); Pose first = null; foreach (var (n, _, loop, at) in Plan())
        {
            var c = clips.First(x => x.Name.EndsWith("_" + n)); int last = c.Frames.Count - 1; float sec = last / c.Fps, own = Array.Find(Plan(), x => x.n == n).sec; Parallel.For(0, last + 1, Par, i => { float t = (loop && i == last ? 0 : i) / (float)last * own; var p = c.Frames[i]; Spread(p, at, t); if (n == "Death") Drape(p, Smooth(.5f, .72f, i / (float)last)); });
            if (!loop) for (int i = 0; i <= last; i++) { float t = i / c.Fps, k = Math.Clamp(1 - Smooth(-.001f, .05f, t) + (n == "Death" ? 0 : Smooth(sec - .15f, sec, t)), 0, 1); foreach (var (l, q, _, _) in pairs) foreach (var w in new[] { l, q }) foreach (var x in w.Links()) c.Frames[i].R[x.bone] = Quaternion.Slerp(c.Frames[i].R[x.bone], first.R[x.bone], k); } first ??= c.Frames[0];
        }
        return clips;
    }
    static void Blend(Pose p, Pose to, float k) { k = Math.Clamp(k, 0, 1); if (k <= 0) return; for (int i = 0; i < p.R.Length; i++) { p.R[i] = Quaternion.Slerp(p.R[i], to.R[i], k); p.T[i] = Vector3.Lerp(p.T[i], to.T[i], k); } }
}
