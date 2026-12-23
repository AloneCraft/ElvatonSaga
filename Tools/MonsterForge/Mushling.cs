using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>マッシュ（022）。黄のいぼのある赤茶の深いかさを背負い、黄ばんだ根の足 4 本で歩く毒きのこ。顔は無い。</summary>
public static class Mushling
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var k = new Kraken { Attack = Swat.Slam, Weight = .35f, Cycle = .62f, Wave = .5f, StepUp = .08f, FallTurn = V(20, 10, 52), Flatten = 1, Lunge = .35f, Breath = .01f }; var dn = -Vector3.UnitY;
        void Leg(string n, float phase, params Vector3[] at) => k.Add(new Tentacle(n, 3, .058f, .011f, dn, 0, 1.2f, at) { Cup = 0, Flat = 1, Phase = phase }); Leg("fore", 0, V(.02f, .26f, .05f), V(.03f, .27f, .20f), V(.02f, .15f, .32f), V(-.03f, .035f, .38f), V(-.10f, .022f, .44f)); Leg("left", .5f, V(.05f, .26f, 0), V(.22f, .29f, .02f), V(.36f, .22f, .04f), V(.42f, .08f, .06f), V(.50f, .020f, .07f), V(.57f, .05f, .08f)); Leg("right", .25f, V(-.05f, .26f, 0), V(-.22f, .28f, .0f), V(-.36f, .22f, .02f), V(-.44f, .08f, .02f), V(-.54f, .020f, .05f)); Leg("back", .75f, V(0, .26f, -.05f), V(-.02f, .28f, -.22f), V(-.04f, .16f, -.36f), V(-.02f, .035f, -.42f), V(.05f, .020f, -.50f));
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .30f, 0), .12f); rig.Add("cap", "body", V(0, .42f, 0), .3f, V(0, .95f, 0)); k.Bones(rig); int body = rig["body"], cap = rig["cap"];
        k.Extra = (p, clip, f, t) => { float w = 2 * PI * f; var a = clip switch { "Idle" => V(2 * Sin(w), 0, 2.5f * Cos(w) - 2.5f), "Walk" => V(3 * Sin(2 * w), 0, 7 * Sin(w)), "Attack" => V(-16 * Step(0, .2f, f) + 60 * Step(.2f, .36f, f) - 44 * Step(.46f, .85f, f), 0, 0), "Hurt" => V(-20 * Sin(PI * Sqrt(f)), 0, 6 * Sin(PI * f) * Sin(4 * w)), _ => V(0, 0, 14 * Step(.2f, .6f, f)) }; p.Rot(cap, Vector3.UnitX, a.X * PI / 180); p.Rot(cap, Vector3.UnitZ, a.Z * PI / 180); };
        var b = new Builder("Mushling", rig, 15000) { AoSize = .14f }; Vector3 rust = new(.52f, .090f, .018f), dark = new(.080f, .012f, .010f), yellow = new(.86f, .66f, .070f), gold = new(.42f, .27f, .035f), ivory = new(.66f, .55f, .26f), gill = new(.12f, .055f, .030f);
        var stem = Tentacle.Pipe((V(0, .20f, 0), .10f), (V(0, .36f, 0), .085f), (V(0, .52f, 0), .10f)); var root = new Stuff { Height = s => .004f * s.Noise(.03f) + .003f * Pow(Max(0, Sin(Vector3.Distance(s.P, V(0, .3f, 0)) * 90)), 5), Paint = s => { var c = Mix(yellow, gold, .35f + .7f * s.Fbm(.06f, 3, 2)); c = Mix(c, new(.10f, .055f, .02f), .7f * Step(.08f, .0f, s.P.Y) + .5f * s.Cav); return new(c, .55f, 1, .4f); } };
        b.Add("body", k.Skin(stem, .04f).And(Box(V(0, 2, 0), V(3, 2, 3)), .006f), root.Over(new Stuff { Height = s => .003f * Streak(s.P, Vector3.UnitY, .006f, .1f), Paint = s => new(Mix(ivory, gold, .4f + .6f * s.Noise(.03f)), .6f, 1, .5f) }, s => Step(.28f, .36f, s.P.Y)), "body root* cap", .0095f).Weight = k.Weights(p => { float h = Step(.34f, .50f, p.Y); return new() { (body, 1 - h), (cap, h) }; }, stem, .14f);
        // かさ：足のすぐ上まで来る深いつりがね形。内側は暗いひだ
        var c0 = V(0, .56f, 0); var bell = Egg(c0, V(.405f, .395f, .400f)).And(Box(V(0, .75f, 0), V(1, .44f, 1)), .035f).Cut(Egg(V(0, .40f, 0), V(.345f, .30f, .34f)).Tag("under"), .02f).Bump(.05f, p => .016f * Sdf.Noise(p * 4.5f) + .035f * Sdf.Noise(V(p.X, 0, p.Z) * 5 + V(3, 0, 1)) * Step(.55f, .33f, p.Y));
        var skin = Skin(rust, dark, .7f, .2f, 1.1f).Also(s => .0020f * Streak(s.P, Vector3.Normalize(V(s.P.X, -1.2f, s.P.Z)), .004f, .06f), (s, t) => { float low = Step(.62f, .32f, s.P.Y + .07f * s.Noise(.09f)); t.Color = Mix(t.Color, dark, .70f * low); t.Color = Mix(t.Color, new(.78f, .20f, .05f), .35f * Step(.3f, 1, s.Up)); t.Rough = .16f + .30f * Max(0, s.Noise(.05f, 5)); t.Soft = .5f; float u = Step(.004f, -.004f, s.Dist("under")); float rib = Abs(Sin(Atan2(s.P.X, s.P.Z) * 34)); t.Color = Mix(t.Color, Mix(gill * .35f, gill * 1.6f, rib), u); t.Rough = Mix(t.Rough, .8f, u); return t; });
        b.Add("cap", bell, skin, "cap"); var patch = new Stuff { Height = s => -.007f * Cracks(s, .030f, .004f, 3, .5f) + .004f * s.Noise(.02f), Paint = s => { var c = Mix(yellow, new(.95f, .84f, .36f), .5f + .5f * s.Noise(.02f)); c = Mix(c, gold * .5f, .85f * Cracks(s, .030f, .004f, 3, .5f)); return new(c, .82f, 1, .4f); } };
        int n = 0; foreach (var (d, r) in new[] { (V(.42f, .30f, 1), .105f), (V(-.62f, .22f, .85f), .085f), (V(-.35f, .95f, .55f), .080f), (V(.62f, .90f, .20f), .070f), (V(.05f, .95f, .95f), .048f), (V(1, .10f, .25f), .080f), (V(-1, .35f, -.15f), .095f), (V(.10f, 1, -.45f), .090f), (V(.75f, .40f, -.75f), .100f), (V(-.55f, .25f, -.95f), .085f), (V(.10f, .10f, -1), .060f), (V(-.12f, -.12f, 1), .050f), (V(.85f, -.20f, .75f), .046f) }) { var u = Vector3.Normalize(d); var at = c0; while (bell.F(at) < -.0f || Vector3.Distance(at, c0) < .3f) { at += u * .004f; if (Vector3.Distance(at, c0) > .6f) break; } int z = n++; b.Add("spot", Egg(default, V(r, .020f, r)).Bump(.012f, p => .010f * Sdf.Noise(p * 22 + V(z * 3, 0, 0))).Place(at - u * .004f, u, V(.1f, 0, 1)), patch, "cap").Max = 170; }
        return b.Make(size, (r, m) => k.Clips("Mushling", r, m));
    }
}
