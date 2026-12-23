using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>はい方。Wave 体を左右にくねらせる蛇、Inch 山を後ろから前へ送る芋虫、Float 宙でうねる。</summary>
public enum Creep { Wave, Inch, Float }
/// <summary>攻撃。Bite 首をたたんで飛び出し、かみつく。Slam 前を高く起こして、上からのしかかる。</summary>
public enum Lunge { Bite, Slam }

/// <summary>長い体の姿を表す数の組。長さは m、角度は度。0 なら基準の待機の姿（Hold だけは 1 が基準）。</summary>
public sealed class Coil
{
    public const int Size = 28; public float[] V = new float[Size]; public Coil() { V[3] = 1; }
    /// <summary>首の付け根の移動。胴は後ろから引かれて付いてくる。</summary>
    public Vector3 Move { get => new(V[0], V[1], V[2]); set { V[0] = value.X; V[1] = value.Y; V[2] = value.Z; } }
    /// <summary>胴の曲がり。Hold は待機の S 字の残り具合、Wave・Phase は波の角度と進み、Kick・KickAt は 1 つの横の膨らみとその場所（0 が首の付け根、1 が尾の先）、Tail は尾の先の振り。</summary>
    public float Hold { get => V[3]; set => V[3] = value; } public float Wave { get => V[4]; set => V[4] = value; } public float Phase { get => V[5]; set => V[5] = value; } public float Kick { get => V[6]; set => V[6] = value; } public float KickAt { get => V[7]; set => V[7] = value; } public float Tail { get => V[8]; set => V[8] = value; }
    /// <summary>体の軸まわりのひねり。首の付け根と、尾の先。</summary>
    public float RollF { get => V[9]; set => V[9] = value; } public float RollB { get => V[10]; set => V[10] = value; }
    /// <summary>首。Gather は 1 で深い S 字にたたむ、Reach は 1 で前へ真っすぐ伸ばす、Rear は真ん中を起こす角度、Nod は上ほど大きく上向く角度、Sway は上ほど大きく左を向く角度、Curl は途中の横の膨らみ、Twist はひねり。</summary>
    public float Gather { get => V[11]; set => V[11] = value; } public float Reach { get => V[12]; set => V[12] = value; } public float Rear { get => V[13]; set => V[13] = value; } public float Nod { get => V[14]; set => V[14] = value; } public float Sway { get => V[15]; set => V[15] = value; } public float Curl { get => V[16]; set => V[16] = value; } public float Twist { get => V[17]; set => V[17] = value; }
    /// <summary>頭の向き（X が上向き、Y が左向き、Z が傾き。首の角度によらない）。Jaw は 1 で大きく開く。Tongue は 1 で舌を全部出す、Flick は舌の先の上下。</summary>
    public Vector3 Head { get => new(V[18], V[19], V[20]); set { V[18] = value.X; V[19] = value.Y; V[20] = value.Z; } } public float Jaw { get => V[21]; set => V[21] = value; } public float Tongue { get => V[22]; set => V[22] = value; } public float Flick { get => V[23]; set => V[23] = value; }
    /// <summary>1 で首の力が抜け、床に落ちる。Air は床から浮かせる高さ、Hump は胴の途中の持ち上がり（KickAt の所）、Hop は落ちた首と頭の跳ね返り（度）。</summary>
    public float Limp { get => V[24]; set => V[24] = value; } public float Air { get => V[25]; set => V[25] = value; } public float Hump { get => V[26]; set => V[26] = value; } public float Hop { get => V[27]; set => V[27] = value; }
    public Coil With(Action<Coil> f) { var c = new Coil { V = (float[])V.Clone() }; f(c); return c; }
}

/// <summary>1 本の首。何本でも足せる。</summary>
public sealed class Neck
{
    /// <summary>待機の首の、水平からの角度（度。90 で真上、90 を超えると後ろへ反る）。付け根から頭へ、何個でも等間隔に書く。</summary>
    public float[] Pitch = { 8, 48, 88, 100, 78, 38, 6 };
    /// <summary>はう時の首の角度。空なら待機の角度の .55 倍。</summary>
    public float[] WalkPitch;
    /// <summary>待機の首の向き（度。正が左）。同じく付け根から頭へ。付け根は胴の向きになじませる。</summary>
    public float[] Yaw = { 0 };
    /// <summary>待機の頭の向き（X が上向き、Y が左向き、Z が傾き）。</summary>
    public Vector3 Face = new(-6, 0, 0);
    /// <summary>揺れの時期のずれ（0〜1）と、攻撃や倒れる動きで遅れる秒。</summary>
    public float Phase, Delay;
    /// <summary>動きで曲がる大きさの倍率。長い首は 1、太く短い芋虫の前は .5、幹は .4。</summary>
    public float Bend = 1;
    /// <summary>倒れた時に落ちる向き（度。正が左）。</summary>
    public float Fall = -32;
    /// <summary>基準の形で、口を開けて作った角度（度）。頭とあごを 1 枚の皮で作る時に使う。動きの中では、この分だけ閉じる。</summary>
    public float JawBind;
    /// <summary>骨の名前。無い物は飛ばす。</summary>
    public string Head = "head", Jaw = "jaw", Tongue = "tongue";
    /// <summary>根元になる幹（首が途中で分かれる体）。空なら胴から直に生える。</summary>
    public Neck On;
    internal bool Stem => H < 0; internal int[] B; internal int H, J, T0, T1; internal Vector3[] P; internal Vector3 Tip;
}

