using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>
/// 宙に浮く頭・仮面・目玉の、体ぜんたいの動き。骨 1 番（body）だけを動かし、いまの拍を返す。残りの骨は、返った拍を使って敵ごとに付ける。
/// 攻撃は 0.2 秒目までに後ろへためて、0.38 秒目に前へ出る。倒れる時は Fall m だけ落とす（床より下は Props が持ち上げる）。
/// </summary>
public sealed class Hovering
{
    public float Bob = .06f, Tilt = 4, Lean = 14, Reach = .45f, Fall = 1.4f; public Vector3 Lie = new(-60, 20, 14);
    /// <summary>W 待機と移動の位相、Live 待機か移動なら 1、Walk 移動なら 1、Back ため、Hit 前へ出ている、Hurt 食らい、Down 倒れる 0〜1、Out 光や煙が消える 0〜1、Flop 床ではねる。</summary>
    public readonly record struct Beat(float W, float Live, float Walk, float Back, float Hit, float Hurt, float Down, float Out, float Flop);
    public Beat Move(Pose p, Props f, string n, float t)
    {
        float w = n == "Idle" ? 2 * PI * t / f.IdleSec : n == "Walk" ? 2 * PI * t / f.Cycle : 0, walk = n == "Walk" ? 1 : 0, back = n == "Attack" ? Props.Bell(t, 0, .20f, .25f, .36f) : 0, hit = n == "Attack" ? Props.Bell(t, .23f, .38f, .52f, .95f) : 0, hurt = n == "Hurt" ? Props.Bell(t, 0, .07f, .15f, .49f) : 0, d = n == "Death" ? t : 0;
        float x = Math.Clamp((d - .12f) / .50f, 0, 1), down = x * x, outs = Sdf.Smooth(.1f, 1f, d), flop = d > .62f ? Exp(-(d - .62f) * 5) * Abs(Sin((d - .62f) * 11)) : 0;
        p.T[1] = new Vector3(.02f * Sin(w) * walk, Bob * Sin(w), 0) + new Vector3(0, .09f, -.20f) * back + new Vector3(0, -.03f, Reach) * hit + new Vector3(.12f, .03f, -.22f) * hurt + new Vector3(0, -Fall * down + .14f * flop, 0);
        p.R[1] = Props.Ry(Tilt * .8f * Sin(w) * (1 - walk) + 30 * hurt + Lie.Y * down) * Props.Rx(Lean * walk - 16 * back + 15 * hit - 12 * hurt + Lie.X * down + 8 * flop) * Props.Rz(Tilt * Sin(w + 1.2f) - Tilt * Sin(1.2f) + 12 * hurt + Lie.Z * down);
        return new(w, n is "Idle" or "Walk" ? 1 : 0, walk, back, hit, hurt, down, outs, flop);
    }
}
