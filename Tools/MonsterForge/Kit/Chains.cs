using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>尾・触角・鎖・髪・翼など、ぶら下がって遅れて動く物。骨は「tail*」のように名前で選ぶ。待機と歩きでは揺れ、食らいでは振れ、倒れる時は力が抜けて床に寝る。どの動きの型でも使える。</summary>
public sealed class Chain
{
    /// <summary>骨の名前（空白区切り、* 可）。親子でつながった骨を 1 本の鎖として扱う。何本あってもよい。</summary>
    public string Bones;
    /// <summary>柔らかさ。0 が角のように固く、.5 が尾、1 が濡れた縄。</summary>
    public float Soft = .5f;
    /// <summary>待機と歩きで振る角度（度）と、その軸。1 周で Beat 回振る。先へ行くほど遅れて大きく振れる。</summary>
    public float Wag = 5; public int Beat = 1;
    /// <summary>振る軸。空なら、尾は縦の軸、翼は平たい面から自動（面の外へ曲がる向き。面の中で曲げると、膜が伸びてつぶれる）。</summary>
    public Vector3? Axis;
    /// <summary>左右対称に振る（翼の羽ばたき）。倒れたら、平たい面を床に向けて寝かせる。</summary>
    public bool Wing;
    /// <summary>倒れても力が抜けない（角・飾り）。床の当たりだけは取る。</summary>
    public bool Firm;
    /// <summary>布が、体の傾きに付いていかずに真下へ垂れる度合い（0〜1）。前かがみの攻撃で、前布が脚の間から後ろへ抜けるのを防ぐ。</summary>
    public float Drape;
    public Chain(string bones) { Bones = bones; }
    /// <summary>尾。</summary>
    public static Chain Tail(string bones, float soft = .5f, float wag = 6) => new(bones) { Soft = soft, Wag = wag };
    /// <summary>翼。flap は羽ばたく角度（度）、beat は 1 周の回数。</summary>
    public static Chain Wings(string bones, float flap = 8, int beat = 1, float soft = .35f) => new(bones) { Soft = soft, Wag = flap, Beat = beat, Wing = true };
}

/// <summary>長い衣の裾。前後左右 4 列、2 節ずつの骨で、脚に押されて開き、少し遅れて戻る。Biped.Skirt で作り、衣の部品の Hem に渡す。</summary>
public sealed class Hem
{
    public float Top, Low, RTop, RLow; /// <summary>脚の太さと、衣との隙間（m）。</summary>
    public float Leg = .06f, Gap = .02f;
    internal static readonly (string n, Vector3 u)[] Rows = { ("f", Vector3.UnitZ), ("b", -Vector3.UnitZ), ("l", Vector3.UnitX), ("r", -Vector3.UnitX) };
    internal float Mid => (Top + Low) / 2; internal Vector3 At(Vector3 u, float y) => u * (RTop + (RLow - RTop) * (Top - y) / (Top - Low)) + new Vector3(0, y, 0);
    internal void Bones(Rig r) { foreach (var (n, u) in Rows) { r.Add("hem1_" + n, "pelvis", At(u, Top), .05f); r.B[^1].Own = true; r.Add("hem2_" + n, "hem1_" + n, At(u, Mid), .05f, At(u, Low)); r.B[^1].Own = true; } }
    /// <summary>脚と腰の下に付くはずの分を、向きと高さで裾の骨へ配る。</summary>
    internal List<(int bone, float w)> Share(Rig r, Vector3 v, List<(int bone, float w)> auto)
    {
        var res = new List<(int, float)>(); float hem = 0, k = Sdf.Smooth(Top + .04f, Top - (Top - Low) * .18f, v.Y);
        // 袖は腕だけに、胴まわりは腕以外だけに付ける（下げた腕の袖口は腰のすぐ横に来るので、混ざると引き伸びる）
        bool Arm(int b) => r.B[b].Name is var n && (n.StartsWith("arm") || n.StartsWith("fore") || n.StartsWith("hand") || n.StartsWith("finger")); float R = RTop + (RLow - RTop) * Math.Clamp((Top - v.Y) / (Top - Low), 0, 1), arms = auto.Where(x => Arm(x.bone)).Sum(x => x.w);
        float pit = r["arm_l"] >= 0 ? r.B[r["arm_l"]].Pos.Y - Top : 0; if (v.Y < Top + pit * .9f)
        {
            float up = Sdf.Smooth(Top + pit * .1f, Top + pit * .8f, v.Y), sleeve = Sdf.Smooth(R + .02f - .05f * up, R + .05f + .07f * up, new Vector2(v.X, v.Z).Length()), low = Sdf.Smooth(Top + pit * .9f, Top + pit * .35f, v.Y); int fore = r[v.X > 0 ? "fore_l" : "fore_r"];
            float want = arms + (sleeve - arms) * low; if (sleeve > 0 && sleeve < 1 && low > 0) want = Sdf.Smooth(.2f, .8f, want);
            auto = auto.Select(x => (x.bone, Arm(x.bone) ? x.w * want / Max(arms, 1e-6f) : x.w * (1 - want) / Max(1 - arms, 1e-6f))).ToList(); if (arms < 1e-4f) auto.Add((fore, want)); if (arms > .9999f) auto.Add((r["pelvis"], 1 - want));
        }
        foreach (var (b, w) in auto) { string n = r.B[b].Name; bool leg = n.StartsWith("thigh") || n.StartsWith("shin") || n.StartsWith("foot") || n.StartsWith("toe"), hip = n is "pelvis" or "spine"; if (leg) { hem += w * k; res.Add((r["pelvis"], w * (1 - k))); } else if (hip) { hem += w * k; res.Add((b, w * (1 - k))); } else res.Add((b, w)); }
        var d = new Vector2(v.X, v.Z); d = d.LengthSquared() > 1e-8f ? Vector2.Normalize(d) : Vector2.UnitY; float down = Sdf.Smooth(Mid + (Top - Mid) * .45f, Mid - (Mid - Low) * .45f, v.Y);
        foreach (var (n, u) in Rows) { float a = Max(0, d.X * u.X + d.Y * u.Z); a *= a; if (a < 1e-4f) continue; res.Add((r["hem1_" + n], hem * a * (1 - down))); res.Add((r["hem2_" + n], hem * a * down)); } return res;
    }
}

