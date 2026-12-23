using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>剣と盾の骸骨の兵。105 スケルトン（継ぎ目に赤紫の靄）と、それを写した 112 デルランの第3形態（青白い氷の骨と藍の闇）で共用する。</summary>
public static class Skeletons
{
    public static Creature Make(string name, int size, float tall, bool copy)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 bone = copy ? new(.72f, .86f, .96f) : new(.90f, .87f, .80f), stain = copy ? new(.10f, .13f, .42f) : new(.36f, .12f, .30f), mist = copy ? new(.050f, .055f, .62f) : new(.56f, .030f, .34f), edge = copy ? new(.055f, .06f, .42f) : new(.42f, .035f, .26f), light = copy ? new(.25f, .80f, 1) : new(1, .30f, .88f), white = copy ? new(.80f, .90f, .97f) : new(.92f, .90f, .86f);
        var j = Bones.Body(tall); j.Attack = Strike.Slash; j.Cycle = .7f; j.DeathSec = 1.6f; j.Hunch = copy ? 2 : 6; j.Crouch = copy ? .05f : .09f; j.HandR = V(.34f, -.42f, .66f); j.ElbowR = V(1, -.3f, -.5f); j.AimR = V(.02f, 1, .12f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.30f, -.44f, .62f); j.ElbowL = V(1, -.2f, -.2f); j.AimL = V(0, 1, 0); j.EdgeL = V(.42f, 0, 1);
        var bn = Bones.Of(j, head: 1.18f); if (!copy) { bn.Broken[-7] = .6f; bn.Broken[8] = .7f; } bn.Eye = light; var (along, knuckle, _) = bn.Axes(-1); var (up, _, back) = bn.Axes(1); j.GripR = (along, knuckle); j.GripL = (up, back); var rig = Bones.Build(j, heldR: true, heldL: true); j.Extra = Bones.Rattle(rig); j.Loose.Drop = new() { new("head", .55f, V(.4f, .4f, .8f)), new("held_r", .35f, V(-.6f, .2f, .3f)), new("held_l", .45f, V(.5f, .1f, .3f)) };
        var b = new Builder(name, rig, 21000) { AoSize = .12f }; var old = copy ? Bones.Old(bone, stain).Also(s => 0, (s, t) => { float v = Veins(s.P, .05f, 12, 3); t.Color = Mix(Mix(t.Color, bone, .55f), light * .5f, .6f * v); t.Glow = .55f * v; t.Rough = .18f; return t; }) : Bones.Old(bone, stain).Dirty(mist * .5f, .25f, .25f); bn.Add(b, old);
        // 骨のすき間で体をつなぐ靄
        var fog = new Stuff { Height = s => .004f * s.Noise(.02f), Paint = s => { float k = Step(-.3f, .45f, s.Fbm(.035f, 4, 2)); return new(Mix(mist * .15f, mist, k), .8f, 1, .3f, .75f * k); } }; void Fog(string at, params Shape[] s) => b.Add("fog", Join(.02f, s).Bump(.008f, p => .008f * Sdf.Noise(p * 30)), fog, at).Max = 260;
        Fog("chest", Egg((j.Chest + j.Neck) / 2 + V(0, .0f, .005f), V(.085f, .13f, .055f) * (tall / 1.8f))); Fog("spine pelvis chest", Rod((j.Pelvis, .030f), (j.Spine, .034f), (j.Chest, .040f))); foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * s }; Fog("arm" + e, Ball(X(j.Shoulder), .040f)); Fog("fore" + e, Ball(X(j.Elbow), .033f)); Fog("hand" + e, Ball(X(j.Wrist), .024f)); Fog("thigh" + e, Ball(X(j.Hip), .050f)); Fog("shin" + e, Ball(X(j.Knee), .046f)); Fog("foot" + e, Ball(X(j.Ankle), .034f)); }
        // 髪束（写しには無い）
        if (!copy) { var hair = new Stuff { Paint = s => new(Mix(mist, light * .8f, .5f + .5f * s.Noise(.012f, 3)), .4f, 1, .7f, .12f) }; foreach (var (x, z, l, k) in new[] { (.060f, -.02f, .30f, .02f), (-.055f, -.03f, .36f, -.02f), (.02f, -.085f, .42f, .01f), (-.03f, -.08f, .30f, .0f), (.075f, .03f, .20f, .03f) }) { var a = bn.At(x, .10f, z); b.Add("hair", Rod((a, .010f), (a + V(x * .5f, -.05f, z * .7f - .02f), .013f), (a + V(x * .6f + k, -l * .42f, z * .8f - .05f), .009f), (a + V(x * .5f - k, -l * .75f, z * .8f - .03f), .002f)), hair, "head").Max = 130; } }
        var glass = new Stuff { Paint = s => new(Mix(light * .75f, white, .7f * Step(.1f, .5f, s.Edge) + .25f * Max(0, s.Noise(.05f, 4))), .08f, 1, .8f, copy ? 1.5f : .7f) }; var fit = Metal(edge * 1.3f, .05f, .3f); b.Sword("sword", bn.Grip(-1), along, knuckle, .80f, .042f, "held_r", glass, fit, Leather(edge * .6f), guard: .10f, hand: .062f);
        // 縦長の盾：白い骨板、赤紫の縁、片側に光の帯
        var g = bn.Grip(1); var side = Vector3.Normalize(Vector3.Cross(up, back)); var line = Smooth(new(-.185f, .36f), new(0, .40f), new(.185f, .36f), new(.205f, .02f), new(.135f, -.33f), new(0, -.52f), new(-.135f, -.33f), new(-.205f, .02f)); float Lid(Vector2 q) { float d = 9; foreach (int s in new[] { 1, -1 }) { float x = (q.X - .075f * s) / .052f; if (Abs(x) < 1) d = Min(d, Abs(q.Y - .10f + .022f * (1 - x * x))); } if (Abs(q.X) < .05f) d = Min(d, Abs(q.Y + .13f)); return d; }
        var plate = Bone(white, Mix(white, edge, .55f), .8f).Also(s => { var q = new Vector2(Vector3.Dot(s.P - g, side), Vector3.Dot(s.P - g, up)); return copy ? -.007f * Step(.011f, .003f, Lid(q)) : -.004f * Step(.006f, .002f, Min(Abs(q.Y - .12f), Abs(q.Y + .16f))); }, (s, t) => { var q = new Vector2(Vector3.Dot(s.P - g, side), Vector3.Dot(s.P - g, up)); float band = Step(.030f, .024f, Abs(q.X - .105f)); t.Color = Mix(t.Color, light, .85f * band); t.Glow = .5f * band; if (copy) t.Color = Mix(t.Color, edge, .85f * Step(.012f, .004f, Lid(q))); return t; });
        b.Shield("shield", line, g, up, back, new Vector2(0, -.03f), "held_l", plate, fit, Leather(edge * .4f), .05f, .042f, .024f, 14, (Vector3.Lerp(j.Elbow, j.Wrist, .5f), j.Wrist - j.Elbow, "fore_l")); return b.Make(size, (r, m) => j.Clips(name, r, m));
    }
}
/// <summary>スケルトン（105）。</summary>
public static class Skeleton { public static Creature Make(int size) => Skeletons.Make("Skeleton", size, 1.8f, false); }
/// <summary>デルランの第3形態（112）。骸骨の兵を写した、左右の整いすぎた氷の骨。</summary>
public static class Delran3 { public static Creature Make(int size) => Skeletons.Make("Delran3", size, 1.9f, true); }
