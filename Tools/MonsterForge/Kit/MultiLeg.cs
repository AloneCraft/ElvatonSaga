using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>虫の攻撃。Gore 頭を下げて突進し角ですくい上げる、Toss 身を起こし角を振り下ろしてからはね上げる、Bite 踏み込んであごで挟む、Tail はさみで押さえて尾を頭越しに突く、Pounce 前脚を上げて飛びかかる、Crash 反って前へ倒れこむ、Dive 腹を前へ曲げて針で刺す（飛ぶ虫）。</summary>
public enum Sting { Gore, Toss, Bite, Tail, Pounce, Crash, Dive }
/// <summary>倒れ方。Flip 横へ転がって裏返り脚を縮める、Side 脚がくずれて横倒し、Slump 腹ばいにつぶれる。</summary>
public enum Husk { Flip, Side, Slump }

/// <summary>脚の多い虫の姿勢を表す数の組。長さは m、角度は度（X がおじぎ、Y が左向き、Z が右への傾き）。</summary>
public sealed class BugAct
{
    public const int Size = 34; public float[] V = new float[Size]; Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); }
    public Vector3 Head { get => G(6); set => S(6, value); }
    /// <summary>腹の回転。X が正で先が上がり、負で下から前へ曲がる。</summary>
    public Vector3 Abd { get => G(9); set => S(9, value); }
    /// <summary>あご・羽の殻・はさみの開き（0〜1）。Fold は飛ぶ羽の止まり具合（1 で止まる）。</summary>
    public float Jaw { get => V[12]; set => V[12] = value; } public float Shell { get => V[13]; set => V[13] = value; } public float Grip { get => V[14]; set => V[14] = value; } public float Fold { get => V[15]; set => V[15] = value; }
    /// <summary>脚の縮み（0 で立ち、1 で腹の上に丸める）と、体の重さを床へ預ける割合。</summary>
    public float Curl { get => V[16]; set => V[16] = value; } public float Limp { get => V[17]; set => V[17] = value; }
    /// <summary>前脚を動かす量（X は外へ）、床から離して体に付ける割合、右だけ余分に上げる割合。</summary>
    public Vector3 Fore { get => G(18); set => S(18, value); } public float Free { get => V[21]; set => V[21] = value; } public float Right { get => V[22]; set => V[22] = value; }
    /// <summary>はさみの腕を動かす量（X は外へ）。</summary>
    public Vector3 Arm { get => G(23); set => S(23, value); }
    /// <summary>尾の付け根側と先側の、1 節ごとの曲げ（正で頭の方へ倒れる）と、横振り。</summary>
    public float TailBase { get => V[26]; set => V[26] = value; } public float TailTip { get => V[27]; set => V[27] = value; } public float TailYaw { get => V[28]; set => V[28] = value; }
    /// <summary>床から浮かせる高さ。Drag は足を付けたまま引きずる前後の量（戻りは踏みかえる）。</summary>
    public float Air { get => V[29]; set => V[29] = value; } public float Drag { get => V[30]; set => V[30] = value; }
    /// <summary>脚を縮める途中の震え。</summary>
    public float Twitch { get => V[31]; set => V[31] = value; }
    /// <summary>いちばん後ろの脚の、ひざを外と下へ開く割合（0〜1）。体を起こした時に、ももが殻へ入るのを防ぐ。</summary>
    public float Splay { get => V[32]; set => V[32] = value; }
    public BugAct With(Action<BugAct> f) { var a = new BugAct { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>6 本・8 本の脚を持つ虫の 5 つの動き。足は床に置いたまま体が動き、届かなくなると 3 本ずつ踏みかえる。骨の名前：body（胸）、head、abd（腹）、jaw または jaw_l・jaw_r、shell_l・shell_r（羽の殻）、tail0〜（尾）、wing_l*・wing_r*（飛ぶ羽）。無い骨は飛ばす。</summary>
public sealed class MultiLeg
{
    public Sting Attack = Sting.Bite; public Husk Death = Husk.Flip; public bool Fly;
    /// <summary>重さ（0 が軽く素早い、1 が重く鈍い）。攻撃で前へ出る長さ（m。0.5 まで）。</summary>
    public float Weight = .4f, Reach = .4f;
    /// <summary>Cycle は歩きの 1 周の秒、Steps はその中で脚を運ぶ回数（小さい虫は 2）。Speed はゲームでの速さ。</summary>
    public float IdleSec = 3, Cycle = .5333f, AttackSec = 1, HurtSec = .5f, DeathSec = 1.5f, Speed = 3.8f, Lift = .10f; public int Steps = 2;
    /// <summary>歩幅の上限（m）。前後の脚のすねが歩きでぶつかる時に下げる。</summary>
    public float Span = 9;
    /// <summary>待機で体を沈める深さ（m）、浮く高さ、待機で前脚を上げて探る強さ（0〜1）。</summary>
    public float Low = .02f, Hover = .4f, Probe = 0;
    /// <summary>頭を上下に振れる倍率（角の長い敵は小さく）。脚を縮めた時の開き（1 が普通、小さいほど内へ）。羽ばたく角度。</summary>
    public float Nod = 1, Curled = 1, Flap = 38; /// <summary>縮めた脚を腹の上へ寝かせる割合（0 で脚先が立ち、1 で平たく折りたたむ）。脚の長い虫は 1 にしないと、倒れても高く突っ張って見える。</summary>
    public float Press = 0; public string Wings = "wing_l* wing_r*";
    public List<Chain> Chains = new(); /// <summary>攻撃の決めの姿勢を自分で書く。渡されるのは待機の最初の姿勢。</summary>
    public Func<BugAct, List<(float t, BugAct a)>> AttackKeys; /// <summary>できた姿勢の数を直す（動きの名前、秒、姿勢）。</summary>
    public Action<string, float, BugAct> Tune;

    sealed class Leg { public string Name; public int Hip, Knee, Foot, Side; public float Phase; public bool Fore; public Vector3 H, K, A, F; public float L1, L2, Mid; }
    readonly List<Leg> L = new(), arms = new(); Rig rig; Mesh skin; int body, head, abd; int[] tail, wing, solid, trunk; float High, Len, Back, sag, hind; Dynamics floor; BugAct still;

    // ───── 骨 ─────
    /// <summary>左右 1 組の脚。hip 付け根、knee ひざ、ankle 足首、tip つま先を左（X が正）で書く。骨は thigh_名前l・shin_・foot_ と右の ～r。foot を false にすると 2 本で済み、ankle は使わない。phase は順番（0〜1。右は半分ずれる）。</summary>
    public void Legs(Rig r, string name, string parent, Vector3 hip, Vector3 knee, Vector3 ankle, Vector3 tip, float radius, float phase, bool fore = false, bool foot = true, float split = .5f) => Pair(L, r, name, parent, hip, knee, foot ? ankle : tip, tip, radius, phase, fore, split, "thigh_", "shin_", foot ? "foot_" : null);
    /// <summary>左右 1 組のはさみの腕。骨は arm_l・fore_l・hand_l と右の ～r。指は nip_l・nip_r を hand_ の子に足す。</summary>
    public void Pincers(Rig r, string parent, Vector3 shoulder, Vector3 elbow, Vector3 wrist, Vector3 tip, float radius) => Pair(arms, r, "", parent, shoulder, elbow, wrist, tip, radius, 0, false, 0, "arm_", "fore_", "hand_");
    static void Pair(List<Leg> to, Rig r, string name, string parent, Vector3 h, Vector3 k, Vector3 a, Vector3 f, float rad, float phase, bool fore, float split, string n1, string n2, string n3)
    {
        foreach (int s in new[] { 1, -1 })
        {
            Vector3 X(Vector3 v) => v with { X = v.X * s }; string x = name + (s > 0 ? "l" : "r"); int i = r.Add(n1 + x, parent, X(h), rad); r.B[^1].Loose = true; r.Add(n2 + x, n1 + x, X(k), rad * .8f, n3 == null ? X(f) : null); if (n3 != null) r.Add(n3 + x, n2 + x, X(a), rad * .7f, X(f));
            to.Add(new Leg { Name = x, Hip = i, Knee = i + 1, Foot = n3 == null ? -1 : i + 2, Side = s, Phase = phase + (s > 0 ? 0 : split), Fore = fore, H = X(h), K = X(k), A = X(a), F = X(f), L1 = Vector3.Distance(h, k), L2 = Vector3.Distance(k, a) });
        }
    }
    /// <summary>1 つの部品を全部の脚へ写す。形は原点から +Y へ長さ len、背（ひざの出る側）を +Z にして作る。seg は thigh・shin・foot（腕は arm・fore・hand）。only は脚の名前の頭文字（空なら全部）。Piece.Copies へ入れる。</summary>
    public List<Copy> On(string seg, float len, string only = "")
    {
        var res = new List<Copy>(); foreach (var l in seg is "arm" or "fore" or "hand" ? arms : L)
        {
            if (only != "" && !only.Contains(l.Name[0])) continue; bool one = seg is "thigh" or "arm", two = seg is "shin" or "fore"; var (a, b) = one ? (l.H, l.K) : two ? (l.K, l.A) : (l.A, l.F); var back = one || two ? l.K - (l.H + l.A) / 2 : Vector3.UnitY; res.Add(new Copy { At = a, Q = Shape.Frame(b - a, back), Scale = Vector3.Distance(a, b) / len, Mirror = l.Side < 0, Bone = seg + "_" + l.Name });
        }
        return res;
    }

    // ───── 姿勢 ─────
    static Quaternion Euler(Vector3 d) => Biped.Euler(d);
    static Quaternion Euler(float x, float y, float z) => Biped.Euler(new(x, y, z));
    static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;
    /// <summary>骨 y と、曲がる軸 n から向きを作る。</summary>
    static Quaternion Basis(Vector3 y, Vector3 n) { y = Vector3.Normalize(y); n = Vector3.Normalize(n - y * Vector3.Dot(n, y)); var z = Vector3.Cross(n, y); return Quaternion.CreateFromRotationMatrix(new(n.X, n.Y, n.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1)); }
    static Quaternion Turned(Vector3 d0, Vector3 n0, Vector3 d1, Vector3 n1) => Quaternion.Normalize(Basis(d1, n1) * Quaternion.Conjugate(Basis(d0, n0)));

    /// <summary>feet はつま先を置く所、droop はつま先を下へ垂らす割合（脚ごと）。</summary>
    Pose Solve(BugAct a, Vector3[] feet, float[] droop, float beat, bool dying)
    {
        var p = new Pose(rig); void Set(int b, Quaternion q) { if (b >= 0) p.R[b] = q; }
        p.T[body] = a.Move + new Vector3(0, a.Air, 0); p.R[body] = Euler(a.Turn); if (dying) p.R[body] = Quaternion.Normalize(p.R[body] * Euler(sag * Sdf.Smooth(.2f, 1, a.Limp), 0, 0)); Set(head, Euler(a.Head)); Set(abd, Euler(a.Abd)); Set(rig["jaw"], Euler(a.Jaw * 28, 0, 0));
        foreach (int s in new[] { 1, -1 }) { string x = s > 0 ? "_l" : "_r"; Set(rig["jaw" + x], Euler(0, s * a.Jaw * 30, 0)); Set(rig["shell" + x], Euler(a.Shell * 30, -s * a.Shell * 42, -s * a.Shell * 14)); Set(rig["nip" + x], Euler(0, s * a.Grip * 34, 0)); }
        for (int i = 0; i < tail.Length; i++) { float k = tail.Length < 2 ? 0 : i / (tail.Length - 1f); p.R[tail[i]] = Euler(a.TailBase + (a.TailTip - a.TailBase) * k, a.TailYaw / tail.Length, 0); }
        foreach (int b in wing) { bool root = !wing.Contains(rig.B[b].Parent); float s = rig.B[b].Name.Contains("_r") ? -1 : 1, hind = rig.B[b].Name.Contains('b') ? .9f : 0; if (root) p.R[b] = Euler(0, s * -34 * a.Fold, s * ((1 - a.Fold) * Flap * Sin(beat - hind) + 12 * a.Fold)); }
        // 腹や角が床へ入る時は、胴だけを上げる。全身を上げると、付いていた足まで床から浮く
        var w = p.World(); { float sunk = 0; foreach (int v in trunk) sunk = Min(sunk, At(v, w)); if (sunk < 0) { p.T[body] += new Vector3(0, -sunk, 0); w = p.World(); } }
        for (int i = 0; i < L.Count; i++)
        {
            var l = L[i]; var (pp, pq) = w[rig.B[l.Hip].Parent]; var hip = pp + Vector3.Transform(l.H - rig.B[rig.B[l.Hip].Parent].Pos, pq); Vector3 Carry(Vector3 v) => hip + Vector3.Transform(v - l.H, pq);
            var tip = feet[i]; if (Fly) tip = Carry(l.F + new Vector3(0, 0, -a.Turn.X * .0035f * l.L2)); if (l.Fore && a.Free > 0 && a.Right * l.Side < 1) { float up = l.Side < 0 ? 1 + a.Right : 1 - a.Right; var o = a.Fore * up; tip = Vector3.Lerp(tip, Carry(l.F + new Vector3(o.X * l.Side, o.Y, o.Z)), a.Free); if (!Fly) tip.Y = Max(tip.Y, l.F.Y); }
            var toe = l.F - l.A; var fq = toe.LengthSquared() < 1e-8f ? Quaternion.Identity : Ik.Aim(toe, toe + new Vector3(0, -droop[i] * toe.Length() * 1.6f, 0)); if (Fly) fq = Quaternion.Normalize(pq * fq);
            Grip(p, l, hip, tip - Vector3.Transform(toe, fq), pq, .5f, a.Curl, fq, i, a.Twitch, l.H.Z < hind ? a.Splay : 0);
        }
        foreach (var l in arms) { var (pp, pq) = w[rig.B[l.Hip].Parent]; var hip = pp + Vector3.Transform(l.H - rig.B[rig.B[l.Hip].Parent].Pos, pq); var o = a.Arm; Grip(p, l, hip, hip + Vector3.Transform(l.A - l.H + new Vector3(o.X * l.Side, o.Y, o.Z), pq), pq, 1, 0, Quaternion.Normalize(pq * Euler(-o.Y * 40, -l.Side * o.X * 30, 0)), 0, 0); }
        if (!dying && !Fly) foreach (var l in arms) floor.Floor(p, l.Foot >= 0 ? new[] { l.Hip, l.Knee, l.Foot } : new[] { l.Hip, l.Knee }, false);
        // 床の当たり。力が抜けた体は、いちばん低い点が床に付くまで下ろす。倒れる時は胴だけで高さを決め、床へ入った脚は 1 本ずつ持ち上げる（脚で体を押し上げると、宙に浮いて見える）
        w = p.World(); float low = 1e9f; foreach (int v in dying ? trunk : solid) low = Min(low, At(v, w)); float limp = Math.Clamp(a.Limp, 0, 1); p.T[0] = new(0, low < 0 ? -low : limp > 0 ? -(low - Max(0, a.Air)) * limp : 0, 0);
        if (dying) { LayTail(p, limp); if (limp > 0) foreach (int b in wing) LayWing(p, b, limp); if (a.Limp + a.Curl > 0 || a.Move != still.Move) Legal(p); } return p;
    }
    /// <summary>倒れた胴が釣り合う前後の傾き。背や腹の丸い所 1 か所だけで立つと宙に浮いて見えるので、重心がいちばん低くなるまで、頭か尻を床へ落とす。</summary>
    float Sag(BugAct a)
    {
        sag = 0; float best = 1e9f, at = 0; for (int d = 0; d <= 40; d++) { sag = d - 20; var w = Solve(a, L.Select(l => l.F).ToArray(), new float[L.Count], 0, true).World(); float low = 1e9f, mid = 0; int n = 0; foreach (int v in trunk) { float y = At(v, w); low = Min(low, y); if (skin.J[v].a != head) { mid += y; n++; } } float h = mid / Math.Max(1, n) - low; if (h < best) { best = h; at = sag; } }
        return at;
    }
    /// <summary>床へ入った脚・腕・羽・尾を、付け根から回して持ち上げる。</summary>
    void Legal(Pose p) { foreach (var l in L.Concat(arms)) floor.Floor(p, l.Foot >= 0 ? new[] { l.Hip, l.Knee, l.Foot } : new[] { l.Hip, l.Knee }, false); foreach (int b in wing) floor.Floor(p, new[] { b }, false); if (tail.Length > 0) floor.Floor(p, tail, false); }
    /// <summary>力の抜けた羽を、体の横の床へ倒す。真下を向いたままだと、床から持ち上げる向きが決まらない。</summary>
    void LayWing(Pose p, int i, float k)
    {
        var b = rig.B[i]; if (wing.Contains(b.Parent)) return; var w = p.World(); var (x, q) = w[i]; var now = Vector3.Transform((b.Tip ?? b.Pos + (b.Pos - rig.B[body].Pos)) - b.Pos, q); float len = now.Length(); var h = now with { Y = 0 }; if (h.Length() < .35f * len) h += Vector3.Transform(new Vector3(b.Name.Contains("_r") ? -1 : 1, 0, -.4f), w[body].q) with { Y = 0 } * len; float dy = Math.Clamp((.02f - x.Y) / len, -.85f, .3f);
        var d = Nz(h, Vector3.UnitX) * Sqrt(1 - dy * dy) + new Vector3(0, dy, 0); p.R[i] = Quaternion.Normalize(Quaternion.Conjugate(w[b.Parent].q) * Quaternion.Slerp(q, Quaternion.Normalize(Ik.Aim(now, d) * q), Min(1, k * 1.5f)));
    }
    /// <summary>力の抜けた尾を、体の後ろの床へ、横へ曲がった形に寝かせる。巻いたままだと、裏返った体が尾の上に乗って浮く。</summary>
    void LayTail(Pose p, float k)
    {
        if (tail.Length == 0 || k <= 0) return; var w = p.World(); var (pp, pq) = w[rig.B[tail[0]].Parent]; var x = w[tail[0]].p; var h = Nz(Vector3.Transform(-Vector3.UnitZ, pq) with { Y = 0 }, -Vector3.UnitZ);
        for (int i = 0; i < tail.Length; i++)
        {
            var b = rig.B[tail[i]]; var rest = (i + 1 < tail.Length ? rig.B[tail[i + 1]].Pos : b.Tip ?? b.Pos + new Vector3(0, 0, -.05f)) - b.Pos; float len = rest.Length(), dy = Math.Clamp((Max(b.Radius, .01f) * 1.1f - x.Y) / len, -.85f, .3f); var d = Vector3.Transform(h, Quaternion.CreateFromAxisAngle(Vector3.UnitY, (8 + 17 * i) * PI / 180)) * Sqrt(1 - dy * dy) + new Vector3(0, dy, 0);
            var to = Quaternion.Normalize(Ik.Aim(Vector3.Transform(rest, pq), d) * pq); var q = Quaternion.Slerp(w[tail[i]].q, to, k); p.R[tail[i]] = Quaternion.Normalize(Quaternion.Conjugate(pq) * q); pq = q; x += Vector3.Transform(rest, q);
        }
    }
    /// <summary>付け根 hip から足首 to へ 2 本の骨を届かせる。curl の分だけ、死んだ虫の縮んだ形へ寄せる。</summary>
    void Grip(Pose p, Leg l, Vector3 hip, Vector3 to, Quaternion pq, float follow, float curl, Quaternion fq, int id, float twitch, float splay = 0)
    {
        Vector3 rel = l.A - l.H, d1 = l.K - l.H, d2 = l.A - l.K, bend = d1 - Vector3.Normalize(rel) * Vector3.Dot(d1, Vector3.Normalize(rel)); bend = Vector3.Transform(Nz(bend, Vector3.UnitY), Quaternion.Slerp(Quaternion.Identity, pq, follow)); bend = Vector3.Transform(bend, Quaternion.Slerp(Quaternion.Identity, Ik.Aim(Vector3.Transform(rel, Quaternion.Slerp(Quaternion.Identity, pq, follow)), Nz(to - hip, rel)), .8f)); if (splay > 0) bend = Nz(Vector3.Lerp(bend, Vector3.Transform(new Vector3(l.Side, -.25f, 0), pq), splay), bend);
        var (q1, q2, _, _) = Biped.Two(l.H, l.K, l.A, hip, to, bend); q1 = Quaternion.Normalize(Quaternion.Conjugate(pq) * q1); q2 = Quaternion.Normalize(Quaternion.Conjugate(pq) * q2); var q3 = Quaternion.Normalize(Quaternion.Conjugate(pq) * fq);
        if (curl > 0)
        {
            // 体から見た縮んだ形：ももは外と腹側へ、すねは内へ折れ、つま先は体の方へ巻く。1 本ずつ形と時間を変えて、そろわないようにする。下になった側の脚は、重みで外へ垂れて床に付く
            float j(int k) => Sin(id * 2.4f + k * 1.7f + 1); float Lie(float a, float b) => a + (b - a) * Press; var o = Nz(rel with { Y = 0 }, Vector3.UnitX * l.Side); o = Nz(o + new Vector3(0, 0, .16f * j(1)), o); var dn = -Vector3.UnitY; float c = Curled * (Death == Husk.Side && !Fly ? .5f : 1), tw = twitch * j(4) * .16f, sink = Death == Husk.Flip && !Fly ? Sdf.Smooth(.05f, .45f, -Vector3.Transform(o, pq).Y) : 0;
            var c1 = Nz(o * (.80f * c + .10f * j(2)) + dn * (Lie(.36f, .12f) + .6f * (1 - Min(1, c)) + Lie(.20f, .08f) * j(3) + tw), dn); var c2 = Nz(-o * (.80f + .14f * j(5) + tw) + dn * (Lie(.34f, .03f) + Lie(.16f, .07f) * j(6)), dn); var c3 = Nz(-o * Lie(.25f, .7f) + dn * (Lie(-.60f, -.12f) + Lie(.3f, .1f) * j(7)), dn); c1 = Nz(Vector3.Lerp(c1, Nz(o + dn * .10f, o), sink), c1); c2 = Nz(Vector3.Lerp(c2, Nz(-o * .45f + dn * .75f, dn), .8f * sink), c2); var n0 = Vector3.Cross(d1, d2); var n1 = Vector3.Cross(c1, c2); if (n1.LengthSquared() < 1e-4f) n1 = n0;
            float k = Math.Clamp(curl * 1.55f - .55f * (.5f + .5f * j(8)), 0, 1); q1 = Quaternion.Slerp(q1, Turned(d1, n0, c1, n1), k); q2 = Quaternion.Slerp(q2, Turned(d2, n0, c2, n1), k); if (l.Foot >= 0) q3 = Quaternion.Slerp(q3, Turned(l.F - l.A, n0, c3, n1), k);
        }
        p.R[l.Hip] = Quaternion.Normalize(q1); p.R[l.Knee] = Quaternion.Normalize(Quaternion.Conjugate(q1) * q2); if (l.Foot >= 0) p.R[l.Foot] = Quaternion.Normalize(Quaternion.Conjugate(q2) * q3);
    }
    float At(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; float s = 0; void A(int i, float x) { if (x > 0) s += x * (w[i].p.Y + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q).Y); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }

    // ───── 足の運び ─────
    float span, duty;
    /// <summary>脚ごとに届く前後の範囲を調べ、全部の脚が同じ速さで床を押せる歩幅を決める。</summary>
    void Stride()
    {
        float cyc = Cycle / Steps; span = Span; foreach (var l in L) { bool Ok(float z) { float d = (l.A + new Vector3(0, Low, z) - l.H).Length(); return d < .975f * (l.L1 + l.L2) && d > 1.15f * Abs(l.L1 - l.L2); } float a = 0, b = 0; while (a > -.8f && Ok(a - .01f)) a -= .01f; while (b < .8f && Ok(b + .01f)) b += .01f; float r = Min(b - a, Speed * cyc * .60f); span = Min(span, r); l.Mid = (a + b) / 2; }
        foreach (var l in L) l.Mid = Math.Clamp(l.Mid, -.35f * span, .35f * span) * .8f; duty = Math.Clamp(span / (Speed * cyc), .34f, .60f);
    }
    /// <summary>1 歩の中の足の位置。床に付いている間は、進む速さで真っすぐ後ろへ流す。</summary>
    (float z, float y, float droop) Step(float u)
    {
        u -= Floor(u); if (u < duty) return (span * (.5f - u / duty), 0, 0); float g = (u - duty) / (1 - duty), v = -span * (1 - duty) / duty, g2 = g * g, g3 = g2 * g; return (-.5f * span * (2 * g3 - 3 * g2 + 1) + v * (g3 - 2 * g2 + g) + .5f * span * (3 * g2 - 2 * g3) + v * (g3 - g2), Lift * Pow(Sin(PI * g), .9f), Sin(PI * g));
    }
    /// <summary>くり返さない動きの足。体が離れたら、3 本ずつの組で先回りして踏みかえる。終わりには元の場所へ戻る。</summary>
    (Vector3[][] at, float[][] droop) Plan(BugAct[] acts)
    {
        int n = acts.Length, k = L.Count, dur = (int)Round(3 + 2 * Weight); var at = new Vector3[n][]; var dr = new float[n][]; var pos = L.Select(l => l.F).ToArray(); var from = (Vector3[])pos.Clone(); var to = (Vector3[])pos.Clone(); int[] start = { -99, -99 }; var c = rig.B[body].Pos; int Group(int i) => L[i].Phase - Floor(L[i].Phase) < .5f ? 0 : 1;
        Vector3 Want(int f, int i) { var a = acts[Math.Clamp(f, 0, n - 1)]; var o = L[i].F - c with { Y = 0 }; return c with { Y = 0 } + Vector3.Transform(o, Quaternion.CreateFromAxisAngle(Vector3.UnitY, a.Turn.Y * .8f * PI / 180)) + new Vector3(a.Move.X, 0, a.Move.Z); }
        for (int f = 0; f < n; f++)
        {
            at[f] = new Vector3[k]; dr[f] = new float[k]; float drag = f == 0 ? 0 : Min(0, acts[f].Drag - acts[f - 1].Drag); bool Busy(int g) => f >= start[g] && f < start[g] + dur;
            for (int g = 0; g < 2; g++)
            {
                if (f > 0 && !Busy(g) && !Busy(1 - g) && acts[f].Curl < .1f) { bool home = f >= n - 3 - 2 * dur; float far = 0; for (int i = 0; i < k; i++) if (Group(i) == g) far = Max(far, Vector3.Distance(pos[i], home ? L[i].F : Want(f + 2, i))); if (far > (home ? .004f : .24f * Len)) { start[g] = f; for (int i = 0; i < k; i++) if (Group(i) == g) { from[i] = pos[i]; to[i] = home ? L[i].F : Want(f + dur + 1, i); } } }
                bool go = Busy(g); float u = go ? (f - start[g] + 1f) / dur : 0; for (int i = 0; i < k; i++) { if (Group(i) != g) continue; float up = 0; if (go) { pos[i] = Vector3.Lerp(from[i], to[i], u * u * (3 - 2 * u)); up = Sin(PI * u); dr[f][i] = up; } else pos[i].Z += drag; at[f][i] = pos[i] + new Vector3(0, up * Min(Lift, .5f * Vector3.Distance(from[i], to[i]) + .02f), 0); }
            }
        }
        return (at, dr);
    }

    // ───── 動き ─────
    BugAct Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, br = Sin(w * 2 - .5f), sl = Sin(w); var a = new BugAct { Air = Fly ? Hover : 0 };
        if (Fly) { a.Move = new(.025f * High * sl, .035f * High * Sin(2 * w), .015f * High * Sin(w + 1)); a.Turn = new(3 + 2.5f * Sin(2 * w + .8f), 4 * Sin(w - .6f), 3 * Sin(w + .5f)); a.Abd = new(-8 + 4 * br, 0, 0); }
        else { a.Move = new(.010f * High * sl, -Low + .019f * High * br, .006f * High * Sin(w - .8f)); a.Turn = new(1.2f * Sin(2 * w - 1.2f), 1.8f * Sin(w - .5f), 1.3f * sl); a.Abd = new(1.6f * Sin(2 * w - 1.6f), 2 * Sin(w - 1.2f), 0); }
        a.Head = new Vector3(3.5f * Nod * Sin(2 * w - 1.5f), 8 * Sin(w - 1.1f) + 3 * Sin(3 * w), 2.5f * Sin(w - .4f)); a.Jaw = .16f + .14f * Sin(2 * w + 2); a.Shell = .02f + .02f * br; a.Grip = .25f + .25f * Sin(3 * w); a.Arm = new(.02f * sl, .02f * br, .02f * Sin(w + 1)); a.TailBase = 1.2f * Sin(2 * w - 1); a.TailTip = 2.5f * Sin(2 * w - 2); a.TailYaw = 14 * Sin(w - .7f);
        if (Probe > 0) { float u = t / IdleSec, k = Probe * Pow(Max(0, Sin(PI * Math.Clamp((u - .30f) / .45f, 0, 1))), .7f); a.Free = k; a.Right = 1; a.Fore = new Vector3(0, .16f + .05f * Sin(w * 6), .10f + .05f * Sin(w * 6 + 1)) * Len * .6f; } return a;
    }
    BugAct Walk(float t)
    {
        float w = 2 * PI * t / Cycle, s = w * Steps, m = .6f + .8f * Weight; var o = Idle(0); return o.With(a =>
        {
            if (Fly) { a.Move = new(.02f * High * Sin(w), .03f * High * Sin(2 * w), 0); a.Turn = new(20 + 3 * Sin(2 * w), 3 * Sin(w), 6 * Sin(w + .5f)); a.Abd = new(-14 + 5 * Sin(2 * w - 1), 0, 0); a.Head = new(-12, 0, 0); }
            else { a.Move = new(.010f * High * Sin(s) * m, -Low - .012f * High + .012f * High * m * Cos(2 * s - .6f), 0); a.Turn = new(1.5f + 1.2f * m * Sin(2 * s), 2.6f * Cos(s), 2.4f * m * Sin(s + .4f)); a.Abd = new(1.5f * m * Sin(2 * s - 1.2f), -3 * Cos(s - .8f), 0); a.Head = new(-1.5f * Sin(2 * s - .8f) * m, -2.6f * Cos(s - .5f) + 1.5f * Sin(w), 0); }
            a.Jaw = .2f; a.Free = 0; a.Splay = .12f; a.TailYaw = 10 * Sin(w - 1); a.TailBase = -1 + 1.5f * Sin(2 * w); a.TailTip = 2 * Sin(2 * w - 1.2f); a.Arm = new(0, .02f, .02f * Sin(s)); a.Shell = .03f + .02f * Sin(2 * s);
        });
    }
    /// <summary>となり合う脚のすねと足が、いちばん近づく所を書き出す（骨の芯どうしの距離）。環境変数 MF_GAP を付けた時だけ。</summary>
    void Gaps(List<Clip> all)
    {
        static float D(Vector3 p, Vector3 a, Vector3 b) { var e = b - a; return Vector3.Distance(p, a + e * Math.Clamp(Vector3.Dot(p - a, e) / Max(1e-9f, e.LengthSquared()), 0, 1)); }
        foreach (var c in all)
        {
            var r = new List<(float d, string s)>(); for (int f = 0; f < c.Frames.Count; f++)
            {
                var w = c.Frames[f].World(); var pts = L.Select(l => { var q = new List<Vector3> { w[l.Knee].p }; if (l.Foot >= 0) q.Add(w[l.Foot].p); int e = l.Foot >= 0 ? l.Foot : l.Knee; q.Add(w[e].p + Vector3.Transform(l.F - rig.B[e].Pos, w[e].q)); return q; }).ToArray();
                for (int i = 0; i < L.Count; i++) for (int j = i + 1; j < L.Count; j++) { float d = 9; for (int a = 1; a < pts[i].Count; a++) for (int k = 0; k <= 10; k++) for (int b = 1; b < pts[j].Count; b++) d = Min(d, D(Vector3.Lerp(pts[i][a - 1], pts[i][a], k / 10f), pts[j][b - 1], pts[j][b])); r.Add((d, $"{L[i].Name}-{L[j].Name} {f / 30f:0.00}秒")); }
            }
            // 上げる予定のない足が、作った時の高さからどれだけ浮いたか（1 こまの中で、いちばん低い足で見る）
            float air = c.Frames.Max(p => { var w = p.World(); return L.Min(l => { int e = l.Foot >= 0 ? l.Foot : l.Knee; return w[e].p.Y + Vector3.Transform(l.F - rig.B[e].Pos, w[e].q).Y - l.F.Y; }); });
            Console.WriteLine($"いちばん低い足の浮き {air * 100:0.0}cm、すねのすき間 {c.Name}: " + string.Join("、", r.GroupBy(x => x.s.Split(' ')[0]).Select(g => g.MinBy(x => x.d)).OrderBy(x => x.d).Take(3).Select(x => $"{x.s} {x.d * 100:0.0}cm")));
        }
    }
    /// <summary>羽の殻を突き抜けたももを書き出す（ももの芯と、まわり 4 本の線が殻の面と交わるかを見る。5 本中の数）。MF_GAP を付けた時だけ。</summary>
    void Pierce(List<Clip> all)
    {
        int[] sh = { rig["shell_l"], rig["shell_r"] }; if (sh[0] < 0) return; var tri = Enumerable.Range(0, skin.I.Count / 3).Where(i => sh.Contains(skin.J[skin.I[i * 3]].a)).ToArray();
        foreach (var c in all)
        {
            var bad = new List<(int n, string s)>(); for (int f = 0; f < c.Frames.Count; f++)
            {
                var w = c.Frames[f].World(); var face = tri.Select(i => { Vector3 V(int k) { int v = skin.I[i * 3 + k], b = skin.J[v].a; return w[b].p + Vector3.Transform(skin.V[v] - rig.B[b].Pos, w[b].q); } return (V(0), V(1), V(2)); }).ToArray();
                foreach (var l in L)
                {
                    Vector3 a = w[l.Hip].p, d = w[l.Knee].p - a, u = Nz(Vector3.Cross(d, Vector3.UnitY), Vector3.UnitX), v = Vector3.Normalize(Vector3.Cross(d, u)); float r = .036f; int n = 0;
                    foreach (var o in new[] { default, u, -u, v, -v }) if (face.Any(q => { Vector3 e1 = q.Item2 - q.Item1, e2 = q.Item3 - q.Item1, h = Vector3.Cross(d, e2); float k = Vector3.Dot(e1, h); if (Abs(k) < 1e-12f) return false; var s = a + o * r - q.Item1; float x = Vector3.Dot(s, h) / k; var g = Vector3.Cross(s, e1); float y = Vector3.Dot(d, g) / k, z = Vector3.Dot(e2, g) / k; return x >= 0 && y >= 0 && x + y <= 1 && z is > .05f and < .95f; })) n++;
                    if (n > 0) bad.Add((n, $"{l.Name} {f / 30f:0.00}秒 {n}/5"));
                }
            }
            Console.WriteLine($"殻を突き抜けたもも {c.Name}: " + (bad.Count == 0 ? "なし" : $"{bad.Count} 回 " + string.Join("、", bad.OrderByDescending(x => x.n).Take(6).Select(x => x.s))));
        }
    }
    static List<(float, BugAct)> Fit(List<(float t, BugAct a)> k, BugAct o, float sec) { var r = k.Select(x => (x.t <= .6f ? x.t : .6f + (x.t - .6f) * (sec - .6f) / .4f, x.a)).ToList(); r.Add((sec, o)); return r; }
    List<(float, BugAct)> Strikes(BugAct o)
    {
        float r = Reach, h = High, n = Nod, len = Len; var k = new List<(float, BugAct)> { (0, o) };
        // z 前後（Reach の倍）、y 上下（高さの倍）、x おじぎ、hd 頭のおじぎ
        void Key(float t, float z, float y, float x, float hd, Action<BugAct> f = null) => k.Add((t, o.With(a => { a.Move += new Vector3(0, y * h, z * (z < 0 ? Back : r)); /* 小さい敵は、引く長さも小さくする */ a.Turn += new Vector3(x, 0, 0); a.Head += new Vector3(hd * n, 0, 0); f?.Invoke(a); })));
        switch (Attack)
        {
            case Sting.Gore: // 沈んでためる → 地をはう突進 → 角を下からはね上げる
                Key(.10f, -.28f, -.05f, 3, 8, a => { a.Abd += new Vector3(4, 0, 0); a.Shell = .05f; }); Key(.20f, -.42f, -.10f, 8, 15, a => { a.Abd += new Vector3(8, 0, 0); a.Turn += new Vector3(0, -4, 3); a.Shell = .08f; a.Jaw = .1f; }); Key(.28f, .45f, -.13f, 10, 18, a => { a.Abd += new Vector3(2, 0, 0); a.Turn += new Vector3(0, -3, 3); a.Splay = .14f; });
                // 頭と角が先に上がり、胸が遅れて付いてくる。腹は胸と逆へ曲げて尻を床へ残す。胸と一緒に傾けると尻が沈み、後ろ脚のももが殻を突き抜ける
                Key(.315f, .84f, -.12f, 9, 8, a => { a.Abd += new Vector3(4, 0, 0); a.Shell = .12f; a.Jaw = .5f; a.Splay = .24f; }); Key(.36f, 1.04f, -.06f, -2, -15, a => { a.Turn += new Vector3(0, 2, -1); a.Abd += new Vector3(1, 0, 0); a.Shell = .18f; a.Jaw = .8f; a.Splay = .30f; }); Key(.40f, 1.07f, .02f, -11, -25, a => { a.Turn += new Vector3(0, 5, -3); a.Abd += new Vector3(4, 0, 0); a.Shell = .22f; a.Jaw = .7f; a.Splay = .30f; });
                Key(.435f, 1.05f, .08f, -18, -27, a => { a.Turn += new Vector3(0, 8, -5); a.Abd += new Vector3(9, 0, 0); a.Shell = .22f; a.Splay = .30f; }); Key(.50f, .97f, .09f, -20, -21, a => { a.Turn += new Vector3(0, 9, -6); a.Abd += new Vector3(12, 0, 0); a.Shell = .15f; a.Splay = .28f; }); Key(.61f, .70f, .0f, -7, -7, a => { a.Abd += new Vector3(3, 0, 0); a.Splay = .14f; }); Key(.73f, .32f, -.05f, 3, 4, a => { a.Abd += new Vector3(4, 0, 0); a.Splay = .14f; }); Key(.86f, .06f, -.01f, .5f, 0, a => a.Splay = .14f); break;
            case Sting.Toss: // 身を起こし、振り下ろし、はね上げる
                Key(.10f, -.16f, .01f, -5, -5, a => { a.Free = .4f; a.Fore = new Vector3(0, .06f, .02f) * len; }); Key(.20f, -.30f, .05f, -13, -10, a => { a.Free = .9f; a.Fore = new Vector3(.03f, .11f, .06f) * len; a.Right = .2f; a.Shell = .20f; }); Key(.275f, .10f, .11f, -21, -13, a => { a.Free = 1; a.Fore = new Vector3(.05f, .26f, .22f) * len; a.Shell = .2f; }); Key(.34f, .92f, -.12f, 12, 20, a => { a.Free = .1f; a.Shell = .05f; a.Abd += new Vector3(8, 0, 0); }); Key(.385f, 1.0f, -.12f, 11, 18); Key(.46f, 1.05f, .06f, -17, -20, a => { a.Turn += new Vector3(0, 8, -6); a.Abd += new Vector3(8, 0, 0); a.Splay = .3f; a.Shell = .28f; }); Key(.53f, 1.0f, .08f, -20, -24, a => { a.Turn += new Vector3(0, 10, -7); a.Abd += new Vector3(12, 0, 0); a.Splay = .3f; a.Shell = .2f; }); Key(.66f, .6f, 0, -5, -6); Key(.80f, .2f, -.03f, 2, 2); break;
            case Sting.Tail: // はさみで押さえ、尾を頭越しに突き下ろす
                Key(.10f, -.20f, -.04f, 2, 2, a => { a.Arm += new Vector3(.08f, .05f, .02f) * len; a.Grip = 1; a.TailBase = -5; a.TailTip = 4; a.TailYaw = 0; }); Key(.20f, -.32f, -.07f, 5, 4, a => { a.Arm += new Vector3(.16f, .10f, .05f) * len; a.Grip = 1.1f; a.TailBase = -13; a.TailTip = 12; a.TailYaw = 0; }); Key(.28f, .45f, -.07f, 5, 0, a => { a.Arm += new Vector3(-.02f, .02f, .26f) * len; a.Grip = .1f; a.TailBase = 12; a.TailTip = 10; a.TailYaw = 0; }); Key(.35f, 1, -.05f, 9, -5, a => { a.Arm += new Vector3(-.06f, -.03f, .24f) * len; a.Grip = 0; a.TailBase = 40; a.TailTip = -40; a.TailYaw = 0; a.Jaw = 1; }); Key(.41f, 1.04f, -.07f, 11, -6, a => { a.Arm += new Vector3(-.06f, -.03f, .20f) * len; a.Grip = 0; a.TailBase = 43; a.TailTip = -45; a.TailYaw = 0; a.Jaw = 1; }); Key(.52f, .85f, -.05f, 4, 0, a => { a.Arm += new Vector3(-.03f, 0, .12f) * len; a.Grip = .05f; a.TailBase = 18; a.TailTip = -6; a.TailYaw = 4; }); Key(.68f, .4f, -.02f, 0, 0, a => { a.TailBase = -4; a.TailTip = 5; }); Key(.84f, .1f, 0, 0, 0); break;
            case Sting.Pounce: // 前脚を振り上げ、飛びかかって牙を立てる
                Key(.10f, -.14f, -.02f, -6, -4, a => { a.Free = .6f; a.Fore = new Vector3(.02f, .12f, .02f) * len; a.Right = .15f; a.Jaw = .6f; }); Key(.20f, -.26f, .0f, -15, -8, a => { a.Free = 1; a.Fore = new Vector3(.05f, .24f, .05f) * len; a.Right = .12f; a.Jaw = 1; a.Abd += new Vector3(-6, 0, 0); }); Key(.285f, .35f, .06f, -22, -2, a => { a.Free = 1; a.Fore = new Vector3(.06f, .50f, .26f) * len; a.Jaw = 1.3f; a.Air = .10f * h; a.Abd += new Vector3(6, 0, 0); }); Key(.35f, 1, -.05f, 12, 12, a => { a.Free = 1; a.Fore = new Vector3(-.04f, .02f, .20f) * len; a.Jaw = 1.2f; }); Key(.41f, 1.03f, -.11f, 15, 16, a => { a.Free = .7f; a.Fore = new Vector3(-.04f, 0, .14f) * len; a.Jaw = 0; }); Key(.52f, .85f, -.08f, 7, 6, a => { a.Free = .4f; a.Jaw = .1f; a.Turn += new Vector3(0, 6, 0); }); Key(.68f, .4f, -.03f, 1, 0, a => a.Turn += new Vector3(0, -2, 0)); Key(.84f, .08f, 0, 0, 0); break;
            case Sting.Crash: // 反ってから前へ倒れこむ
                Key(.10f, -.16f, .0f, -6, -6, a => { a.Free = .5f; a.Fore = new Vector3(.03f, .08f, 0) * len; }); Key(.20f, -.30f, .02f, -14, -10, a => { a.Free = 1; a.Fore = new Vector3(.06f, .16f, .01f) * len; a.Jaw = 1; }); Key(.275f, .10f, .05f, -19, -10, a => { a.Free = 1; a.Fore = new Vector3(.08f, .32f, .14f) * len; a.Jaw = 1; }); Key(.36f, .95f, -.14f, 24, 14, a => { a.Free = 1; a.Fore = new Vector3(-.02f, .0f, .18f) * len; a.Abd += new Vector3(12, 0, 0); }); Key(.42f, 1, -.18f, 27, 17, a => { a.Free = 1; a.Fore = new Vector3(-.02f, .0f, .16f) * len; a.Abd += new Vector3(15, 0, 0); }); Key(.52f, .95f, -.11f, 18, 8, a => a.Free = .8f); Key(.68f, .55f, -.05f, 5, 0, a => a.Abd += new Vector3(-4, 0, 0)); Key(.84f, .12f, 0, 0, 0); break;
            case Sting.Dive: // 引いて腹を曲げ、針から突っこむ
                Key(.10f, -.22f, .03f, 5, -4, a => a.Abd += new Vector3(-14, 0, 0)); Key(.20f, -.40f, .06f, -8, 6, a => a.Abd += new Vector3(-34, 0, 0)); Key(.28f, .40f, .02f, -28, 16, a => a.Abd += new Vector3(-52, 0, 0)); Key(.345f, 1.05f, -.08f, -42, 24, a => { a.Abd += new Vector3(-46, 0, 0); a.Jaw = 1; }); Key(.41f, 1.08f, -.08f, -40, 22, a => { a.Abd += new Vector3(-40, 0, 0); a.Jaw = 1; }); Key(.52f, .62f, .04f, -14, 4, a => a.Abd += new Vector3(-16, 0, 0)); Key(.68f, .12f, .07f, 5, 0, a => a.Abd += new Vector3(4, 0, 0)); Key(.84f, -.04f, .02f, 1, 0); break;
            default: // 引いて、踏み込んで、挟んで、ひねる
                Key(.10f, -.28f, -.03f, -3, -8, a => a.Jaw = .7f); Key(.20f, -.45f, -.05f, -5, -14, a => { a.Jaw = 1.1f; a.Abd += new Vector3(-6, 0, 0); a.Fore = new Vector3(.02f, .12f, .05f) * len; a.Free = .6f; a.Right = .3f; }); Key(.28f, .30f, -.03f, 0, -8, a => { a.Jaw = 1.35f; a.Fore = new Vector3(.02f, .10f, .20f) * len; a.Free = .8f; }); Key(.345f, 1, -.05f, 8, 12, a => { a.Jaw = 1.2f; a.Free = .3f; a.Abd += new Vector3(8, 0, 0); }); Key(.39f, 1.05f, -.07f, 9, 15, a => a.Jaw = -.05f); Key(.46f, .95f, -.05f, 5, 8, a => { a.Jaw = -.05f; a.Turn += new Vector3(0, 9, 5); a.Head += new Vector3(0, 8, 8); }); Key(.55f, .78f, -.04f, 3, 4, a => { a.Jaw = 0; a.Turn += new Vector3(0, -7, -4); a.Head += new Vector3(0, -6, -6); }); Key(.72f, .28f, -.01f, 0, 0); Key(.86f, .05f, 0, 0, 0); break;
        }
        return Fit(k, o, AttackSec);
    }
    List<(float, BugAct)> Hurts(BugAct o)
    {
        float p = 1.15f - .35f * Weight, T = HurtSec / .5f, h = High; var k = new List<(float, BugAct)> { (0, o) };
        // s 体への衝撃、d 遅れて来る頭と尾、q 脚を踏ん張って引きずる量
        void Key(float t, float s, float d, float q, float shell) => k.Add((t * T, o.With(a => { a.Move += new Vector3(-.03f * s, (Fly ? .05f : -.11f) * s, -.19f * s) * p * h; a.Turn += new Vector3(-10 * s, 10 * s, (Fly ? 24 : 7) * s) * p; a.Head += new Vector3(-13 * d * Max(.5f, Nod), 10 * d, 7 * d) * p; a.Abd += new Vector3(-9 * d, -7 * d, 0) * p; a.Drag = -.085f * q * h * p; a.Shell += shell * p; a.Splay = .32f * Math.Clamp(Max(s, d), 0, 1); a.Jaw += .8f * Max(0, d); a.Grip = Max(0, d); a.TailBase += -8 * d * p; a.TailTip += 12 * d * p; a.TailYaw += 16 * d; a.Arm += new Vector3(-.05f, .06f, -.10f) * d * Len * p; a.Fold = .5f * Max(0, d); a.Free = Fly ? 0 : .35f * Max(0, d); a.Fore = new Vector3(0, .10f, -.06f) * Len * Max(0, d); })));
        Key(.034f, .78f, .15f, .45f, .20f); Key(.085f, 1.08f, .85f, 1, .38f); Key(.14f, .86f, 1.1f, 1.15f, .18f); Key(.22f, .40f, .55f, 1.15f, .02f); Key(.32f, -.10f, -.12f, 1.15f, .03f); Key(.41f, .03f, -.05f, 1.15f, 0); k.Add((HurtSec, o)); return k;
    }
    List<(float, BugAct)> Deaths(BugAct o)
    {
        float s = DeathSec / 1.5f, h = High, air = o.Air; var k = new List<(float, BugAct)> { (0, o) };
        void Key(float t, float x, float y, float z, Vector3 turn, float curl, float limp, float hd, Action<BugAct> f = null) => k.Add((t * s, o.With(a => { a.Move = new(x * h, o.Move.Y * (1 - limp) + y * h, z * h); a.Turn = turn; a.Curl = curl; a.Limp = limp; a.Head = new Vector3(hd * Max(.5f, Nod), hd * .5f, hd * .3f); a.Free = 0; a.Jaw = .5f; a.Splay = .3f * (1 - curl); a.TailBase = -4 * limp; a.TailTip = 9 * limp; a.TailYaw = 24 * limp; a.Grip = .4f; a.Arm = new Vector3(.04f, Fly || Death != Husk.Flip ? -.08f : .30f, -.04f) * Len * limp; /* 裏返ると、背の側が床になる */ a.Fold = limp; if (Fly) a.Air = air * (1 - limp); f?.Invoke(a); })));
        if (Fly) // きりもみで落ち、弾んで裏返る
        {
            Key(.09f, 0, .05f, -.14f, new(-14, 12, 16), 0, 0, -16, a => a.Fold = .3f); Key(.24f, .03f, .06f, -.16f, new(10, 60, -20), .15f, 0, 8, a => a.Fold = .7f); Key(.46f, .02f, 0, -.05f, new(30, 130, 60), .4f, .72f, 10); Key(.56f, .02f, 0, 0, new(12, 150, 118), .6f, 1, 12); Key(.66f, .03f, 0, .02f, new(2, 160, 160), .7f, 1, 4, a => a.Air = .10f * h); Key(.78f, .04f, 0, .04f, new(-4, 165, 184), .85f, 1, 10); Key(.92f, .04f, 0, .04f, new(-2, 166, 170), 1, 1, 12, a => a.Twitch = 1); Key(1.05f, .04f, 0, .04f, new(-3, 166, 176), .92f, 1, 14, a => a.Twitch = -1); Key(1.18f, .04f, 0, .04f, new(-3, 166, 174), 1, 1, 14);
        }
        else if (Death == Husk.Flip) // のけぞり、片側の脚がくずれ、殻の丸みで裏返って揺れ、脚を縮める
        {
            Key(.09f, .02f, .02f, -.12f, new(-12, 8, -8), 0, 0, -16, a => a.Shell = .28f); Key(.22f, .0f, -.12f, -.10f, new(4, 10, 12), 0, 0, 8, a => a.Shell = .06f); Key(.36f, -.12f, -.10f, -.06f, new(8, 12, 46), .10f, .25f, 12); Key(.51f, -.30f, 0, -.02f, new(6, 15, 102), .30f, .9f, 4); Key(.64f, -.44f, 0, 0, new(0, 18, 148), .42f, 1, -14, a => a.Shell = .16f); Key(.77f, -.52f, 0, 0, new(0, 20, 181), .50f, 1, -14, a => a.Shell = .10f); /* 丸い背で左右へ揺れて収まる */ Key(.93f, -.46f, 0, 0, new(0, 20, 148), .66f, 1, -23, a => { a.Twitch = 1; a.Shell = .12f; }); Key(1.08f, -.495f, 0, 0, new(0, 20, 168), .80f, 1, -16, a => { a.Twitch = -1; a.Shell = .11f; }); Key(1.21f, -.475f, 0, 0, new(0, 20, 156), .93f, 1, -20, a => { a.Twitch = .4f; a.Shell = .11f; }); Key(1.33f, -.482f, 0, 0, new(0, 20, 161), 1, 1, -18.5f, a => a.Shell = .11f); Key(1.42f, -.48f, 0, 0, new(0, 20, 160), 1, 1, -19, a => a.Shell = .11f);
        }
        else if (Death == Husk.Side) // 前からくずれ、頭が床に当たり、横倒しになる
        {
            Key(.09f, 0, .02f, -.10f, new(-12, 6, -5), 0, 0, -14, a => a.Shell = .25f); Key(.26f, 0, -.16f, .02f, new(17, 6, 4), 0, 0, 14); Key(.40f, 0, -.22f, .06f, new(20, 8, 10), .05f, .3f, 10, a => a.Shell = .12f); Key(.60f, -.10f, -.10f, .06f, new(12, 12, 48), .30f, .8f, 8); Key(.76f, -.20f, 0, .05f, new(5, 16, 92), .60f, 1, 12); Key(.90f, -.21f, 0, .05f, new(4, 16, 84), .80f, 1, 16, a => a.Twitch = 1); Key(1.05f, -.21f, 0, .05f, new(4, 16, 89), .90f, 1, 16, a => a.Twitch = -1); Key(1.20f, -.21f, 0, .05f, new(4, 16, 88), .96f, 1, 17);
        }
        else { Key(.09f, 0, .02f, -.12f, new(-14, 6, -5), 0, 0, -16, a => a.Shell = .3f); Key(.28f, .02f, -.10f, .02f, new(12, 6, 7), 0, 0, 10); Key(.50f, .03f, -.30f, .08f, new(16, 8, 12), .12f, .8f, 16); Key(.64f, .03f, -.3f, .10f, new(8, 9, 15), .22f, 1, 20); Key(.80f, .03f, -.3f, .10f, new(10, 9, 13), .34f, 1, 24, a => a.Twitch = 1); Key(1.0f, .03f, -.3f, .10f, new(9, 9, 14), .40f, 1, 24); }
        k.Add((DeathSec, k[^1].Item2)); return k;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。型だけ変えて見比べる時は、環境変数 MF_STING・MF_HUSK に名前を入れる。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        if (Enum.TryParse(Environment.GetEnvironmentVariable("MF_STING"), out Sting st)) Attack = st; if (Enum.TryParse(Environment.GetEnvironmentVariable("MF_HUSK"), out Husk hu)) Death = hu;
        rig = r; skin = mesh; body = r["body"]; if (body < 0) throw new Exception("MultiLeg: 骨「body」がありません"); if (L.Count == 0) throw new Exception("MultiLeg: Legs で脚を 1 組以上足してください"); head = r["head"]; abd = r["abd"]; int[] All(Func<string, bool> q) => Enumerable.Range(0, r.B.Count).Where(i => q(r.B[i].Name)).ToArray(); tail = All(n => n.StartsWith("tail")); wing = All(n => Builder.Match(Wings, n));
        var use = Dynamics.Solid(r, mesh, Chains); solid = Enumerable.Range(0, mesh.V.Count).Where(v => use[v] && !wing.Contains(mesh.J[v].a)).ToArray(); foreach (int b in wing) r.B[b].Hang = true; floor = new Dynamics(r, mesh); var legs = L.Concat(arms).SelectMany(l => new[] { l.Hip, l.Knee, l.Foot }).ToHashSet(); trunk = solid.Where(v => !legs.Contains(mesh.J[v].a) && !tail.Contains(mesh.J[v].a)).ToArray(); hind = L.Min(l => l.H.Z) + .01f; High = solid.Where(v => !tail.Contains(mesh.J[v].a)).Max(v => mesh.V[v].Y); Back = Min(Reach, .42f * Max(mesh.V.Max(v => v.Y), .6f * (mesh.V.Max(v => v.Z) - mesh.V.Min(v => v.Z)))); Len = L.Average(l => l.L1 + l.L2); Stride();
        still = Idle(0); sag = Fly || Death != Husk.Flip ? 0 : Sag(Deaths(still)[^1].Item2); var rest = L.Select(l => l.F).ToArray(); var par = new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }; const float Flick = 3; // 羽ばたきは、およそ 3 こまで 1 回
        Clip Make(string n, float sec, bool loop, Func<float, BugAct> at)
        {
            int c = (int)Round(sec * 30); var acts = Enumerable.Range(0, c + 1).Select(i => { float t = loop && i == c ? 0 : i / 30f * sec / (c / 30f); var a = at(t); Tune?.Invoke(n, t, a); return a; }).ToArray(); var none = new float[L.Count]; var fr = new Pose[c + 1]; var plan = loop || Fly ? default : Plan(acts);
            Parallel.For(0, c + 1, par, i =>
            {
                var feet = rest; var dr = none; if (plan.at != null) { feet = plan.at[i]; dr = plan.droop[i]; } else if (n == "Walk" && !Fly) { feet = new Vector3[L.Count]; dr = new float[L.Count]; for (int k = 0; k < L.Count; k++) { var (z, y, d) = Step((i == c ? 0 : i / (float)c) * Steps + L[k].Phase); feet[k] = L[k].F + new Vector3(0, y, z + L[k].Mid); dr[k] = d; } }
                fr[i] = Solve(acts[i], feet, dr, 2 * PI * (i == c ? 0 : i * Round(c / Flick) / c), n == "Death");
            });
            // 転がる時の床の当たりは角ばるので、上へだけならす（床へは沈めない）
            if (n == "Death") { var y = fr.Select(p => p.T[0].Y).ToArray(); for (int i = 1; i < c; i++) { float s = 0; int m = 0; for (int k = -2; k <= 2; k++) if (i + k >= 0 && i + k <= c) { s += y[i + k]; m++; } fr[i].T[0].Y = Max(y[i], Mix(s / m, y[i], Sdf.Smooth(.75f, .85f, i / (float)c))); } Parallel.For(0, c + 1, par, i => { if (i > 0) Legal(fr[i]); }); }
            return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() };
        }
        static float Mix(float a, float b, float k) => a + (b - a) * k;
        // 頭・腹・尾は、体より少し遅れて動く
        Clip Keys(string n, float sec, List<(float t, BugAct a)> k) { var tr = Track.Of(k.Select(x => (x.t, x.a.V))); return Make(n, sec, false, t => { float fade = Math.Clamp((sec - t) / .18f, 0, 1) * (n == "Hurt" ? .4f : 1); var v = (float[])tr(t).Clone(); Array.Copy(tr(Max(0, t - .016f * fade)), 6, v, 6, 3); Array.Copy(tr(Max(0, t - .034f * fade)), 9, v, 9, 3); v[27] = tr(Max(0, t - .022f * fade))[27]; return new BugAct { V = v }; }); }
        var all = new List<Clip> { Make("Idle", IdleSec, true, Idle), Make("Walk", Cycle, true, Walk), Keys("Attack", AttackSec, AttackKeys?.Invoke(still) ?? Strikes(still)), Keys("Hurt", HurtSec, Hurts(still)), Keys("Death", DeathSec, Deaths(still)) }; if (Chains.Count > 0) new Dynamics(r, mesh).Run(all, Chains); if (Environment.GetEnvironmentVariable("MF_GAP") != null) { Gaps(all); Pierce(all); } return all;
    }
}