/// <summary>
/// 蛇・芋虫・首の多い竜の動きの型。体の中心線を先に決め、骨はそこへ合わせる。
/// 骨は「首の付け根」から前（首と頭）と後ろ（胴と尾）へ 2 方向に伸ばす。付け根は床の近くにあるので、動きをまぜても体が浮かない。
/// </summary>
public sealed class Serpent
{
    public Creep Move = Creep.Wave; public Lunge Attack = Lunge.Bite;
    /// <summary>重さ（0 が素早い、1 が鈍い）。攻撃で頭が前へ出る長さ（m、.5 まで）。かみつく高さ（m。0 なら待機の頭の 8 割）。</summary>
    public float Weight = .4f, Strike = .45f, StrikeY;
    public float IdleSec = 3.6f, Cycle = .75f, AttackSec = 1, HurtSec = .5f, DeathSec = 1.6f, Speed = 3.8f;
    /// <summary>待機の胴の、上から見た向き（度）。首の付け根から尾の先へ等間隔に書く。0 が真後ろ、90 が右（-X）へ伸びる向き。</summary>
    public float[] Rest = { 15, 50, 95, 120, 90, 50, 20, 0, -12 };
    /// <summary>待機の胴を床から浮かせる高さ（m）。付け根から尾の先へ。床をはう時は .35 倍に下げる。尾を上げた芋虫などに使う。</summary>
    public float[] Lift = { 0 };
    /// <summary>倒れた後の胴の向き。空なら Rest をゆるめた形。</summary>
    public float[] Slack;
    /// <summary>はう時の横の振れ幅（m）。波の長さ（m。0 なら Speed×Cycle で、床を滑らない）。Inch では山の高さと、体の中の山の数。</summary>
    public float Amp = .26f, Length, Hump = .16f, Humps = 1;
    /// <summary>宙に浮く高さ（Float）。1 で大きく口を開く時のあごと頭の角度（度）。舌の出る長さ（m）。首の付け根を前後左右へずらす量（待機の体が x=0・z=0 の近くに来るようにする）。</summary>
    public float Hover = .4f, JawOpen = 46, TongueOut = .14f; public Vector2 At;
    /// <summary>倒れた時のひねり（度。180 で腹が真上）。</summary>
    public float Belly = 150;
    /// <summary>倒れた頭の傾き（度）。90 で、ほおが床に付く。</summary>
    public float Cheek = 88;
    /// <summary>攻撃・食らう・倒れる動きで体を曲げる大きさ。太く短い体は .5〜.7 にする（1 のままだと、折れ目の皮がよじれる）。</summary>
    public float Supple = 1;
    public List<Neck> Necks = new();
    /// <summary>攻撃を自分で書く時に使う。渡されるのは待機の最初の姿。Extra は最後のひと手（姿勢・動きの名前・0〜1 の時刻・秒）。</summary>
    public Func<Coil, List<(float t, Coil c)>> AttackKeys; public Action<Pose, string, float, float> Extra;

    Rig rig; Mesh skin; int[] trunk; Vector3[] P; float[] len; int[][] own, front; Vector2 home; float reach, push, aim, walkZ, HeadY; bool ready;

    // ───── 骨 ─────
    /// <summary>まっすぐ伸ばした 1 本の体の骨を足す。形も同じ軸（x=0、高さ y）に沿って +Z を頭にして作る。base は首の付け根、tail は尾の先、skull は頭の付け根、nose は鼻先の z。</summary>
    public Neck Bones(Rig r, float y, float baseZ, float tail, int trunkCount, float skull, int neckCount, float nose, Func<float, float> radius) { Trunk(r, radius, Enumerable.Range(0, trunkCount + 1).Select(i => new Vector3(0, y, baseZ + (tail - baseZ) * i / trunkCount)).ToArray()); return AddNeck(r, "", radius(skull), Enumerable.Range(0, neckCount + 1).Select(i => new Vector3(0, y, baseZ + (skull - baseZ) * i / neckCount)).Append(new(0, y, nose)).ToArray()); }
    /// <summary>胴の骨 body0・body1… を、首の付け根から尾の先への点で足す。最後の点は尾の先で、骨にならない。radius は z から太さ（半径）を返す。</summary>
    public void Trunk(Rig r, Func<float, float> radius, params Vector3[] at) { for (int i = 0; i < at.Length - 1; i++) r.Add("body" + i, i == 0 ? "root" : "body" + (i - 1), at[i], radius((at[i].Z + at[i + 1].Z) / 2), at[i + 1]); trunk = Enumerable.Range(0, at.Length - 1).Select(i => r["body" + i]).ToArray(); P = at; }
    /// <summary>首を 1 本足す。点は付け根（胴の最初の点と同じか近く）から頭の付け根、最後に鼻先。骨は neck＋名前＋番号 と head＋名前。</summary>
    public Neck AddNeck(Rig r, string name, float radius, params Vector3[] at) => AddNeck(r, name, radius, null, at);
    /// <summary>幹（AddStem の戻り値）の先から生える首。最初の点は幹の先の近くに置く。</summary>
    public Neck AddNeck(Rig r, string name, float radius, Neck on, params Vector3[] at)
    {
        int n = at.Length - 2; var k = new Neck { Head = "head" + name, Jaw = "jaw" + name, Tongue = "tongue" + name, B = new int[n], P = at, Tip = at[^1], On = on };
        for (int i = 0; i < n; i++) k.B[i] = r.Add($"neck{name}{i}", i > 0 ? $"neck{name}{i - 1}" : on != null ? r.B[on.B[^1]].Name : "body0", at[i], radius, at[i + 1]);
        k.H = r.Add(k.Head, $"neck{name}{n - 1}", at[n], radius, at[^1]); Necks.Add(k); return k;
    }
    /// <summary>頭の無い幹を足す。骨は stem0・stem1…。最後の点は幹の先で、ここから AddNeck で首を分ける。首より先に呼ぶ。</summary>
    public Neck AddStem(Rig r, float radius, params Vector3[] at)
    {
        int n = at.Length - 1; var k = new Neck { Head = "", Jaw = "", Tongue = "", H = -1, B = new int[n], P = at.Append(at[^1] + Vector3.Normalize(at[^1] - at[^2]) * .1f).ToArray(), Pitch = new[] { 15f, 60, 75 }, Bend = .4f }; k.Tip = k.P[^1];
        for (int i = 0; i < n; i++) k.B[i] = r.Add("stem" + i, i == 0 ? "body0" : "stem" + (i - 1), at[i], radius, at[i + 1]); Necks.Add(k); return k;
    }
    /// <summary>1 本の体のための、なめらかな骨の割り当て（部品の Weight へ入れる）。隣り合う 3 本でなだらかに分けるので、強く曲げても輪切りの角が出ない。頭の付け根から前は頭だけに付く。soft は頭と首のなじむ長さ。</summary>
    public Func<Vector3, List<(int bone, float w)>> Along(float soft = .07f)
    {
        var k = Necks[0]; var id = trunk.Reverse().Concat(k.B).Append(k.H).ToArray(); int nt = trunk.Length, n = id.Length; float skull = k.P[^2].Z;
        var mid = Enumerable.Range(0, nt).Select(i => (P[i].Z + P[i + 1].Z) / 2).Reverse().Concat(Enumerable.Range(0, k.B.Length).Select(i => (k.P[i].Z + k.P[i + 1].Z) / 2)).ToArray();
        return p =>
        {
            float z = p.Z, t; if (z >= mid[^1]) t = n - 2 + (z < skull ? .5f * (z - mid[^1]) / (skull - mid[^1]) : .5f + (z - skull) / soft); else if (z <= mid[0]) t = Max(-.5f, (z - mid[0]) / (mid[1] - mid[0])); else { int i = 0; while (z > mid[i + 1]) i++; t = i + (z - mid[i]) / (mid[i + 1] - mid[i]); }
            t = Min(t, n - .5f); var l = new List<(int, float)>(); for (int i = Math.Max(0, (int)t - 2); i < Math.Min(n, (int)t + 4); i++) { float d = Abs(t - i), w = d < .5f ? .75f - d * d : d < 1.5f ? .5f * (1.5f - d) * (1.5f - d) : 0; if (w > 0) l.Add((id[i], w)); } return l;
        };
    }

