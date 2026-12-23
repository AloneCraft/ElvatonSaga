using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ガールデン（083）。神殿を守る、焼き物の赤い鬼神の像。向きの違う 2 本の角、三つまたの短い槍、金のかぎ爪。下は黒い石の丸い台で、すべって進む。</summary>
public static class Garlden
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.10f, .44f, .40f, .44f, .22f, .16f).Spread(24); j.Attack = Strike.Slam; j.Death = Fall.Forward; j.Weight = .9f; j.Hunch = 6; j.Crouch = .02f; j.Cycle = 1.3f; j.Lift = .02f; j.Sway = .3f; j.Swing = .25f; j.HandR = V(.92f, -.16f, .46f); j.AimR = V(0, 1, .08f); j.EdgeR = V(0, -.1f, 1); j.HandL = V(.62f, -.62f, .52f); j.ElbowL = V(1, .1f, -.4f);
        var gr = Folk.Grip(j) with { X = -Folk.Grip(j).X }; j.GripR = (Vector3.UnitZ, -Vector3.UnitY); var rig = j.Build(fingers: false, toes: false); var b = new Builder("Garlden", rig, 24800) { AoSize = .2f }; Vector3 clay = new(.78f, .17f, .020f), brick = new(.27f, .045f, .012f), gold = new(.86f, .60f, .085f), old = new(.32f, .17f, .030f), black = new(.028f, .026f, .032f), ember = new(1, .30f, .03f);
        var up = Folk.Muscle(j, .098f, .11f, V(.33f, .30f, .22f), .72f, 1.5f, .14f); var hands = Folk.Hand(j.Wrist, j.Knuckle, V(-1, 0, .15f), .085f, .35f, 3, 1.15f); var grip = Folk.Hand(j.Wrist, j.Knuckle, V(-1, 0, .15f), .085f, 1, 3); var body = up.Add(hands.S, .025f).Add(grip.S.Flip(), .025f).And(Box(V(0, 2.02f, 0), V(3, 1.22f, 3)), .02f);
        var o = V(0, 1.89f, .10f); const float K = .52f; var head = b.Head(o, K, new Folk.Look { Jaw = 1.4f, Brow = 2.0f, Nose = 1.5f, Mouth = 1.8f, Open = .62f, Eye = .85f, Cheek = 1.35f, Ear = 1.1f, Iris = ember, White = new(.05f, .012f, .008f), Glow = 1.8f, Fang = 1.8f, Tilt = 2 }); body = body.Add(head, .06f);
        // 焼き物の肌：型の継ぎ目と、奥で赤く光るひび
        var pot = Rock(clay, brick, .3f).Also(s => -.006f * Step(.006f, .001f, Abs(s.P.X)) * (s.P.Z < 0 ? 1 : .4f), (s, t) => { float c = Cracks(s, .26f, .006f, 8, .50f); t.Color = Mix(t.Color, clay * 1.18f, .5f * Step(.1f, .8f, s.Up)); t.Color = Mix(t.Color, brick, .55f * (1 - s.Ao)); float x = Abs(s.P.X); if (x > .36f && s.P.Y > 1.1f) t.Color = Mix(t.Color, black, .85f * Step(.2f, .6f, Sin(Vector3.Distance(s.P with { X = x }, j.Shoulder) * 42 + 1.2f * s.Noise(.1f)))); t.Color = Mix(t.Color, ember, .9f * c); t.Glow = .9f * c; t.Rough = .55f; return t; });
        b.Add("body", body, pot.Mouthed(K, black, brick * .6f, .15f, ""), "* !thigh* !shin* !foot*"); b.Focus(o + V(0, 0, .15f), .28f, 1.7f); var gilt = Metal(gold, .10f, .32f).Worn(new(.95f, .78f, .30f)).Also(null, (s, t) => { t.Color = Mix(t.Color, old, .8f * (1 - s.Ao) + .5f * Step(.1f, .5f, s.Fbm(.07f, 4, 6))); return t; });
        // 角：右（画面左）は真上へ長く、左は横へ曲がる
        Shape Horned(params (Vector3, float)[] k) => Rod(k.Select(q => (o + q.Item1, q.Item2)).ToArray()).Bump(.006f, p => .005f * Sin(p.Y * 90 + p.X * 60)); var hornMat = pot.Also(null, (s, t) => { var q = s.P - o; float g = q.X < 0 ? Step(.36f, .30f, q.Y) : Step(.40f, .46f, q.X); t.Color = Mix(t.Color, gold, g); t.Metal = .6f * g; t.Rough = Mix(t.Rough, .3f, g); return t; }); b.Add("horn_a", Horned((V(-.15f, .17f, .02f), .060f), (V(-.21f, .30f, .02f), .052f), (V(-.225f, .46f, .01f), .038f), (V(-.215f, .63f, .0f), .004f)), hornMat, "head").Max = 460; b.Add("horn_b", Horned((V(.15f, .17f, .02f), .060f), (V(.29f, .22f, .02f), .050f), (V(.42f, .22f, .02f), .036f), (V(.53f, .30f, .02f), .004f)), hornMat, "head").Max = 460;
        // 金の爪と腰の飾り、手首の輪
        b.Claws("claw", .22f, .034f, gold, .25f, hands.Tips.Select(q => (q.at, q.dir, V(1, .2f, 0), 1f, "hand_l")).ToArray()); var fan = b.Add("fan", Horn(V(0, 0, 0), V(0, -.13f, .06f), V(0, -.28f, .02f), .045f).Stretch(V(.8f, 1, .5f)), gilt, "pelvis"); fan.Copies = Enumerable.Range(0, 7).Select(i => { float a = -1.5f + .5f * i; return new Copy { At = V(.30f * Sin(a), .86f, .235f * Cos(a)), Q = Quaternion.CreateFromAxisAngle(Vector3.UnitY, a), Scale = 1.05f - .08f * Abs(i - 3) }; }).ToList(); fan.Max = 90; foreach (int s in new[] { 1, -1 }) b.Add("band", Ring(Vector3.Lerp(j.Elbow, j.Wrist, .80f) with { X = Vector3.Lerp(j.Elbow, j.Wrist, .80f).X * s }, Vector3.Normalize((j.Wrist - j.Elbow) * V(s, 1, 1)), .088f, .022f), gilt, s > 0 ? "fore_l" : "fore_r").Max = 220; b.Add("belt", Ring(V(0, .90f, 0), Vector3.UnitY, .27f, .040f).Stretch(V(1.12f, 1, .88f)), gilt, "pelvis").Max = 380;
        // 黒い石の丸い台：折れ線の溝が光る
        float Zig(Vector3 p) { float x = p.X + .10f - .10f * Abs((p.Y * 3.4f % 1 + 1) % 1 * 2 - 1); return p.Z > 0 ? Step(.016f, .006f, Abs(x)) * Step(.14f, .20f, p.Y) * Step(.66f, .60f, p.Y) : 0; } var plinth = Egg(V(0, .44f, 0), V(.60f, .47f, .52f)).Bump(.03f, p => .010f * Sdf.Noise(p * 5) - .030f * Max(Step(.020f, .008f, Abs(p.Y - .74f)), Step(.020f, .008f, Abs(p.Y - .17f))) - .022f * Step(.05f, .02f, Abs(Sin(Atan2(p.X, p.Z) * 4 + (p.Y > .74f ? .7f : 0)))) * Step(.70f, .76f, p.Y) - .02f * Zig(p)).And(Box(V(0, .45f, 0), V(2, .447f, 2)), .02f); b.Add("plinth", plinth, Rock(black * 1.5f, black * .5f, .22f).Also(null, (s, t) => { float z = Zig(s.P); t.Color = Mix(t.Color, ember, z); t.Glow = 1.1f * z; t.Color = Mix(t.Color, new(.13f, .12f, .14f), .5f * Step(.15f, .5f, s.Edge)); t.Rough = .42f; return t; }), "root pelvis").Weight = p => { float k = Step(.55f, .92f, p.Y); return new() { (rig["pelvis"], k), (rig["root"], 1 - k) }; };
        // 三つまたの短い槍
        Shape Hold(Shape s) => s.Place(gr, Vector3.UnitZ, Vector3.UnitX); b.Add("shaft", Hold(Limb(V(0, -.36f, 0), V(0, .34f, 0), .020f, .020f)), Wood(black * 1.6f, black * .7f, Vector3.UnitZ), "hand_r").Max = 200; b.Add("fork", Hold(Join(.012f, Limb(V(-.13f, .36f, 0), V(.13f, .36f, 0), .024f, .024f), Rod((V(0, .34f, 0), .026f), (V(0, .48f, 0), .034f), (V(0, .68f, 0), .003f)), Rod((V(.13f, .36f, 0), .024f), (V(.145f, .46f, 0), .030f), (V(.115f, .62f, 0), .003f)), Rod((V(-.13f, .36f, 0), .024f), (V(-.145f, .46f, 0), .030f), (V(-.115f, .62f, 0), .003f)), Ball(V(0, -.38f, 0), .036f)).Stretch(V(1, 1, .75f))), pot, "hand_r").Max = 760;
        return b.Make(size, (r, m) => j.Clips("Garlden", r, m));
    }
}
