using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>
/// 骨組みの無い「物」の敵（岩・結晶・貝・飛ぶ刃・空の兜）の 5 つの動き。姿勢は Act に自分で書く。
/// Act(姿勢, 動きの名前, 秒)。攻撃・食らい・倒れるは、待機の 0 秒の形から始める（Rest で写してから、包絡 Bell を掛けた量を足す）。
/// Crumbles が真なら、倒れる時は Fall.Start 秒から部品がばらばらに落ちる。
/// </summary>
public sealed class Props
{
    public float IdleSec = 3, Cycle = 1, AttackSec = 1, HurtSec = .5f, DeathSec = 1.5f;
    public Action<Pose, string, float> Act; public bool Crumbles = true; public Crumble Fall = new() { Drop = new(), Near = 1, Start = .12f };
    /// <summary>a で 0、b〜c で 1、d で 0 になる山。</summary>
    public static float Bell(float t, float a, float b, float c, float d) => Sdf.Smooth(a, b, t) * (1 - Sdf.Smooth(c, d, t));
    public static Quaternion Rx(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitX, deg * PI / 180);
    public static Quaternion Ry(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitY, deg * PI / 180);
    public static Quaternion Rz(float deg) => Quaternion.CreateFromAxisAngle(Vector3.UnitZ, deg * PI / 180);
    /// <summary>床より下へ出た分だけ、全体を持ち上げる。</summary>
    static void Afloor(Rig rig, Mesh m, Pose p)
    {
        var w = p.World(); float low = 0; float[] Ws(Vector4 v) => new[] { v.X, v.Y, v.Z, v.W };
        for (int v = 0; v < m.V.Count; v += 2) { var j = m.J[v]; var k = Ws(m.Wt[v]); float y = 0; int i = 0; foreach (int b in new[] { j.a, j.b, j.c, j.d }) { if (k[i] > 0) y += k[i] * (w[b].p + Vector3.Transform(m.V[v] - rig.B[b].Pos, w[b].q)).Y; i++; } low = Min(low, y); }
        if (low < -.001f) for (int b = 1; b < rig.B.Count; b++) if (rig.B[b].Parent == 0) p.T[b] += new Vector3(0, -low, 0);
    }
    public List<Clip> Clips(string name, Rig rig, Mesh mesh)
    {
        Clip Do(string n, float sec, bool loop) { int c = (int)Round(sec * 30); var k = new Clip { Name = $"AS_{name}_{n}" }; for (int i = 0; i <= c; i++) { var p = new Pose(rig); Act(p, n, loop && i == c ? 0 : i / 30f); Afloor(rig, mesh, p); k.Frames.Add(p); } return k; }
        var all = new List<Clip> { Do("Idle", IdleSec, true), Do("Walk", Cycle, true), Do("Attack", AttackSec, false), Do("Hurt", HurtSec, false), Do("Death", DeathSec, false) }; if (Crumbles) Fall.Run(rig, mesh, all[4]); return all;
    }
}

/// <summary>人の上半身と、床に巻いた尾（人魚・蛇の剣士）をつなぐ。</summary>
public static class Naga
{
    /// <summary>尾の付け根の骨を、腰の傾きと上下に付いていかせず、床に水平に保つ。倒れる時は付け根をゆるめて寝かせ、次の節から先だけを床に保つ。Build の後に呼ぶ。</summary>
    public static void Rooted(this Biped j, string bone = "tail0", string next = "tail1")
    {
        var before = j.Extra; var rig = j.Rig; j.Extra = (p, n, u, t) =>
        {
            before?.Invoke(p, n, u, t); void Hold(int b, float k, bool follow)
            {
                int up = rig.B[b].Parent; var w = p.World(); var q = w[up].q; var inv = Quaternion.Conjugate(q); p.R[b] = Quaternion.Slerp(Quaternion.Identity, inv, k) * p.R[b]; var rest = rig.B[b].Pos; var now = w[up].p + Vector3.Transform(rest - rig.B[up].Pos, q);
                var want = follow ? new Vector3(now.X, rest.Y, now.Z) : new Vector3(rest.X + (w[up].p.X - rig.B[up].Pos.X), rest.Y, rest.Z + (w[up].p.Z - rig.B[up].Pos.Z)); p.T[b] += Vector3.Transform((want - now) * k, inv);
            }
            float loose = n == "Death" ? Sdf.Smooth(.15f, .6f, t) : 0; Hold(rig[bone], 1 - loose, false); Hold(rig[next], 1, true);
        };
    }
}