/// <summary>できた動きに、鎖・翼・裾の揺れと床の当たりを足す。</summary>
public sealed class Dynamics
{
    readonly Rig rig; readonly Mesh skin; readonly int[][] own; readonly float dt = 1 / 30f; const int Sub = 6;
    public Dynamics(Rig r, Mesh m) { rig = r; skin = m; own = new int[r.B.Count][]; var g = Enumerable.Range(0, m.V.Count).GroupBy(v => m.J[v].a).ToDictionary(x => x.Key, x => x.Where((_, i) => i % 2 == 0).ToArray()); for (int i = 0; i < own.Length; i++) own[i] = g.GetValueOrDefault(i, Array.Empty<int>()); }
    static ParallelOptions Par => new() { MaxDegreeOfParallelism = Tracer.Threads };
    static bool Is(Clip c, string n) => c.Name.EndsWith("_" + n);
    static bool Hit(string pat, string name) => Builder.Match(pat, name);
    /// <summary>力が抜けて垂れる骨に印を付け、体を床へ下ろす時に数える点を返す。翼や尾まで数えると、倒れた体が宙に浮く。</summary>
    public static bool[] Solid(Rig rig, Mesh m, List<Chain> chains) { foreach (var b in rig.B) b.Hang = chains.Any(c => !c.Firm && Hit(c.Bones, b.Name)); return m.J.Select(j => !rig.B[j.a].Hang).ToArray(); }

    /// <summary>clips の先頭は待機。鎖どうしは順番に計算するので、枝分かれした物も書ける。</summary>
    public void Run(List<Clip> clips, List<Chain> chains, Hem hem = null)
    {
        foreach (var c in chains)
        {
            var on = Enumerable.Range(0, rig.B.Count).Where(i => Hit(c.Bones, rig.B[i].Name)).ToHashSet(); if (on.Count == 0) throw new Exception($"鎖「{c.Bones}」に当たる骨がありません"); var used = new HashSet<int>();
            foreach (int b in on.OrderBy(i => i)) { if (used.Contains(b)) continue; var line = new List<int> { b }; used.Add(b); while (true) { int n = Enumerable.Range(0, rig.B.Count).FirstOrDefault(i => rig.B[i].Parent == line[^1] && on.Contains(i) && !used.Contains(i), -1); if (n < 0) break; line.Add(n); used.Add(n); } One(clips, c, line.ToArray()); }
        }
        if (hem != null) { var start = new Quaternion[8]; var move = new Vector3[8]; foreach (var k in clips) Cloth(k, hem, start, move); }
    }