    // ───── 中心線から姿勢へ ─────
    static Quaternion Q(float yaw, float pitch, float roll) { const float d = PI / 180; return Quaternion.CreateFromAxisAngle(Vector3.UnitY, yaw * d) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, -pitch * d) * Quaternion.CreateFromAxisAngle(Vector3.UnitZ, roll * d); }
    static Vector3 Dir(float yaw, float pitch) { const float d = PI / 180; return new(Sin(yaw * d) * Cos(pitch * d), Sin(pitch * d), Cos(yaw * d) * Cos(pitch * d)); }
    /// <summary>その向きを向いた骨の、向きの基準。基準の姿勢の向きを差し引く。</summary>
    static Quaternion From(Vector3 d) { d = Vector3.Normalize(d); return Quaternion.Conjugate(Q(Atan2(d.X, d.Z) * 180 / PI, Asin(Math.Clamp(d.Y, -1, 1)) * 180 / PI, 0)); }
    /// <summary>等間隔の数の列を、なめらかにつないで読む。</summary>
    static float Read(float[] a, float u) { if (a.Length == 1) return a[0]; float x = Math.Clamp(u, 0, 1) * (a.Length - 1); int i = Math.Min((int)x, a.Length - 2); float t = x - i, b = a[i], c = a[i + 1], p = i > 0 ? a[i - 1] : 2 * b - c, q = i + 2 < a.Length ? a[i + 2] : 2 * c - b; return .5f * (2 * b + (c - p) * t + (2 * p - 5 * b + 4 * c - q) * t * t + (3 * b - p - 3 * c + q) * t * t * t); }

    /// <summary>at は「体の場所（0 が首の付け根、1 が尾の先か頭）と首の番号（胴は -1）→ その場所での姿の数」。場所ごとに違う時刻を読ませて、動きを端へ伝える。walk は歩きの進み（0〜1。歩いていなければ負）。</summary>
    Pose Solve(Func<float, int, Coil> at, float walk)
    {
        int n = trunk.Length; var c0 = at(0, -1); var ry = trunk.Select(b => rig.B[b].Radius).ToArray(); var rn = Necks.Select(k => k.B.Append(k.Stem ? k.B[^1] : k.H).Select(b => rig.B[b].Radius).ToArray()).ToArray(); Pose best = null; var drop = new float[Necks.Count]; var shut = new float[Necks.Count]; var droop = new float[Necks.Count]; // 倒れた頭の、床に付くまでの下向きの角度、床に押されて閉じるあごの角度、床へ垂れる舌の角度
        for (int pass = 0; pass < (ready ? 9 : 2); pass++)
        {
            var p = best = new Pose(rig); var pos = new Vector3[n + 1]; var roll = new float[n]; var lift = new float[n + 1]; bool flo = Move == Creep.Float;
            // 高さ：床に寝る胴は太さの分だけ上げる。山や浮きはその上に足す
            for (int j = 0; j <= n; j++)
            {
                float u = j / (float)n; var c = at(u, -1); float r = j == 0 ? ry[0] : j == n ? ry[n - 1] * .8f : (ry[j - 1] + ry[j]) / 2, d = (u - c.KickAt) / .22f, y = Read(Lift, u) * (walk >= 0 && !flo ? .35f : 1) * (1 - c.Limp) + c.Hump * Exp(-d * d) + c.Air;
                if (walk >= 0 && Move == Creep.Inch) y += Hump * Pow(.5f - .5f * Cos(2 * PI * (Humps * u + walk)), 1.4f) * Sdf.Smooth(-.15f, .25f, u) * Sdf.Smooth(1.1f, .85f, u); if (flo) y += .22f * Amp * Sin(2 * PI * (u * 1.2f - (walk >= 0 ? walk : c.Phase))) * (1 - c.Limp); lift[j] = y; pos[j].Y = r + y;
            }
            float Flat(int j) { float dy = pos[j + 1].Y - pos[j].Y, l = len[j]; dy = Math.Clamp(dy, -.92f * l, .92f * l); pos[j + 1].Y = pos[j].Y + dy; return Sqrt(l * l - dy * dy); }
            float head0 = 0; // 付け根での体の向き
            if (walk >= 0 && Move != Creep.Inch)
            {
                // 進む道すじ X=f(Z) は床に止まっていて、体がその上を流れる。だから腹が横へ滑らない
                float wave = Length > 0 ? Length : Speed * Cycle; float X(float d) => Amp * (.42f + .58f * Sdf.Smooth(-.05f, .45f, d / len.Sum())) * Sin(2 * PI * (walk - d / wave)); float d0 = 0; pos[0] = new(X(0) + At.X * .3f, pos[0].Y, 0);
                for (int j = 0; j < n; j++) { float l = Flat(j), d = d0 + l; for (int k = 0; k < 6; k++) { float dx = X(d) - X(d0); d = d0 + Sqrt(Max(.05f * l * l, l * l - dx * dx)); } pos[j + 1] = new(X(d) + At.X * .3f, pos[j + 1].Y, -d); d0 = d; } head0 = Atan(-(X(.01f) - X(-.01f)) / .02f) * 180 / PI; for (int j = 0; j <= n; j++) pos[j].Z += walkZ;
            }
            else
            {
                for (int j = 0; j < n; j++)
                {
                    float u = (j + .5f) / n; var c = at(u, -1); float d = (u - c.KickAt) / .17f, loose = Slack != null ? Read(Slack, u) : Read(Rest, u) * .55f + 16 * Sin(7 * u + 1), tip = Sdf.Smooth(.55f, 1, u);
                    float yaw = Read(Rest, u) * c.Hold + loose * (1 - c.Hold) + c.Wave * Sin(2 * PI * (1.25f * u - c.Phase)) * (.5f + .5f * Sdf.Smooth(0, .4f, u)) + c.Kick * 2.33f * d * Exp(-d * d) + c.Tail * tip * tip; if (j == 0) head0 = yaw; float l = Flat(j); var f = Dir(yaw, 0); pos[j + 1] = new(pos[j].X - f.X * l, pos[j + 1].Y, pos[j].Z - f.Z * l);
                }
                // 重心をその場に置いてから、付け根を動かして胴を引く。形だけを変えると尾が床を滑る
                var mid = new Vector2(pos.Average(x => x.X), pos.Average(x => x.Z)); if (!ready) home = mid + At; var o = home - mid; for (int j = 0; j <= n; j++) pos[j] += new Vector3(o.X, 0, o.Y);
                if (c0.Move != Vector3.Zero) { var keep = Enumerable.Range(0, n).Select(j => new Vector2(pos[j + 1].X - pos[j].X, pos[j + 1].Z - pos[j].Z).Length()).ToArray(); pos[0] += c0.Move with { Y = 0 }; for (int j = 0; j < n; j++) { var q = new Vector2(pos[j + 1].X - pos[j].X, pos[j + 1].Z - pos[j].Z); q = q.LengthSquared() > 1e-9f ? Vector2.Normalize(q) * keep[j] : new(0, -keep[j]); pos[j + 1] = new(pos[j].X + q.X, pos[j + 1].Y, pos[j].Z + q.Y); } var g = pos[0] - pos[1]; head0 = Atan2(g.X, g.Z) * 180 / PI; }
            }
            var wq = new Quaternion[rig.B.Count]; Array.Fill(wq, Quaternion.Identity); for (int j = 0; j < n; j++) { var f = Vector3.Normalize(pos[j] - pos[j + 1]); var c = at((j + .5f) / n, -1); roll[j] = c.RollF + (c.RollB - c.RollF) * (j + .5f) / n; wq[trunk[j]] = Q(Atan2(f.X, f.Z) * 180 / PI, Asin(f.Y) * 180 / PI, roll[j]) * From(P[j] - P[j + 1]); }
            p.T[trunk[0]] = pos[0] - P[0];

            var ends = new Dictionary<Neck, (Vector3 x, float yaw)>();
            for (int a = 0; a < Necks.Count; a++)
            {
                var k = Necks[a]; int m = k.B.Length; var x = pos[0] + Vector3.Transform(k.P[0] - P[0], wq[trunk[0]]); float up = 0, from = head0; if (k.On != null) { (x, from) = ends[k.On]; x += Vector3.Transform(k.P[0] - k.On.P[^2], wq[k.On.B[^1]]); }
                for (int i = 0; i < m; i++)
                {
                    float v = (i + .5f) / m, l = Vector3.Distance(k.P[i], k.P[i + 1]); var c = at(v, a); if (k.Bend != 1) c = c.With(q => { q.Gather *= k.Bend; q.Rear *= k.Bend; q.Nod *= k.Bend; q.Sway *= k.Bend; q.Curl *= k.Bend; if (k.Stem) q.Reach *= .7f; }); float baseP = walk >= 0 ? k.WalkPitch != null ? Read(k.WalkPitch, v) : Read(k.Pitch, v) * .55f : Read(k.Pitch, v);
                    float pitch = baseP + c.Gather * 40 * Sin(2 * PI * v) + c.Rear * Sin(PI * Min(1, v + .12f)) + c.Nod * v * v; pitch += (aim * (1 + .5f * Cos(PI * v)) - pitch) * c.Reach; pitch += (-32 - pitch) * c.Limp; if (i == 0 && Move == Creep.Inch && walk >= 0) pitch += 10 * Sin(2 * PI * walk);
                    float follow = 1 - Sdf.Smooth(0, .55f, v), yaw = Read(k.Yaw, v); yaw += (from - yaw) * follow * (k.On != null ? .4f : .85f); yaw *= 1 - .8f * c.Reach * v; yaw += c.Sway * Pow(v, 1.3f) + c.Curl * Sin(2 * PI * v) + k.Fall * c.Limp * (.4f + v);
                    float floor = rn[a][i + 1]; if (x.Y + l * Sin(pitch * PI / 180) < floor) { float s = Asin(Math.Clamp((floor - x.Y) / l, -.95f, .95f)) * 180 / PI; pitch = Cos(pitch * PI / 180) < 0 ? 180 - s : s; } pitch += c.Hop * v;
                    var f = Dir(yaw, pitch); wq[k.B[i]] = Q(yaw, pitch, c.RollF * (1 - v) + c.Twist * v) * From(k.P[i + 1] - k.P[i]); x += f * l; up = yaw;
                }
                if (k.Stem) { ends[k] = (x, up); continue; }
                var h = at(1, a); float free = h.Limp; wq[k.H] = Q(k.Face.Y + h.Head.Y + (up - k.Face.Y) * (.35f + .55f * free), (k.Face.X + h.Head.X) * (1 - free) + h.Nod * .5f * (1 - free) + h.Hop - drop[a], k.Face.Z + h.Head.Z + h.Twist) * From(k.Tip - k.P[^2]);
                float lie = (k.Face.Z + h.Head.Z + h.Twist) * PI / 180; // 横倒しの頭では、あごが重みで床の側へずれる
                if (k.J >= 0) wq[k.J] = wq[k.H] * Quaternion.CreateFromAxisAngle(Vector3.UnitY, -4 * free * Sin(lie) * PI / 180) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, (h.Jaw * JawOpen - shut[a] - k.JawBind) * PI / 180);
                if (k.T0 >= 0) { wq[k.T0] = wq[k.H] * Quaternion.CreateFromAxisAngle(Vector3.UnitX, ((h.Jaw * JawOpen - shut[a]) * (.82f - .4f * Max(free, Min(1, h.Tongue))) - h.Flick * .3f) * PI / 180); p.T[k.T0] = Vector3.Transform(Vector3.Normalize(k.Tip - k.P[^2]), Quaternion.Identity) * h.Tongue * TongueOut; } if (k.T1 >= 0)
                {
                    wq[k.T1] = wq[k.T0] * Quaternion.CreateFromAxisAngle(Vector3.UnitX, -h.Flick * PI / 180);
                    if (free > 0) { var f = Vector3.Transform(Vector3.Normalize(k.Tip - k.P[^2]), wq[k.T1]); var side = Vector3.Cross(f, -Vector3.UnitY); if (side.LengthSquared() > 1e-4f) { side = Vector3.Normalize(side); wq[k.T1] = Quaternion.CreateFromAxisAngle(side, droop[a] * PI / 180) * wq[k.T1]; wq[k.T0] = Quaternion.CreateFromAxisAngle(side, droop[a] * .25f * PI / 180) * wq[k.T0]; } }
                }
            }
            for (int b = 1; b < rig.B.Count; b++) { int q = rig.B[b].Parent; if (wq[b] == Quaternion.Identity && Free(b)) wq[b] = wq[q]; p.R[b] = Quaternion.Normalize(Quaternion.Conjugate(wq[q]) * wq[b]); }
            // 実際の面のいちばん低い所を測り、床にちょうど触れる高さへ直す
            var w = p.World(); float Low(int b) { float y = 9; foreach (int v in own[b]) y = Min(y, Skinned(v, w).Y); return y; }
            for (int j = 0; j < n; j++) { float y = Low(trunk[j]); if (y < 8) ry[j] += (lift[j] + lift[j + 1]) / 2 - y; }
            for (int a = 0; a < Necks.Count; a++)
            {
                var k = Necks[a]; int m = k.B.Length; float limp = at(1, a).Limp * (1 - Math.Clamp(at(1, a).Hop / 6, 0, 1)); if (limp < .5f) limp = 0;
                for (int i = 0; i < m; i++) { float y = Low(k.B[i]); if (y < 0) { rn[a][i + 1] -= y; rn[a][i] -= y * .5f; } else if (i > 0 && y < 8) rn[a][i] = Max(.02f, rn[a][i] - y * limp * .7f); }
                // 頭：もぐる時は、下向きをゆるめ、床に押されたあごを閉じ、足りない分だけ首ごと上げる。力が抜けた時は、鼻先が床に付くまで下げる
                if (k.Stem) continue; float hi = Low(k.H), lo = k.J >= 0 ? Low(k.J) : 9, y1 = Min(hi, lo), size = Vector3.Distance(k.Tip, k.P[^2]), deg = Atan(y1 / size) * 180 / PI, nose = 9, open = at(1, a).Jaw * JawOpen * .8f; if (y1 > 8) continue; foreach (int v in front[a]) nose = Min(nose, Skinned(v, w).Y); // 太いほおが先に床に付くので、鼻先は別に測る
                if (limp > 0 && pass < 5 && nose is > .004f and < 8) drop[a] = Min(30, drop[a] + Atan(nose / size) * 180 / PI * limp * .8f);
                    if (y1 >= 0) { } else if (drop[a] > 0 && nose <= y1 + .006f) drop[a] = Max(0, drop[a] + deg * 1.2f); else if (limp > 0 && lo < hi && shut[a] < open && Cos((k.Face.Z + at(1, a).Head.Z + at(1, a).Twist) * PI / 180) > .5f) shut[a] = Min(open, shut[a] - deg * 1.3f); else rn[a][m] -= y1;
                    if (k.T1 >= 0) { float t = Low(k.T1); if (t < 8) droop[a] = Math.Clamp(droop[a] + (t - .003f) * at(1, a).Limp * 260, 0, 75); } // 舌の先が床に付くまで垂らす
            }
        }
        return best;
    }
    bool Free(int b) => !trunk.Contains(b) && Necks.All(k => b != k.H && b != k.J && b != k.T0 && b != k.T1 && !k.B.Contains(b));
    Vector3 Skinned(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; var s = Vector3.Zero; void A(int i, float x) { if (x > 0) s += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }

    // ───── 動き ─────
    Coil Idle(float t, float phase)
    {
        float w = 2 * PI * (t / IdleSec + phase), m = .75f + .4f * Weight; float Beat(float at, float wide) { float x = t / IdleSec + phase - at; x -= Floor(x); x = x > .5f ? x - 1 : x; return Exp(-x * x / (wide * wide)); }
        // 舌は続けて 2 回、少し置いて 1 回。同じ間合いにすると機械に見える
        float a = Beat(.18f, .030f), b = Beat(.29f, .026f), c = Beat(.72f, .034f); float tongue = Min(1, a + b * .8f + c), fast = Sin(w * 22);
        return new Coil { Air = Move == Creep.Float ? Hover + .05f * Sin(w) : 0, Gather = (.24f * Sin(w) + .07f * Sin(2 * w + 1)) * m, Rear = 4 * Sin(w + .8f), Sway = (15 * Sin(w - .6f) + 3.5f * Sin(2 * w)) * m, Curl = 7.5f * Sin(w), Nod = 3.5f * Sin(2 * w - .5f), Twist = 3 * Sin(w - .9f), Wave = Move == Creep.Float ? 14 : 3, Phase = t / IdleSec, RollF = 3.5f * Sin(w), RollB = 7 * Sin(w - 1), Tail = 20 * Sin(w - 1.2f) + 5 * Sin(2 * w), Head = new(-1.8f * Sin(2 * w - 1), -6 * Sin(w - 1.1f), 1.5f * Sin(w)), Jaw = .08f * Min(1, tongue * 3), Tongue = tongue, Flick = (17 * fast - 9) * tongue * tongue }; // 口は舌を出す間だけ細く開き、ふだんはぴったり閉じる
    }
    Coil Walk(float u) { float w = 2 * PI * u; return new Coil { Air = Move == Creep.Float ? Hover : 0, Nod = 2 * Sin(2 * w), Rear = 2 * Sin(2 * w + 1), Head = new(1.5f * Sin(2 * w + 2), -5 * Cos(w), 3 * Sin(w)), Twist = 3 * Sin(w), RollB = 5 * Sin(w - 1) }; }
    List<(float, Coil)> Bites(Coil o)
    {
        var k = new List<(float, Coil)> { (0, o) }; float s = (AttackSec - .6f) / .4f; void Key(float t, float gather, float out_, float jaw, Vector3 head, Action<Coil> f = null) => k.Add((t < .6f ? t : .6f + (t - .6f) * s, o.With(c => { c.Gather = gather; c.Reach = reach * out_; c.Move = new(0, 0, push * out_ - (.05f + .3f * Max(0, push - .2f)) * gather); c.Jaw = jaw; c.Head += head; c.Tongue = 0; c.Flick = 0; c.Sway *= 1 - out_; f?.Invoke(c); })));
        // 溜め：頭の場所は変えずに、首の S 字を深くし、胴を前へ寄せて縮める。0.2 秒までにほぼ溜まる
        Key(.08f, .6f, 0, .03f, new(-3, 0, 0), c => { c.Move += new Vector3(0, 0, .06f); c.Hold = 1.05f; }); Key(.19f, 1.1f, 0, .16f, new(-4, 0, 3), c => { c.Move += new Vector3(0, 0, .14f); c.Kick = 15; c.KickAt = .15f; c.Rear += 5; c.Hold = 1.10f; });
        // 放つ：口は飛び出す途中で開き、当たる直前がいちばん大きい
        Key(.255f, .55f, .34f, .85f, new(13, 0, 0), c => { c.Kick = 15; c.KickAt = .22f; }); Key(.315f, 0, .94f, 1.06f, new(24, 0, -4), c => { c.Kick = 9; c.KickAt = .32f; c.Hold = .94f; }); Key(.345f, 0, 1.03f, .80f, new(12, 0, -4), c => { c.Kick = 6; c.KickAt = .4f; c.Hold = .92f; });
        // かみ止め、体ごとひねって締める。胴は遅れて頭の方へ引き寄せられ、巻きがきつくなる
        Key(.385f, 0, 1.02f, .13f, new(-9, 4, 6), c => { c.Twist = 6; c.Kick = -10; c.KickAt = .2f; }); Key(.46f, .02f, .94f, .10f, new(-5, 10, 14), c => { c.Twist = 26; c.Kick = -24; c.KickAt = .3f; c.RollF = 14; c.Hold = 1.08f; }); Key(.54f, .05f, .82f, .12f, new(-6, -9, -10), c => { c.Twist = -18; c.Kick = -24; c.KickAt = .42f; c.RollF = -6; c.Hold = 1.17f; c.Move += new Vector3(0, 0, .05f); }); Key(.62f, .10f, .60f, .14f, new(-2, 3, 3), c => { c.Kick = -14; c.KickAt = .6f; c.Hold = 1.14f; c.Move += new Vector3(0, 0, .06f); });
        Key(.78f, .42f, .10f, .05f, new(2, 0, 0), c => { c.Kick = -4; c.KickAt = .8f; c.Hold = 1.04f; }); Key(.90f, .12f, 0, 0, default, c => c.KickAt = .9f); k.Add((AttackSec, o)); return k;
    }
    Coil Tame(Coil o, Coil c) => Supple >= 1 ? c : c.With(q => { float S(float a, float b) => a + (b - a) * Supple; q.Rear = S(o.Rear, c.Rear); q.Nod = S(o.Nod, c.Nod); q.Sway = S(o.Sway, c.Sway); q.Curl = S(o.Curl, c.Curl); q.Wave = S(o.Wave, c.Wave); q.Kick = S(o.Kick, c.Kick); q.Tail = S(o.Tail, c.Tail); q.Hump = S(o.Hump, c.Hump); q.RollB = o.RollB + S(c.RollF - o.RollF, c.RollB - o.RollB); q.Twist = S(o.Twist, c.Twist); q.Head = o.Head + (c.Head - o.Head) * Supple; });
    List<(float, Coil)> Slams(Coil o)
    {
        var k = new List<(float, Coil)> { (0, o) }; float s = (AttackSec - .6f) / .4f; void Key(float t, float rear, float nod, float z, float jaw, float head, float hump = 0, float at = .2f) => k.Add((t < .6f ? t : .6f + (t - .6f) * s, o.With(c => { c.Rear += rear; c.Nod += nod; c.Move = new(0, 0, Strike * z); c.Jaw = jaw; c.Head += new Vector3(head, 0, 0); c.Hump = hump; c.KickAt = at; c.Tongue = 0; })));
        Key(.10f, 18, 6, -.12f, .2f, 4, .03f); Key(.20f, 42, 16, -.22f, .6f, 16, .05f); Key(.28f, 38, 10, .25f, 1, 14, .10f, .15f); Key(.35f, -34, -26, .95f, .9f, -10, .05f, .30f); Key(.40f, -44, -34, 1, .2f, -14, .02f, .45f); Key(.48f, -26, -20, .92f, .1f, -4, .05f, .6f); Key(.60f, -10, -8, .7f, .1f, 0, .02f, .8f); Key(.80f, 4, 2, .15f, .1f, 0, 0, .9f); k.Add((AttackSec, o)); return k;
    }
    List<(float, Coil)> Hurts(Coil o)
    {
        float p = 1.15f - .3f * Weight, T = HurtSec / .5f; var k = new List<(float, Coil)> { (0, o) };
        // 首が弾かれ、打たれた衝撃が横の膨らみになって尾へ走る
        void Key(float t, float a, float neck, float kick, float where, float jaw) => k.Add((t * T, o.With(c => { c.Move = new Vector3(-.05f, 0, -.12f) * a * p; c.Rear += 24 * neck * p; c.Nod += 26 * neck * p; c.Sway += 30 * neck * p; c.Curl += -20 * a * p; c.Twist += 20 * neck * p; c.Head += new Vector3(16, 14, 12) * a * p; c.Jaw = jaw; c.Kick = kick * p; c.KickAt = where; c.RollF += 10 * a; c.Tongue = 0; c.Flick = 0; })));
        Key(.035f, .75f, .45f, 16, .02f, .45f); Key(.09f, 1, 1, 30, .15f, .75f); Key(.16f, .62f, .92f, 30, .36f, .60f); Key(.24f, .15f, .42f, 24, .60f, .30f); Key(.33f, -.18f, -.18f, 14, .85f, .10f); Key(.42f, .04f, -.05f, 5, 1.05f, .04f); k.Add((HurtSec, o.With(c => c.KickAt = 1.1f))); k[0] = (0, o.With(c => c.KickAt = -.1f)); return k;
    }
    List<(float, Coil)> Deaths(Coil o)
    {
        float s = DeathSec / 1.6f, B = Belly; var k = new List<(float, Coil)> { (0, o) }; void Key(float t, float limp, float hold, float wave, float phase, float rf, float rb, float twist, float jaw, Action<Coil> f = null) => k.Add((t * s, o.With(c => { c.Limp = limp; c.Hold = hold; c.Wave = wave; c.Phase = o.Phase + phase; c.RollF = rf; c.RollB = rb; c.Twist = twist; c.Jaw = jaw; c.Tongue = limp * 1.15f; c.Flick = 0; c.Air = o.Air * (1 - limp); c.Tail = 0; f?.Invoke(c); })));
        Key(.09f, 0, 1, 6, .04f, -12, 0, 16, .9f, c => { c.Rear += 20; c.Nod += 34; c.Sway += 20; c.Head = new(26, 8, 10); c.Move = new(0, 0, -.08f); });
        // のたうつ：ひねりと波を左右へ 3 回振り、だんだん首の力が抜ける
        Key(.24f, 0, .95f, 24, .22f, 50, 14, -20, 1, c => { c.Rear += 8; c.Sway -= 32; c.Curl += 24; c.Head = new(20, -16, -14); c.Hump = .07f; c.KickAt = .35f; }); Key(.42f, .10f, .85f, 32, .50f, -34, 44, 34, .8f, c => { c.Rear += 4; c.Sway += 28; c.Curl -= 28; c.Hump = .08f; c.KickAt = .55f; c.Head = new(12, 12, 16); }); Key(.58f, .36f, .70f, 30, .74f, B * .35f, -26, -4, .95f, c => { c.Sway -= 18; c.Curl += 16; c.Head = new(10, -10, -6); c.Hump = .05f; c.KickAt = .7f; });
        // 頭が床に当たり、一度跳ねて横へずれ、ほおを付けて止まる
        Key(.75f, 1, .52f, 22, .92f, B * .72f, B * .10f, Cheek * .72f, .70f, c => c.Move = new(-.02f, 0, .03f)); Key(.83f, .94f, .40f, 17, 1.0f, B * .85f, B * .45f, Cheek * .86f, .85f, c => { c.Hop = 8; c.Move = new(-.05f, 0, .05f); }); Key(.91f, 1, .30f, 13, 1.06f, B * .95f, B * .75f, Cheek * 1.05f, .42f, c => { c.Move = new(-.07f, 0, .06f); c.Tail = 34; });
        // 尾は左右へだんだん小さく打ち、最後に止まる
        void End(float t, float hold, float wave, float tail) => Key(t, 1, hold, wave, 1.1f, B, B, Cheek, .38f, c => { c.Move = new(-.07f, 0, .06f); c.Tail = tail; }); End(1.01f, .16f, 7, -58); End(1.12f, .06f, 3, 42); End(1.22f, .01f, 0, -20); End(1.32f, 0, 0, 0); k.Add((DeathSec, k[^1].Item2)); return k;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        rig = r; skin = mesh; len = Enumerable.Range(0, trunk.Length).Select(i => Vector3.Distance(P[i], P[i + 1])).ToArray(); own = new int[r.B.Count][]; var g = Enumerable.Range(0, mesh.V.Count).GroupBy(v => mesh.J[v].a).ToDictionary(x => x.Key, x => x.ToArray()); for (int i = 0; i < own.Length; i++) own[i] = g.GetValueOrDefault(i, Array.Empty<int>());
        front = Necks.Select(k => k.Stem ? Array.Empty<int>() : own[k.H].Concat(r[k.Jaw] is int q and >= 0 ? own[q] : Array.Empty<int>()).Where(v => Vector3.Dot(mesh.V[v] - k.P[^2], Vector3.Normalize(k.Tip - k.P[^2])) > .75f * Vector3.Distance(k.Tip, k.P[^2])).ToArray()).ToArray(); foreach (var k in Necks) { k.J = k.Stem ? -1 : r[k.Jaw]; k.T0 = k.Stem ? -1 : r[k.Tongue + "0"]; k.T1 = k.Stem ? -1 : r[k.Tongue + "1"]; }
        // 待機では、尾は .8 秒、頭は .12 秒遅れて揺れる
        Coil Still(float t, float u, int a) => Idle(t - (a < 0 ? .8f : .12f) * u, a < 0 ? 0 : Necks[a].Phase); var nk = Necks.First(k => !k.Stem); Vector3 HeadOf(Pose p) => p.World()[nk.H].p; ready = false; aim = 0;
        // 飛び出す長さを、首の伸びと付け根の前進に分ける。首が届く分だけ首で出す
        var still = HeadOf(Solve((u, a) => Still(0, u, a), -1)); walkZ = 0; walkZ = still.Z + .08f - HeadOf(Solve((_, _) => new Coil(), 0)).Z; ready = true; // はう時も、頭の前後の位置は待機とほぼ同じにする
        HeadY = still.Y; float Long(Neck k) => Enumerable.Range(0, k.B.Length).Sum(i => Vector3.Distance(k.P[i], k.P[i + 1])) + (k.On == null ? 0 : Long(k.On)); float nl = Long(nk), rise = (StrikeY > 0 ? StrikeY : HeadY * .8f) - r.B[trunk[0]].Radius; aim = Asin(Math.Clamp(rise / nl, -.6f, .85f)) * 180 / PI; reach = 0; float got = 0; for (float e = .1f; e <= 1.001f && got < Strike * .72f; e += .05f) { float z = HeadOf(Solve((u, a) => Still(0, u, a).With(c => c.Reach = e), -1)).Z - still.Z; if (z > got) { got = z; reach = e; } } push = Max(0, Strike - got);
        Clip Make(string n, float sec, bool loop, Func<float, float, int, Coil> at) { int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; Parallel.For(0, c + 1, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => { float t = loop && i == c ? 0 : i / (float)c * sec; fr[i] = Solve((u, a) => at(t, u, a), n == "Walk" ? t / sec : -1); }); for (int i = 0; i <= c; i++) Extra?.Invoke(fr[i], n, loop && i == c ? 0 : i / (float)c, i / 30f); return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() }; }
        // 決めの姿と待機の差を、待機の最初の姿へ足す。遅れ（尾・頭・首ごと）は終わりへ向けて消し、待機へぴったり戻す
        Clip Keys(string n, float sec, float tail, float head, Func<Coil, List<(float, Coil)>> make)
        {
            var zero = Enumerable.Range(-1, Necks.Count + 1).Select(a => Still(0, 0, a)).ToArray(); var tr = zero.Select(o => Track.Of(make(o).Select(x => (x.Item1, Tame(o, x.Item2).V)))).ToArray();
            return Make(n, sec, false, (t, u, a) => { float late = (a < 0 ? tail : head) * u + (a < 0 || n == "Hurt" ? 0 : Necks[a].Delay); if (n != "Death") late *= Math.Clamp((sec - t) / .3f, 0, 1); var o = Still(0, u, a); var v = tr[a + 1](Max(0, t - late)); float sway = o.Air - zero[a + 1].Air; for (int i = 0; i < Coil.Size; i++) o.V[i] += v[i] - zero[a + 1].V[i]; if (n == "Death") o.Air -= sway * Math.Clamp(o.Limp, 0, 1); /* 宙の揺れの差が残ると、倒れた尾が床へもぐる */ return o; });
        }
        float f = .8f + .4f * Weight; return new() { Make("Idle", IdleSec, true, Still), Make("Walk", Cycle, true, (t, u, a) => Walk((t - (a < 0 ? 0 : .03f * u)) / Cycle + (a < 0 ? 0 : Necks[a].Phase * .5f))), Keys("Attack", AttackSec, .03f * f, 0, AttackKeys ?? (Attack == Lunge.Slam ? Slams : Bites)), Keys("Hurt", HurtSec, .02f * f, .02f * f, Hurts), Keys("Death", DeathSec, .20f * f, .03f, Deaths) };
    }

    /// <summary>まっすぐ伸ばして作った体を、待機の最初の姿を基準の姿に作り直す。look・UE の見本の絵・当たりの箱が、伸びきった棒でなく本来の姿になる。Builder.Make の戻り値に使う。</summary>
    public static Creature Settle(Creature c)
    {
        var old = c.Rig; var w0 = c.Clips.First(k => k.Name.EndsWith("_Idle")).Frames[0].World(); var r = new Rig(); for (int i = 0; i < old.B.Count; i++) { var b = old.B[i]; r.B.Add(new Bone { Name = b.Name, Parent = b.Parent, Pos = w0[i].p, Radius = b.Radius, Loose = b.Loose, Under = b.Under, Own = b.Own, Hang = b.Hang, Tip = b.Tip is Vector3 t ? w0[i].p + Vector3.Transform(t - b.Pos, w0[i].q) : null }); }
        foreach (var k in c.Clips) k.Frames = k.Frames.Select(f => { var w = f.World(); var q = w.Select((x, i) => Quaternion.Normalize(x.q * Quaternion.Conjugate(w0[i].q))).ToArray(); var n = new Pose(r); for (int i = 0; i < q.Length; i++) { int p = r.B[i].Parent; var pq = p < 0 ? Quaternion.Identity : Quaternion.Conjugate(q[p]); n.R[i] = Quaternion.Normalize(pq * q[i]); var t = Vector3.Transform(w[i].p - (p < 0 ? Vector3.Zero : w[p].p), pq) - (r.B[i].Pos - (p < 0 ? Vector3.Zero : r.B[p].Pos)); n.T[i] = t.Length() < 1e-5f ? Vector3.Zero : t; } return n; }).ToList();
        foreach (var m in c.Parts) for (int v = 0; v < m.V.Count; v++) { Vector3 p = default, n = default, t = default; var (a, b, d, e) = m.J[v]; var k = m.Wt[v]; void A(int i, float s) { if (s <= 0) return; p += s * (w0[i].p + Vector3.Transform(m.V[v] - old.B[i].Pos, w0[i].q)); n += s * Vector3.Transform(m.N[v], w0[i].q); if (m.Tan.Count > 0) t += s * Vector3.Transform(new Vector3(m.Tan[v].X, m.Tan[v].Y, m.Tan[v].Z), w0[i].q); } A(a, k.X); A(b, k.Y); A(d, k.Z); A(e, k.W); m.V[v] = p; m.N[v] = Vector3.Normalize(n); if (m.Tan.Count > 0) { t -= m.N[v] * Vector3.Dot(t, m.N[v]); m.Tan[v] = new(Vector3.Normalize(t), m.Tan[v].W); } }
        // 宙に浮く体も、基準の姿は床に付ける（浮く高さは動きの中に入る）
        float low = c.Parts.Min(m => m.V.Min(v => v.Y)); if (low > .012f) { var d = new Vector3(0, low, 0); foreach (var m in c.Parts) for (int v = 0; v < m.V.Count; v++) m.V[v] -= d; for (int i = 1; i < r.B.Count; i++) { r.B[i].Pos -= d; if (r.B[i].Tip is Vector3 t) r.B[i].Tip = t - d; if (r.B[i].Parent == 0) foreach (var k in c.Clips) foreach (var f in k.Frames) f.T[i] += d; } }
        c.Rig = r; return c;
    }
}
