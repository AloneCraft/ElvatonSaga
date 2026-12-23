using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>攻撃の型。Slam 片腕の打ち下ろし、SlamBoth 両手の打ち下ろし、Punch 殴り、Slash 斬り、Thrust 突き、Cast 杖や手の魔法。</summary>
public enum Strike { Slam, SlamBoth, Punch, Slash, Thrust, Cast }
/// <summary>倒れ方。Forward ひざをついて前へ、Back あおむけ、Side ひざから崩れて横へ、Crumble 骨がばらけて崩れ落ちる（骸骨や石の兵。Crumble.cs）。</summary>
public enum Fall { Forward, Back, Side, Crumble }

/// <summary>人型の姿勢を表す数の組。角度は度で X が前かがみ、Y が左向き、Z が右への傾き。長さは、腰と足は脚の長さ、手は腕の長さを 1 とする。</summary>
public sealed class Body
{
    public const int Size = 65; public float[] V = new float[Size];
    Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    public Vector3 Hip { get => G(0); set => S(0, value); }
    public Vector3 HipR { get => G(3); set => S(3, value); }
    public Vector3 Spine { get => G(6); set => S(6, value); }
    public Vector3 Chest { get => G(9); set => S(9, value); }
    public Vector3 Neck { get => G(12); set => S(12, value); }
    public Vector3 Head { get => G(15); set => S(15, value); }
    /// <summary>1 で床に沿って横たわる（浮いた所を床まで下ろす）。</summary>
    public float Down { get => V[18]; set => V[18] = value; }
    public float Jaw { get => V[19]; set => V[19] = value; }
    /// <summary>倒れて床に着いた体が弾む高さ（脚の長さを 1 とする）。</summary>
    public float Hop { get => V[64]; set => V[64] = value; }
    /// <summary>右手・左手の握り（1 でこぶし）。</summary>
    public void Fists(float right, float left) { V[63] = right; V[62] = left; }
    /// <summary>腕（0 が左、1 が右）。X は体の外向き。</summary>
    public struct ArmRef { public Body B; public int O; public Vector3 Hand { get => B.G(O); set => B.S(O, value); } public Vector3 Elbow { get => B.G(O + 3); set => B.S(O + 3, value); } /* 武器の向きと刃の向き（体の外向きが X） */ public Vector3 Aim { get => B.G(O + 6); set => B.S(O + 6, value); } public Vector3 Edge { get => B.G(O + 9); set => B.S(O + 9, value); } public float Shrug { get => B.V[O + 12]; set => B.V[O + 12] = value; } public float Flex { get => B.V[O + 13]; set => B.V[O + 13] = value; } public float Twist { get => B.V[O + 14]; set => B.V[O + 14] = value; } /* 1 で握りこぶし */ public float Fist { get => B.V[O == 20 ? 62 : 63]; set => B.V[O == 20 ? 62 : 63] = value; } }
    public ArmRef L => new() { B = this, O = 20 }; public ArmRef R => new() { B = this, O = 35 };
    /// <summary>足。At は元の位置からのずれ（X は外向き）、Pitch はかかとの上がり、Follow は 1 で足首の力が抜けて、すねに付いていく。</summary>
    public struct FootRef { public Body B; public int O; public Vector3 At { get => B.G(O); set => B.S(O, value); } public float Pitch { get => B.V[O + 3]; set => B.V[O + 3] = value; } public float Yaw { get => B.V[O + 4]; set => B.V[O + 4] = value; } public float Follow { get => B.V[O + 5]; set => B.V[O + 5] = value; } }
    public FootRef FL => new() { B = this, O = 50 }; public FootRef FR => new() { B = this, O = 56 };
    public Body With(Action<Body> f) { var b = new Body { V = (float[])V.Clone() }; f(b); return b; }
    public Body Mirror() { var b = new Body { V = (float[])V.Clone() }; for (int i = 20; i < 35; i++) (b.V[i], b.V[i + 15]) = (b.V[i + 15], b.V[i]); for (int i = 50; i < 56; i++) (b.V[i], b.V[i + 6]) = (b.V[i + 6], b.V[i]); (b.V[62], b.V[63]) = (b.V[63], b.V[62]); b.V[0] *= -1; foreach (int i in new[] { 3, 6, 9, 12, 15 }) { b.V[i + 1] *= -1; b.V[i + 2] *= -1; } return b; }
}

/// <summary>人型の骨組みと 5 つの動き。左半身（+X）の関節の位置を決め、性格の数字を変えて使う。子鬼・剣士・巨人のどれにも使える。</summary>
public sealed class Biped
{
    // ───── 関節（基準の姿勢。腕は少し開いて少し曲げておく） ─────
    public Vector3 Pelvis, Spine, Chest, Neck, Head, Crown, Clav, Shoulder, Elbow, Wrist, Knuckle, Hip, Knee, Ankle, Ball, Toe;
    /// <summary>関節のまわりの体の太さ（半径）。割り当てに使う。0 なら自動。</summary>
    public float RTorso, RArm, RLeg, RHead;
    public Rig Rig = new();

    // ───── 性格 ─────
    /// <summary>重さ。0 が小鬼、0.5 が人、1 が巨人。揺れの大きさと遅れに効く。</summary>
    public float Weight = .5f;
    /// <summary>猫背（度）。形がすでに猫背なら 0 のまま。</summary>
    public float Hunch = 6;
    /// <summary>ひざの曲げ。腰を落とす量（脚の長さの割合）。</summary>
    public float Crouch = .05f;
    /// <summary>足の開き・左足の前出し（脚の長さの割合）。</summary>
    public float Wide = .06f, Stagger = .16f;
    /// <summary>待機の手の位置（肩から、腕の長さを 1 とした向き。X は外向き）と、ひじの向き。</summary>
    public Vector3 HandL = new(.24f, -.90f, .16f), HandR = new(.24f, -.90f, .10f), ElbowL = new(.7f, -.1f, -1), ElbowR = new(.7f, -.1f, -1);
    /// <summary>武器・盾・杖の向き。Grip は基準の姿勢での柄の向きと刃（盾なら表）の向き。持たない手は null。Aim・Edge は待機での向き（X は外向き）。</summary>
    public (Vector3 dir, Vector3 edge)? GripL, GripR; public Vector3 AimL = new(0, 1, .1f), EdgeL = new(.3f, 0, 1), AimR = new(.1f, .55f, .8f), EdgeR = new(0, -.8f, .6f);
    /// <summary>倒れた時に、Edge の向きが上を向くか。盾は true、剣や槍は false。</summary>
    public bool FaceUpL = true, FaceUpR;
    /// <summary>両手持ち。左手を、右手から武器に沿ってこの長さ（m）だけ離れた所に添える。0 なら使わない。</summary>
    public float TwoHand;
    /// <summary>待機の 1 周・歩きの 1 周・攻撃の長さ（秒）。</summary>
    public float IdleSec = 3, Cycle = .8f, AttackSec = 1.0f, HurtSec = .5f, DeathSec = 1.4f;
    /// <summary>ゲームでの移動の速さ（m/秒）。歩幅はこれから決まる。Lift は足を上げる高さ（脚の割合）、Sway は体の横揺れの倍率、Swing は腕の振りの倍率。</summary>
    public float Speed = 3.8f, Lift = .20f, Sway = 1, Swing = 1;
    public Strike Attack = Strike.Slam; public Fall Death = Fall.Forward; public bool Lefty;
    /// <summary>動きの大きさの倍率（攻撃・食らい）。</summary>
    public float Power = 1;
    /// <summary>手のひらの向き（左手。基準の姿勢）。こぶしを握る向きになる。</summary>
    public Vector3 Palm = new(-1, 0, 0);
    /// <summary>尾・翼・触角・髪など、遅れて揺れる物。倒れると床に寝る。</summary>
    public List<Chain> Chains = new(); Hem hem;
    /// <summary>尻尾・あご・飾りなど、ほかの骨を動かす（姿勢, 動きの名前, 0〜1 の時刻, 秒）。あごは Jaw の値も使える。</summary>
    public Action<Pose, string, float, float> Extra;
    /// <summary>攻撃の決めの姿勢を自分で書き換える（待機の姿勢 → 時刻と姿勢の列）。</summary>
    public Func<Body, List<(float t, Body b)>> AttackKeys;
    /// <summary>型が作った決めの姿勢を少しだけ直す（"Attack" か "Death", 時刻, 姿勢）。</summary>
    public Action<string, float, Body> Tune;
    /// <summary>腕を上げたり前へ回したりした時に、鎖骨が付いていく角度（度）。肩の厚い体では 30 ほどにすると、肩とわきの面が伸びない。</summary>
    public float ShoulderLift = 13;
    /// <summary>攻撃で、手足が体から遅れる大きさの倍率。重い敵で打つ瞬間が 0.4 秒より遅くなる時は .5 ほどにする。</summary>
    public float AttackLate = 1;

    /// <summary>長い衣の裾の骨を足す（8 本）。Build の後に呼び、戻り値を衣の部品の Hem へ入れる。top は腰の高さ、low は裾の高さ、rTop・rLow はそこでの衣の半径。裾は床から身長の 5% は上げておく。</summary>
    public Hem Skirt(float top, float low, float rTop, float rLow) { hem = new Hem { Top = top, Low = low, RTop = rTop, RLow = rLow, Leg = RLeg > 0 ? RLeg : Pelvis.Y * .07f }; hem.Bones(Rig); return hem; }