    // ───── 鎖 ─────
    void One(List<Clip> clips, Chain c, int[] line)
    {
        int n = line.Length; var rest = new Vector3[n]; var rad = new float[n]; float side = rig.B[line[0]].Pos.X + (n > 1 ? rig.B[line[1]].Pos.X : (rig.B[line[0]].Tip ?? rig.B[line[0]].Pos).X) < 0 ? -1 : 1;
        for (int i = 0; i < n; i++) { var b = rig.B[line[i]]; var tip = i + 1 < n ? rig.B[line[i + 1]].Pos : b.Tip ?? b.Pos + (i > 0 ? rest[i - 1] * .8f : (b.Pos - rig.B[b.Parent].Pos) * .8f); rest[i] = tip - b.Pos; if (rest[i].LengthSquared() < 1e-8f) rest[i] = new(0, -.02f, 0); var u = Vector3.Normalize(rest[i]); var r = own[line[i]].Select(v => { var q = skin.V[v] - b.Pos; return (q - u * Vector3.Dot(q, u)).Length(); }).OrderBy(x => x).ToArray(); rad[i] = r.Length == 0 ? .01f : c.Wing ? .01f : r[r.Length / 2]; }
        var normal = c.Wing ? Flat(line) : Vector3.UnitY; var axis = c.Axis ?? Vector3.UnitY; bool auto = c.Wing && c.Axis == null; if (auto) { var span = Nz(rest.Aggregate((a, b) => a + b)); axis = Nz(Vector3.Cross(normal, span)); var go = Vector3.Cross(axis, span); if ((Abs(go.Y) > .6f ? go.Y : -go.Z) < 0) axis = -axis; if (Vector3.Cross(normal, span).Y < 0) normal = -normal; } Quaternion[] idle0 = null, base0 = null; float soft = Math.Clamp(c.Soft, 0, 1), om = 42 - 32 * soft;
        foreach (var clip in clips)
        {
            bool loop = Is(clip, "Idle") || Is(clip, "Walk"), dead = Is(clip, "Death"); int nf = clip.Frames.Count - 1; var fr = clip.Frames; var up = fr.Select(p => p.World()[rig.B[line[0]].Parent]).ToArray(); var own0 = fr.Select(p => line.Select(b => p.R[b]).ToArray()).ToArray();
            base0 ??= own0[0]; Quaternion Goal(int i, float f, float phase) { int a = Math.Clamp((int)f, 0, nf), b = Math.Min(nf, a + 1); var q = Quaternion.Slerp(own0[a][i], own0[b][i], f - a); if (!loop) return idle0 == null ? q : Quaternion.Normalize(idle0[i] * Quaternion.Conjugate(base0[i]) * q); float w = c.Wag * (Is(clip, "Walk") ? 1.4f : 1) * (n == 1 ? 1 : .45f + .9f * i / (n - 1f)) * Sin(2 * PI * phase * c.Beat - i * .75f + (c.Wing ? 0 : line[0] * 1.7f)) * PI / 180; var turn = Quaternion.CreateFromAxisAngle(axis, w * (c.Wing && !auto ? side : 1)); if (auto && i == 0) turn = Quaternion.CreateFromAxisAngle(normal, c.Wag * .4f * (1 - Abs(normal.Y)) * Sin(2 * PI * phase * c.Beat + 1) * PI / 180) * turn; /* 付け根だけは面の中でも回し、翼ごと上下させる */ return Quaternion.Normalize(q * turn); }
            (Vector3 p, Quaternion q) Up(float f) { int a = Math.Clamp((int)f, 0, nf), b = Math.Min(nf, a + 1); return (Vector3.Lerp(up[a].p, up[b].p, f - a), Quaternion.Slerp(up[a].q, up[b].q, f - a)); }
            var x = new Vector3[n + 1]; var v = new Vector3[n + 1]; var par = rig.B[rig.B[line[0]].Parent].Pos; var world = new Quaternion[n]; var res = new Quaternion[nf + 1][];
            void Aim(float f, float phase, Quaternion[] w) { var (pp, pq) = Up(f); for (int i = 0; i < n; i++) { var want = Quaternion.Normalize((i == 0 ? pq : w[i - 1]) * Goal(i, f, phase)); w[i] = Quaternion.Normalize(Ik.Aim(Vector3.Transform(rest[i], want), x[i + 1] - x[i]) * want); } }
            { var (pp, pq) = Up(0); x[0] = pp + Vector3.Transform(rig.B[line[0]].Pos - par, pq); var q = pq; for (int i = 0; i < n; i++) { q = Quaternion.Normalize(q * Goal(i, 0, 0)); x[i + 1] = x[i] + Vector3.Transform(rest[i], q); } }
            for (int turn = loop ? -2 : 0; turn <= 0; turn++) for (int f = 0; f <= nf; f++)
            {
                if (turn == 0) { Aim(f, f / (float)nf, world); var l = res[f] = new Quaternion[n]; var q = up[f].q; for (int i = 0; i < n; i++) { l[i] = Quaternion.Normalize(Quaternion.Conjugate(q) * world[i]); q = world[i]; } } if (f == nf) break;
                for (int s = 1; s <= Sub; s++)
                {
                    float t = f + s / (float)Sub, h = dt / Sub, limp = dead && !c.Firm ? Sdf.Smooth(.12f, .38f, t / nf) : 0, k = om * om * Pow(1 - limp, 2) + .5f * limp, damp = 2 * (.55f - .2f * soft) * Sqrt(k) + 1.5f * limp, lim = (c.Wing ? 32 : 30 + 30 * soft + 15 * limp) * PI / 180 /* 翼は、1 つの節で折れると膜が伸びる */; var (pp, pq) = Up(t); x[0] = pp + Vector3.Transform(rig.B[line[0]].Pos - par, pq); var q = pq;
                    for (int i = 0; i < n; i++)
                    {
                        q = Quaternion.Normalize(q * Goal(i, t, t / nf)); if (c.Drape > 0) q = Quaternion.Normalize(Quaternion.Slerp(Quaternion.Identity, Ik.Aim(Vector3.Transform(rest[i], q), -Vector3.UnitY), c.Drape * (1 - limp)) * q); var to = x[i] + Vector3.Transform(rest[i], q); var old = x[i + 1]; var a = (to - old) * k - v[i + 1] * damp + new Vector3(0, -16 * limp, 0); var y = old + (v[i + 1] + a * h) * h; float len = rest[i].Length(); var g = to - x[i]; var e = y - x[i]; float an = Acos(Math.Clamp(Vector3.Dot(g, e) / Max(1e-9f, g.Length() * e.Length()), -1, 1)); if (an > lim) e = Vector3.Transform(g, Quaternion.Slerp(Quaternion.Identity, Ik.Aim(g, e), lim / an)); y = x[i] + Vector3.Normalize(e) * len; // 1 つの節だけが折れないよう、曲がりを抑える
                        if (y.Y < rad[i]) { y.Y = rad[i]; var o = y - x[i]; float flat = Sqrt(o.X * o.X + o.Z * o.Z), want = Sqrt(Max(0, len * len - o.Y * o.Y)); if (flat > 1e-5f) y = new(x[i].X + o.X / flat * want, y.Y, x[i].Z + o.Z / flat * want); y = Vector3.Lerp(y, new(old.X, y.Y, old.Z), .3f * limp); }
                        v[i + 1] = (y - old) / h; if (v[i + 1].Length() > 12) v[i + 1] *= 12 / v[i + 1].Length(); x[i + 1] = y; q = Quaternion.Normalize(Ik.Aim(Vector3.Transform(rest[i], q), y - x[i]) * q);
                    }
                }
            }
            if (loop) res[nf] = res[0]; for (int f = 0; f <= nf; f++)
            {
                float t = f * dt, end = nf * dt, back = loop || dead || idle0 == null ? 0 : Sdf.Smooth(end - .22f, end, t); for (int i = 0; i < n; i++) { var q = res[f][i]; if (f == 0 && !loop && idle0 != null) q = idle0[i]; if (back > 0) q = Quaternion.Slerp(q, idle0[i], back); fr[f].R[line[i]] = q; }
            }
            if (loop && idle0 == null) { Parallel.For(0, nf + 1, Par, f => Floor(fr[f], line)); idle0 = line.Select(b => fr[0].R[b]).ToArray(); continue; }
            Parallel.For(0, nf + 1, Par, f => { if (c.Wing && dead) Lay(fr[f], line, rest, normal, Sdf.Smooth(.35f, .75f, f / (float)nf)); Floor(fr[f], line); });
            if (dead) { Settle(fr, line); Parallel.For(Math.Max(0, nf - 8), nf, Par, f => Floor(fr[f], line)); }
        }
    }
    /// <summary>倒れた最後の 0.15 秒を、最後の姿勢でぴたりと止める。</summary>
    static void Settle(List<Pose> fr, int[] line) { int n = fr.Count - 1; for (int f = Math.Max(0, n - 8); f < n; f++) foreach (int b in line) fr[f].R[b] = Quaternion.Slerp(fr[f].R[b], fr[n].R[b], Sdf.Smooth(n - 9, n - 3, f)); }
    // 平たい部品の、面の向き（点の散らばりがいちばん小さい向き）
    Vector3 Flat(int[] line)
    {
        var p = line.SelectMany(b => own[b]).Select(v => skin.V[v]).ToArray(); if (p.Length < 4) return Vector3.UnitZ; var c = p.Aggregate(Vector3.Zero, (a, b) => a + b) / p.Length; var best = Vector3.UnitZ; float low = 1e9f; for (int i = 0; i < 400; i++) { float y = 1 - (i + .5f) / 400, r = Sqrt(1 - y * y), a = i * 2.39996f; var d = new Vector3(Cos(a) * r, y, Sin(a) * r); float s = 0; foreach (var q in p) { float e = Vector3.Dot(q - c, d); s += e * e; } if (s < low) { low = s; best = d; } } return best;
    }
    // 倒れた翼を、付け根の節から先まで床へ寝かせる。平たい面を床に向け、先を床へ付ける
    void Lay(Pose p, int[] line, Vector3[] rest, Vector3 normal, float k)
    {
        if (k <= 0) return; var w = p.World(); int up = rig.B[line[0]].Parent; var q0 = w[line[0]].q; var x = w[line[0]].p; var h = Vector3.Transform(Nz(rest.Aggregate((a, b) => a + b)), q0) with { Y = 0 };
        if (h.Length() < .4f) { var o = Vector3.Transform(normal, q0) with { Y = 0 }; var body = x - w[up].p; if (Vector3.Dot(o, body) < 0) o = -o; h += Nz(o); } h = Nz(h); float s = Vector3.Transform(normal, q0).Y < 0 ? -1 : 1; var par = w[up].q;
        for (int i = 0; i < line.Length; i++)
        {
            float len = rest[i].Length(), dy = Math.Clamp((.015f - x.Y) / len, -.92f, .3f); var d = h * Sqrt(1 - dy * dy) + new Vector3(0, dy, 0); var u = Vector3.UnitY * s; u = Nz(u - d * Vector3.Dot(u, d)); var to = Quaternion.Normalize(Basis(d, u) * Quaternion.Conjugate(Basis(rest[i], normal))); var q = Quaternion.Slerp(w[line[i]].q, to, k);
            p.R[line[i]] = Quaternion.Normalize(Quaternion.Conjugate(par) * q); par = q; x += Vector3.Transform(rest[i], q);
        }
    }
    static Vector3 Nz(Vector3 v) => v.LengthSquared() > 1e-12f ? Vector3.Normalize(v) : Vector3.UnitZ;
    float Y(int v, (Vector3 p, Quaternion q)[] w, out Vector3 at) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; var s = Vector3.Zero; void A(int i, float x) { if (x > 0) s += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); at = s; return s.Y; }
    /// <summary>床より下へ出た骨を、付け根から順に持ち上げる。</summary>
    public void Floor(Pose p, int[] line, bool lift = true)
    {
        // 1 周目は次の節の分も見て持ち上げる（付け根が床の下だと、先の骨だけでは直せない）
        void Raise(int turn) { for (int i = 0; i < line.Length; i++) for (int it = 0; it < 9; it++)
        {
            int b = line[i];
            var w = p.World(); float low = -.001f; Vector3 at = default; foreach (int v in turn == 0 && i + 1 < line.Length ? own[b].Concat(own[line[i + 1]]) : own[b]) { float y = Y(v, w, out var q); if (y < low) { low = y; at = q; } } if (low >= -.001f) break;
            var o = at - w[b].p; var flat = new Vector3(o.X, 0, o.Z); float l = flat.Length(); if (l < .01f) break; var axis = Vector3.Cross(flat / l, Vector3.UnitY); float a = Math.Clamp(-low / l * 1.1f, 0, .5f); var up = w[rig.B[b].Parent].q; p.R[b] = Quaternion.Normalize(Quaternion.Conjugate(up) * Quaternion.CreateFromAxisAngle(axis, a) * w[b].q);
        } }
        Raise(0); Raise(1); // 体の下に敷かれた付け根は、回しても上がらない。骨ごと少し持ち上げ、その分だけ先の節も直す
        if (!lift) return; { var w = p.World(); float low = 0; foreach (int v in own[line[0]]) low = Min(low, Y(v, w, out _)); if (low < -.002f) p.T[line[0]] += Vector3.Transform(new Vector3(0, Min(-low, .08f), 0), Quaternion.Conjugate(w[rig.B[line[0]].Parent].q)); } Raise(1);
    }

    // ───── 裾 ─────
    static Quaternion Basis(Vector3 y, Vector3 n) { y = Vector3.Normalize(y); n = Vector3.Normalize(n - y * Vector3.Dot(n, y)); var z = Vector3.Cross(n, y); return Quaternion.CreateFromRotationMatrix(new(n.X, n.Y, n.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1)); }
    void Cloth(Clip clip, Hem h, Quaternion[] idleR, Vector3[] idleT)
    {
        bool idle = Is(clip, "Idle"), loop = idle || Is(clip, "Walk"), dead = Is(clip, "Death"); int nf = clip.Frames.Count - 1; var fr = clip.Frames; int hip = rig["pelvis"]; var hp = rig.B[hip].Pos; var worlds = fr.Select(p => p.World()).ToArray(); var a = new float[4, 2]; var va = new float[4, 2]; bool first = true;
        for (int turn = loop ? -2 : 0; turn <= 0; turn++) for (int f = 0; f <= nf; f++)
        {
            var w = worlds[f]; var (pp, pq) = w[hip]; var bones = new[] { "l", "r" }.Select(s => new[] { "thigh_", "shin_", "foot_" }.Select(n => w[rig[n + s]].p).ToArray()).ToArray(); var feet = new[] { "l", "r" }.Select(s => { int b = rig["foot_" + s]; int t = rig["toe_" + s]; var e = t >= 0 ? rig.B[t].Tip ?? rig.B[t].Pos : rig.B[b].Tip ?? rig.B[b].Pos + new Vector3(0, 0, .12f); return w[b].p + Vector3.Transform(e - rig.B[b].Pos, w[b].q); }).ToArray();
            var pts = new List<Vector3>(); for (int s = 0; s < 2; s++) { var q = bones[s]; for (int i = 1; i <= 5; i++) { pts.Add(Vector3.Lerp(q[0], q[1], i / 5f)); pts.Add(Vector3.Lerp(q[1], q[2], i / 5f)); } pts.Add(feet[s]); pts.Add(Vector3.Lerp(q[2], feet[s], .5f)); }
            var u0 = Vector3.Transform(Vector3.UnitY, pq); float lie = Sdf.Smooth(.25f, .85f, 1 - u0.Y); var legs = Nz(bones[0][2] - bones[0][0] + bones[1][2] - bones[1][0]); var D = Nz(Vector3.Lerp(-Vector3.UnitY, legs, lie)); var pose = turn == 0 ? fr[f] : null; float hemUp = Max(.004f, h.Low * .35f);
            for (int c = 0; c < 4; c++)
            {
                var (n, u) = Hem.Rows[c]; var T0 = h.At(u, h.Top); var M0 = h.At(u, h.Mid); var L0 = h.At(u, h.Low); var o = Vector3.Transform(u, pq); o = Nz(o - D * Vector3.Dot(o, D)); var T = pp + Vector3.Transform(T0 - hp, pq); float l1 = Vector3.Distance(T0, M0), l2 = Vector3.Distance(M0, L0), rest = Atan2(h.RLow - h.RTop, h.Top - h.Low);
                float Need(Vector3 from, float len, float min) { float r = min; foreach (var p in pts) { float s = Vector3.Dot(p - from, D), x = Vector3.Dot(p - from, o) + h.Leg + h.Gap, side = Vector3.Dot(p - from, Vector3.Cross(D, o)); if (x > .01f) x += Min(side * side / x, x) * .8f; /* 斜め前の足は、2 列の間に来るので余分に開く */ if (s > len * .12f && s < len * 1.15f) r = Max(r, Atan2(x, s)); } return Min(r, 1.45f); }
                Vector3 Dir(float g) => Nz(D * Cos(g) + o * Sin(g)); float floor1 = -1;
                float n1 = Need(T, l1, -.2f), t1 = Max(rest, n1); Step(c, 0, t1, Max(n1, floor1)); var d1 = Dir(a[c, 0]); var M = T + d1 * l1; float sink = 0; if (lie < .5f) { sink = Math.Clamp(hemUp - (M.Y + Dir(rest).Y * l2), 0, l1 * .45f) * (1 - lie * 2); M -= d1 * sink * Min(1, 1 / Max(.3f, -d1.Y)); }
                float n2 = Need(M, l2, -.2f), t2 = Max(rest, n2); if (lie < .5f) { float drop = Math.Clamp((M.Y - hemUp) / l2, .05f, 1); t2 = Max(t2, Acos(drop)); n2 = Max(n2, Acos(drop)); } Step(c, 1, t2, n2); var d2 = Dir(a[c, 1]);
                if (pose == null) continue; int b1 = rig["hem1_" + n], b2 = rig["hem2_" + n]; var q1 = Quaternion.Normalize(Basis(d1, o) * Quaternion.Conjugate(Basis(M0 - T0, u))); var q2 = Quaternion.Normalize(Basis(d2, o) * Quaternion.Conjugate(Basis(L0 - M0, u))); pose.R[b1] = Quaternion.Normalize(Quaternion.Conjugate(pq) * q1); pose.R[b2] = Quaternion.Normalize(Quaternion.Conjugate(q1) * q2); pose.T[b2] = Vector3.Transform(M - T - d1 * l1, Quaternion.Conjugate(q1));
            }
            first = false; void Step(int c, int j, float to, float min) { if (first) { a[c, j] = to; va[c, j] = 0; return; } const float om = 15; for (int s = 0; s < 4; s++) { va[c, j] += ((to - a[c, j]) * om * om - va[c, j] * 1.1f * om) * dt / 4; a[c, j] += va[c, j] * dt / 4; } if (a[c, j] < min) { a[c, j] = min; va[c, j] = Max(0, va[c, j]); } if (a[c, j] > 1.5f) { a[c, j] = 1.5f; va[c, j] = 0; } }
        }
        var ids = Hem.Rows.SelectMany(r => new[] { rig["hem1_" + r.n], rig["hem2_" + r.n] }).ToArray(); if (loop) for (int i = 0; i < 8; i++) { fr[nf].R[ids[i]] = fr[0].R[ids[i]]; fr[nf].T[ids[i]] = fr[0].T[ids[i]]; }
        Parallel.For(0, nf + 1, Par, f => { for (int r = 0; r < 4; r++) Floor(fr[f], new[] { ids[r * 2], ids[r * 2 + 1] }, false); }); if (idle) for (int i = 0; i < 8; i++) { idleR[i] = fr[0].R[ids[i]]; idleT[i] = fr[0].T[ids[i]]; }
        if (!loop) for (int f = 0; f <= nf; f++) { float k = f == 0 ? 1 : dead ? 0 : Sdf.Smooth(nf - 6, nf, f); if (k > 0) for (int i = 0; i < 8; i++) { fr[f].R[ids[i]] = Quaternion.Slerp(fr[f].R[ids[i]], idleR[i], k); fr[f].T[ids[i]] = Vector3.Lerp(fr[f].T[ids[i]], idleT[i], k); } } if (dead) Settle(fr, ids);
    }
}
