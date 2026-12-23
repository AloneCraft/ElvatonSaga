using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>モルタロ（033）。橙のうろこと淡い黄の腹板を持つ、3 つ首の蛇の竜。</summary>
public static class Mortaro
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Weight = .75f, IdleSec = 4, Cycle = .9f, Amp = .20f, Strike = .42f, AttackSec = 1.1f, HurtSec = .55f, At = new(.26f, -.10f), Rest = new[] { 12f, 62, 96, 74, 24, -18 }, JawOpen = 34, TongueOut = .12f };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .215f, K = .34f; var tail = Enumerable.Range(0, 9).Select(i => V(0, y, -.25f * i)).ToArray(); float Thick(float z) => Max(.014f, .205f * (1 - Pow(Math.Clamp(-z / 2.02f, 0, 1), 1.8f)));
        s.Trunk(rig, Thick, tail); var stem = s.AddStem(rig, .20f, V(0, y, 0), V(0, y, .24f), V(0, y, .48f)); stem.Pitch = new[] { 22f, 62, 82 };
        Vector3 orange = new(.92f, .33f, .030f), rust = new(.36f, .095f, .015f), cream = new(.80f, .70f, .36f), black = new(.03f, .016f, .012f); const float Open = 24;
        // 腹は下側。体をまっすぐ伸ばして書くので、下向きの面が腹板になる
        float Belly(Vector3 p, Vector3 side) { var d = p - V(0, y, 0); float x = Vector3.Dot(d, side); return Step(-.15f, -.55f, (p.Y - y) / Max(.02f, Sqrt(x * x + (p.Y - y) * (p.Y - y)))); }
        var scale = Scales(orange, rust, _ => -Vector3.UnitZ, .034f, .34f); var plate = new Stuff { Height = q => { float u = Vector3.Distance(q.P, V(0, y, 0)) / .062f; u -= Floor(u); return .006f * u - .008f * Step(.12f, 0, u); }, Paint = q => { float u = Vector3.Distance(q.P, V(0, y, 0)) / .062f; u -= Floor(u); return new(Mix(cream * (1 + .25f * q.Fbm(.05f)), rust * .6f, .85f * Step(.16f, 0, u) + .3f * (1 - q.Ao)), .42f, 1, .4f); } };
        var hide = scale.Over(plate, q => q.P.Z > .5f && Abs(q.P.X) > .3f ? Step(-.2f, -.6f, q.N.Y) : Belly(q.P, Vector3.UnitX) * Step(-1.95f, -1.7f, q.P.Z)).Mouthed(K, new(.55f, .10f, .10f), new(.05f, .02f, .015f), 0, "", "_l", "_r");
        var b = new Builder("Mortaro", rig, 24000) { AoSize = .15f }; Shape body = Rod(Enumerable.Range(0, 17).Select(i => (V(0, y, .02f - .125f * i), Thick(-.125f * i))).ToArray()).Add(Limb(V(0, y, -.05f), V(0, y, .42f), .205f, .205f), .05f).Add(Egg(V(0, y, .50f), V(.32f, .165f, .16f)), .07f); var spineOn = new List<(Vector3 at, Vector3 back, string bone, float k)>(); for (int i = 0; i < 15; i++) spineOn.Add((V(0, y + Thick(-.12f * i) * .93f, -.12f * i), -Vector3.UnitZ, "body" + Math.Min(7, (int)(.12f * i / .25f)), 1 - .045f * i));
        foreach (var (n, side, phase, delay) in new[] { ("", 0, .37f, .05f), ("_l", 1, 0f, 0f), ("_r", -1, .71f, .10f) })
        {
            var d = Vector3.Normalize(V(side * .85f, 0, 1)); var x = Vector3.Cross(Vector3.UnitY, d); var a = V(side * .20f, y, .52f); var at = Enumerable.Range(0, 5).Select(i => a + d * .135f * i).Append(a + d * (.54f + K)).ToArray(); var k = s.AddNeck(rig, n, .092f, stem, at); k.Phase = phase; k.Delay = delay; k.JawBind = Open;
            k.Pitch = side == 0 ? new[] { 86f, 98, 66, 16 } : new[] { 38f, 80, 60, 6 }; k.Yaw = new[] { side * 88f, side * 70, side * 24, side * 8 }; k.Face = new(-4, side * 8, 0); k.Fall = side == 0 ? -20 : side * 40; k.WalkPitch = side == 0 ? new[] { 60f, 62, 40, 5 } : new[] { 20f, 50, 34, 0 };
            var turn = Quaternion.CreateFromAxisAngle(Vector3.UnitY, Atan2(d.X, d.Z)); rig.Add("jaw" + n, "head" + n, at[4] + V(0, -.075f * K, 0) + d * .04f * K, .03f, at[4] + V(0, -.16f * K, 0) + d * .8f * K);
            var head = b.Drake(at[4] + V(0, .012f, 0), turn, K, n, hide, Open, new(.95f, .78f, .10f), .25f, 1.05f, 16, 2.1f, true); body = body.Add(Limb(a - d * .06f, at[4] + d * .02f, .125f, .088f), .07f).Add(head, .04f);
            for (int i = 0; i < 6; i++) { float t = .05f + .085f * i; spineOn.Add((a + d * t + V(0, Mix(.118f, .086f, t / .54f), 0), -d, i < 2 ? "neck" + n + "0" : i < 3 ? "neck" + n + "1" : i < 5 ? "neck" + n + "2" : "neck" + n + "3", .72f)); }
            foreach (int e in new[] { 1, -1 }) b.Add("horn", Horn(at[4] + V(0, .135f * K, 0) + x * e * .17f * K + d * .10f * K, at[4] + V(0, .25f * K, 0) + x * e * .24f * K - d * .10f * K, at[4] + V(0, .33f * K, 0) + x * e * .25f * K - d * .34f * K, .058f * K, .8f), Bone(cream, rust, .5f), "head" + n).Max = 110;
        }
        b.Add("body", body, hide, "* !jaw*", .011f); foreach (var h in new[] { "", "_l", "_r" }) { int i = rig["head" + h]; b.Focus(rig.B[i].Pos + (h == "" ? V(0, 0, .15f) : V(h == "_l" ? .1f : -.1f, 0, .12f)), .18f, 1.7f); }
        var thorn = b.Add("thorn", Horn(V(0, -.02f, 0), V(0, .055f, -.015f), V(0, .085f, -.060f), .026f, .8f), Bone(cream, new(.40f, .22f, .06f), .5f), "*"); thorn.Copies = spineOn.Select(q => new Copy { At = q.at, Q = Shape.Frame(Vector3.UnitY, -q.back), Scale = q.k, Bone = q.bone }).ToList(); thorn.Max = 60;
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("Mortaro", r, m)));
    }
}
