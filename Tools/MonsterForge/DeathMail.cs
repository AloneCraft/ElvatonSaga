using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デスメイル（059）。持ち主の死んだ、赤紫の動く全身鎧。兜の中は闇で、大きなとがった盾を構え、右のこぶしで殴る。</summary>
public static class DeathMail
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.92f, .33f, .49f, .43f, .14f, .13f).Spread(11); j.Attack = Strike.Slam; j.Death = Fall.Crumble; j.Weight = .8f; j.Hunch = 6; j.Crouch = .05f; j.Cycle = 1.1f; j.HandR = V(.40f, -.86f, .14f); j.HandL = V(.22f, -.46f, .56f); j.ElbowL = V(1, -.3f, -.3f);
        var gl = Folk.Grip(j); var face = V(1, 0, 0); j.GripL = (Vector3.UnitY, face); j.AimL = V(0, 1, .05f); j.EdgeL = V(.25f, 0, 1); var rig = j.Build(fingers: false, toes: false); var b = new Builder("DeathMail", rig, 24500) { AoSize = .13f }; Vector3 magenta = new(.70f, .135f, .56f), pink = new(.92f, .42f, .90f), dark = new(.115f, .015f, .085f), black = new(.008f, .006f, .012f);
        var plate = new Stuff { Height = s => -.0014f * Step(.90f, 1, Streak(s.P, V(.5f, 1, .3f), .006f, .06f, 7)) + .0010f * s.Noise(.04f), Paint = s => { var c = Mix(magenta, dark, .10f + .45f * Max(0, s.Fbm(.12f, 4, 3)) + .35f * Step(.0f, -.8f, s.Up)); c = Mix(c, pink, .55f * Step(.25f, 1, s.Up)); c = Mix(c, pink * 1.05f, .85f * Step(.10f, .5f, s.Edge)); c = Mix(c, dark * .45f, .8f * s.Cav + .7f * (1 - s.Ao)); c = Mix(c, new(.16f, .055f, .040f), .55f * Step(.18f, .5f, s.Fbm(.08f, 4, 12)) * (1 - s.Ao + .35f)); return new(c, .30f + .20f * Max(0, s.Noise(.05f, 5)), 1, .5f, .02f, .45f); } };
        var body = Folk.Muscle(j, .062f, .086f, V(.235f, .24f, .155f), .74f, .2f); var gauntlet = Folk.Hands(j, .070f, .6f, 1).S.Bump(.006f, p => .005f * Abs(Sin(p.Y * 80))); b.Add("void", body.Grow(-.012f), new Stuff { Paint = s => new(Mix(black, dark * .6f, .3f * s.Noise(.05f)), .9f, .6f) }, "*", 0, .35f); b.Add("hands", gauntlet.And(Join(0, Ball(j.Knuckle, .16f), Ball(j.Knuckle with { X = -j.Knuckle.X }, .16f))), plate, "hand_l hand_r", 0, .8f); b.Suit(j, body, plate, .026f, 1.7f, 3);
        // 首のあて、丸い兜、中は闇
        b.Add("gorget", Cone(V(0, 1.565f, 0), V(0, 1.665f, .01f), .155f, .105f, .01f).Shell(.012f).Cut(Ball(V(0, 1.72f, .01f), .088f)).Cut(Box(V(0, 1.53f, 0), V(.3f, .04f, .3f))), plate, "chest neck").Max = 520;
        var c = V(0, 1.795f, .012f); var helm = Egg(c, V(.118f, .135f, .138f)).Add(Limb(c + V(0, .10f, -.09f), c + V(0, .085f, .09f), .028f, .022f), .03f).Shell(.012f).Cut(Box(c + V(0, -.165f, 0), V(.3f, .06f, .3f))); helm = helm.Cut(Custom(p => Max(Abs(p.Y - c.Y - .002f) - .026f, .018f - p.Z), c + V(-.2f, -.05f, 0), c + V(.2f, .05f, .2f)), .004f); var visor = Egg(c + V(0, -.030f, .008f), V(.127f, .125f, .152f)).Shell(.010f).Cut(Custom(p => -(p.Y - c.Y + .028f), c - V(.2f, .2f, .2f), c + V(.2f, .2f, .25f))).Cut(Custom(p => p.Z - c.Z - .010f, c - V(.2f, .2f, .2f), c + V(.2f, .2f, .02f))).Cut(Box(c + V(0, -.165f, 0), V(.3f, .06f, .3f))); for (int i = 0; i < 4; i++) visor = visor.Cut(Box(c + V(.022f + .018f * i, -.075f, .13f), V(.0040f, .022f, .10f), .002f).Both());
        b.Add("helm", helm, plate, "head", 0, 1.4f); b.Add("visor", visor, plate, "head", 0, 1.2f); b.Add("dark", Egg(c + V(0, -.01f, 0), V(.098f, .112f, .112f)), Flat(black, 1), "head").Max = 160; foreach (int s in new[] { 1, -1 }) b.Add("ember", Egg(c + V(.040f * s, .002f, .098f), V(.013f, .006f, .008f)), new Stuff { Paint = _ => new(new(1, .35f, .85f), .5f, 1, 0, 1.5f) }, "head").Max = 40;
        b.Add("spike", Horn(j.Shoulder + V(.02f, .10f, 0), j.Shoulder + V(.045f, .18f, 0), j.Shoulder + V(.05f, .265f, -.01f), .040f), plate, "clav_l arm_l").Max = 130;
        // 大きな盾：右下がりにとがり、真ん中が盛り上がる
        var line = Shape.Smooth(new(-.29f, .46f), new(0, .50f), new(.29f, .46f), new(.31f, .10f), new(.21f, -.28f), new(0, -.62f), new(-.21f, -.28f), new(-.31f, .10f)); Shape Sh(Shape s) => s.Place(gl + face * .085f, Vector3.UnitY, face); float Bow(Vector2 q) => .08f - .95f * q.X * q.X - .10f * q.Y * q.Y; b.Add("shield", Sh(Join(.02f, Plate(line, .022f, .005f, Bow), Plate(Shape.Smooth(new(-.14f, .25f), new(.14f, .25f), new(.15f, .02f), new(0, -.32f), new(-.15f, .02f)), .055f, .018f, Bow))), plate, "hand_l", 0, 1.3f).Max = 1500; b.Add("rim", Sh(Plate(line, .042f, .008f, Bow).Cut(Plate(line, .3f, 0).Size(.89f))), plate.Also(null, (s, t) => { t.Color = Mix(t.Color, pink, .35f); return t; }), "hand_l").Max = 1100; b.Rivets("stud", .012f, plate, "hand_l", Enumerable.Range(0, 14).Select(i => { var q = line[i * line.Length / 14] * .945f; return (gl + face * (.110f + Bow(q)) + Vector3.UnitY * q.Y + Vector3.Cross(Vector3.UnitY, face) * q.X, face); }));
        return b.Make(size, (r, m) => j.Clips("DeathMail", r, m));
    }
}
