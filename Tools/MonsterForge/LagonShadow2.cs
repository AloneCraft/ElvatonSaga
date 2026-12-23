using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ラゴンの影・第 2 の姿（115）。冷えた溶岩のような黒いうろこの下で炎の筋が燃える、羽を広げた竜の巨人。</summary>
public static class LagonShadow2
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.86f, .62f, .43f, .47f, .17f, .20f).Spread(18); j.Attack = Strike.SlamBoth; j.Death = Fall.Crumble; j.Weight = 1; j.Hunch = 12; j.Crouch = .08f; j.Wide = .12f; j.Cycle = 1.35f; j.Sway = 1.4f; j.HandL = V(.62f, -.60f, .48f); j.HandR = V(.62f, -.62f, .46f);
        var rig = j.Build(fingers: false, toes: false); var (wl, wr) = Folk.Bat(rig, V(.20f, 2.20f, -.24f), V(.72f, 2.72f, -.38f), V(1.22f, 3.02f, -.34f), V(.16f, 1.56f, -.24f), new[] { V(1.86f, 1.60f, -.44f), V(1.40f, 1.12f, -.52f), V(.76f, 1.06f, -.50f) }, .062f, .20f, 6, 5);
        const float K = .78f; var at = V(0, 2.62f, .16f); var b = new Builder("LagonShadow2", rig, 24800) { AoSize = .24f }; Vector3 coal = new(.060f, .050f, .055f), soot = new(.014f, .011f, .013f), fire = new(1, .23f, .015f), straw = new(1, .82f, .36f), claw = new(.86f, .70f, .34f), rust = new(.62f, .13f, .012f);
        var body = Folk.Muscle(j, .150f, .185f, V(.46f, .42f, .32f), .62f, 1.5f, .19f); var (hand, tips) = Folk.Hand(j.Wrist, j.Knuckle, V(-1, 0, .15f), .120f, .30f, 4, 1.25f); var (foot, toes) = Folk.Foot(j, .125f, 3); body = body.Add(hand.Both(), .04f).Add(foot.Both(), .05f).Add(Limb(j.Neck + V(0, -.05f, -.03f), at, .20f, .17f), .06f);
        // 溶岩の皮：大きなひびの奥で火が燃える。胸・腹・もも・肩は面まで赤い
        float Heat(Spot s) { var p = s.P; float x = Abs(p.X); float chest = Step(.24f, .10f, Vector3.Distance(V(x, p.Y, p.Z), V(.20f, 1.98f, .30f))), abs = Step(.40f, .25f, x) * Step(1.30f, 1.40f, p.Y) * Step(1.74f, 1.62f, p.Y) * Step(.05f, .2f, p.Z) * Step(.35f, .8f, Abs(Sin(p.Y * 19))), sh = Step(.24f, .08f, Vector3.Distance(V(x, p.Y, p.Z), j.Shoulder + V(.03f, .10f, .06f))), th = Step(.20f, .06f, Vector3.Distance(V(x, p.Y, p.Z), Vector3.Lerp(j.Hip, j.Knee, .45f) + V(.02f, 0, .15f))); return Max(Max(chest, abs), Max(sh, th)); }
        var hide = Scales(coal, soot, p => V(0, -1, -.1f), .075f, .30f).Also(s => -.010f * Cracks(s, .27f, .010f, 5, .60f), (s, t) => { float h = Heat(s), c = Max(Cracks(s, .27f, .010f, 5, .60f), Veins(s.P, .20f, 14, 6) * (.25f + .75f * h)); t.Color = Mix(t.Color, rust, .95f * h * (.65f + .45f * s.Noise(.06f, 4))); t.Color = Mix(t.Color, Mix(fire, straw, .5f * h), c); t.Glow = (.9f + 1.1f * h) * c + .30f * h; t.Rough = .5f; return t; }).Mouthed(K, soot, fire * .5f, .5f, "");
        body = body.Add(b.Drake(at, Quaternion.CreateFromAxisAngle(Vector3.UnitX, .38f), K, "", hide, 22, straw, 3.2f, 1.25f, 13, 2.2f, false), .06f); 
        b.Add("body", body, hide, "*"); b.Focus(at + V(0, -.05f, .2f), .32f, 1.7f);
        // 額の炎の角、後ろへ流れるたてがみの角
        var blaze = new Stuff { Height = s => .004f * s.Noise(.03f), Paint = s => { float u = Step(at.Y + .10f, at.Y + .52f, s.P.Y); return new(Mix(fire, straw, u), .4f, 1, .3f, .7f + .9f * u); } }; b.Add("crest", Horn(at + V(0, .10f, .04f), at + V(0, .33f, .08f), at + V(0, .56f, -.03f), .058f), blaze, "head").Max = 220; var horny = Bone(coal * 2.4f, soot, .4f).Also(null, (s, t) => { float e = .5f * Step(.1f, .4f, s.Edge); t.Color = Mix(t.Color, fire, e); t.Glow = e; return t; }); foreach (int s in new[] { 1, -1 }) for (int i = 0; i < 4; i++) { var q = at + V((.10f + .035f * i) * s, .09f - .065f * i, -.03f - .015f * i); b.Add("mane", Horn(q, q + V((.13f + .02f * i) * s, .10f - .03f * i, -.09f), q + V((.26f + .03f * i) * s, .20f - .075f * i, -.24f), .044f - .004f * i), horny, "head").Max = 130; }
        foreach (int s in new[] { 1, -1 }) { for (int i = 0; i < 3; i++) { var q = Vector3.Lerp(j.Knee, j.Ankle, .15f + .27f * i); q = V((q.X + .10f) * s, q.Y, q.Z - .05f); b.Add("spur", Horn(q, q + V(.12f * s, .02f, -.05f), q + V(.25f * s, -.03f - .02f * i, -.08f), .044f), horny, s > 0 ? "shin_l" : "shin_r").Max = 90; } var e = j.Elbow with { X = j.Elbow.X * s }; b.Add("spur", Horn(e + V(0, 0, -.06f), e + V(.06f * s, .06f, -.20f), e + V(.08f * s, .16f, -.36f), .055f), horny, s > 0 ? "fore_l" : "fore_r").Max = 90; }
        b.Nails("claw", tips, .27f, .043f, claw, "hand", V(1, .2f, 0), .25f); b.Nails("toe", toes, .17f, .042f, soot * 4, "foot", Vector3.UnitY, .3f);
        Stuff Skinned(Wing w) => w.Hide(coal * .75f, soot, rust * .9f, coal * 1.3f, 1.4f, 1.6f).Also(null, (s, t) => { var (a, f) = w.Bones(s.P); float g = Max(Step(.075f, .055f, a), Step(.030f, .020f, f)) * Step(-.1f, .5f, s.Noise(.05f, 3) + .3f); t.Color = Mix(t.Color, fire, .75f * g); t.Glow += .55f * g; return t; }); wl.Add(b, "wing", Skinned(wl)); wr.Add(b, "wing", Skinned(wr));
        var fl = new Flyer { Flap = 26, Top = 0, IdleBeats = 1 }; fl.Wings(wl, wr); j.Chains.Add(Chain.Wings("wing_*", 0)); return b.Make(size, (r, m) => fl.Overlay(j.Clips("LagonShadow2", r, m), r, m));
    }
}
