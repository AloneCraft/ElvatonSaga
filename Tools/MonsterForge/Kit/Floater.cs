using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>浮く敵の攻撃。Sweep 柄物を横へなぎ払う、Chop 上から打ち下ろす、Thrust 突く、Grasp 手を突き出してつかむ、Cast 手や玉に力をためて放つ、Lunge 体ごと飛びかかる（頭・仮面・玉）。</summary>
public enum Blow { Sweep, Chop, Thrust, Grasp, Cast, Lunge }
/// <summary>浮く敵の倒れ方。Crumple 衣が中身を失って崩れ落ちる、Plunge 落ちて跳ねて転がる（頭・仮面・玉）。</summary>
public enum Sink { Crumple, Plunge }

/// <summary>浮く敵の姿勢を表す数の組。長さは m、角度は度（X がおじぎ、Y が左向き、Z が右への傾き）。手と柄物の位置は、胸の骨から見た位置で、胸が回ると一緒に動く。</summary>
public sealed class Drift
{
    public const int Size = 33; public float[] V = new float[Size]; Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); } public Vector3 Chest { get => G(6); set => S(6, value); } public Vector3 Head { get => G(9); set => S(9, value); }
    /// <summary>あご。1 で大きく開く。</summary>
    public float Jaw { get => V[12]; set => V[12] = value; }
    /// <summary>柄物の握りの位置（胸から見た m）、柄の先の向き、刃の向き。</summary>
    public Vector3 At { get => G(13); set => S(13, value); } public Vector3 Axis { get => G(16); set => S(16, value); } public Vector3 Edge { get => G(19); set => S(19, value); }
    /// <summary>柄物を持たない手を、待機の位置からどれだけ動かすか（m）。</summary>
    public Vector3 HandR { get => G(22); set => S(22, value); } public Vector3 HandL { get => G(25); set => S(25, value); }
    /// <summary>手が柄を握る強さ（1 で柄に付く、0 で離れる）。</summary>
    public float GripR { get => V[28]; set => V[28] = value; } public float GripL { get => V[29]; set => V[29] = value; }
    /// <summary>裾を後ろへ流す角度と、外へ開く角度。</summary>
    public float Stream { get => V[30]; set => V[30] = value; } public float Flare { get => V[31]; set => V[31] = value; }
    /// <summary>崩れ具合。1 で胸も頭も腰まで沈み、裾は床に広がる。</summary>
    public float Slump { get => V[32]; set => V[32] = value; }
    public Drift With(Action<Drift> f) { var a = new Drift { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>浮いて漂う敵の 5 つの動き。衣の人型のほか、浮く頭・仮面・玉にも使える。無い骨は飛ばす。</summary>
public sealed class Floater
{
    public Blow Attack = Blow.Cast; public Sink Death = Sink.Crumple;
    public float IdleSec = 3.2f, Cycle = .8f, AttackSec = 1.05f, HurtSec = .5f, DeathSec = 1.5f;
    /// <summary>床から浮く高さ（m）。上下の揺れ（m）。重さ（0 が軽く素早い、1 が重い）。攻撃で前へ出る長さ（m。0.5 まで）。</summary>
    public float Hover = .12f, Bob = .035f, Weight = .4f, Reach = .36f;
    /// <summary>進む時の前への傾き（度）と、裾が後ろへ流れる角度（度）。</summary>
    public float Lean = 13, Trail = 24;
    /// <summary>待機と移動で、頭を左（+X）へ向けておく角度（度）。元の絵の斜め顔に合わせる。攻撃の間は正面へ戻す。</summary>
    public float Look;
    public string Body = "body", Chest = "chest", Neck = "neck", Head = "head", Jaw = "jaw";
    /// <summary>柄物の骨。root の子にし、右手が握る所へ置く。空なら素手。Two なら左手も添える。Axis は柄の先の向き、Edge は刃（穂先なら上にしたい面）の向きで、どちらも作った時の向き。</summary>
    public string Weapon; public bool Two = true; public Vector3 Axis = Vector3.UnitY, Edge = Vector3.UnitZ;
    /// <summary>裾の骨（Robe.Columns の戻り値）。布の固さ（大きいほど早く戻る）と、揺れる角度（度）。</summary>
    public Skirt Skirt; public float Stiff = 13, Flutter = 5;
    /// <summary>崩れた後の、裾の下の節の寝かせ方（度。0 が真下、90 が水平）。大きいほど低く広く広がり、縁が浮きやすい。</summary>
    public float Lie = 77;
    /// <summary>袖口や飾り布のように、手前の骨からぶら下がって重さで垂れる骨。骨には先の位置（Tip）が要る。</summary>
    public string[] Hang = Array.Empty<string>();
    /// <summary>尾・髪・触手など。Chains.cs の物をそのまま使う。</summary>
    public List<Chain> Chains = new();
    /// <summary>攻撃の決めの姿勢を自分で書く。渡されるのは待機の最初の姿勢。Tune は、できた決めの列を動きの名前ごとに直す。Extra は最後のこまへの手直し（姿勢・動きの名前・0〜1・秒）。</summary>
    public Func<Drift, List<(float t, Drift a)>> AttackKeys; public Action<string, List<(float t, Drift a)>> Tune; public Action<Pose, string, float, float> Extra;
    /// <summary>できた後に読む：手が柄へ届かなかった最大の長さ（m）。</summary>
    public float Gap;

    sealed class Arm { public int A, F, H; public Vector3 S, E, W; public bool Right; }
    Rig rig; Mesh skin; int body, chest, neck, head, jaw, tool; readonly List<Arm> arms = new(); float H, L; int[][] own; int[][][] half;
    static Quaternion Euler(Vector3 d) => Biped.Euler(d); static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;
    static Quaternion Conj(Quaternion q) => Quaternion.Conjugate(q); static Quaternion Mul(Quaternion a, Quaternion b) => Quaternion.Normalize(a * b); static float Ease(float a, float b, float x) => Sdf.Smooth(a, b, x);

    // ───── 姿勢 ─────
    Pose Solve(Drift a)
    {
        var p = new Pose(rig); p.T[body] = a.Move; p.R[body] = Euler(a.Turn); float down = Math.Clamp(a.Slump, 0, 1); int c0 = chest >= 0 ? chest : body;
        if (chest >= 0) { p.R[chest] = Euler(a.Chest); p.T[chest] = new(0, -down * .80f * (rig.B[chest].Pos.Y - rig.B[body].Pos.Y), 0); } if (neck >= 0) { p.R[neck] = Euler(a.Head * .4f); p.T[neck] = new(0, -down * (.90f + .30f * down) * (rig.B[neck].Pos.Y - rig.B[c0].Pos.Y), down * down * .105f * H); /* 頭は胴の上でなく、前の床へ転げ落ちる */ } if (head >= 0 && head != body) p.R[head] = Euler(a.Head * (neck >= 0 ? .6f : 1)); if (jaw >= 0) p.R[jaw] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, a.Jaw * 24 * PI / 180);
        var (cp, cq) = p.World()[c0]; var from = rig.B[c0].Pos; Vector3 tp = default; var tq = Quaternion.Identity;
        if (tool >= 0) { tp = cp + Vector3.Transform(a.At, cq); tq = Mul(cq, Mul(Shape.Frame(a.Axis, a.Edge), Conj(Shape.Frame(Axis, Edge)))); p.T[tool] = tp - rig.B[tool].Pos; p.R[tool] = tq; }
        foreach (var m in arms)
        {
            float g = tool < 0 ? 0 : Math.Clamp(m.Right ? a.GripR : a.GripL, 0, 1); var s = cp + Vector3.Transform(m.S - from, cq); var to = cp + Vector3.Transform(m.W - from + (m.Right ? a.HandR : a.HandL), cq); to.Y = Max(to.Y, .10f); if (g > 0) to = Vector3.Lerp(to, tp + Vector3.Transform(m.W - rig.B[tool].Pos, tq), g);
            float l = Vector3.Distance(m.S, m.E) + Vector3.Distance(m.E, m.W), over = Vector3.Distance(s, to) - l * .985f; if (over > 0) { var d = Vector3.Normalize(to - s) * Min(over, .12f); s += d; p.T[m.A] = Vector3.Transform(d, Conj(cq)); if (g > .99f) Gap = Max(Gap, over - .12f); } // 届かない時は、衣の下で肩を前へ出す
            var line = Vector3.Normalize(m.W - m.S); var pole = m.E - m.S; pole = Vector3.Transform(Nz(pole - line * Vector3.Dot(pole, line), -Vector3.UnitY), cq); var (q1, q2, _, _) = Biped.Two(m.S, m.E, m.W, s, to, pole); p.R[m.A] = Mul(Conj(cq), q1); p.R[m.F] = Mul(Conj(q1), q2); if (m.H >= 0) p.R[m.H] = Mul(Conj(q2), Quaternion.Slerp(q2, tq, g));
        }
        return p;
    }

    // ───── 決めの姿勢 ─────
    Drift Rest() { int c = chest >= 0 ? chest : body; return new Drift { Move = new(0, Hover, 0), Jaw = .12f, Axis = Axis, Edge = Edge, At = tool >= 0 ? rig.B[tool].Pos - rig.B[c].Pos : default, GripR = 1, GripL = Two ? 1 : 0 }; }
    Drift Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, up = Sin(w), late = Sin(w - .9f), sl = Sin(w + 1.1f); return Rest().With(a =>
        {
            a.Move += new Vector3(.010f * H * sl, Bob * up, .006f * H * late); a.Turn = new(1.6f * late, 2.2f * sl, 1.4f * Sin(w - .4f)); a.Chest = new(1.4f * Sin(w - 1.3f), 2.0f * Sin(w + .5f), -1.0f * Sin(w - .9f)); a.Head = new(2.2f * Sin(w - 1.9f), Look + 5 * Sin(w - .3f), 2.0f * late); a.Jaw = .14f + .12f * Sin(w - 1.6f);
            a.At += new Vector3(0, -.016f * Sin(w - .5f), .008f * late); a.Axis += .035f * new Vector3(sl, late, 0); a.HandR = new(0, .022f * Sin(w - .7f), .015f * sl); a.HandL = new(0, .022f * Sin(w - 1.2f), .015f * late); a.Flare = 1.5f * up;
        });
    }
    Drift Walk(float t)
    {
        float w = 2 * PI * t / Cycle, s = Sin(w), s2 = Sin(2 * w), late = Sin(w - .8f), late2 = Sin(2 * w - 1.6f); return Rest().With(a => // 柄物と手は、体より 0.1 秒ほど遅れて振れる
        {
            a.Move += new Vector3(.013f * H * s, .65f * Bob * s2, .02f * H); a.Turn = new(Lean + 2.4f * Sin(2 * w + .8f), 3.4f * s, 3.6f * Sin(w + .6f)); a.Chest = new(Lean * .35f + 2.2f * Sin(2 * w - .4f), -3.0f * Sin(w - .5f), -2.2f * Sin(w + .2f)); a.Head = new(-Lean * .95f + 3.2f * Sin(2 * w - 1.2f), Look * .8f + 3.5f * Sin(w - 1), 2.4f * Sin(w - .5f)); a.Jaw = .25f + .1f * s2;
            a.At += new Vector3(.018f * late, -.03f + .020f * late2, -.03f + .010f * late); var level = Euler(new(-Lean * 1.15f, 0, 0)); a.Axis = Vector3.Transform(a.Axis + new Vector3(-.10f + .06f * late, .09f * late2, 0), level); a.Edge = Vector3.Transform(a.Edge, level); a.At += new Vector3(.03f, 0, 0); /* 体が前へ傾いても、柄は待機と同じ斜めに保つ */ a.HandR = new(.01f, -.03f + .035f * late2, -.05f + .03f * late); a.HandL = new(-.01f, -.03f - .035f * late2, -.05f - .03f * late); a.Stream = Trail + 4 * Sin(2 * w - 1);
        });
    }
    List<(float, Drift)> Strikes(Drift o)
    {
        var k = new List<(float, Drift)> { (0, o) }; float r = Reach; void Key(float t, Action<Drift> f) => k.Add((t, o.With(f)));
        // z 前へ（Reach の倍率）と y 上下、bx by 体のおじぎと左向き、cx cy 胸、hx hy 頭
        void Pose(float t, float z, float y, float bx, float by, float cx, float cy, float hx, float hy, float jaw, float flare, Action<Drift> more = null) => Key(t, a => { a.Move += new Vector3(0, y * H, z * r); a.Turn += new Vector3(bx, by, by * -.12f); a.Chest += new Vector3(cx, cy, 0); a.Head += new Vector3(hx, hy - Look * Ease(.15f, .30f, t) * Ease(.95f, .55f, t), 0); a.Jaw = jaw; a.Flare = flare; more?.Invoke(a); });
        Action<Drift> Tool(float x, float y, float z, Vector3 axis, Vector3 edge) => a => { a.At = new Vector3(x, y, z) * L; a.Axis = axis; a.Edge = edge; }; Action<Drift> Arms(Vector3 right, Vector3 left) => a => { a.HandR = right * L; a.HandL = left * L; };
        switch (Attack)
        {
            case Blow.Sweep: // 腕は構えたまま、腰と胸のひねりで刈る。柄の先をいつも少し上げておくと、柄の後ろが左ひじの下を通り、袖にも胴にも刺さらない
                Pose(.10f, -.12f, .010f, -2, -17, -2, -14, 2, 18, .2f, 2, Tool(-.22f, -.16f, .88f, new(-.66f, .46f, .62f), new(.16f, -.80f, .57f)));
                Pose(.20f, -.30f, .020f, -5, -33, -5, -29, 4, 42, .5f, 4, Tool(-.32f, -.12f, .82f, new(-.80f, .42f, .52f), new(.42f, -.52f, .74f)));
                Pose(.27f, -.28f, .015f, -3, -38, -3, -34, 4, 52, .8f, 4, Tool(-.34f, -.14f, .82f, new(-.84f, .40f, .48f), new(.52f, -.34f, .78f)));
                Pose(.32f, .30f, -.015f, 5, -12, 6, -14, 0, 18, 1, 7, Tool(-.20f, -.26f, .90f, new(-.78f, .34f, .58f), new(.62f, -.22f, .75f)));
                Pose(.37f, .95f, -.030f, 9, 20, 9, 18, -6, -20, 1, 11, Tool(-.08f, -.32f, .96f, new(-.72f, .32f, .66f), new(.68f, -.14f, .72f)));
                Pose(.43f, 1.0f, -.030f, 7, 40, 7, 36, -4, -46, .7f, 13, Tool(-.03f, -.32f, .96f, new(-.70f, .32f, .68f), new(.70f, -.12f, .70f)));
                Pose(.52f, .85f, -.020f, 4, 46, 4, 42, -2, -54, .4f, 8, Tool(-.03f, -.30f, .95f, new(-.69f, .34f, .68f), new(.70f, -.20f, .66f)));
                Pose(.68f, .50f, -.010f, 1, 29, 2, 25, 0, -33, .25f, 3, Tool(-.03f, -.28f, .92f, new(-.62f, .40f, .72f), new(.58f, -.48f, .60f)));
                Pose(.86f, .14f, 0, 0, 8, 0, 7, 0, -8, .15f, 1, Tool(-.01f, -.27f, .88f, new(-.52f, .46f, .74f), new(.26f, -.84f, .46f))); break;
            case Blow.Chop:
                Pose(.10f, -.10f, .012f, -4, -6, -6, -8, 2, 6, .3f, 2, Tool(-.24f, .32f, .74f, new(-.26f, .85f, .40f), new(.05f, -.45f, .88f)));
                Pose(.20f, -.25f, .030f, -9, -8, -12, -12, 8, 12, .8f, 5, Tool(-.26f, .66f, .46f, new(-.16f, .92f, -.20f), new(.05f, .15f, .98f)));
                Pose(.27f, -.12f, .035f, -8, -6, -12, -10, 10, 10, 1, 6, Tool(-.24f, .72f, .46f, new(-.14f, .88f, -.36f), new(.05f, .35f, .93f)));
                Pose(.33f, .75f, 0, 8, 2, 9, 2, -4, 0, 1, 9, Tool(-.14f, .24f, .92f, new(-.04f, .42f, .90f), new(0, -.88f, .42f)));
                Pose(.38f, 1.0f, -.045f, 15, 5, 16, 6, -14, -4, .8f, 12, Tool(-.08f, -.22f, .88f, new(0, -.42f, .90f), new(0, -.90f, -.42f)));
                Pose(.50f, .92f, -.035f, 12, 4, 13, 5, -10, -3, .4f, 6, Tool(-.08f, -.24f, .86f, new(0, -.36f, .92f), new(0, -.92f, -.36f)));
                Pose(.78f, .25f, -.005f, 2, 1, 2, 1, -1, 0, .15f, 1, Tool(-.20f, -.14f, .92f, new(-.20f, .30f, .92f), new(0, -.94f, .30f))); break;
            case Blow.Thrust:
                Pose(.10f, -.20f, .008f, -3, -10, -3, -12, 2, 14, .2f, 2, Tool(-.36f, -.10f, .56f, new(-.10f, .16f, .98f), new(0, -.98f, .16f)));
                Pose(.20f, -.45f, .012f, -6, -18, -5, -22, 4, 30, .5f, 4, Tool(-.44f, -.10f, .34f, new(.22f, .10f, .97f), new(0, -.98f, .10f)));
                Pose(.27f, -.42f, .010f, -5, -19, -4, -24, 4, 33, .8f, 4, Tool(-.46f, -.10f, .30f, new(.28f, .08f, .96f), new(0, -.98f, .08f)));
                Pose(.34f, .95f, -.010f, 10, 6, 8, 10, -8, -8, 1, 10, Tool(-.12f, -.06f, 1.0f, new(-.10f, .0f, .99f), new(0, -.99f, 0)));
                Pose(.40f, 1.0f, -.012f, 11, 9, 9, 13, -9, -10, .8f, 12, Tool(-.08f, -.06f, 1.02f, new(-.14f, -.02f, .99f), new(0, -.99f, 0)));
                Pose(.52f, .85f, -.008f, 7, 6, 6, 9, -6, -7, .3f, 5, Tool(-.12f, -.08f, .92f, new(-.10f, .02f, .99f), new(0, -.99f, 0)));
                Pose(.78f, .22f, 0, 1, 1, 1, 1, 0, 0, .15f, 1); break;
            case Blow.Grasp:
                Pose(.10f, -.15f, .012f, -4, -5, -6, -8, 2, 6, .3f, 3, Arms(new(-.10f, .18f, -.18f), new(.12f, .10f, -.14f)));
                Pose(.20f, -.35f, .028f, -9, -9, -11, -15, 6, 14, .8f, 6, Arms(new(-.22f, .42f, -.42f), new(.24f, .26f, -.34f)));
                Pose(.27f, -.25f, .030f, -8, -9, -10, -15, 8, 14, 1.1f, 7, Arms(new(-.20f, .46f, -.38f), new(.24f, .30f, -.32f)));
                Pose(.34f, .85f, .0f, 11, 6, 10, 12, -10, -8, 1.3f, 10, Arms(new(.10f, .24f, .48f), new(-.02f, .16f, .34f)));
                Pose(.40f, 1.0f, -.018f, 14, 8, 13, 16, -13, -12, 1.2f, 12, Arms(new(.16f, .08f, .52f), new(-.06f, .06f, .40f)));
                Pose(.52f, .88f, -.014f, 10, 6, 9, 11, -8, -8, .7f, 5, Arms(new(.18f, -.02f, .34f), new(-.10f, -.02f, .26f)));
                Pose(.78f, .25f, 0, 2, 1, 2, 2, -1, 0, .2f, 1, Arms(new(.03f, 0, .06f), new(-.02f, 0, .04f))); break;
            case Blow.Lunge:
                Pose(.10f, -.35f, .02f, -10, -4, 0, 0, 0, 0, .3f, 3); Pose(.20f, -.75f, .05f, -20, -7, 0, 0, 0, 0, .9f, 6); Pose(.27f, -.50f, .05f, -16, -5, 0, 0, 0, 0, 1.3f, 7); Pose(.34f, 1.0f, -.02f, 16, 3, 0, 0, 0, 0, 1.5f, 12); Pose(.385f, 1.35f, -.04f, 20, 4, 0, 0, 0, 0, .1f, 12); Pose(.46f, 1.05f, -.02f, 6, 2, 0, 0, 0, 0, 0, 5); Pose(.56f, .80f, .01f, -6, -3, 0, 0, 0, 0, .2f, 2); Pose(.80f, .18f, 0, -1, 0, 0, 0, 0, 0, .15f, 1); break;
            default: // Cast：体を丸めて集め、開いて放つ
                Pose(.10f, -.12f, .004f, 4, -3, 5, -5, 6, 3, .1f, -2, Arms(new(.10f, .06f, -.12f), new(-.08f, .04f, -.10f)) + (a => { if (tool >= 0) a.At += new Vector3(0, .10f, -.10f) * L; }));
                Pose(.20f, -.28f, -.004f, 8, -5, 10, -8, 10, 6, .1f, -5, Arms(new(.18f, .14f, -.24f), new(-.16f, .12f, -.22f)) + (a => { if (tool >= 0) { a.At += new Vector3(0, .24f, -.22f) * L; a.Axis += new Vector3(0, .1f, -.25f); } }));
                Pose(.30f, -.05f, .030f, -8, 2, -9, 3, -4, 0, .9f, 8, Arms(new(.02f, .46f, .06f), new(-.02f, .40f, .04f)) + (a => { if (tool >= 0) { a.At += new Vector3(0, .34f, -.02f) * L; a.Axis += new Vector3(0, .1f, -.1f); } }));
                Pose(.36f, .55f, .010f, 7, 5, 6, 8, -8, -6, 1.2f, 13, Arms(new(.08f, .22f, .36f), new(-.04f, .18f, .30f)) + (a => { if (tool >= 0) { a.At += new Vector3(.05f, .08f, .16f) * L; a.Axis += new Vector3(0, -.1f, .55f); } }));
                Pose(.52f, .50f, .006f, 5, 4, 5, 6, -6, -5, 1, 7, Arms(new(.08f, .18f, .32f), new(-.04f, .15f, .27f)) + (a => { if (tool >= 0) { a.At += new Vector3(.05f, .06f, .13f) * L; a.Axis += new Vector3(0, -.08f, .45f); } })); Pose(.78f, .12f, 0, 1, 1, 1, 1, -1, 0, .3f, 1); break;
        }
        k = k.Select(x => (x.Item1 <= .6f ? x.Item1 : .6f + (x.Item1 - .6f) * (AttackSec - .6f) / .45f, x.Item2)).ToList(); k.Add((AttackSec, o)); return k;
    }
    List<(float, Drift)> Hurts(Drift o)
    {
        float p = 1.15f - .3f * Weight, T = HurtSec / .5f; var k = new List<(float, Drift)> { (0, o) }; void Key(float t, float a, float n) => k.Add((t * T, o.With(x => { x.Move += new Vector3(-.02f, .012f, -.085f) * a * p * H; x.Turn += new Vector3(-13, 9, 6) * a * p; x.Chest += new Vector3(-13, 9, 0) * n * p; x.Head += new Vector3(-24, 14, 8) * n * p; x.Jaw += 1.2f * Max(0, a); x.At += new Vector3(.12f, .15f, -.08f) * n * L; x.Axis += new Vector3(-.14f, .12f, 0) * n; x.HandR = new Vector3(-.16f, .26f, -.12f) * n * L; x.HandL = new Vector3(.18f, .20f, -.10f) * n * L; x.Flare = 9 * a; })));
        Key(.035f, .70f, .25f); Key(.085f, 1, .9f); Key(.15f, .74f, 1.05f); Key(.24f, .26f, .5f); Key(.33f, -.14f, -.08f); Key(.42f, .03f, -.05f); k.Add((HurtSec, o)); return k;
    }
    List<(float, Drift)> Deaths(Drift o)
    {
        float s = DeathSec / 1.5f, y0 = rig.B[body].Pos.Y; var k = new List<(float, Drift)> { (0, o) }; void Key(float t, Action<Drift> f) => k.Add((t * s, o.With(f)));
        if (Death == Sink.Plunge)
        {
            float fall = Hover, h = H; Key(.09f, a => { a.Move += new Vector3(0, .02f * h, -.12f * h); a.Turn = new(-24, 12, -8); a.Jaw = 1.2f; }); Key(.24f, a => { a.Move += new Vector3(.02f * h, .03f * h, -.12f * h); a.Turn = new(-8, 20, 6); a.Jaw = .8f; }); Key(.50f, a => { a.Move = new(.05f * h, 0, -.05f * h); a.Turn = new(26, 24, 34); a.Jaw = .3f; }); Key(.62f, a => { a.Move = new(.09f * h, .10f * h, 0); a.Turn = new(38, 26, 58); a.Jaw = .7f; });
            Key(.76f, a => { a.Move = new(.13f * h, 0, .03f * h); a.Turn = new(42, 28, 84); a.Jaw = .3f; }); Key(.86f, a => { a.Move = new(.15f * h, .02f * h, .04f * h); a.Turn = new(41, 28, 96); a.Jaw = .5f; }); Key(.98f, a => { a.Move = new(.17f * h, 0, .04f * h); a.Turn = new(40, 28, 92); a.Jaw = .4f; }); Key(1.14f, a => { a.Move = new(.17f * h, 0, .04f * h); a.Turn = new(40, 28, 94); a.Jaw = .4f; });
        }
        else
        {
            // 打たれてのけぞり、手がほどけ、腰から沈む。胸、頭の順に遅れて落ちる
            float to = .055f * H - y0; Vector3 r = new Vector3(-.30f, -.95f, -.15f) * L, l = new Vector3(.70f, -.80f, -.12f) * L; void At(float t, float fall, float z, Vector3 turn, float slump, Vector3 ch, Vector3 hd, float hands, float grip, float jaw, float flare) => Key(t, a => { a.Move = new(0, Hover * (1 - fall) + to * fall, z * H); a.Turn = turn; a.Slump = slump; a.Chest = ch; a.Head = hd; a.HandR = r * hands; a.HandL = l * hands; a.GripR = grip; a.GripL = Min(grip, a.GripL) * grip; a.Jaw = jaw; a.Flare = flare; });
            At(.08f, -.02f, -.06f, new(-12, 6, 4), 0, new(-12, 5, 0), new(-24, 6, 0), -.1f, 1, 1.2f, 9); At(.20f, -.01f, -.08f, new(-9, 8, 5), .02f, new(-10, 6, 2), new(-22, 10, 4), -.05f, .8f, 1.3f, 4); At(.30f, .07f, -.07f, new(-3, 8, 3), .06f, new(0, 6, 4), new(4, 12, 6), .1f, 0, .9f, 2);
            At(.46f, .36f, -.05f, new(3, 8, 0), .26f, new(9, 6, 6), new(20, 16, 10), .4f, 0, .7f, 8); At(.62f, .82f, -.03f, new(6, 8, -3), .62f, new(18, 6, 8), new(14, 22, 12), .75f, 0, .9f, 12); At(.72f, 1, -.02f, new(7, 8, -4), .86f, new(26, 6, 9), new(24, 26, 16), .95f, 0, .5f, 12); At(.84f, .94f, -.02f, new(5, 8, -4), .93f, new(14, 8, 9), new(16, 26, 50), 1.02f, 0, .3f, 8);
            At(.98f, .93f, -.02f, new(4, 8, -4), .92f, new(11, 8, 9), new(5, 18, 76), 1, 0, .75f, 8); /* はらんだ空気で一度止まり、遅れてもう一段沈む */ At(1.16f, 1, -.02f, new(3, 8, -2), 1, new(9, 8, 5), new(3, 14, 84), 1, 0, .45f, 8); At(1.26f, 1, -.02f, new(3, 8, -2), 1, new(9, 8, 5), new(3, 14, 82), 1, 0, .48f, 8);
        }
        k.Add((DeathSec, k[^1].Item2)); return k;
    }

    // ───── 布と、手を離れた柄物 ─────
    (Vector3 p, Quaternion q) Between((Vector3 p, Quaternion q)[][] w, int b, float f) { int i = Math.Min((int)f, w.Length - 1), j = Math.Min(i + 1, w.Length - 1); return (Vector3.Lerp(w[i][b].p, w[j][b].p, f - i), Quaternion.Slerp(w[i][b].q, w[j][b].q, f - i)); }
    static Quaternion Level(Quaternion q, float k) { var up = Vector3.Transform(Vector3.UnitY, q); return Mul(Quaternion.Slerp(Quaternion.Identity, Ik.Aim(up, Vector3.UnitY), k), q); }
    /// <summary>裾の列ごとに 2 つの重りをぶら下げ、体の動きから遅れて付いてこさせる。崩れる時は、床に届いた分を外へ広げる。</summary>
    void Cloth(Clip clip, Drift[] act, bool loop, Pose idle)
    {
        int nf = clip.Frames.Count - 1, nc = Skirt.Cols.Count; const int sub = 8; float dt = 1f / 30 / sub; bool walk = clip.Name.EndsWith("_Walk"), dead = clip.Name.EndsWith("_Death"); var w = clip.Frames.Select(p => p.World()).ToArray(); var fr = clip.Frames; var hip = rig.B[body].Pos;
        // 振り抜いた柄の後ろは、なびいた裾の上を通る。布が柄より上へ出たら、柄の下へ押さえる（攻撃と食らいだけ）
        float tail = tool < 0 || loop || dead ? 0 : own[tool].Max(v => Vector3.Dot(rig.B[tool].Pos - skin.V[v], Vector3.Normalize(Axis)));
        void Under(ref Vector3 x, ref Vector3 v, float f)
        {
            if (tail <= 0) return; var (g, q) = Between(w, tool, f); var d = -Vector3.Transform(Vector3.Normalize(Axis), q); var flat = new Vector2(d.X, d.Z); float s = Math.Clamp(Vector2.Dot(new(x.X - g.X, x.Z - g.Z), flat) / Max(1e-4f, flat.LengthSquared()), 0, tail); var at = g + d * s; float k = Ease(.46f, .20f, new Vector2(x.X - at.X, x.Z - at.Z).Length()), over = x.Y - (at.Y - .10f); if (k > 0 && over > 0) { x.Y -= over * k; v.Y = Min(v.Y, 0); }
        }
        for (int c = 0; c < nc; c++)
        {
            var col = Skirt.Cols[c]; int A = rig[col.A], B = rig[col.B]; Vector3 d1 = col.J1 - col.J0, d2 = col.Tip - col.J1, x1 = default, x2 = default, v1 = default, v2 = default; float l1 = d1.Length(), l2 = d2.Length(); bool first = true; float bunch = .42f + .12f * Sin(c * 2.4f);
            (Vector3 o, Vector3 g1, Vector3 g2, float limp, Quaternion q) Goal(float f)
            {
                var (bp, bq) = Between(w, body, f); int i = Math.Min((int)f, nf), j = Math.Min(i + 1, nf); float m = f - i; float V(Func<Drift, float> g) => g(act[i]) * (1 - m) + g(act[j]) * m; float stream = V(a => a.Stream), flare = V(a => a.Flare), limp = V(a => a.Slump), ph = 2 * PI * f / nf, back = -col.Out.Z; var o = bp + Vector3.Transform(col.J0 - hip, bq); var q = Level(bq, .55f);
                // 波は前の列から後ろへ、上から下へ伝わる。後ろの列ほど大きくなびく
                float beat = walk ? 2 : 1, wave = loop ? Flutter * (walk ? 1.6f : 1) * (1 + .5f * back) : 0, lag = c * 2 * PI / nc; var side = Vector3.Cross(-Vector3.UnitY, col.Out); Quaternion R(float k, float d) => Mul(Quaternion.CreateFromAxisAngle(Vector3.UnitX, stream * (k == 0 ? .75f : 1.25f + .25f * back) * PI / 180), Quaternion.CreateFromAxisAngle(side, (flare * (.6f + .5f * k) + wave * (walk ? .6f + 1.6f * k : .5f + k) * Sin(beat * ph - lag * .5f - d)) * PI / 180));
                var g1 = Vector3.Transform(d1, Mul(q, R(0, 0))); var g2 = Vector3.Transform(d2, Mul(q, R(1, 1.2f)));
                float room = (o.Y - .03f) / (l1 + l2); if (dead && room < 1) { float t = Acos(Math.Clamp(room, 0, 1)), k = Ease(1, .86f, room); var u = Nz(Vector3.Transform(col.Out, bq) with { Y = 0 }, col.Out); Vector3 Dir(float a) => new Vector3(0, -Cos(a), 0) + u * Sin(a); /* どの列も外へ広げる。内へ折る列を混ぜると、間の布がねじれる */ float t1 = Max(.45f * t, Acos(Math.Clamp((o.Y - .03f) / l1, 0, 1))), t2 = Acos(Math.Clamp((o.Y - .03f - l1 * Cos(t1)) / l2, 0, 1)); g1 = Nz(Vector3.Lerp(g1 / l1, Dir(t1), k), Dir(t1)) * l1; g2 = Nz(Vector3.Lerp(g2 / l2, Dir(t2), k), Dir(t2)) * l2; }
                return (o, g1, g2, limp, q);
            }
            for (int turn = loop ? -2 : 0; turn <= 0; turn++) for (int f = 0; f <= nf; f++)
            {
                if (first) { var (o, g1, g2, _, _) = Goal(0); x1 = o + g1; x2 = x1 + g2; first = false; }
                if (turn == 0)
                {
                    var (o, _, _, limp, _) = Goal(f); var bq = w[f][body].q; var p = fr[f]; var qa = Mul(Ik.Aim(Vector3.Transform(d1, bq), x1 - o), bq); var qb = Mul(Ik.Aim(Vector3.Transform(d2, qa), x2 - x1), qa);
                    p.R[A] = Mul(Conj(bq), qa); p.R[B] = Mul(Conj(qa), qb); p.T[B] = -d1 * bunch * limp;
                }
                if (f == nf) break;
                for (int s = 1; s <= sub; s++)
                {
                    var (o, g1, g2, limp, _) = Goal(f + s / (float)sub); float k1 = Stiff * Stiff * (1 + limp), k2 = k1 * .62f, z1 = 2 * .42f * Sqrt(k1) * (1 + limp), z2 = 2 * .36f * Sqrt(k2) * (1 + limp);
                    v1 += ((o + g1 - x1) * k1 - v1 * z1) * dt; x1 += v1 * dt; var e = o + Vector3.Normalize(x1 - o) * l1; v1 += (e - x1) / dt * .5f; x1 = e; Under(ref x1, ref v1, f + s / (float)sub); v2 += ((x1 + g2 - x2) * k2 - v2 * z2) * dt; x2 += v2 * dt; e = x1 + Vector3.Normalize(x2 - x1) * l2; v2 += (e - x2) / dt * .5f; x2 = e; Under(ref x2, ref v2, f + s / (float)sub); if (x1.Y < .02f) { x1.Y = .02f; v1 *= .6f; } if (x2.Y < .012f) { x2.Y = .012f; v2 *= .6f; }
                }
            }
            if (loop) { fr[nf].R[A] = fr[0].R[A]; fr[nf].R[B] = fr[0].R[B]; } else for (int f = 0; f <= nf; f++) { float t = f / 30f, k = Max(1 - Ease(0, .10f, t), dead ? 0 : Ease(nf / 30f - .24f, nf / 30f, t)); if (k > 0) foreach (int b in new[] { A, B }) fr[f].R[b] = Quaternion.Slerp(fr[f].R[b], idle.R[b], k); }
            if (dead) Hold(fr, A, B);
            Parallel.For(0, nf + 1, Par, f =>
            {
                var p = fr[f]; Raise(p, A); float limp = act[f].Slump;
                if (dead && limp > 0) { var w = p.World(); var d = Vector3.Transform(d2 / l2, w[B].q); float fall = Math.Clamp((w[B].p.Y - .02f) / l2, 0, 1); var flat = Nz(d with { Y = 0 }, col.Out); p.R[B] = Mul(Conj(w[A].q), Mul(Ik.Aim(d, Vector3.Lerp(d, flat * Sqrt(1 - fall * fall) - Vector3.UnitY * fall, Ease(.3f, .9f, limp))), w[B].q)); } // 縮めたり持ち上げたりして浮いた先を、床へ向け直す
                Raise(p, B);
            });
        }
        half = null; if (dead) for (int f = 0; f <= nf; f++) Lay(fr[f], f / 30f * 1.5f / DeathSec, w[nf][body]);
    }
    /// <summary>崩れた裾を床へ寝かせる。上の節は腰から外へ低い山を作り、下の節は山の肩から床へ斜めに落ちる。平らに広げると、布の丸みの分だけ縁が宙に浮く。t は 1.5 秒の動きに直した秒、end は最後の腰。</summary>
    void Lay(Pose p, float t, (Vector3 p, Quaternion q) end)
    {
        int nc = Skirt.Cols.Count; half ??= Skirt.Cols.Select(c => { var side = Vector3.Cross(Vector3.UnitY, c.Out); return own[rig[c.B]].GroupBy(v => Vector3.Dot(skin.V[v] - c.J1, side) > 0 ? 0 : 1).OrderBy(g => g.Key).Select(g => g.ToArray()).ToArray(); }).ToArray(); var ahead = Vector3.Transform(Vector3.UnitZ, end.q); var yaw = Quaternion.CreateFromAxisAngle(Vector3.UnitY, Atan2(ahead.X, ahead.Z)); var ks = new float[nc]; if (t < .3f) return;
        for (int c = 0; c < nc; c++)
        {
            var col = Skirt.Cols[c]; int A = rig[col.A], B = rig[col.B]; float touch = .54f + .15f * (c * 3 % nc) / nc, k = ks[c] = Ease(touch, touch + .28f, t), puff = 1 - Ease(touch + .16f, 1.32f, t); if (k <= 0) continue; // 列ごとに時をずらして着き、はらんだ空気が抜けて沈む
            Vector3 d1 = Vector3.Transform(col.J1 - col.J0, yaw), d2 = Vector3.Transform(col.Tip - col.J1, yaw), u = Vector3.Transform(col.Out, yaw), o = end.p + Vector3.Transform(col.J0 - rig.B[body].Pos, end.q); float l1 = d1.Length(), l2 = d2.Length();
            float front = Pow(Max(0, col.Out.Z), 4), open = Min(86, Lie + 6 * Sin(c * 2.4f + 1) - 6 * front - 13 * puff) * PI / 180; var at = o + u * l1 * (.40f + .12f * Sin(c * 1.7f) - .42f * front); /* 前の列は引き寄せて、転げ落ちた頭の下に敷く */ at.Y = .01f + l2 * Cos(open);
            void Put(int b, Vector3? pos, Quaternion q) { var w = p.World(); var (up, uq) = w[rig.B[b].Parent]; if (pos is Vector3 to) p.T[b] = Vector3.Transform(Vector3.Lerp(w[b].p, to, k) - up, Conj(uq)) - (rig.B[b].Pos - rig.B[rig.B[b].Parent].Pos); p.R[b] = Mul(Conj(uq), Quaternion.Slerp(w[b].q, q, k)); }
            Put(A, null, Mul(Ik.Aim(d1, at - o), yaw)); Put(B, at, Mul(Ik.Aim(d2, u * Sin(open) - Vector3.UnitY * Cos(open)), yaw));
        }
        // 縁の布は隣の列にも引かれる。全部の列を置いてから、左右の傾きと高さを少しずつ合わせる
        for (int turn = 0; turn < 12; turn++) for (int c = 0; c < nc; c++) { int A = rig[Skirt.Cols[c].A], B = rig[Skirt.Cols[c].B]; float tilt = Math.Clamp((Low(p, half[c][0], 9) - Low(p, half[c][1], 9)) / .35f, -.3f, .3f), low; if (turn < 8 && ks[c] > 0) { var w = p.World(); p.R[B] = Mul(Conj(w[A].q), Mul(Quaternion.CreateFromAxisAngle(Vector3.Transform(Skirt.Cols[c].Out, yaw), -.3f * ks[c] * tilt), w[B].q)); }
            low = -.010f - Low(p, own[B], 9); if (low < 0) low *= ks[c]; p.T[B] += Vector3.Transform(new Vector3(0, low * .7f, 0), Conj(p.World()[A].q)); }
    }
    static ParallelOptions Par => new() { MaxDegreeOfParallelism = Tracer.Threads };
    /// <summary>倒れた最後の 0.2 秒を、最後の姿勢でぴたりと止める。</summary>
    static void Hold(List<Pose> fr, params int[] bones) { int n = fr.Count - 1; for (int f = Math.Max(0, n - 9); f < n; f++) foreach (int b in bones) { float k = Ease(n - 10, n - 3, f); fr[f].R[b] = Quaternion.Slerp(fr[f].R[b], fr[n].R[b], k); fr[f].T[b] = Vector3.Lerp(fr[f].T[b], fr[n].T[b], k); } }
    /// <summary>転がる物の高さを合わせる。横を向くと床からの高さが変わるので、決めの姿勢の y を「床からのすき間」とみなす。</summary>
    void Settle(Clip clip, Drift[] act) { var all = Enumerable.Range(0, skin.V.Count).ToArray(); for (int f = 0; f < act.Length; f++) { float k = Ease(.24f, .50f, f / 30f * 1.5f / DeathSec); if (k > 0) clip.Frames[f].T[body] += new Vector3(0, (act[f].Move.Y - Low(clip.Frames[f], all, 9)) * k, 0); } }
    /// <summary>その骨の付いた面が床の下へ出たら、骨ごと持ち上げる。</summary>
    void Raise(Pose p, int b)
    {
        var w = p.World(); float low = Low(p, own[b], 0);
        if (low < -.002f) { int up = rig.B[b].Parent; p.T[b] += Vector3.Transform(new Vector3(0, -low * 1.05f, 0), up < 0 ? Quaternion.Identity : Conj(w[up].q)); }
    }
    float Low(Pose p, int[] of, float low)
    {
        var w = p.World(); foreach (int v in of) { var (a, c, d, e) = skin.J[v]; var k = skin.Wt[v]; float y = 0; void A(int i, float x) { if (x > 0) y += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)).Y; } A(a, k.X); A(c, k.Y); A(d, k.Z); A(e, k.W); low = Min(low, y); } return low;
    }
    /// <summary>袖口や飾り布。手前の骨に付いたまま、先が重さで下を向き、遅れて振れる。</summary>
    void Dangle(Clip clip, string name, bool loop, Pose idle)
    {
        int b = rig[name], up = rig.B[b].Parent, nf = clip.Frames.Count - 1; const int sub = 8; float dt = 1f / 30 / sub; var rest = (rig.B[b].Tip ?? throw new Exception($"Floater: 骨「{name}」に先の位置（Tip）がありません")) - rig.B[b].Pos; float l = rest.Length(); var w = clip.Frames.Select(p => p.World()).ToArray(); Vector3 x = default, v = default; bool first = true, dead = clip.Name.EndsWith("_Death");
        (Vector3 o, Vector3 g) Goal(float f) { var (p, q) = Between(w, up, f); var o = p + Vector3.Transform(rig.B[b].Pos - rig.B[up].Pos, q); var own = Vector3.Transform(rest / l, q); return (o, Nz(own * .45f - Vector3.UnitY * .75f, own) * l); }
        for (int turn = loop ? -2 : 0; turn <= 0; turn++) for (int f = 0; f <= nf; f++)
        {
            if (first) { var (o, g) = Goal(0); x = o + g; first = false; } if (turn == 0) { var (o, _) = Goal(f); var q = w[f][up].q; var a = Vector3.Transform(rest, q); var turnTo = Ik.Aim(a, x - o); float an = 2 * Acos(Math.Clamp(Abs(turnTo.W), 0, 1)); if (an > .95f) turnTo = Quaternion.Slerp(Quaternion.Identity, turnTo, .95f / an); clip.Frames[f].R[b] = Mul(Conj(q), Mul(turnTo, q)); } if (f == nf) break;
            for (int s = 1; s <= sub; s++) { var (o, g) = Goal(f + s / (float)sub); v += ((o + g - x) * 190 - v * 11) * dt; x += v * dt; var e = o + Vector3.Normalize(x - o) * l; v += (e - x) / dt * .5f; x = e; if (x.Y < .015f) { x.Y = .015f; v *= .6f; } }
        }
        if (loop) clip.Frames[nf].R[b] = clip.Frames[0].R[b]; else for (int f = 0; f <= nf; f++) { float t = f / 30f, k = Max(1 - Ease(0, .10f, t), dead ? 0 : Ease(nf / 30f - .24f, nf / 30f, t)); if (k > 0) clip.Frames[f].R[b] = Quaternion.Slerp(clip.Frames[f].R[b], idle.R[b], k); } if (dead) Hold(clip.Frames, b);
    }
    /// <summary>手を離れた柄物を落とす。刃も柄も床に寝るまで回り、着いたら小さく跳ねて止まる。</summary>
    void Let(Clip clip, Drift[] act)
    {
        var fr = clip.Frames; int nf = fr.Count - 1, f0 = Array.FindIndex(act, a => a.GripR < .5f); if (f0 < 1) return; var p0 = rig.B[tool].Pos + fr[f0].T[tool]; var q0 = fr[f0].R[tool]; var v0 = (fr[f0].T[tool] - fr[f0 - 1].T[tool]) * 30 * .5f + new Vector3(-.35f, .25f, .45f); var ax = Vector3.Transform(Axis, q0); var ed = Vector3.Transform(Edge, q0); var fa = Nz(ax with { Y = 0 }, Vector3.UnitX); var fe = ed - fa * Vector3.Dot(ed, fa); fe = Nz(fe with { Y = 0 }, Vector3.Cross(fa, Vector3.UnitY)); var q1 = Mul(Mul(Shape.Frame(fa, fe), Conj(Shape.Frame(ax, ed))), q0); float land = -1; var at = p0;
        for (int f = f0; f <= nf; f++)
        {
            float t = (f - f0) / 30f, T = Sqrt(2 * p0.Y / 9.8f) + .08f, k = Ease(0, T, t); at += land < 0 && f > f0 ? new Vector3(v0.X, 0, v0.Z) / 30 : default; float y = p0.Y + v0.Y * t - 4.9f * t * t, s = land < 0 ? 0 : (t - land), hop = land < 0 ? 0 : 5 * Exp(-9 * s) * Abs(Sin(17 * s)); fr[f].R[tool] = Mul(Quaternion.CreateFromAxisAngle(fe, hop * PI / 180), Quaternion.Slerp(q0, q1, k)); if (t >= T && land < 0) land = t;
            fr[f].T[tool] = new Vector3(at.X, Max(land < 0 ? y : 0, 0), at.Z) - rig.B[tool].Pos; if (land >= 0) fr[f].T[tool] -= new Vector3(0, .3f, 0); Raise(fr[f], tool);
        }
        Hold(fr, tool);
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        if (Environment.GetEnvironmentVariable("MF_BLOW") is string mb) Attack = Enum.Parse<Blow>(mb); if (Environment.GetEnvironmentVariable("MF_SINK") is string ms) Death = Enum.Parse<Sink>(ms); // 型を見比べる時だけ使う
        rig = r; skin = mesh; foreach (var b in r.B) b.Hang = Skirt != null && b.Name.StartsWith("hem") || Hang.Contains(b.Name); int Must(string n) => r[n] >= 0 ? r[n] : throw new Exception($"Floater: 骨「{n}」がありません"); body = Must(Body); chest = r[Chest]; neck = r[Neck]; head = r[Head]; jaw = r[Jaw]; tool = Weapon == null ? -1 : Must(Weapon); if (tool >= 0 && r.B[tool].Parent != 0) throw new Exception($"Floater: 柄物の骨「{Weapon}」は root の子にしてください");
        H = mesh.V.Max(v => v.Y) - mesh.V.Min(v => v.Y); arms.Clear(); foreach (var s in new[] { "_r", "_l" }) if (r["arm" + s] >= 0) { int a = r["arm" + s], f = Must("fore" + s), h = r["hand" + s]; arms.Add(new Arm { A = a, F = f, H = h, S = r.B[a].Pos, E = r.B[f].Pos, W = h >= 0 ? r.B[h].Pos : r.B[f].Tip ?? throw new Exception($"Floater: 骨「fore{s}」に先の位置が要ります"), Right = s == "_r" }); } L = arms.Count > 0 ? arms.Average(a => Vector3.Distance(a.S, a.E) + Vector3.Distance(a.E, a.W)) : H * .35f;
        own = Enumerable.Range(0, r.B.Count).Select(_ => new List<int>()).Select((l, i) => Enumerable.Range(0, mesh.V.Count).Where(v => mesh.J[v].a == i).ToArray()).ToArray(); if (head >= 0 && jaw >= 0) own[head] = own[head].Concat(own[jaw]).ToArray(); /* あごが床に当たったら、頭ごと持ち上げる */ Gap = 0; var still = Idle(0); var acts = new List<Drift[]>();
        Clip Make(string n, float sec, bool loop, Func<float, Drift> at) { int c = (int)Round(sec * 30); var act = Enumerable.Range(0, c + 1).Select(i => at(loop && i == c ? 0 : i / (float)c * sec)).ToArray(); acts.Add(act); return new Clip { Name = $"AS_{name}_{n}", Frames = act.Select(Solve).ToList() }; }
        // 頭は体より少し遅れて動く
        Clip Keys(string n, float sec, List<(float t, Drift a)> k) { Tune?.Invoke(n, k); var tr = Track.Of(k.Select(x => (x.t, x.a.V))); return Make(n, sec, false, t => { float fade = Math.Clamp((sec - t) / .18f, 0, 1) * (n == "Hurt" ? .5f : 1); var v = (float[])tr(t).Clone(); Array.Copy(tr(Max(0, t - .030f * fade)), 9, v, 9, 4); return new Drift { V = v }; }); }
        var all = new List<Clip> { Make("Idle", IdleSec, true, Idle), Make("Walk", Cycle, true, Walk), Keys("Attack", AttackSec, AttackKeys?.Invoke(still) ?? Strikes(still)), Keys("Hurt", HurtSec, Hurts(still)), Keys("Death", DeathSec, Deaths(still)) };
        for (int i = 0; i < 5; i++) { bool loop = i < 2; if (Skirt != null) Cloth(all[i], acts[i], loop, all[0].Frames[0]); foreach (var h in Hang) Dangle(all[i], h, loop, all[0].Frames[0]); if (i == 4) foreach (var f in all[i].Frames) { foreach (var m in arms) foreach (int b in new[] { m.A, m.F, m.H }.Where(b => b >= 0)) Raise(f, b); foreach (var h in Hang) Raise(f, r[h]); } }
        if (tool >= 0) Let(all[4], acts[4]); if (Death == Sink.Plunge) Settle(all[4], acts[4]); foreach (var f in all[4].Frames) foreach (int b in new[] { body, chest, neck, head }.Where(b => b >= 0)) Raise(f, b); for (int i = 0; i < 5; i++) for (int f = 0; f < all[i].Frames.Count; f++) Extra?.Invoke(all[i].Frames[f], new[] { "Idle", "Walk", "Attack", "Hurt", "Death" }[i], i < 2 && f == all[i].Frames.Count - 1 ? 0 : f / (all[i].Frames.Count - 1f), f / 30f);
        if (Chains.Count > 0) { Dynamics.Solid(r, mesh, Chains); foreach (var b in r.B) b.Hang |= Skirt != null && b.Name.StartsWith("hem") || Hang.Contains(b.Name); new Dynamics(r, mesh).Run(all, Chains); } if (Gap > .01f) Console.WriteLine($"注意: Floater: 手が柄に最大 {Gap * 100:0.0} cm 届かない。柄物を体へ近づけるか、腕を長くする"); return all;
    }
}
