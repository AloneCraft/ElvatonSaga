using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ロックマン（049）。割れた黄土の砂岩がつながって人の形になった、逆三角の体の岩の巨人。</summary>
public static class RockMan
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.42f, .62f, .37f, .47f, .24f, .24f).Spread(6); j.Attack = Strike.SlamBoth; j.Death = Fall.Crumble; j.Weight = 1; j.Hunch = 7; j.Crouch = .03f; j.Cycle = 1.25f; j.Sway = 1.8f; j.HandL = j.HandR = V(.30f, -.84f, .20f); j.Head = V(0, 1.86f, .05f); j.Neck = V(0, 1.80f, .02f);
        var rig = j.Build(fingers: false, toes: false); j.Draft(.17f, .19f, V(.52f, .40f, .36f)); var b = new Builder("RockMan", rig, 23500) { AoSize = .26f }; Vector3 sand = new(.74f, .52f, .12f), ochre = new(.31f, .20f, .055f), light = new(.93f, .76f, .30f), black = new(.022f, .016f, .012f);
        var rock = Rock(sand, ochre, .22f).Also(s => .006f * s.Fbm(.05f, 4, 3) - .010f * Cracks(s, .24f, .007f, 6, .32f), (s, t) => { t.Color = Mix(t.Color, light, .55f * Step(.1f, .85f, s.Up + .3f * s.Noise(.1f))); t.Color = Mix(t.Color, light, .5f * Step(.12f, .5f, s.Edge)); t.Color = Mix(t.Color, ochre * .6f, .6f * Step(.0f, -.8f, s.Up) + .5f * (1 - s.Ao)); t.Color = Mix(t.Color, new(.17f, .19f, .055f), .55f * Step(.22f, .45f, s.Fbm(.12f, 4, 14)) * Step(-.2f, .5f, s.Up)); t.Color = Mix(t.Color, black, .85f * Cracks(s, .24f, .007f, 6, .32f)); t.Rough = .9f; return t; });
        int n = 0; void Put(string bone, Vector3 c, Vector3 r, bool both = false) { int z = ++n; if (both && rig[bone + "_l"] < 0) { b.Add("rock", Stones.Stone(c, r, z), rock, bone); z = ++n; b.Add("rock", Stones.Stone(c with { X = -c.X }, r * (1 + .06f * Sin(z)), z), rock, bone); return; } b.Add("rock", Stones.Stone(c, r, z), rock, both ? bone + "_l" : bone); if (both) { z = ++n; b.Add("rock", Stones.Stone(c with { X = -c.X }, r * (1 + .06f * Sin(z)), z), rock, bone + "_r"); } }
        // 胴：細かい岩が重なる。背中は継ぎ目が広い
        Put("chest", V(.24f, 1.55f, .10f), V(.30f, .23f, .25f), true); Put("chest", V(0, 1.68f, .06f), V(.24f, .15f, .27f)); Put("chest", V(0, 1.40f, .22f), V(.15f, .14f, .14f)); Put("chest", V(.30f, 1.58f, -.20f), V(.24f, .27f, .17f), true); Put("spine", V(.20f, 1.24f, .12f), V(.21f, .16f, .22f), true); Put("spine", V(0, 1.16f, .22f), V(.13f, .12f, .13f)); Put("spine", V(.22f, 1.22f, -.14f), V(.19f, .19f, .14f), true); Put("pelvis", V(.18f, .97f, .06f), V(.22f, .14f, .23f), true); Put("pelvis", V(0, .92f, .12f), V(.13f, .13f, .18f)); Put("pelvis", V(0, .96f, -.16f), V(.19f, .13f, .12f));
        // 肩・腕・拳
        var S = j.Shoulder; var E = j.Elbow; var W = j.Wrist; var K = j.Knuckle; Put("clav", V(.72f, 1.86f, .0f), V(.31f, .24f, .30f), true); Put("clav", V(.60f, 1.70f, -.18f), V(.18f, .18f, .16f), true); Put("arm", Vector3.Lerp(S, E, .45f), V(.21f, .20f, .21f), true); Put("arm", Vector3.Lerp(S, E, .88f), V(.17f, .13f, .17f), true); Put("fore", Vector3.Lerp(E, W, .38f), V(.225f, .20f, .22f), true); Put("fore", Vector3.Lerp(E, W, .86f), V(.19f, .13f, .19f), true); var fist = Vector3.Lerp(W, K, .62f); Put("hand", fist, V(.22f, .19f, .23f), true); for (int i = 0; i < 3; i++) Put("hand", fist + V(-.03f, -.12f, .15f - .13f * i), V(.105f, .10f, .075f), true); Put("hand", fist + V(-.12f, .03f, .19f), V(.075f, .10f, .08f), true);
        // 短い脚
        Put("thigh", Vector3.Lerp(j.Hip, j.Knee, .42f), V(.19f, .21f, .20f), true); Put("shin", j.Knee + V(0, -.02f, .05f), V(.16f, .13f, .16f), true); Put("shin", Vector3.Lerp(j.Knee, j.Ankle, .62f), V(.165f, .17f, .165f), true); Put("foot", V(j.Ankle.X, .155f, .06f), V(.185f, .125f, .25f), true);
        // 頭：角ばった額と眉の岩、奥まった目の溝、鼻・頬・あご
        var c = V(0, 2.18f, .10f); Put("head", c + V(0, .22f, -.02f), V(.40f, .24f, .33f)); Put("head", c + V(-.17f, .34f, .02f), V(.17f, .14f, .20f)); Put("head", c + V(.20f, .32f, -.06f), V(.16f, .12f, .19f)); Put("head", c + V(.17f, .115f, .22f), V(.19f, .075f, .13f), true); Put("head", c + V(0, -.03f, .28f), V(.080f, .13f, .10f)); Put("head", c + V(.20f, -.09f, .17f), V(.15f, .12f, .15f), true); Put("head", c + V(0, -.29f, .16f), V(.24f, .105f, .19f)); Put("head", c + V(0, -.06f, -.16f), V(.32f, .26f, .20f));
        var dark = new Stuff { Height = s => .01f * s.Noise(.05f), Paint = s => new(Mix(black, ochre * .35f, .4f + .5f * s.Noise(.07f)), .95f, .8f, .1f) }; b.Add("maw", Egg(c + V(0, -.165f, .24f), V(.09f, .045f, .06f)), dark, "head").Max = 100; b.Add("core", Join(.05f, Egg(c + V(0, .02f, .02f), V(.27f, .26f, .21f)), Egg(V(0, 1.50f, 0), V(.42f, .30f, .20f)), Egg(V(0, 1.14f, 0), V(.26f, .30f, .17f)), Limb(V(-.6f, 1.72f, 0), V(.6f, 1.72f, 0), .13f, .13f), Join(0, Limb(S, E, .10f, .10f), Limb(E, W, .11f, .10f), Limb(W, fist, .10f, .11f), Limb(j.Hip, j.Knee, .12f, .10f), Limb(j.Knee, j.Ankle, .10f, .09f)).Both()), dark, "*", 0, .35f);
        foreach (int s in new[] { 1, -1 }) b.Add("eye", Egg(c + V(.135f * s, .030f, .245f), V(.040f, .018f, .020f)), new Stuff { Paint = _ => new(new(1, .62f, .16f), .4f, 1, 0, 1.3f) }, "head").Max = 60;
        return b.Make(size, (r, m) => j.Clips("RockMan", r, m));
    }
}
