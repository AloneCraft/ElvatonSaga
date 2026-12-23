using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ゴソ（005）。頭だけが大きい、子供ほどの骸骨の亡者。さび赤のぼろをまとい、爪のように長い指でひっかく。</summary>
public static class Goso
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 rust = new(.72f, .235f, .020f), dark = new(.20f, .055f, .015f);
        var j = Bones.Body(.94f); j.Crown += V(0, .25f, 0); j.Attack = Strike.SlamBoth; j.Cycle = .5f; j.DeathSec = 1.6f; j.Hunch = 20; j.Crouch = .16f; j.HandL = V(.30f, -.62f, .55f); j.HandR = V(.30f, -.56f, .60f); var bn = Bones.Of(j, head: 3.5f); bn.Broken[-3] = .5f; bn.Broken[5] = .6f; bn.Eye = new(1, .36f, .04f);
        var rig = Bones.Build(j, heldR: false, heldL: false); j.Extra = Bones.Rattle(rig); j.Loose.Drop = new() { new("head", .62f, V(.3f, .5f, .9f)) }; var b = new Builder("Goso", rig, 15000) { AoSize = .10f }; bn.Add(b, Bones.Old(new(.82f, .77f, .64f), new(.30f, .20f, .10f)).Dirty(new(.17f, .10f, .055f), .55f, .3f));
        // 前開きの革の胴着と、手首・足首・腰の布切れ
        var cloth = Cloth(rust, dark, 1, .004f).Dirty(new(.06f, .035f, .02f), .5f, .3f); float top = j.Neck.Y - .035f, low = j.Pelvis.Y + .03f; var c = (j.Chest + j.Neck) / 2; var vest = Cone(V(0, low, c.Z - .005f), V(0, top, c.Z - .015f), .098f, .135f, .02f).Stretch(V(1.06f, 1, .88f), V(0, low, c.Z)).Shell(.012f).Cut(Box(V(0, top + .02f, c.Z), V(.075f, .05f, .3f), .02f)).Cut(Custom(p => (Abs(p.X + .008f) - .030f - .10f * (p.Y - low) - .014f * Sin(p.Y * 90)) * .8f, V(-.2f, low - .1f, c.Z), V(.2f, top + .1f, c.Z + .4f)), .004f).Cut(Limb(j.Shoulder, j.Shoulder + V(.1f, -.02f, 0), .058f, .07f).Both(), .01f).Cut(Custom(p => p.Y - low - .03f - .030f * Sin(Atan2(p.X, p.Z) * 7) - .02f * Sin(Atan2(p.X, p.Z) * 17), V(-.3f, low - .1f, -.3f), V(.3f, low + .1f, .3f)), .004f); b.Add("vest", vest, Leather(rust).Over(cloth, _ => .6f), "chest spine").Max = 1500;
        var rag = Join(.006f, Enumerable.Range(0, 11).Select(i => { float a = i * 2 * PI / 11; var u = V(Sin(a), 0, Cos(a)); var p0 = V(0, j.Pelvis.Y + .02f, j.Pelvis.Z); float l = .10f + .06f * Abs(Sin(i * 2.7f)); return Rod((p0 + u * .092f, .016f), (p0 + u * .108f + V(0, -l * .5f, 0), .018f), (p0 + u * .112f + V(0, -l, 0), .003f)); }).Append(Ring(V(0, j.Pelvis.Y + .02f, j.Pelvis.Z), Vector3.UnitY, .094f, .017f)).ToArray()); b.Add("rag", rag, cloth, "pelvis thigh*").Max = 1300;
        Shape Wrap(Vector3 a, Vector3 d, float r) { var s = Join(0, Ring(Vector3.Lerp(a, d, .72f), d - a, r, .011f), Ring(Vector3.Lerp(a, d, .80f), d - a + V(.02f, 0, .02f), r, .012f), Ring(Vector3.Lerp(a, d, .88f), d - a, r * .95f, .011f)); var e = Vector3.Lerp(a, d, .82f); return s.Add(Rod((e + V(0, 0, -r), .012f), (e + V(.01f, -.05f, -r - .02f), .010f), (e + V(.02f, -.10f, -r - .02f), .002f))); }
        foreach (int s in new[] { 1, -1 }) { var w = Wrap(j.Elbow, j.Wrist, .026f); var f = Wrap(j.Knee, j.Ankle, .034f); string e = s > 0 ? "_l" : "_r"; b.Add("wrap", s > 0 ? w : w.Flip(), cloth, "fore" + e).Max = 420; b.Add("wrap", s > 0 ? f : f.Flip(), cloth, "shin" + e).Max = 420; for (int i = 0; i < 4; i++) { var d = Vector3.Normalize(j.Knuckle - j.Wrist); var side = V(0, .1f, 1); var at = j.Knuckle + d * .020f + side * (.020f * (1.5f - i)); Vector3 X(Vector3 v) => v with { X = v.X * s }; b.Add("claw", Horn(X(at), X(at + d * .07f + V(.012f, 0, 0)), X(at + d * .125f + V(-.02f, 0, .01f)), .0085f), Bone(new(.80f, .74f, .60f), new(.20f, .12f, .07f), .4f), "hand" + e).Max = 50; } }
        return b.Make(size, (r, m) => j.Clips("Goso", r, m));
    }
}