    static Vector3 M(Vector3 v) => v with { X = -v.X };
    /// <summary>身長から人の体つきを作る。shoulder は肩幅、leg は脚の長さの割合、arm は腕の長さの割合、head は頭の高さの割合。できた後で、どの関節も書き換えてよい。</summary>
    public static Biped Human(float h, float shoulder = .25f, float leg = .50f, float arm = .42f, float head = .14f, float hips = .10f)
    {
        float hip = h * leg, neck = h * (1 - head) - h * .02f, sh = neck - h * .035f, t = neck - hip, a = h * arm; var s = new Vector3(h * shoulder * .5f, sh, 0); var up = Vector3.Normalize(new(.42f, -.90f, -.02f)); var fo = Vector3.Normalize(new(.30f, -.93f, .20f)); var e = s + up * a * .44f; var w = e + fo * a * .38f;
        return new Biped { Pelvis = new(0, hip + h * .02f, 0), Spine = new(0, hip + t * .30f, 0), Chest = new(0, hip + t * .60f, 0), Neck = new(0, neck, 0), Head = new(0, neck + h * .035f, h * .008f), Crown = new(0, h, h * .01f), Clav = new(h * .03f, sh + h * .005f, h * .005f), Shoulder = s, Elbow = e, Wrist = w, Knuckle = w + fo * a * .18f, Hip = new(h * hips * .5f, hip, 0), Knee = new(h * hips * .55f, hip * .53f, h * .012f), Ankle = new(h * hips * .6f, h * .045f, -h * .01f), Ball = new(h * hips * .66f, h * .014f, h * .068f), Toe = new(h * hips * .7f, h * .012f, h * .105f), Weight = Math.Clamp((h - .9f) / 1.8f, 0, 1) };
    }
    /// <summary>基準の姿勢の腕を、肩から外へ deg 度開く。Build の前に呼ぶ。わきで腕と胴がくっつき、腕を上げると面が伸びる時に使う。</summary>
    public Biped Spread(float deg) { var q = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, deg * PI / 180); Vector3 R(Vector3 v) => Shoulder + Vector3.Transform(v - Shoulder, q); Elbow = R(Elbow); Wrist = R(Wrist); Knuckle = R(Knuckle); return this; }
    /// <summary>骨を作る。名前は root pelvis spine chest neck head、左右に clav arm fore hand finger thigh shin foot toe（_l・_r）。指と足先は要らなければ省く。</summary>
    public Rig Build(bool fingers = true, bool toes = true) => Rig = Build(fingers, toes, new Rig());
    Rig Build(bool fingers, bool toes, Rig r)
    {
        r.Add("root", null, default); r.Add("pelvis", "root", Pelvis, RTorso * .95f); r.B[^1].Under = 1.9f; r.Add("spine", "pelvis", Spine, RTorso * .9f); r.Add("chest", "spine", Chest, RTorso); r.Add("neck", "chest", Neck, RHead * .7f); r.Add("head", "neck", Head, RHead, Crown);
        foreach (var (x, f) in new (string, Func<Vector3, Vector3>)[] { ("_l", v => v), ("_r", M) })
        {
            r.Add("clav" + x, "chest", f(Clav), RTorso * .35f); r.Add("arm" + x, "clav" + x, f(Shoulder), RArm); r.Add("fore" + x, "arm" + x, f(Elbow), RArm * .92f); r.Add("hand" + x, "fore" + x, f(Wrist), RArm * .9f, fingers ? null : f(Knuckle)); if (fingers) r.Add("finger" + x, "hand" + x, f(Vector3.Lerp(Wrist, Knuckle, .62f)), RArm * .7f, f(Knuckle + (Knuckle - Wrist) * .3f));
            r.Add("thigh" + x, "pelvis", f(Hip), RLeg); r.Add("shin" + x, "thigh" + x, f(Knee), RLeg * .85f); r.Add("foot" + x, "shin" + x, f(Ankle), RLeg * .7f, toes ? null : f(Toe)); if (toes) r.Add("toe" + x, "foot" + x, f(Ball), RLeg * .55f, f(Toe));
        }
        return r;
    }

    /// <summary>関節から作る体の下書き。筒を溶け合わせただけなので、この上へ筋肉・顔・鎧を足す。arm・leg は手足の太さ（半径）、chest は胸の（横, 縦, 前後）の半径。</summary>
    public Shape Draft(float arm, float leg, Vector3 chest, float belly = .8f, float head = 0)
    {
        // 骨の割り当ては太さを見て決める。下書きの太さをそのまま骨へ伝える
        RArm = arm * 1.1f; RLeg = leg * 1.1f; RTorso = (chest.X + chest.Z) * .5f; RHead = head > 0 ? head : Vector3.Distance(Head, Crown) * .5f; if (Rig != null) { var fit = Build(Rig["finger_l"] >= 0, Rig["toe_l"] >= 0, new Rig()); foreach (var q in Rig.B) { int i = fit[q.Name]; if (i >= 0) q.Radius = fit.B[i].Radius; } }
        float k = arm * .8f, hd = head > 0 ? head : Vector3.Distance(Head, Crown) * .5f; var up = (Chest + Neck) / 2; var limb = Shape.Join(k * .5f, Shape.Limb(Shoulder, Elbow, arm * 1.15f, arm * .85f), Shape.Limb(Elbow, Wrist, arm * .95f, arm * .65f), Shape.Limb(Wrist, Vector3.Lerp(Wrist, Knuckle, .8f), arm * .75f, arm * .6f), Shape.Limb(Hip, Knee, leg * 1.2f, leg * .85f), Shape.Limb(Knee, Ankle, leg * .95f, leg * .6f), Shape.Limb(Ankle with { Y = leg * .55f }, Toe with { Y = leg * .38f }, leg * .55f, leg * .38f));
        return Shape.Join(k, Shape.Egg(up, chest), Shape.Egg((Spine + Chest) / 2, new(chest.X * belly, (Chest.Y - Pelvis.Y) * .7f, chest.Z * belly)), Shape.Egg(Pelvis, new(Hip.X + leg * 1.1f, leg * 1.5f, leg * 1.35f)), Shape.Limb(Shoulder, M(Shoulder), arm * 1.1f, arm * 1.1f), Shape.Limb(Neck - new Vector3(0, hd * .4f, 0), Head, hd * .55f, hd * .5f), Shape.Egg(Vector3.Lerp(Head, Crown, .45f), new(hd * .82f, hd * 1.12f, hd * .95f)), limb, limb.Flip());
    }

    // ───── 姿勢を骨の回転へ ─────
    float LegLen => Vector3.Distance(Hip, Knee) + Vector3.Distance(Knee, Ankle); float ArmLen => Vector3.Distance(Shoulder, Elbow) + Vector3.Distance(Elbow, Wrist);
    int I(string n) => Rig[n]; Mesh skin; int[][] touch; static readonly string[] Core = { "pelvis", "spine", "chest", "neck", "head" };
    internal static Quaternion Euler(Vector3 d) { d *= PI / 180; return Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.UnitY, d.Y) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, d.X) * Quaternion.CreateFromAxisAngle(Vector3.UnitZ, d.Z)); }
    static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;
    static Quaternion Basis(Vector3 y, Vector3 n) { y = Vector3.Normalize(y); n = Vector3.Normalize(n - y * Vector3.Dot(n, y)); var z = Vector3.Cross(n, y); return Quaternion.CreateFromRotationMatrix(new(n.X, n.Y, n.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1)); }
    /// <summary>付け根 a から先 t へ 2 本の骨を届かせる。pole は曲がる所が向く側。戻り値は 2 本の世界の向き。</summary>
    internal static (Quaternion, Quaternion, Vector3 mid, Vector3 end) Two(Vector3 r0, Vector3 r1, Vector3 r2, Vector3 a, Vector3 t, Vector3 pole)
    {
        float l1 = Vector3.Distance(r0, r1), l2 = Vector3.Distance(r1, r2), d = Math.Clamp(Vector3.Distance(a, t), Abs(l1 - l2) + .02f * l1, (l1 + l2) * .998f); var u = Nz(t - a, -Vector3.UnitY); var p = Nz(pole - u * Vector3.Dot(pole, u), Vector3.UnitZ); float c = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d), s = Sqrt(Max(0, 1 - c * c)); var mid = a + (u * c + p * s) * l1; var end = a + u * d;
        var n = Vector3.Normalize(Vector3.Cross(u, -p)); var rn = Vector3.Cross(r1 - r0, r2 - r1); return (Quaternion.Normalize(Basis(mid - a, n) * Quaternion.Conjugate(Basis(r1 - r0, rn))), Quaternion.Normalize(Basis(end - mid, n) * Quaternion.Conjugate(Basis(r2 - r1, rn))), mid, end);
    }
    /// <summary>ひじの向きを、腕の付け根がねじれない向き（基準から最短で回した時の向き）から limit 度までに抑える。肩の面がしぼれるのを防ぐ。</summary>
    static Vector3 Ease(Vector3 r0, Vector3 r1, Vector3 r2, Quaternion parent, Vector3 to, Vector3 pole, float limit)
    {
        var u = Nz(to, -Vector3.UnitY); var line = Vector3.Normalize(r2 - r0); var bend = r1 - r0; bend -= line * Vector3.Dot(bend, line); var free = Vector3.Transform(Vector3.Transform(bend, parent), Ik.Aim(Vector3.Transform(line, parent), u)); free = Nz(free - u * Vector3.Dot(free, u), Vector3.UnitZ); var p = Nz(pole - u * Vector3.Dot(pole, u), free);
        float a = Atan2(Vector3.Dot(Vector3.Cross(free, p), u), Vector3.Dot(free, p)), lim = limit * PI / 180; return Abs(a) <= lim ? p : Vector3.Transform(free, Quaternion.CreateFromAxisAngle(u, lim * Tanh(a / lim)));
    }
    sealed class Fix { public float Hip; public float[] Hand = new float[2], Foot = new float[2], Out = new float[2]; public float Chest, Head, Pelvis; }

    /// <summary>姿勢の数から、骨の回転を求める。床にめり込む所は持ち上げ、Down なら床まで下ろす。</summary>
    public Pose Solve(Body b)
    {
        var f = new Fix(); var p = Raw(b, f); if (touch == null) return p; float down = Math.Clamp(b.Down, 0, 1), L = LegLen;
        for (int it = 0; it < (down > 0 ? 14 : 4); it++)
        {
            var w = p.World(); float Low(params string[] bones) { float y = 9; foreach (var n in bones) { int k = I(n); if (k < 0 || touch[k] == null) continue; foreach (int v in touch[k]) y = Min(y, At(v, w)); } return y; }
            float gain = it < 2 ? 1 : .8f; bool moved = false;
            if (down > 0) { float hip = Low("pelvis"), ch = Low("chest", "clav_l", "clav_r"), hd = Low("head"), sp = Low("spine"); float lie = Vector3.Transform(Vector3.UnitZ, w[1].q).Y < 0 ? 1 : -1; float r = Vector3.Distance(Pelvis, Chest) + .3f * Vector3.Distance(Chest, Neck), rh = Vector3.Distance(Neck, Crown); f.Hip -= down * Min(hip, Min(sp, ch + .02f * L)) * gain; if (down > .5f) { f.Chest = Math.Clamp(f.Chest + lie * (ch - Min(hip, sp)) / r * 40 * gain, -28, 28); f.Head = Math.Clamp(f.Head + lie * hd / rh * 45 * gain, -48, 48); } moved = true; }
            else { float c = Low(Core); if (c < -.002f) { f.Hip -= c; moved = true; } }
            for (int s = 0; s < 2; s++)
            {
                string x = s == 0 ? "_l" : "_r"; float hand = Low("hand" + x, "finger" + x, "fore" + x, "held" + x), foot = Low("foot" + x, "toe" + x), shin = Low("shin" + x); float lay = Math.Clamp(down * 2 - 1, 0, 1); if (shin < -.001f) { f.Out[s] -= shin * 2.2f * lay; foot = Min(foot, shin * (1 - lay * .75f)); } else if (foot > 0) foot *= .6f; if (hand < -.001f || down > .5f && hand > .003f) { f.Hand[s] -= hand * gain * (hand > 0 ? down : 1); moved = true; }
                if (foot < -.001f || down > .5f && foot > .003f) { f.Foot[s] -= foot * gain * (foot > 0 ? down : 1); moved = true; }
            }
            if (!moved) break; p = Raw(b, f);
        }
        if (down > 0) { var w = p.World(); float y = 9; foreach (var l in touch) if (l != null) foreach (int v in l) y = Min(y, At(v, w)); if (y < 0) p.T[1] -= new Vector3(0, y, 0); p.T[1] += new Vector3(0, b.Hop * L, 0); } return p;
    }
    float At(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; float y = 0; void A(int i, float s) { if (s > 0) y += s * (w[i].p.Y + Vector3.Transform(skin.V[v] - Rig.B[i].Pos, w[i].q).Y); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return y; }

    Pose Raw(Body b, Fix f)
    {
        var p = new Pose(Rig); float L = LegLen, A = ArmLen; var q = new Quaternion[Rig.B.Count]; Array.Fill(q, Quaternion.Identity); void Set(string n, string parent, Quaternion world) { int i = I(n); if (i < 0) return; q[i] = world; p.R[i] = Quaternion.Normalize(Quaternion.Conjugate(q[I(parent)]) * world); }
        // 胴：親から順に重ねる
        var hipQ = Euler(b.HipR + new Vector3(f.Pelvis, 0, 0)); var hip = Pelvis + b.Hip * L + new Vector3(0, f.Hip, 0);
        var feet = new (Vector3 at, Quaternion q)[2]; for (int s = 0; s < 2; s++)
        {
            feet[s] = Foot(s, (s == 0 ? b.FL : b.FR).Pitch);
        }
        (Vector3, Quaternion) Foot(int s, float pitch)
        {
            var o = s == 0 ? b.FL : b.FR; float sx = s == 0 ? 1 : -1; Vector3 S(Vector3 v) => s == 0 ? v : M(v); var fq = Euler(new(pitch, o.Yaw * sx, 0)); var pivot = S(pitch > 0 ? Ball : Ankle with { Y = 0, Z = Ankle.Z - (Ball.Z - Ankle.Z) * .35f }); pivot.Y = 0; var off = o.At * L; off.X *= sx; return (pivot + off + Vector3.Transform(S(Ankle) - pivot, fq) + new Vector3(0, f.Foot[s], 0), fq);
        }
        // 足が届かない時は腰を下げる
        if (b.Down < .01f) for (int it = 0; it < 4; it++) for (int s = 0; s < 2; s++) { var h = hip + Vector3.Transform((s == 0 ? Hip : M(Hip)) - Pelvis, hipQ); var d = h - feet[s].at; float flat = d.X * d.X + d.Z * d.Z, max = L * .992f; if (flat + d.Y * d.Y > max * max && flat < max * max * .8f) hip.Y -= d.Y - Sqrt(max * max - flat); }
        p.T[1] = hip - Pelvis; Set("pelvis", "root", hipQ); var sq = hipQ * Euler(b.Spine + new Vector3(f.Chest * .5f, 0, 0)); Set("spine", "pelvis", sq); var cq = sq * Euler(b.Chest + new Vector3(f.Chest * .5f, 0, 0)); Set("chest", "spine", cq); var nq = cq * Euler(b.Neck + new Vector3(f.Head * .4f, 0, 0)); Set("neck", "chest", nq); Set("head", "neck", nq * Euler(b.Head + new Vector3(f.Head * .6f, 0, 0)));
        var chest = hip + Vector3.Transform(Spine - Pelvis, hipQ) + Vector3.Transform(Chest - Spine, sq);

        Vector3 grip = default, gripAxis = default, gripEdge = default; for (int k = 0; k < 2; k++)
        {
            int s = 1 - k; var o = s == 0 ? b.L : b.R; float sx = s == 0 ? 1 : -1; string x = s == 0 ? "_l" : "_r"; Vector3 S(Vector3 v) => s == 0 ? v : M(v); var hand = o.Hand; float len = hand.Length(); var dir = hand / Max(len, .01f);
            // 手を上げると、肩も一緒に上がる
            var clq = cq * Quaternion.CreateFromAxisAngle(Vector3.UnitZ, sx * (o.Shrug + ShoulderLift * .91f * Max(0, dir.Y + .1f)) * PI / 180) * Quaternion.CreateFromAxisAngle(Vector3.UnitY, -sx * (9 + ShoulderLift * .54f) * dir.Z * Min(1, len) * PI / 180); var clav = chest + Vector3.Transform(S(Clav) - Chest, cq); Set("clav" + x, "chest", clq); var sh = clav + Vector3.Transform(S(Shoulder - Clav), clq);
            var target = sh + Vector3.Transform(S(hand), cq) * A; var pole = Vector3.Transform(S(o.Elbow), cq); target.Y += f.Hand[s]; if (b.Down > 0) { target.Y = target.Y * (1 - b.Down) + b.Down * Min(target.Y, sh.Y); pole = Vector3.Lerp(pole, new(sx, .05f, 0), b.Down); }
            bool both = TwoHand != 0 && GripR != null && s == 0; var g = both ? (M(GripR.Value.dir), M(GripR.Value.edge)) : s == 0 ? GripL : GripR; Quaternion hq = default, q1 = default, q2 = default; var palm = S(Vector3.Lerp(Wrist, Knuckle, .55f) - Wrist); Vector3 end = default;
            if (g is null) { (q1, q2, _, end) = Reach(target); var axis = Vector3.Normalize(S(Wrist - Elbow)); var hinge = Vector3.Normalize(Vector3.Cross(S(Elbow - Shoulder), S(Wrist - Elbow))); q2 = Quaternion.Normalize(q2 * Quaternion.CreateFromAxisAngle(axis, sx * o.Twist * .5f * PI / 180)); hq = Quaternion.Normalize(q2 * Quaternion.CreateFromAxisAngle(hinge, o.Flex * PI / 180) * Quaternion.CreateFromAxisAngle(axis, sx * o.Twist * .5f * PI / 180)); if (b.Down > 0) { var d = Vector3.Normalize(Vector3.Transform(S(Knuckle - Wrist), hq)); hq = Quaternion.Normalize(Quaternion.Slerp(Quaternion.Identity, Ik.Aim(d, Nz(d with { Y = -.08f }, d)), b.Down) * hq); } /* 倒れたら、手を床に沿わせる */ }
            else
            {
                // 武器は、上体のひねりには付いていき、前かがみにはほとんど付いていかない（切っ先が床を向かない）。倒れたら床に寝かせる
                var fw = Vector3.Transform(Vector3.UnitZ, cq); var turn = Quaternion.Slerp(Quaternion.CreateFromAxisAngle(Vector3.UnitY, Atan2(fw.X, fw.Z) * .4f * (1 - b.Down)), cq, .12f * (1 - b.Down)); var aim = Vector3.Normalize(Vector3.Transform(S(o.Aim), turn)); var edge = Vector3.Transform(S(o.Edge), turn);
                if (b.Down > 0) { var flat = Nz(new(aim.X, 0, aim.Z), new(sx, 0, 0)); aim = Vector3.Normalize(Vector3.Lerp(aim, flat, b.Down)); edge = Vector3.Lerp(edge, (s == 0 ? FaceUpL : FaceUpR) ? Vector3.UnitY : Vector3.Cross(Vector3.UnitY, flat), b.Down); }
                if (both) { aim = gripAxis; edge = gripEdge; } var want = Quaternion.Normalize(Basis(aim, Nz(edge - aim * Vector3.Dot(edge, aim), Abs(aim.X) < .9f ? Vector3.UnitX : Vector3.UnitY)) * Quaternion.Conjugate(Basis(g.Value.Item1, g.Value.Item2))); hq = want;
                for (int it = 0; it < (both ? 4 : 1); it++)
                {
                    if (both) target = grip + gripAxis * TwoHand - Vector3.Transform(palm, hq); (q1, q2, _, end) = Reach(target);
                    // 手首が折れすぎないように、前腕からの曲がりを抑える。余りは武器の向きが譲る
                    var rel = Quaternion.Normalize(Quaternion.Conjugate(q2) * want); var axis = Vector3.Normalize(S(Wrist - Elbow)); var tw = Twist(rel, axis); var sw = Quaternion.Normalize(rel * Quaternion.Conjugate(tw)); if (sw.W < 0) sw = -sw; float an = 2 * Acos(Math.Clamp(sw.W, -1, 1)), lim = (68 + 20 * b.Down) * PI / 180; if (an > lim) sw = Quaternion.Slerp(Quaternion.Identity, sw, lim / an); if (tw.W < 0) tw = -tw; hq = Quaternion.Normalize(q2 * sw * tw); if (it == (both ? 3 : 0)) q2 = Quaternion.Normalize(q2 * Quaternion.Slerp(Quaternion.Identity, tw, .5f));
                }
            }
            (Quaternion, Quaternion, Vector3, Vector3) Reach(Vector3 to) => Two(S(Shoulder), S(Elbow), S(Wrist), sh, to, Ease(S(Shoulder), S(Elbow), S(Wrist), clq, to - sh, pole, 60)); Set("arm" + x, "clav" + x, q1);
            Set("fore" + x, "arm" + x, q2); Set("hand" + x, "fore" + x, hq); Set("finger" + x, "hand" + x, Quaternion.Normalize(hq * Quaternion.CreateFromAxisAngle(Vector3.Normalize(Vector3.Cross(S(Knuckle - Wrist), S(Palm))), o.Fist * 78 * PI / 180))); if (s == 1 && GripR != null) { grip = end + Vector3.Transform(palm, hq); gripAxis = Vector3.Normalize(Vector3.Transform(GripR.Value.dir, hq)); gripEdge = Vector3.Transform(GripR.Value.edge, hq); }
        }
        for (int s = 0; s < 2; s++)
        {
            var o = s == 0 ? b.FL : b.FR; float sx = s == 0 ? 1 : -1; string x = s == 0 ? "_l" : "_r"; Vector3 S(Vector3 v) => s == 0 ? v : M(v); var h = hip + Vector3.Transform(S(Hip) - Pelvis, hipQ); var pole = Vector3.Transform(new(sx * .22f, 0, 1), Quaternion.Slerp(hipQ, Euler(new(0, o.Yaw * sx, 0)), .35f)); if (b.Down > 0 || o.Follow > 0) pole = Vector3.Lerp(pole, Vector3.Transform(new(sx * .5f, 0, 1), hipQ), Max(b.Down, o.Follow));
            // 寝ている時にひざが床へ当たるなら、足先を遠くへやって脚を伸ばす
            var far = feet[s].at - h; far.Y = 0; var at = feet[s].at + Nz(far, -Vector3.UnitZ) * f.Out[s]; var (q1, q2, mid, end) = Two(S(Hip), S(Knee), S(Ankle), h, at, pole); float pitch = o.Pitch;
            // 足首は、甲の側へ 20 度までしか曲がらない。すねが倒れたら、かかとを上げる
            if (b.Down <= 0) for (int it = 0; it < 4; it++) { var d = end - mid; var fwd = Vector3.Transform(Vector3.UnitZ, Euler(new(0, o.Yaw * sx, 0))); float need = Atan2(-Vector3.Dot(d, fwd), -d.Y) * 180 / PI - 20 - pitch; if (need < .2f) break; pitch = Min(pitch + need * .8f, 80); feet[s] = Foot(s, pitch); (q1, q2, mid, end) = Two(S(Hip), S(Knee), S(Ankle), h, feet[s].at, pole); } Set("thigh" + x, "pelvis", q1); Set("shin" + x, "thigh" + x, q2); var limp = Quaternion.Normalize(q2 * Quaternion.CreateFromAxisAngle(Vector3.UnitX, (48 - 30 * Vector3.Transform(Vector3.UnitZ, hipQ).Y) * PI / 180)); // うつぶせなら甲を床へ寝かせる
            var fq = Quaternion.Slerp(feet[s].q, limp, Math.Clamp(o.Follow, 0, 1)); Set("foot" + x, "shin" + x, fq); Set("toe" + x, "foot" + x, Quaternion.Normalize(fq * Quaternion.CreateFromAxisAngle(Vector3.UnitX, -Min(Max(0, pitch) * .95f, 50) * (1 - o.Follow) * (1 - .8f * Sdf.Smooth(.02f, .10f, o.At.Y)) * PI / 180)));
        }
        return p;
    }
    static Quaternion Twist(Quaternion q, Vector3 axis) { float d = q.X * axis.X + q.Y * axis.Y + q.Z * axis.Z; var t = new Quaternion(axis * d, q.W); return t.LengthSquared() < 1e-10f ? Quaternion.Identity : Quaternion.Normalize(t); }

    // ───── 動き ─────
    // 体の場所ごとの遅れ（秒）。腰から先へ順に伝わる
    static readonly (int from, int to, float lag)[] Lags = { (0, 6, 0), (6, 9, .010f), (9, 12, .022f), (12, 15, .034f), (15, 18, .046f), (18, 20, .02f), (20, 23, .030f), (23, 26, .024f), (26, 32, .042f), (32, 33, .024f), (33, 35, .055f), (35, 38, .030f), (38, 41, .024f), (41, 47, .042f), (47, 48, .024f), (48, 50, .055f), (50, 62, 0), (62, 64, .03f), (64, 65, 0) };
    float LagK => .6f + .9f * Weight;
    Body Late(Func<float, Body> at, float t, float fade = 1) { var r = new Body(); foreach (var g in Lags.GroupBy(x => x.lag)) { var b = at(t - g.Key * LagK * fade); foreach (var (a, e, _) in g) Array.Copy(b.V, a, r.V, a, e - a); } return r; }

    Body Stand() { var b = new Body { Hip = new(0, -Crouch, 0), Spine = new(Hunch * .4f, 0, 0), Chest = new(Hunch * .6f, 0, 0), Neck = new(-Hunch * .35f, 0, 0), Head = new(-Hunch * .45f, 0, 0) }; var (l, r) = (b.L, b.R); l.Hand = HandL; l.Elbow = ElbowL; l.Aim = AimL; l.Edge = EdgeL; r.Hand = HandR; r.Elbow = ElbowR; r.Aim = AimR; r.Edge = EdgeR; var (fl, fr) = (b.FL, b.FR); fl.At = new(Wide, 0, Stagger * .5f); fr.At = new(Wide, 0, -Stagger * .5f); fl.Yaw = 8; fr.Yaw = 16; return b; }
    Body Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, m = .6f + .6f * Weight, br = Sin(w + .6f), sl = Sin(w - .3f), s2 = Sin(2 * w + .5f); var b = Stand();
        b.Hip += new Vector3(.020f * sl * Sway, -.008f + .009f * br, .006f * Sin(w + 1.6f)) * m; b.HipR += new Vector3(.8f * br, 1.4f * sl, -1.5f * sl) * m; b.Spine += new Vector3(-1.3f * br, 1.2f * Sin(w - .6f), 1.2f * sl) * m; b.Chest += new Vector3(-2.2f * br, 1.6f * Sin(w - .8f), 1.0f * sl) * m; b.Neck += new Vector3(1.2f * br, 1.5f * Sin(w - 1.1f), 0) * m; b.Head += new Vector3(1.6f * br + .7f * s2, 4.0f * Sin(w - 1.4f), 1.6f * sl) * m; b.Jaw = .25f + .25f * br;
        for (int s = 0; s < 2; s++) { var a = s == 0 ? b.L : b.R; float x = s == 0 ? 1 : -1; a.Hand += new Vector3(.018f * br + x * .012f * sl, .012f * br, .022f * Sin(w - .9f + s * .5f)) * m; a.Shrug = 2.6f * br * m; a.Flex = 3 * Sin(w - 1.2f + s); a.Aim += new Vector3(.02f * Sin(w - 1), .03f * br, .02f * sl) * m; } return b;
    }
    /// <summary>歩き。足の裏が付いている間は、決めた速さで真っすぐ後ろへ流れる。</summary>
    Body Walk(float t)
    {
        float L = LegLen, ph = t / Cycle, m = .55f + .65f * Weight, duty = Math.Clamp(1.12f * L / (Speed * Cycle), .30f, .62f), span = Math.Min(Speed * Cycle * duty / L, 1.15f), w = 2 * PI * ph, bump = Min(duty * .5f, .15f), run = Math.Clamp((.55f - duty) / .2f, 0, 1), roll = 1.1f - .45f * Weight, jolt = Cos(2 * w - 4 * PI * bump - 1.5f) + .35f * Sin(4 * w - 8 * PI * bump - 2.4f); /* 足が着いた衝撃が、少し遅れて武器の先へ届く */ var b = Stand();
        for (int s = 0; s < 2; s++)
        {
            var o = s == 0 ? b.FL : b.FR; float u = ph + s * .5f; u -= Floor(u); float z, y = 0, pitch;
            if (u < duty) { float k = u / duty; z = span * (.5f - k); pitch = -9 * (1 - Sdf.Smooth(0, .22f, k)) + 34 * roll * Sdf.Smooth(.55f, 1, k); }
            else { float k = (u - duty) / (1 - duty), v = -span * (1 - duty) / duty, k2 = k * k, k3 = k2 * k; z = -.5f * span * (2 * k3 - 3 * k2 + 1) + v * (k3 - 2 * k2 + k) + .5f * span * (3 * k2 - 2 * k3) + v * (k3 - k2); y = Lift * Pow(Sin(PI * Pow(k, .85f)), .75f); /* 離れたらすぐ上げる。遅いと、下を向いた足先が前へこすれる */ pitch = roll * (34 + 18 * Sdf.Smooth(0, .25f, k)) - (52 * roll + 9) * Sdf.Smooth(.25f, .92f, k); }
            o.At = new(Wide * .35f, y, z + .02f); o.Pitch = pitch; o.Yaw = 5;
            // 腕は反対の脚と一緒に振る
            float f = -Cos(w + s * PI - .25f) * Swing * m; if (Shield) f *= s == 0 ? .40f : .75f; /* 盾は前に構えたまま運ぶ */ var a = s == 0 ? b.L : b.R; a.Hand += new Vector3(.05f + .03f * Abs(f), .06f + .10f * Max(0, f) + .03f * Max(0, -f), .40f * f + .06f); a.Flex = 14 * f; a.Shrug = 3 * f + 4 * Cos(2 * w - 4 * PI * bump); a.Aim = Tip(a.Aim + new Vector3(0, .12f * f, -.05f * f), 5 * jolt, 2.5f * jolt); a.Edge = Tip(a.Edge, 5 * jolt, 2.5f * jolt);
        }
        float side = Cos(w - 2 * PI * duty * .5f) * Sway, fore = Cos(w), drop = Cos(2 * w - 4 * PI * bump), late = Cos(2 * w - 4 * PI * bump - .8f);
        b.Hip += new Vector3(.055f * side * m, -.045f - .02f * run - (.026f + .022f * Weight) * drop, .02f + .012f * Sin(2 * w)); b.HipR += new Vector3(5 + 4 * run + 2.0f * late, -11 * fore, -4.5f * side * m); b.Spine += new Vector3(3 + 2.5f * late * m, 8 * fore, 5 * side * m); b.Chest += new Vector3(3 + 3.0f * late * m, 13 * fore, 5.5f * side * m); b.Neck += new Vector3(-4 - 2 * late * m, -5 * fore, -3 * side * m); b.Head += new Vector3(-6 - 2.5f * late * m, -5 * fore, -3.5f * side * m); b.Jaw = .5f + .3f * late; return b;
    }

    /// <summary>武器の向きを、後ろへ back 度・体の外へ side 度倒す。</summary>
    static Vector3 Tip(Vector3 v, float back, float side) => Vector3.Transform(v, Euler(new(-back, 0, -side)));
    bool Shield => GripL != null && TwoHand == 0;
    /// <summary>攻撃の決めの姿勢。右手で打つ形で書き、Lefty なら左右を入れ替える。</summary>
    List<(float, Body)> Strikes(Body o)
    {
        float P = Power; var k = new List<(float, Body)> { (0, o) }; void Key(float t, Action<Body> f) => k.Add((t, o.With(f)));
        void Torso(Body b, Vector3 hip, Vector3 hr, Vector3 sp, Vector3 ch, Vector3 nk, Vector3 hd) { b.Hip += hip * P; b.HipR += hr * P; b.Spine += sp * P; b.Chest += ch * P; b.Neck += nk * P; b.Head += hd * P; }
        void Feet(Body b, float lz, float lp, float rz, float rp, float up = 0) { var (l, r) = (b.FL, b.FR); l.At += new Vector3(0, up, lz); l.Pitch += lp; r.At += new Vector3(0, 0, rz); r.Pitch += rp; }
        void Arm(Body.ArmRef a, Vector3 hand, Vector3? elbow = null, Vector3? aim = null, Vector3? edge = null, float flex = 0, float shrug = 0) { a.Hand = hand; if (elbow is Vector3 e) a.Elbow = e; if (aim is Vector3 v) a.Aim = Vector3.Normalize(v); if (edge is Vector3 g) a.Edge = Vector3.Normalize(g); a.Flex = flex; a.Shrug = shrug; } float T = AttackSec;
        // 打たない左手。上体が倒れても、腰の横に残す（体と一緒に回すと、後ろへ高く跳ね上がる）
        void Off(Body b, Vector3 hand, Vector3? elbow = null, float flex = 0) => Arm(b.L, Level(b, hand), elbow is Vector3 e ? Level(b, e) : null, flex: flex);
        // 盾を持つ左手。後ろへ振ると盾が水平に跳ね上がるので、打つ間も体の左前に残し、表を外へ開くだけにする
        void Guard(Body b, float open, float high = 0) { if (!Shield) return; var l = b.L; l.Hand = Vector3.Lerp(Vector3.Lerp(HandL, new(.20f, -.14f, .80f), high), new(.62f, -.62f, .34f), open); l.Hand = Level(b, l.Hand); l.Elbow = Level(b, ElbowL); l.Aim = Vector3.Lerp(AimL, new(-.10f, 1, .04f), high); l.Edge = Vector3.Normalize(Vector3.Lerp(EdgeL, new(.80f, 0, .60f), open)); }
        switch (Attack)
        {
            case Strike.Slam:
            case Strike.SlamBoth:
                bool two = Attack == Strike.SlamBoth; float o1 = two ? 0 : 1; void Up(Body b, Vector3 hand, Vector3 elbow, Vector3 aim, Vector3 edge, float flex, float shrug, Vector3 off, float fist) { Arm(b.R, hand, elbow, aim, edge, flex, shrug); if (two) { Arm(b.L, hand, elbow, aim, edge, flex, shrug); b.Fists(fist, fist); } else { Off(b, off, new(.8f, 0, -.8f)); b.Fists(fist, fist * .6f); } }
                Key(.09f, b => { Torso(b, new(-.01f * o1, -.06f, -.05f), new(4, -10 * o1, 0), new(3, -8 * o1, 0), new(2, -8 * o1, 0), new(-3, 6, 0), new(-3, 8, 0)); Up(b, new(.54f, -.16f, .40f), new(1, -.3f, -.5f), new(.2f, .8f, .5f), new(0, -.5f, .8f), 6, 5, new(.44f, -.66f, .26f), .5f); });
                Key(.165f, b => { Torso(b, new(-.04f * o1, -.03f, -.10f), new(-4, -18 * o1, 3 * o1), new(-4, -9 * o1, 3 * o1), new(-7, -11 * o1, 5 * o1), new(5, 10, -2), new(6, 12, -2)); Feet(b, .02f, -6, 0, 2); Up(b, new(.56f, .46f, .22f), new(1, -.2f, .0f), new(.2f, .75f, -.4f), new(0, .5f, .8f), -6, 8, new(.46f, -.50f, .46f), 1); });
                Key(.285f, b => { Torso(b, new(-.05f * o1, .01f, -.13f), new(-9, -23 * o1, 4 * o1), new(-9, -9 * o1, 5 * o1), new(-13, -13 * o1, 7 * o1), new(9, 12, -4), new(12, 15, -3)); Feet(b, .04f, -10, 0, 4); Up(b, new(.42f, .80f, -.08f), new(1, .1f, .25f), new(.1f, .45f, -.9f), new(0, .9f, .45f), -18, 9, new(.48f, -.40f, .55f), 1); });
                Key(.328f, b => { Torso(b, new(0, -.02f, .05f), new(8, -2 * o1, 0), new(6, 0, 0), new(6, 2 * o1, 0), default, new(2, 0, 0)); Feet(b, .10f, -4, 0, 14); Up(b, new(.12f, .52f, .80f), new(1, -.2f, -.1f), new(0, .8f, .6f), new(0, -.6f, .8f), -10, 2, new(.50f, -.52f, .22f), 1); });
                Key(.375f, b => { Torso(b, new(.03f * o1, -.20f, .16f), new(24, 14 * o1, 0), new(17, 9 * o1, 0), new(16, 10 * o1, 0), new(-14, -8, 0), new(-20, -10, 0)); Feet(b, .12f, 0, 0, 30); Up(b, new(-.02f, .0f, .93f), new(1, -.2f, -.5f), new(-.05f, -.25f, .95f), new(0, -.95f, -.25f), 12, -4, new(.44f, -.62f, -.14f), 1); });
                Key(.45f, b => { Torso(b, new(.03f * o1, -.27f, .17f), new(28, 17 * o1, 0), new(21, 11 * o1, 0), new(22, 12 * o1, 0), new(-6, -8, 0), new(-6, -10, 0)); Feet(b, .12f, 0, 0, 34); Up(b, new(-.05f, -.05f, .90f), new(1, -.2f, -.5f), new(-.08f, -.32f, .92f), new(0, -.92f, -.3f), 18, 6, new(.48f, -.56f, -.20f), 1); });
                Key(.53f, b => { Torso(b, new(.03f * o1, -.25f, .165f), new(27, 16 * o1, 0), new(19, 10 * o1, 0), new(19, 11 * o1, 0), new(-10, -8, 0), new(-12, -10, 0)); Feet(b, .12f, 0, 0, 32); Up(b, new(-.03f, -.08f, .90f), new(1, -.2f, -.5f), new(-.08f, -.30f, .92f), new(0, -.92f, -.3f), 16, 2, new(.46f, -.58f, -.14f), 1); });
                Key(.66f, b => { Torso(b, new(.02f * o1, -.16f, .10f), new(16, 10 * o1, 0), new(11, 6 * o1, 0), new(11, 6 * o1, 0), new(-6, -5, 0), new(-8, -6, 0)); Feet(b, .10f, 0, 0, 18); Up(b, new(.16f, -.36f, .72f), new(1, -.2f, -.7f), new(0, .1f, 1), new(0, -1, .1f), 8, 0, new(.42f, -.66f, .04f), .6f); });
                Key(.84f * T, b => { Torso(b, new(0, -.03f, .02f), new(1, 1 * o1, 0), new(-2, 1 * o1, 0), new(-3, 0, 0), default, new(1, 0, 0)); Feet(b, .02f, 0, 0, 3); }); break;
            case Strike.Punch:
                Key(.10f, b => { b.Fists(1, .7f); Torso(b, new(-.01f, -.05f, -.04f), new(3, -14, 0), new(2, -10, 0), new(2, -10, 0), new(0, 12, 0), new(0, 12, 0)); Arm(b.R, new(.42f, -.42f, .15f), new(.8f, -.3f, -1), flex: 0); Off(b, new(.18f, -.25f, .62f), new(1, -.6f, -.2f)); });
                Key(.23f, b => { b.Fists(1, .7f); Torso(b, new(-.03f, -.06f, -.12f), new(-3, -26, 2), new(-2, -14, 2), new(-3, -18, 3), new(2, 20, 0), new(2, 22, 0)); Feet(b, .02f, -8, 0, 4); Arm(b.R, new(.46f, -.10f, -.28f), new(.8f, .1f, -1), flex: -6, shrug: 6); Off(b, new(.05f, -.05f, .80f), new(1, -.6f, -.2f)); });
                Key(.29f, b => { b.Fists(1, .7f); Torso(b, new(0, -.07f, .05f), new(8, 2, 0), new(5, 4, 0), new(5, 6, 0), new(-3, -2, 0), new(-3, -3, 0)); Feet(b, .12f, -4, 0, 18); Arm(b.R, new(.20f, -.05f, .42f), new(1, .0f, -.6f)); Off(b, new(.20f, -.30f, .45f)); });
                Key(.335f, b => { b.Fists(1, .7f); Torso(b, new(.02f, -.11f, .17f), new(14, 24, 0), new(8, 15, 0), new(8, 20, 0), new(-9, -18, 0), new(-10, -22, 0)); Feet(b, .16f, 0, 0, 34); Arm(b.R, Level(b, new(-.28f, .02f, .97f)), new(1, -.1f, -.2f), flex: 0, shrug: 4); Off(b, new(.48f, -.45f, -.20f), new(.8f, 0, -1)); });
                Key(.42f, b => { b.Fists(1, .7f); Torso(b, new(.02f, -.13f, .19f), new(16, 30, 0), new(9, 18, 0), new(9, 23, 0), new(-9, -20, 0), new(-10, -24, 0)); Feet(b, .16f, 0, 0, 38); Arm(b.R, Level(b, new(-.42f, -.04f, .88f)), new(1, -.1f, -.2f)); Off(b, new(.50f, -.42f, -.28f), new(.8f, 0, -1)); });
                Key(.56f, b => { b.Fists(1, .7f); Torso(b, new(.01f, -.09f, .12f), new(9, 16, 0), new(5, 9, 0), new(4, 10, 0), new(-4, -8, 0), new(-4, -10, 0)); Feet(b, .14f, 0, 0, 22); Arm(b.R, new(-.02f, -.42f, .66f), new(1, -.2f, -.6f)); Off(b, new(.36f, -.62f, .02f)); });
                Key(.80f * T, b => { Torso(b, new(0, -.02f, 0), new(-1, -2, 0), new(-1, -1, 0), new(-1, -2, 0), default, default); Feet(b, .02f, 0, 0, 2); }); break;
            case Strike.Slash:
                Key(.10f, b => { Torso(b, new(-.01f, -.05f, -.04f), new(3, -10, 0), new(2, -8, 0), new(2, -8, 0), new(0, 8, 0), new(0, 10, 0)); Arm(b.R, new(.48f, -.12f, .30f), new(1, -.4f, -.6f), new(.25f, .95f, .1f), new(0, -.1f, 1)); Guard(b, 0, .45f); });
                Key(.262f, b => { Torso(b, new(-.04f, -.02f, -.10f), new(-6, -24, 3), new(-5, -13, 3), new(-7, -17, 4), new(5, 18, 0), new(6, 20, 0)); Feet(b, .07f, -14, 0, 4, .075f); Arm(b.R, new(.40f, .52f, -.10f), new(1, .0f, .1f), new(.30f, .55f, -.80f), new(.1f, .85f, .5f), shrug: 6); Off(b, new(.30f, -.20f, .70f), new(1, -.6f, -.2f)); Guard(b, 0, 1); });
                Key(.305f, b => { Torso(b, new(0, -.05f, .09f), new(6, -4, 0), new(5, 0, 0), new(5, 2, 0), new(-2, 2, 0), new(-2, 2, 0)); Feet(b, .23f, -8, 0, 16, .030f); Arm(b.R, new(.26f, .38f, .74f), new(1, -.2f, -.1f), new(.35f, .80f, .45f), new(-.1f, -.45f, .9f)); Off(b, new(.40f, -.35f, .35f)); Guard(b, .15f, .7f); });
                Key(.35f, b => { Torso(b, new(.02f, -.14f, .22f), new(15, 18, 0), new(10, 12, 0), new(10, 15, 0), new(-9, -14, 0), new(-10, -16, 0)); Feet(b, .27f, 0, 0, 32); Arm(b.R, new(-.22f, .12f, .92f), new(1, -.2f, -.3f), new(-.35f, -.05f, .93f), new(-.75f, -.65f, -.2f)); Off(b, new(.55f, -.50f, -.15f), new(.8f, 0, -1)); Guard(b, .75f); });
                Key(.425f, b => { Torso(b, new(.03f, -.19f, .25f), new(18, 30, 0), new(12, 17, 0), new(12, 22, 0), new(-9, -18, 0), new(-10, -20, 0)); Feet(b, .27f, 0, 0, 38); Arm(b.R, new(-.62f, -.52f, .50f), new(1, .0f, -.2f), new(-.85f, -.42f, .20f), new(-.45f, -.60f, -.7f)); Off(b, new(.60f, -.45f, -.30f), new(.8f, 0, -1)); Guard(b, 1); if (Shield) { /* 振り抜くと剣が盾を貫くので、体の前の低い所で止める */ var r = b.R; r.Hand = new(-.36f, -.50f, .64f); r.Aim = new(-.42f, -.72f, .55f); } });
                Key(.55f, b => { Torso(b, new(.02f, -.12f, .16f), new(11, 20, 0), new(7, 11, 0), new(6, 13, 0), new(-5, -10, 0), new(-5, -12, 0)); Feet(b, .27f, 0, 0, 24); Arm(b.R, new(-.50f, -.62f, .48f), new(1, -.1f, -.4f), new(-.75f, -.15f, .60f), new(-.35f, -.90f, -.3f)); Off(b, new(.40f, -.65f, 0)); Guard(b, .7f); if (Shield) { var r = b.R; r.Hand = new(.10f, -.60f, .52f); r.Aim = new(.02f, -.10f, 1); r.Edge = new(-.2f, -1, -.1f); } });
                Key(.80f * T, b => { Torso(b, new(0, -.02f, .01f), new(0, 2, 0), new(-1, 1, 0), new(-1, 1, 0), default, default); Feet(b, .02f, 0, 0, 2); var r = b.R; r.Hand = Vector3.Lerp(r.Hand, new(.10f, -.55f, .60f), .35f); Guard(b, .1f); });
                { /* 踏み出した足は、すらせずに持ち上げて戻す */ var (t0, a) = k[^2]; var (t1, z) = k[^1]; var m = new Body(); for (int i = 0; i < Body.Size; i++) m.V[i] = (a.V[i] + z.V[i]) * .5f; var fl = m.FL; fl.At += new Vector3(0, .055f, .02f); fl.Pitch += 12; k.Insert(k.Count - 1, ((t0 + t1) * .5f, m)); } break;
            case Strike.Thrust:
                Key(.10f, b => { Torso(b, new(-.01f, -.06f, -.05f), new(3, -14, 0), new(2, -8, 0), new(2, -8, 0), new(0, 10, 0), new(0, 12, 0)); Arm(b.R, new(.35f, -.50f, .08f), new(.6f, .1f, -1), new(-.05f, .15f, 1), new(0, -1, .1f)); Guard(b, 0, .3f); });
                Key(.23f, b => { Torso(b, new(-.02f, -.10f, -.14f), new(2, -26, 0), new(1, -13, 0), new(1, -16, 0), new(0, 20, 0), new(0, 22, 0)); Feet(b, .02f, -6, 0, 2); Arm(b.R, new(.34f, -.34f, -.42f), new(.6f, .3f, -1), new(-.05f, .06f, 1), new(0, -1, .05f)); Off(b, new(.12f, -.15f, .75f), new(1, -.6f, -.2f)); Guard(b, 0, .8f); });
                Key(.335f, b => { Torso(b, new(.01f, -.16f, .22f), new(15, 20, 0), new(8, 12, 0), new(7, 17, 0), new(-8, -16, 0), new(-9, -20, 0)); Feet(b, .24f, 0, 0, 34); Arm(b.R, Level(b, new(-.22f, -.08f, .97f)), new(1, -.3f, -.2f), new(-.03f, .02f, 1), new(0, -1, 0)); Off(b, new(.50f, -.50f, -.25f), new(.8f, 0, -1)); Guard(b, .75f); });
                Key(.42f, b => { Torso(b, new(.01f, -.17f, .24f), new(16, 24, 0), new(9, 14, 0), new(8, 19, 0), new(-8, -17, 0), new(-9, -21, 0)); Feet(b, .24f, 0, 0, 38); Arm(b.R, Level(b, new(-.28f, -.12f, .95f)), new(1, -.3f, -.2f), new(-.04f, .0f, 1), new(0, -1, 0)); Off(b, new(.52f, -.48f, -.30f), new(.8f, 0, -1)); Guard(b, .9f); });
                Key(.56f, b => { Torso(b, new(0, -.10f, .12f), new(8, 8, 0), new(4, 4, 0), new(4, 4, 0), new(-3, -4, 0), new(-3, -6, 0)); Feet(b, .20f, 0, 0, 20); Arm(b.R, Level(b, new(.16f, -.38f, .46f)), new(.8f, 0, -1), new(-.03f, .15f, 1), new(0, -1, .1f)); Off(b, new(.36f, -.62f, .05f)); Guard(b, .5f); });
                Key(.80f * T, b => { Torso(b, new(0, -.02f, 0), new(0, -2, 0), default, default, default, default); Feet(b, .03f, 0, 0, 2); Guard(b, .1f); }); break;
            case Strike.Cast:
                Key(.10f, b => { Torso(b, new(0, -.05f, -.03f), new(5, 0, 0), new(5, 0, 0), new(6, 0, 0), new(2, 0, 0), new(4, 0, 0)); Arm(b.R, new(.10f, -.42f, .48f), new(1, -.6f, -.3f), new(0, 1, .15f), new(0, -.15f, 1)); Arm(b.L, new(.05f, -.42f, .48f), new(1, -.6f, -.3f)); });
                Key(.23f, b => { Torso(b, new(0, -.09f, -.07f), new(9, -8, 0), new(9, -4, 0), new(10, -5, 0), new(4, 6, 0), new(8, 6, 0)); Arm(b.R, new(.06f, -.28f, .42f), new(1, -.5f, -.3f), new(.05f, .97f, -.22f), new(0, .2f, 1), shrug: 8); Arm(b.L, new(-.06f, -.30f, .42f), new(1, -.5f, -.3f), flex: 25, shrug: 8); });
                Key(.345f, b => { Torso(b, new(0, .01f, .11f), new(-3, 6, 0), new(-6, 4, 0), new(-9, 5, 0), new(-3, -3, 0), new(-6, -4, 0)); Feet(b, .06f, 0, 0, 16); Arm(b.R, new(.14f, .38f, .80f), new(1, -.4f, -.2f), new(0, .92f, .40f), new(0, -.4f, .92f), shrug: 4); Arm(b.L, new(.12f, .16f, .90f), new(1, -.5f, -.2f), flex: -38); });
                Key(.50f, b => { Torso(b, new(0, .01f, .12f), new(-3, 7, 0), new(-7, 4, 0), new(-10, 6, 0), new(-3, -4, 0), new(-5, -5, 0)); Feet(b, .06f, 0, 0, 18); Arm(b.R, new(.16f, .42f, .78f), new(1, -.4f, -.2f), new(0, .90f, .44f), new(0, -.44f, .9f), shrug: 4); Arm(b.L, new(.16f, .19f, .88f), new(1, -.5f, -.2f), flex: -42); });
                Key(.64f, b => { Torso(b, new(0, -.03f, .05f), new(3, 2, 0), new(2, 0, 0), new(3, 0, 0), default, default); Arm(b.R, new(.18f, -.30f, .62f), new(1, -.4f, -.5f), new(0, 1, .2f), new(0, -.2f, 1)); Arm(b.L, new(.24f, -.45f, .50f), flex: -8); }); break;
        }
        k.Add((T, o)); return k;
    }
    // 前かがみの分だけ手を起こす。突きや殴りが床へ向かわないようにする
    static Vector3 Level(Body b, Vector3 h) => Vector3.Transform(h, Quaternion.CreateFromAxisAngle(Vector3.UnitX, -.85f * (b.HipR.X + b.Spine.X + b.Chest.X) * PI / 180));
    List<(float, Body)> Hurts(Body o)
    {
        float P = Power * (1.15f - .22f * Weight), T = HurtSec, back = .17f + .06f * Weight; var k = new List<(float, Body)> { (0, o) };
        // 持ち物のある手：上体と一緒に後ろへ下がり、武器の先は 2 こまほど遅れて後ろと外へ振れる（tip）。上体の回転にそのまま乗せると、手が前へ残って、見えない手すりをつかんだ形になる
        void Held(Body b, Body.ArmRef a, float tip, float wide) { a.Hand = Vector3.Lerp(a.Hand, Level(b, a.Hand), .9f) + new Vector3(wide, .35f * wide, -.10f * Abs(wide)); a.Aim = Tip(a.Aim, 34 * tip, 17 * tip); a.Edge = Tip(a.Edge, 34 * tip, 17 * tip); }
        // a 上体、hd 頭、al・ar 左右の腕（高さも時刻もそろえない）、step 右足を後ろへ引いて受け止める
        void Key(float t, float a, float hd, float al, float ar, float step, float lift = 0, float tip = 0) => k.Add((t * T / .5f, o.With(b => { b.Hip += new Vector3(-.03f, -.09f * Abs(a), -.16f) * a * P; b.HipR += new Vector3(-9, 10, 3) * a * P; b.Spine += new Vector3(-12, 8, 4) * a * P; b.Chest += new Vector3(-15, 9, 5) * a * P; b.Neck += new Vector3(-6, -5, 3) * hd * P; b.Head += new Vector3(-13, -10, 6) * hd * P; b.Jaw += .8f * Max(0, a); var (l, r) = (b.L, b.R); if (GripR != null) { Held(b, r, P * tip, .34f * ar); Held(b, l, .55f * P * tip, .24f * al); } else { l.Hand += new Vector3(.24f, .12f, .20f) * al; r.Hand += new Vector3(.30f, .34f, .16f) * ar; } l.Shrug += 6 * al; r.Shrug += 9 * ar; l.Flex += 22 * al; r.Flex += 14 * ar; var (fl, fr) = (b.FL, b.FR); fl.Pitch -= 10 * Max(0, a); fr.At += new Vector3(.03f * step, lift, -back * step); })));
        Key(.033f, .74f, -.5f, .10f, .40f, .35f, .05f, -.18f); Key(.085f, 1, .55f, .45f, .95f, 1, 0, .55f); Key(.145f, .80f, 1.15f, 1, 1.05f, 1, 0, 1); Key(.22f, .34f, .75f, .85f, .55f, 1, 0, .62f); Key(.31f, -.14f, .05f, .30f, .05f, .55f, .05f, -.28f); Key(.40f, .05f, -.10f, -.05f, .0f, .02f, 0, .10f); k.Add((T, o)); return k;
    }
    List<(float t, Body b)> Tuned(string name, List<(float t, Body b)> k) { if (Tune != null) k = k.Select((q, i) => i == 0 ? q : (q.t, q.b.With(b => Tune(name, q.t, b)))).ToList(); return k; }
    List<(float, Body)> Deaths(Body o)
    {
        float s = DeathSec / 1.4f, H = Pelvis.Y / LegLen, kn = Vector3.Distance(Knee, Ankle) / LegLen; var k = new List<(float, Body)> { (0, o) }; void Key(float t, Action<Body> f) => k.Add((t * s, o.With(f)));
        void Limp(Body b, float a) { b.Neck *= 1 - a; b.Head *= 1 - a; b.Spine *= 1 - a; b.Chest *= 1 - a; var (l, r) = (b.L, b.R); l.Flex = r.Flex = 22 * a; }
        void Legs(Body b, Vector3 l, Vector3 r, float fol, float yaw = 0) { var (x, y) = (b.FL, b.FR); x.At = l; y.At = r; x.Follow = y.Follow = fol; x.Pitch = y.Pitch = 0; x.Yaw += yaw; y.Yaw += yaw; } void Hands(Body b, Vector3 l, Vector3 r) { var (x, y) = (b.L, b.R); x.Hand = l; y.Hand = r; }
        Key(.10f, b => { b.Hip += new Vector3(-.02f, -.06f, -.10f); b.HipR += new Vector3(-6, 6, 2); b.Spine += new Vector3(-9, 6, 3); b.Chest += new Vector3(-12, 7, 4); b.Head += new Vector3(-10, -8, 5); Hands(b, new(.45f, -.60f, .45f), new(.50f, -.60f, .35f)); });
        if (Death == Fall.Back)
        {
            Key(.34f, b => { b.Hip += new Vector3(-.03f, -.20f, -.26f); b.HipR = new(-22, 8, 4); b.Spine = new(-6, 4, 2); b.Chest = new(-4, 4, 3); b.Head = new(16, -4, 4); Hands(b, new(.55f, -.15f, .55f), new(.60f, -.05f, .50f)); Legs(b, new(Wide, .02f, .12f), new(Wide + .03f, 0, -.22f), 0); });
            Key(.62f, b => { b.Hip = new(-.04f, -.74f, -.42f); b.HipR = new(-62, 9, 3); b.Spine = new(4, 2, 2); b.Chest = new(8, 2, 2); b.Head = new(24, -4, 6); b.Down = .15f; Hands(b, new(.80f, .05f, .40f), new(.85f, .10f, .35f)); Legs(b, new(Wide + .04f, .10f, .22f), new(Wide + .06f, .02f, .10f), .35f); });
            Key(.80f, b => { Limp(b, 1); b.Hip = new(-.04f, -H + .1f, -.44f); b.HipR = new(-90, 10, 0); b.Head = new(-8, 12, 6); b.Down = 1; Hands(b, new(.90f, .15f, -.1f), new(.95f, .05f, -.1f)); Legs(b, new(Wide + .10f, .10f, .42f), new(Wide + .14f, 0, .46f), .9f); });
            Key(1.02f, b => { Limp(b, 1); b.Hip = new(-.04f, -H + .1f, -.44f); b.HipR = new(-89, 10, 0); b.Head = new(0, 32, 8); b.Down = 1; Hands(b, new(.86f, -.10f, -.1f), new(.90f, -.28f, -.1f)); Legs(b, new(Wide + .16f, 0, .46f), new(Wide + .22f, 0, .48f), 1); });
        }
        else
        {
            bool side = Death is Fall.Side or Fall.Crumble;
            Key(.36f, b => { b.Hip += new Vector3(.02f, -(1 - kn) * .72f, .02f); b.HipR = new(4, 2, -2); b.Spine = new(10, 0, -3); b.Chest = new(14, -4, -3); b.Head = new(22, 4, 4); Hands(b, new(.42f, -.82f, .30f), new(.45f, -.80f, .30f)); Legs(b, new(Wide + .02f, .02f, -.22f), new(Wide + .05f, .02f, -.40f), .35f); });
            Key(.54f, b => { b.Hip = new(.02f, -(1 - kn) * 1.02f, .02f); b.HipR = new(side ? 6 : 16, side ? -12 : 2, side ? -22 : -2); b.Spine = new(16, 0, side ? -14 : -3); b.Chest = new(18, -4, side ? -14 : -3); b.Head = new(26, 4, side ? -16 : 6); Hands(b, new(.40f, -.86f, .18f), new(.42f, -.86f, .18f)); Legs(b, new(Wide + .03f, .02f, -kn * 1.0f), new(Wide + .07f, .02f, -kn * 1.08f), 1); });
            if (side)
            {
                Key(.80f, b => { Limp(b, 1); b.Hip = new(.22f, -H + .2f, -.02f); b.HipR = new(6, -30, -84); b.Spine = new(8, 0, 0); b.Chest = new(6, 0, 0); b.Head = new(12, 0, -14); b.Down = 1; Hands(b, new(.35f, -.55f, .62f), new(.05f, -.45f, .75f)); Legs(b, new(-.1f, .02f, -.42f), new(-.50f, .05f, -.25f), 1); });
                Key(1.04f, b => { Limp(b, 1); b.Hip = new(.22f, -H + .2f, -.02f); b.HipR = new(14, -32, -90); b.Spine = new(8, 0, 0); b.Chest = new(10, 0, 0); b.Head = new(16, 6, -10); b.Down = 1; Hands(b, new(.30f, -.50f, .70f), new(.00f, -.35f, .80f)); Legs(b, new(-.12f, 0, -.44f), new(-.55f, 0, -.22f), 1); });
            }
            else
            {
                Key(.80f, b => { Limp(b, 1); b.Hip = new(.02f, -H + .2f, -.20f); b.HipR = new(84, 6, 0); b.Head = new(-14, 26, 0); b.Down = 1; Hands(b, new(.74f, -.40f, .25f), new(.80f, -.30f, .25f)); Legs(b, new(Wide + .04f, .05f, -1.02f), new(Wide + .12f, .02f, -1.05f), 1); });
                Key(1.02f, b => { Limp(b, 1); b.Hip = new(.02f, -H + .2f, -.20f); b.HipR = new(88, 6, 0); b.Head = new(-4, 48, 0); b.Down = 1; Hands(b, new(.64f, -.72f, .06f), new(.78f, -.56f, .06f)); Legs(b, new(Wide + .06f, 0, -1.08f), new(Wide + .16f, 0, -1.10f), 1); });
            }
        }
        // 体が床を打った後、少し弾んで沈む
        { var (t0, a) = k[^2]; var (t1, z) = k[^1]; var m = new Body(); for (int i = 0; i < Body.Size; i++) m.V[i] = a.V[i] + (z.V[i] - a.V[i]) * .6f; m.Down = 1; m.Hop = .035f; m.Head += new Vector3(Death == Fall.Back ? 9 : -9, 0, 0); k.Insert(k.Count - 1, (t0 + (t1 - t0) * .42f, m)); }
        k.Add((1.12f * s, k[^1].Item2)); k.Add((DeathSec, k[^1].Item2)); return k;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig rig, Mesh mesh)
    {
        // 動きの型の見比べ用：環境変数 MF_STRIKE・MF_FALL で差し替える
        if (Enum.TryParse(Environment.GetEnvironmentVariable("MF_STRIKE"), out Strike st)) Attack = st; if (Enum.TryParse(Environment.GetEnvironmentVariable("MF_FALL"), out Fall fa)) Death = fa;
        Rig = rig; skin = mesh; touch = Extremes(rig, mesh, Dynamics.Solid(rig, mesh, Chains)); var still = Late(Idle, 0); if (Lefty) still = still.Mirror();
        Clip Do(string n, float sec, bool loop, Func<float, Body> at) => Par(name, n, sec, loop, at);
        Clip Act(string n, float sec, List<(float, Body)> keys, float late = 1) { if (Lefty) keys = keys.Select(k => (k.Item1, k.Item2.Mirror())).ToList(); var at = MonsterForge.Track.Of(keys.Select(k => (k.Item1, k.Item2.V))); Body tr(float t) => new() { V = at(t) }; return Do(n, sec, false, t => Late(x => tr(Max(0, x)), t, late * Math.Clamp((sec - t) / .18f, 0, 1))); }
        var all = new List<Clip> { Do("Idle", IdleSec, true, t => Late(Idle, t)), Do("Walk", Cycle, true, t => Late(Walk, t)), Act("Attack", AttackSec, Tuned("Attack", AttackKeys?.Invoke(still) ?? Strikes(still)), AttackLate), Act("Hurt", HurtSec, Hurts(still), .4f), Act("Death", DeathSec, Tuned("Death", Deaths(still))) };
        if (Chains.Count > 0 || hem != null) new Dynamics(rig, mesh).Run(all, Chains, hem); if (Death == Fall.Crumble) Loose.Run(rig, mesh, all[4]); return all;
    }
    /// <summary>Fall.Crumble の時の、ばらけ方。</summary>
    public Crumble Loose = new();
    Clip Par(string name, string n, float sec, bool loop, Func<float, Body> at)
    {
        int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; Parallel.For(0, c + 1, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => { float t = (loop && i == c ? 0 : i) / 30f * (sec * 30 / c); var b = at(t); fr[i] = Solve(b); if (Rig["jaw"] is int j && j >= 0) fr[i].Rot(j, Vector3.UnitX, b.Jaw * 22 * PI / 180); }); for (int i = 0; i <= c; i++) Extra?.Invoke(fr[i], n, loop && i == c ? 0 : i / (float)c, i / 30f); return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() };
    }
    // 床に当たりうる点。骨ごとに、いろいろな向きでいちばん外の点を選んでおく
    internal static int[][] Extremes(Rig rig, Mesh skin, bool[] use)
    {
        var by = Enumerable.Range(0, skin.V.Count).Where(v => use[v]).GroupBy(v => skin.J[v].a).ToDictionary(g => g.Key, g => g.ToArray()); var dirs = new List<Vector3>(); for (int i = 0; i < 90; i++) { float y = 1 - 2 * (i + .5f) / 90, r = Sqrt(1 - y * y), a = i * 2.39996f; dirs.Add(new(Cos(a) * r, y, Sin(a) * r)); }
        return Enumerable.Range(0, rig.B.Count).Select(b => by.TryGetValue(b, out var l) ? dirs.Select(d => l.MaxBy(v => Vector3.Dot(skin.V[v], d))).Distinct().ToArray() : null).ToArray();
    }
}
