using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>アイアンフィスト（081）。頭より大きな黒ずんだ鋼のこぶしを垂らす、青白い筋肉の巨人。</summary>
public static class IronFist
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.14f, .52f, .42f, .44f, .13f, .17f).Spread(16); j.Attack = Strike.Punch; j.Death = Fall.Forward; j.Weight = .9f; j.Hunch = 24; j.Crouch = .12f; j.Wide = .14f; j.Stagger = .24f; j.Cycle = 1.05f; j.Sway = 1.7f; j.HandL = V(.30f, -.70f, .56f); j.HandR = V(.38f, -.86f, .28f); j.Head += V(0, -.07f, .12f); j.Neck += V(0, -.04f, .05f);
        var rig = j.Build(fingers: false, toes: false); var b = new Builder("IronFist", rig, 24000) { AoSize = .2f }; Vector3 ice = new(.50f, .68f, .84f), navy = new(.10f, .15f, .38f), steel = new(.30f, .36f, .46f), black = new(.020f, .022f, .030f), blood = new(.17f, .022f, .015f);
        var body = Folk.Muscle(j, .135f, .150f, V(.44f, .33f, .28f), .62f, 1.3f, .19f); Vector3 S = j.Shoulder, E = j.Elbow, W = j.Wrist, K = j.Knuckle; body = body.Add(Join(.06f, Egg(S + V(.03f, .05f, 0), V(.215f, .20f, .20f)), Egg(default, V(.175f, .20f, .175f)).Place(Vector3.Lerp(E, W, .48f), W - E, Vector3.UnitZ), Limb(j.Neck + V(.06f, .02f, -.08f), S + V(-.02f, .10f, -.03f), .15f, .16f)).Both(), .06f).Add(Folk.Foot(j, .105f).S.Both(), .04f);
        var o = V(0, 1.945f, .20f); const float k0 = .30f; var head = b.Head(o, k0, new Folk.Look { Jaw = 1.45f, Brow = 1.75f, Nose = .85f, Mouth = 1.35f, Open = .05f, Eye = .72f, Cheek = 1.1f, Ear = .7f, Iris = new(.05f, .08f, .30f), White = new(.30f, .36f, .50f), Tilt = 4 }); body = body.Add(head, .04f);
        float Iron(Vector3 p) { p.X = Abs(p.X); return p.X < .30f ? 0 : Step(-.12f, .06f, Vector3.Dot(p - W, Vector3.Normalize(W - E)) + .06f * Sdf.Noise(p * 11)); } var skin = Skin(ice, navy, .7f, 1.0f, 1.8f).Mouthed(k0, "").Also(s => .006f * Veins(s.P, .17f, 7, 4) * Step(.25f, .5f, Abs(s.P.X)), (s, t) => { t.Color = Mix(t.Color, navy, .40f * Step(.0f, -.8f, s.Up) + .30f * Step(.15f, .5f, s.Fbm(.3f, 3, 3))); float m = Step(.18f, .42f, s.Fbm(.13f, 4, 8) + .35f * Step(.35f, .75f, Abs(s.P.X)) - .10f); t.Color = Mix(t.Color, steel, .7f * m); t.Rough = Mix(t.Rough, .32f, m); t.Metal = .55f * m; return t; });
        var forge = Metal(new(.20f, .22f, .28f), .16f, .32f).Worn(new(.62f, .72f, .84f), .9f).Also(s => -.010f * Step(.62f, .30f, Cells(s.P / .16f).d1) * (Cells(s.P / .16f).id > .55f ? 1 : 0), (s, t) => { t.Color = Mix(t.Color, blood, .75f * Step(.18f, .40f, s.Fbm(.10f, 4, 19)) * (1 - s.Ao + .45f)); return t; }); b.Add("body", body, skin.Over(forge, s => Iron(s.P)), "*"); b.Focus(o + V(0, 0, .08f), .18f, 1.8f);
        // こぶし：節の並んだ鋼の塊
        var d = Vector3.Normalize(K - W); var c = W + d * .27f; var side = Vector3.UnitZ; var n = -Vector3.Normalize(Vector3.Cross(side, d)); if (n.X > 0) n = -n; var f = Join(.05f, Egg(default, V(.225f, .235f, .260f)).Place(c, -d, side), Limb(W - d * .05f, W + d * .10f, .150f, .170f)); for (int i = 0; i < 4; i++) { float u = (i - 1.5f) * .118f; f = f.Add(Join(.025f, Limb(c + d * .10f + side * u - n * .07f, c + d * .205f + side * u * .96f + n * .03f, .082f, .080f), Limb(c + d * .205f + side * u * .96f + n * .03f, c + d * .08f + side * u * .92f + n * .19f, .078f, .068f)), .016f); } f = f.Add(Limb(c - d * .06f + side * .20f + n * .10f, c + d * .08f + side * .06f + n * .245f, .075f, .062f), .02f); foreach (int s in new[] { 1, -1 }) b.Add("fist" + (s > 0 ? "_l" : "_r"), s > 0 ? f : f.Flip().Size(1.08f, c with { X = -c.X }), forge, s > 0 ? "hand_l" : "hand_r");
        b.Rivets("bolt", .026f, forge, "hand_l", Enumerable.Range(0, 4).Select(i => (c + d * .185f + side * (i - 1.5f) * .114f - n * .115f, Vector3.Normalize(d - n)))); b.Rivets("bolt", .028f, forge, "hand_r", Enumerable.Range(0, 4).Select(i => { var p = c + (d * .185f + side * (i - 1.5f) * .114f - n * .115f) * 1.08f; var q = Vector3.Normalize(d - n); return (p with { X = -p.X }, q with { X = -q.X }); }));
        var waist = Folk.Muscle(j, .135f, .150f, V(.44f, .33f, .28f), .62f, 0, .19f); b.Add("loin", waist.Grow(.022f).And(Box(j.Pelvis + V(0, -.03f, 0), V(.6f, .19f, .6f)).Bump(.02f, p => .020f * Sdf.Noise(p * 10)), .01f), Leather(new(.030f, .032f, .045f)), "pelvis thigh_l thigh_r spine").Max = 1200; b.Add("belt", waist.Grow(.040f).And(Box(j.Pelvis + V(0, .13f, 0), V(.6f, .035f, .6f)), .008f), forge, "pelvis spine").Max = 520;
        return b.Make(size, (r, m) => j.Clips("IronFist", r, m));
    }
}
