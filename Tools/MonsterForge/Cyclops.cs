using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>サイクロプス（051）。右肩で留めた青い粗布をまとい、鋲を打った太い棍棒を立てて持つ、太鼓腹の一つ目の巨人。</summary>
public static class Cyclops
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(3.15f, .46f, .40f, .43f, .20f, .22f).Spread(14); j.Attack = Strike.Slam; j.Death = Fall.Forward; j.Weight = 1; j.Hunch = 8; j.Crouch = .05f; j.Cycle = 1.15f; j.Sway = 1.5f; j.HandR = V(.42f, -.44f, .56f); j.AimR = V(.12f, 1, .06f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.42f, -.74f, .18f); j.Neck -= V(0, .10f, 0); j.Head = V(0, 2.52f, .10f);
        var gr = Folk.Grip(j) with { X = -Folk.Grip(j).X }; j.GripR = (Vector3.UnitZ, -Vector3.UnitY); var rig = j.Build(fingers: false, toes: false); var b = new Builder("Cyclops", rig, 24500) { AoSize = .3f }; Vector3 tan = new(.60f, .43f, .15f), shade = new(.27f, .145f, .055f), blue = new(.10f, .21f, .72f), navy = new(.030f, .055f, .22f), brass = new(.62f, .42f, .13f);
        var trunk = Folk.Muscle(j, .195f, .245f, V(.56f, .48f, .44f), 1.02f, .55f, .26f).Add(Egg(V(0, 1.60f, .16f), V(.60f, .50f, .50f)), .15f).Add(Folk.Hands(j, .135f, .55f, 1).S, .05f).Add(Folk.Foot(j, .135f).S.Both(), .05f); var o = V(0, 2.80f, .14f); const float K = .72f; var look = new Folk.Look { One = true, Jaw = 1.35f, Brow = 1.6f, Nose = 1.25f, Mouth = 1.65f, Open = .10f, Eye = 1.45f, Cheek = 1.2f, Iris = new(.10f, .30f, .85f), White = new(.70f, .64f, .52f), Fang = .4f };
        var head = b.Head(o, K, look); var chin = Join(.05f, Egg(o + V(0, -.36f, .10f), V(.27f, .11f, .24f)), Egg(o + V(0, -.45f, .06f), V(.33f, .11f, .26f))); var body = trunk.Add(chin, .06f).Add(head, .06f).Bump(.02f, p => .012f * Sdf.Noise(p * 3.2f));
        // 重いまぶた
        var ball = o + V(0, .045f, .385f) * K; body = body.Add(Tentacle.Pipe((ball + V(-.115f, .010f, .0f), .020f), (ball + V(-.06f, .062f, .045f), .032f), (ball + V(.06f, .062f, .045f), .032f), (ball + V(.115f, .010f, .0f), .020f)), .015f);
        var skin = Skin(tan, shade, 1.1f, .6f, 2.6f).Mouthed(K, "").Also(s => -.006f * Step(.012f, .0f, Abs(s.P.X - .20f - .30f * (s.P.Y - 2.0f)) + .5f * Max(0, Abs(s.P.Y - 2.0f) - .16f)) * Step(0, .1f, s.P.Z), (s, t) => { float sc = Step(.016f, .003f, Abs(s.P.X - .20f - .30f * (s.P.Y - 2.0f)) + .5f * Max(0, Abs(s.P.Y - 2.0f) - .16f)) * Step(0, .1f, s.P.Z); t.Color = Mix(t.Color, new(.66f, .32f, .22f), .7f * sc); t.Color = Mix(t.Color, shade * .7f, .5f * Step(.35f, .05f, s.P.Y)); return t; });
        b.Add("body", body, skin, "*"); b.Focus(o + V(0, 0, .2f), .40f, 1.7f);
        // 斜めに掛けた一枚布（右肩で留める）と腰布
        var weave = Cloth(blue, navy, 1.5f, .010f).Dirty(new(.20f, .17f, .12f), .6f, .9f); float Fold(Vector3 p) => .020f * Sin((p.X * .8f + p.Y) * 17 + 2 * Sdf.Noise(p * 2.2f)) * Step(.1f, .5f, Abs(p.X) + .25f);
        var wrap = trunk.Grow(.035f).Bump(.03f, Fold).And(Box(V(0, 1.85f, 0), V(.74f, .56f, .9f)), .02f).And(Custom(p => (p.Y - 2.03f + .78f * p.X) * .78f, V(-1, 1, -1), V(1, 3, 1)), .02f).Cut(trunk.Grow(.006f)); wrap = wrap.Cut(Limb(j.Shoulder, j.Elbow, .285f, .26f), .02f); b.Add("wrap", wrap, weave, "spine chest pelvis clav_r", .020f, .8f);
        var kilt = Cone(V(0, .40f, .04f), V(0, 1.50f, .05f), .74f, .60f, .02f).Bump(.05f, p => .026f * Sin(Atan2(p.X, p.Z) * 13 + Sin(p.Y * 4)) * Step(1.45f, .8f, p.Y)).Shell(.026f).Cut(Box(V(0, .20f, 0), V(2, .46f, 2)).Bump(.05f, p => .035f * Sdf.Noise(p * 6))).Cut(Box(V(0, 1.75f, 0), V(2, .30f, 2))); b.Add("kilt", kilt, weave, "pelvis thigh_l thigh_r", .015f).Weight = Folk.Kilt(rig, 1.42f, .66f);
        b.Add("belt", trunk.Grow(.075f).And(Box(V(0, 1.42f, 0), V(1, .075f, 1)), .02f).And(Box(V(0, 1.42f, 0), V(.72f, .3f, .9f)), .02f), Leather(new(.055f, .038f, .030f)), "pelvis spine").Max = 700; b.Add("buckle", Lathe(default, .01f, new(0, .035f), new(.09f, .030f), new(.12f, .012f), new(.12f, -.03f), new(0, -.03f)).Place(V(0, 1.42f, .735f), Vector3.UnitZ, Vector3.UnitY), Metal(brass, .1f), "pelvis spine").Max = 260; b.Add("pin", Ball(V(-.42f, 2.36f, .26f), .065f).Stretch(V(1, 1, .6f), V(-.42f, 2.36f, .26f)), Metal(brass, .1f), "clav_r").Max = 160;
        // 棍棒
        var club = Rod((V(0, -.34f, 0), .055f), (V(0, -.28f, 0), .062f), (V(0, 0, 0), .050f), (V(0, .35f, 0), .085f), (V(0, .80f, 0), .165f), (V(0, 1.18f, 0), .195f), (V(0, 1.36f, 0), .13f)).Bump(.03f, p => .018f * Sdf.Noise(p * 6) + .010f * Sdf.Noise(p * V(20, 4, 20))).Place(gr, Vector3.UnitZ, Vector3.UnitX); b.Add("club", club, Wood(new(.105f, .145f, .33f), new(.030f, .038f, .10f), Vector3.UnitZ), "hand_r").Max = 1100;
        var stud = b.Add("stud", Rod((V(0, -.02f, 0), .034f), (V(0, .02f, 0), .034f), (V(0, .075f, 0), .005f)), Metal(new(.40f, .42f, .48f), .2f), "hand_r"); stud.Copies = Enumerable.Range(0, 22).Select(i => { float a = i * 2.4f, y = .58f + .032f * i, r = Mix(.115f, .185f, Step(.5f, 1.1f, y)); var d = Shape.Frame(Vector3.UnitZ, Vector3.UnitX); var n = Vector3.Transform(V(Cos(a), 0, Sin(a)), d); return new Copy { At = gr + Vector3.Transform(V(Cos(a) * r, y, Sin(a) * r), d), Q = Shape.Frame(n, Vector3.UnitZ), Scale = 1 }; }).ToList(); stud.Max = 34;
        b.Tufts("hair", head, p => p.Y > o.Y + .30f && p.Z < o.Z + .06f ? 1 : 0, p => V(p.X, .5f, -1), new(.16f, .09f, .04f), new(.05f, .03f, .02f), .15f, .055f, .075f, .5f, "head", null, 40, 3);
        return b.Make(size, (r, m) => j.Clips("Cyclops", r, m));
    }
}
