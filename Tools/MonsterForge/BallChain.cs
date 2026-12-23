using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ボール（071）。大きさの違う 7 つの青い玉が一列に連なり、横に広い U の字で宙にうねる。</summary>
public static class BallChain
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        // 頭の玉から尾の玉まで（元の絵の位置。横の並びを、奥行きへ 3 割ほど回す）
        float[] R = { .26f, .23f, .215f, .20f, .18f, .14f, .12f }; float[] gap = { .36f, .42f, .38f, .36f, .30f, .25f };
        var s = new Serpent { Move = Creep.Float, Hover = .06f, Amp = .16f, Length = 1.7f, Weight = .5f, Strike = .45f, Belly = 30, At = new(.42f, .50f), Lift = new[] { .06f, 0, .14f, .50f, .86f }, Rest = new[] { 42f, 60, 70, 60 }, Slack = new[] { 40f, -30, 60, -40 } };
        const float y = .215f; var rig = new Rig(); rig.Add("root", null, default); var tail = new List<Vector3> { V(0, y, 0) }; for (int i = 2; i < 6; i++) tail.Add(tail[^1] - Vector3.UnitZ * gap[i]); tail.Add(tail[^1] - Vector3.UnitZ * .12f); s.Trunk(rig, _ => y, tail.ToArray()); var k = s.AddNeck(rig, "", .22f, null, V(0, y, 0), V(0, y, gap[1]), V(0, y, gap[1] + gap[0]), V(0, y, gap[1] + gap[0] + .26f)); k.Pitch = new[] { 78f, 112 }; k.Face = V(0, 0, 0); k.Bend = .6f; k.Yaw = new[] { 0f, 30 };
        var at = new[] { V(0, y, gap[1] + gap[0]), V(0, y, gap[1]), V(0, y, 0) }.Concat(tail.Skip(1).Take(4)).ToArray(); string[] on = { "head", "neck1", "body0", "body1", "body2", "body3", "body4" };
        var b = new Builder("BallChain", rig, 9000) { AoSize = .10f }; Vector3 blue = new(.085f, .13f, .90f), deep = new(.020f, .022f, .27f), warm = new(1f, .66f, .36f), black = new(.01f, .01f, .02f);
        for (int i = 0; i < 7; i++)
        {
            int z = i; var c = at[i]; var orb = Ball(c, R[i]).Stretch(V(1 + .035f * Sin(i * 3f), 1 - .03f * Cos(i * 5f), 1), c).Bump(.012f, p => R[z] * .035f * Sdf.Noise((p - c) / R[z] * 1.7f + V(z * 7, 0, 0)));
            var glass = new Stuff { Height = q => -.0035f * Cracks(q, R[z] * .85f, .0035f, z + 2, .45f), Paint = q => { var d = (q.P - c) / R[z]; float swirl = Sdf.Fbm(d * 1.6f + V(Sdf.Noise(d * 2.2f + V(z, 3, 1)), Sdf.Noise(d * 2.2f + V(5, z, 2)), 0) * 1.4f + V(z * 4, 0, 0), 4); var col = Mix(blue, deep, .15f + 1.5f * Max(0, swirl)); col = Mix(col, blue * 1.7f + V(.05f, .08f, .05f), .6f * Step(.05f, .32f, -swirl)); float vein = Veins(q.P, R[z] * .6f, 14, z) * Step(0, .3f, q.Noise(R[z] * .5f, 3)); col = Mix(col, new(.36f, .27f, .15f), .55f * vein); col = Mix(col, black, .8f * Cracks(q, R[z] * .85f, .0035f, z + 2, .45f)); float shine = Step(.86f, .97f, Vector3.Dot(q.N, Vector3.Normalize(V(.55f, .75f, .35f)))); col = Mix(col, warm, .85f * shine); return new(col, .10f + .35f * vein, 1, .3f, .20f * shine + .06f * Step(.1f, .4f, -swirl), .35f * vein); } };
            b.Add("orb" + i, orb, glass, on[i]).Max = i < 2 ? 1100 : 800;
            if (i < 6) { var d = at[i + 1]; b.Add("link" + i, Tube((c, R[i] * .34f), ((c + d) / 2, .030f), (d, R[i + 1] * .34f)).Bump(.012f, p => .010f * Sin(Atan2(p.X, p.Y - y) * 5 + p.Z * 40)), Slime(new(.03f, .025f, .07f), black), on[i] + " " + on[i + 1]).Max = 420; }
        }
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("BallChain", r, m)));
    }
}
