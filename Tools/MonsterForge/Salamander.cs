using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>サラマンダ（041）。口を大きく開けた、青緑の大とかげ。皮のひびとのどの奥に、弱い熾火が残る。</summary>
public static class Salamander
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var q = Quadruped.Lizard(.62f, 1.10f, .46f, .24f, 14, .66f); q.Weight = .4f; q.Cycle = .55f; q.JawBind = 30; q.JawMax = 46; q.RFore = .070f; q.RHind = .085f; q.RTorso = .24f; q.RNeck = .17f; q.RHead = .15f; q.Tail = new[] { V(0, .44f, -.70f), V(0, .36f, -1.02f), V(0, .26f, -1.34f), V(0, .20f, -1.64f), V(0, .28f, -1.94f) }; q.Chains.Add(Chain.Tail("tail*", .5f, 12)); q.Ready = a => { a.Jaw = .55f; a.Head = V(-8, 0, 0); };
        var rig = q.Build(); var b = new Builder("Salamander", rig, 21000) { AoSize = .15f }; Vector3 teal = new(.105f, .43f, .20f), dark = new(.045f, .20f, .10f), pale = new(.24f, .36f, .20f), black = new(.010f, .014f, .012f), ember = new(.95f, .16f, .04f);
        var h = q.Heads[0]; var turn = Quaternion.CreateFromAxisAngle(Vector3.UnitX, .06f); const float K = .66f;
        float Crack(Spot s) => Cracks(s, .15f, .006f, 3, .5f) * Step(-.35f, .25f, s.Up); float Blot(Vector3 p) => Step(.26f, .36f, Sdf.Fbm(p * 5.2f + V(3, 0, 7), 3)) * Step(.16f, .34f, p.Y);
        var hide = Scales(teal, dark, q.Nap, .030f, .30f).Also(s => -.006f * Crack(s) - .0035f * Blot(s.P), (s, t) => { t.Color = Mix(t.Color, pale, .65f * Step(-.15f, -.75f, s.Up)); t.Color = Mix(t.Color, black, .80f * Blot(s.P)); float c = Crack(s); t.Color = Mix(t.Color, Mix(black, ember, .40f * Step(.1f, .5f, s.Fbm(.3f, 2, 9))), c); t.Glow = Max(t.Glow, .16f * c * Step(0, .35f, s.Fbm(.3f, 2, 9))); return t; }).Mouthed(K, new(.62f, .08f, .06f), new(.10f, .02f, .02f), .30f, "");
        var skull = b.Drake(h.Head, turn, K, "", hide, q.JawBind, new(.85f, .55f, .08f), .10f, 1.15f, 26, 1.6f); Shape Toes(Quadruped.Leg l, float r) { var parts = new List<Shape> { Egg(l.Ball + V(0, .020f, 0), V(r * 2.6f, r * 1.4f, r * 2.9f)) }; float a0 = Atan2(l.Toe.X - l.Ball.X, l.Toe.Z - l.Ball.Z) + .25f; for (int i = 0; i < 4; i++) { float a = a0 + (i / 3f * 2 - 1) * .75f; var d = V(Sin(a), 0, Cos(a)); parts.Add(Tube((l.Ball + V(0, .02f, 0), r * 1.1f), (l.Ball + d * .085f + V(0, .030f, 0), r * .95f), (l.Ball + d * .15f + V(0, r * .3f, 0), r * .75f))); } return Join(.016f, parts.ToArray()); }
        var trunk = Join(.09f, Egg(V(0, .43f, .28f), V(.255f, .205f, .40f)), Egg(V(0, .40f, -.08f), V(.265f, .195f, .44f)), Egg(V(0, .43f, -.48f), V(.225f, .185f, .32f)), Limb(V(0, .48f, .45f), Vector3.Lerp(h.Neck, h.Head, .9f) + V(0, .02f, 0), .19f, .165f)).Add(Tube((q.Tail[0] + V(0, 0, .12f), .165f), (q.Tail[1], .120f), (q.Tail[2], .083f), (q.Tail[3], .050f), (q.Tail[4], .014f)), .07f).Add(skull, .07f);
        Shape Leg(Quadruped.Leg l, float u, float w) => Join(.04f, Limb(l.Hip, l.Knee, u, u * .80f), Limb(l.Knee, l.Ankle, u * .82f, w), Limb(l.Ankle, l.Ball, w, w * .8f)); var body = trunk.Add(Join(0, Leg(q.Fore, .095f, .050f), Leg(q.Hind, .115f, .054f)).Both(), .06f).Add(Join(0, Toes(q.Fore, .027f), Toes(q.Hind, .029f)).Both(), .025f).Bump(.012f, p => .010f * Sdf.Noise(p * 6) + .003f * Sdf.Noise(p * 20)); var skin = q.Skin(rig).Feet(rig, q, .20f);
        b.Add("body", body, hide, "*").Weight = skin; b.Focus(h.Head + V(0, 0, .32f), .40f, 1.8f);
        // 背骨に沿った、寝たとげの列
        var spine = b.Add("spine", Horn(V(0, -.02f, .02f), V(0, .045f, -.01f), V(0, .075f, -.06f), .030f, .8f), Chitin(new(.05f, .13f, .075f), dark), "*"); spine.Copies = new(); spine.Weight = skin; spine.Max = 60; for (int i = 0; i < 24; i++) { float z = .62f - i * .098f; float y = 1; while (y > 0 && trunk.F(V(0, y, z)) > 0) y -= .004f; spine.Copies.Add(new Copy { At = V(0, y, z), Scale = (.6f + .5f * Sin(PI * Math.Clamp((i + 3) / 20f, 0, 1))) * (i % 2 == 0 ? 1 : .75f) }); }
        foreach (var (l, bone) in new[] { (q.Fore, "paw"), (q.Hind, "foot") }) { float a0 = Atan2(l.Toe.X - l.Ball.X, l.Toe.Z - l.Ball.Z) + .25f; b.Claws("claw", .055f, .014f, new(.10f, .09f, .08f), Enumerable.Range(0, 8).Select(i => { int s = i < 4 ? 1 : -1; float a = a0 + (i % 4 / 3f * 2 - 1) * .75f; var d = V(Sin(a) * s, 0, Cos(a)); return ((l.Ball with { X = l.Ball.X * s }) + d * .155f + V(0, .008f, 0), d + V(0, -.12f, 0), Vector3.UnitY, 1f, bone + (s > 0 ? "_l" : "_r")); }).ToArray()); }
        return b.Make(size, (r, m) => q.Clips("Salamander", r, m));
    }
}
