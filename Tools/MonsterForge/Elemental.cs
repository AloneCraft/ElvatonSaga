using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>エレメンタル（019）。四次元の立方体（超立方体）を、W 方向へ回しながら三次元へ映した結晶（DEC-421）。
/// 16 個の角がそれぞれ骨で、24 枚の面は 4 つの角につながる。角を動かすだけで、面が裏返るように入れ替わって形が変わる。
/// 骨は移動だけをするので、面の向き（法線）は材質が画面の上で求める（ue_elemental.py）。</summary>
public static class Elemental
{
    const float Size = .30f, Depth = 3.2f;   // 立方体の半分の長さ（m）と、W 方向の目の遠さ（小さいほど手前の角が大きくふくらむ）
    /// <summary>荷電粒子砲の溜め・照射・戻り（秒）。C++ の EvsCombat::ParticleBeam と同じ値にする。</summary>
    public const float ChargeSec = 2, FireSec = .6f, RecoverSec = .6f;
    static readonly Vector3 C = new(0, 1, 0);
    static readonly Quaternion Corner = Ik.Aim(new(1, 1, 1), Vector3.UnitY), Muzzle = Props.Rz(45);   // 角を上にした向き／四角い筒を正面へ向けた向き

    /// <summary>角 i を、ZW・XW・YW の面で回して（ラジアン）、三次元へ映す。</summary>
    static Vector3 Project(int i, float zw, float xw, float yw, float d)
    {
        float x = (i & 1) * 2 - 1, y = (i >> 1 & 1) * 2 - 1, z = (i >> 2 & 1) * 2 - 1, w = (i >> 3 & 1) * 2 - 1;
        static void Turn(ref float a, ref float b, float t) { float c = Cos(t), s = Sin(t); (a, b) = (a * c - b * s, a * s + b * c); }
        Turn(ref z, ref w, zw); Turn(ref x, ref w, xw); Turn(ref y, ref w, yw); return new Vector3(x, y, z) * (d / (d - w));
    }
    /// <summary>四分の一回転ごとに止まりかける回り方。steps は（始め, 終わり）の秒。四分の一回ると、同じ形に戻る。</summary>
    static float Quarters(float t, params (float a, float b)[] steps) => steps.Sum(s => Sdf.Smooth(s.a, s.b, t)) * PI / 2;

    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", C, .3f, C + Vector3.UnitY * .5f); rig.Add("core", "body", C, .1f, C + Vector3.UnitY * .1f); var rest = new Vector3[16]; int[] bone = new int[16];
        for (int i = 0; i < 16; i++) { rest[i] = Vector3.Transform(Project(i, 0, 0, 0, Depth) * Size, Corner); bone[i] = rig.Add("v" + i, "body", C + rest[i], .05f, C + rest[i] * 1.1f); }
        Look Shade(Point p, bool frame) { var n = Vector3.Dot(p.N, p.D) > 0 ? -p.N : p.N; var r = Vector3.Reflect(p.D, n); float sky = Sdf.Smooth(-.4f, .9f, r.Y), rim = Pow(1 - Math.Clamp(-Vector3.Dot(p.D, n), 0, 1), 3); var c = Vector3.Lerp(new(.05f, .002f, .035f), new(.62f, .04f, .36f), sky) + new Vector3(1, .5f, .85f) * rim * .6f; return frame ? new Look { Color = new(.5f, .03f, .3f), Emissive = new Vector3(1f, .22f, .62f) * (.35f + .8f * sky), Alpha = 1 } : new Look { Color = default, Emissive = c * .8f, Alpha = .72f + .28f * rim }; }
        Mesh frame = new() { Name = "frame", Mat = new Mat { Name = "Frame", TwoSided = true, Fn = p => Shade(p, true) } }, glass = new() { Name = "glass", Mat = new Mat { Name = "Glass", TwoSided = true, Fn = p => Shade(p, false) } }, core = new() { Name = "core", Mat = new Mat { Name = "Core", TwoSided = true, Fn = p => new Look { Emissive = new(3, 2.2f, 2.8f), Alpha = 1 } } };
        // 面の上の点。4 つの角からの近さを、そのまま骨の割り当てにする（角がどう動いても、面はまっすぐ張る）
        void Patch(Mesh m, int[] k, float u0, float v0, float u1, float v1, int nu, int nv)
        {
            int o = m.V.Count; for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) { float u = u0 + (u1 - u0) * i / nu, v = v0 + (v1 - v0) * j / nv; var w = new Vector4((1 - u) * (1 - v), u * (1 - v), u * v, (1 - u) * v); m.V.Add(C + rest[k[0]] * w.X + rest[k[1]] * w.Y + rest[k[2]] * w.Z + rest[k[3]] * w.W); m.T.Add(new(u, v)); m.J.Add((bone[k[0]], bone[k[1]], bone[k[2]], bone[k[3]])); m.Wt.Add(w); }
            for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) { int a = o + j * (nu + 1) + i, b = a + nu + 1; m.Tri(a, a + 1, b + 1); m.Tri(a, b + 1, b); }
        }
        const float f = .10f; for (int p = 0; p < 4; p++) for (int q = p + 1; q < 4; q++) for (int s = 0; s < 16; s++)
        {
            if ((s >> p & 1) == 1 || (s >> q & 1) == 1) continue; int[] k = { s, s | 1 << p, s | 1 << p | 1 << q, s | 1 << q };
            Patch(frame, k, 0, 0, 1, f, 6, 1); Patch(frame, k, 0, 1 - f, 1, 1, 6, 1); Patch(frame, k, 0, f, f, 1 - f, 1, 6); Patch(frame, k, 1 - f, f, 1, 1 - f, 1, 6); Patch(glass, k, f, f, 1 - f, 1 - f, 4, 4);
        }
        void Gem(Mesh m, Vector3 at, float r, int b) { Vector3[] e = { Vector3.UnitX, Vector3.UnitZ, -Vector3.UnitX, -Vector3.UnitZ }; for (int i = 0; i < 8; i++) { int o = m.V.Count; var top = i < 4 ? Vector3.UnitY : -Vector3.UnitY; foreach (var d in new[] { top, e[i % 4], e[(i + 1) % 4] }) { m.V.Add(at + d * r); m.T.Add(new(.05f, .05f)); m.J.Add((b, b, b, b)); m.Wt.Add(new(1, 0, 0, 0)); } if (i < 4) m.Tri(o, o + 2, o + 1); else m.Tri(o, o + 1, o + 2); } }
        for (int i = 0; i < 16; i++) Gem(frame, C + rest[i], .034f, bone[i]); Gem(core, C, .10f, rig["core"]);
        foreach (var m in new[] { frame, glass, core }) m.SmoothNormals();

        // 形：W の回転と、向き・大きさ・前後ののび。体の位置と傾きは body の骨が持つ（Niagara もそれについていく）
        void Set(Pose p, float zw, float xw, float yw, float d, float s, Quaternion q, float along, Vector3 move, Quaternion lean) { p.T[1] = move; p.R[1] = lean; for (int i = 0; i < 16; i++) p.T[bone[i]] = Vector3.Transform(Project(i, zw, xw, yw, d) * s * new Vector3(1, 1, along), q) - rest[i]; }
        Vector3 Shake(float t, float a) => new Vector3(Sin(t * 171), Sin(t * 143 + 1), Sin(t * 197 + 2)) * a; var I = Quaternion.Identity; const float turn = 2 * PI;
        var clips = new List<Clip>
        {
            Creature.Clip(rig, "AS_Elemental_Idle", 8, true, (p, t) => { Set(p, turn * t, turn * t, 0, Depth, Size, Corner, 1, new(0, .05f * Sin(2 * turn * t), 0), I); p.R[2] = Props.Ry(720 * t); }),
            Creature.Clip(rig, "AS_Elemental_Walk", 3, true, (p, t) => { Set(p, turn * t, 0, 0, Depth - .5f, Size, Corner, 1, new(0, .05f * Sin(2 * turn * t), 0), Props.Rx(14)); p.R[2] = Props.Ry(720 * t); }),
            // 体当たり：W 方向へ一回りして、手前へふくらんだ角で突く
            Creature.Clip(rig, "AS_Elemental_Attack", 1, false, (p, t) => { float hit = Props.Bell(t, .16f, .36f, .44f, .92f), draw = Props.Bell(t, 0, .13f, .16f, .34f); Set(p, -Quarters(t, (0, .36f), (.20f, .52f), (.44f, .78f), (.62f, 1)), 0, 0, Depth - .75f * hit, Size * (1 - .12f * draw - .10f * hit), Quaternion.Slerp(Corner, Muzzle, hit), 1 + .9f * hit, new(0, .22f * hit + .06f * draw, .62f * hit - .20f * draw), I); }),
            Creature.Clip(rig, "AS_Elemental_Hurt", .5f, false, (p, t) => { float hit = Props.Bell(t, 0, .12f, .2f, 1); Set(p, .55f * hit * Cos(t * 16), .7f * hit * Sin(t * 13), 0, Depth, Size * (1 - .16f * hit), Corner, 1, new Vector3(.05f, .04f, -.30f) * hit + Shake(t, .025f * hit), Props.Rx(-20 * hit) * Props.Rz(12 * hit * Sin(t * 25))); }),
            // 荷電粒子砲：四分の一回転を重ねるごとに速くなり、最後は八分の一回して、四角い輪が前後にのびた砲の形で止まる
            Creature.Clip(rig, "AS_Elemental_Beam", ChargeSec + FireSec + RecoverSec, false, (p, u) =>
            {
                const float fold = 1.6f; float sec = u * (ChargeSec + FireSec + RecoverSec), t = sec < ChargeSec ? sec * fold / ChargeSec : sec - ChargeSec + fold, end = fold + FireSec;   // 下の時刻は、溜めを 1.6 秒として書いてある
                float back = Sdf.Smooth(end, end + RecoverSec, t), open = Sdf.Smooth(1.16f, fold - .06f, t) * (1 - back), aim = Sdf.Smooth(.55f, 1.35f, t) * (1 - back), fire = Props.Bell(t, fold, fold + .05f, end, end + .2f), tight = Props.Bell(t, .2f, 1.1f, 1.2f, 1.45f);
                float zw = Quarters(t, (0, .50f), (.72f, 1.0f)) + PI / 4 * (Sdf.Smooth(1.16f, fold - .06f, t) + back), xw = Quarters(t, (.42f, .78f), (.96f, 1.2f)), yw = 0;
                Set(p, zw, xw, yw, Depth - 1.15f * open - .35f * tight, Size * (1 - .16f * open - .22f * tight), Quaternion.Slerp(Corner, Muzzle, aim), 1 + 1.0f * open + .25f * fire, new Vector3(0, .36f * aim, -.22f * fire) + Shake(t, .012f * open + .012f * fire), Props.Rz(-90 * Sdf.Smooth(.5f, 1.5f, t) * (1 - back) + 14 * (t - fold) * fire * 4)); p.R[2] = Props.Ry(450 * t);
            }),
            // 倒れる：W の回転が止まり、角が一つずつ床へ落ちて、つぶれた板になる
            Creature.Clip(rig, "AS_Elemental_Death", 1.5f, false, (p, t) =>
            {
                float s = t * 1.5f, w = .9f * Sdf.Smooth(0, .35f, s); Vector3 Fall(Vector3 v, int i, float floor) { float a = .22f + .16f * Abs(Sin(i * 2.7f)), y0 = C.Y + v.Y - floor, g = 9.8f, x = s - a; if (x <= 0) return C + v; float land = Sqrt(2 * y0 / g), y, z = Sdf.Smooth(0, .55f, x); if (x < land) y = y0 - .5f * g * x * x; else { float b = x - land, up = .9f; y = Max(0, up * b - .5f * g * b * b); } var flat = new Vector3(v.X * 1.25f + .10f * Sin(i * 5.1f), 0, v.Z * 1.25f + .10f * Cos(i * 3.3f)); return new Vector3(v.X + (flat.X - v.X) * z, floor + y, v.Z + (flat.Z - v.Z) * z); }
                for (int i = 0; i < 16; i++) p.T[bone[i]] = Fall(Vector3.Transform(Project(i, w, w * .6f, 0, Depth) * Size, Corner), i, .036f + .10f * (i % 3 == 0 ? 1 : 0) * Abs(Sin(i * 1.9f))) - C - rest[i]; p.T[2] = Fall(default, 3, .10f) - C;
            }),
        };
        return new Creature { Name = "Elemental", Rig = rig, Clips = clips, Parts = new() { frame, glass, core }, Flat = true };
    }
}
