using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ガグラム（080）。桃色のコウモリの羽を立てて宙に浮く、青い石の肌のガーゴイル。足を腹の下へ丸め、節のある腹とひと塊に見える。</summary>
public static class Gagram
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(1.58f, .33f, .36f, .47f, .20f, .13f).Spread(24); j.Attack = Strike.SlamBoth; j.Death = Fall.Back; j.Weight = .6f; j.Hunch = 5; j.Cycle = 1.1f; j.Sway = .4f; j.HandL = j.HandR = V(.66f, -.52f, .40f);
        var rig = j.Build(fingers: false, toes: false); var (wl, wr) = Folk.Bat(rig, V(.10f, 1.12f, -.15f), V(.38f, 1.34f, -.22f), V(.30f, 1.72f, -.20f), V(.09f, .70f, -.15f), new[] { V(.24f, 2.02f, -.20f), V(.70f, 1.62f, -.26f), V(.68f, 1.02f, -.28f) }, .030f, .16f, 5, 7); j.Afloat(.36f, -78, 118, 30);
        var b = new Builder("Gagram", rig, 24500) { AoSize = .16f }; Vector3 blue = new(.24f, .47f, .92f), deep = new(.040f, .060f, .42f), grey = new(.42f, .55f, .74f), magenta = new(.72f, .10f, .47f), wine = new(.16f, .018f, .12f), moss = new(.085f, .15f, .055f), black = new(.012f, .014f, .035f);
        var belly = Join(.08f, Egg(V(0, .66f, .02f), V(.205f, .22f, .185f)), Egg(V(0, .47f, .02f), V(.235f, .20f, .215f))); var body = Folk.Muscle(j, .074f, .092f, V(.25f, .20f, .165f), .72f, 1.3f, .12f).Add(belly, .07f); var (hand, tips) = Folk.Hand(j.Wrist, j.Knuckle, V(-1, 0, .15f), .070f, .35f, 3, 1.2f); var (foot, toes) = Folk.Foot(j, .072f, 3); body = body.Add(hand.Both(), .02f).Add(foot.Both(), .025f);
        var o = V(0, 1.30f, .07f); const float K = .35f; var head = b.Head(o, K, new Folk.Look { Jaw = 1.35f, Brow = 1.7f, Nose = 1.35f, Mouth = 1.5f, Open = .16f, Eye = .9f, Cheek = 1.2f, Pointed = true, Ear = 1.1f, Iris = new(.30f, .55f, 1), White = new(.03f, .05f, .22f), Glow = 1.1f, Fang = 1.3f }); body = body.Add(head, .05f);
        // 石と皮の中間の肌：欠け、ひび、溝の苔、腹の横の節
        float Ribbed(Vector3 p) => Step(.15f, .55f, p.Y - .28f + .1f) * Step(.90f, .76f, p.Y) * Step(.02f, .10f, p.Z) * Step(.22f, .14f, Abs(p.X)); var stone = Rock(blue, deep, .16f).Also(s => .009f * Abs(Sin(s.P.Y * 52)) * Ribbed(s.P) + .004f * s.Fbm(.03f, 3, 4), (s, t) => { t.Color = Mix(t.Color, grey, .40f * Step(.0f, .5f, s.Fbm(.11f, 4, 7)) + .45f * Step(.1f, .5f, s.Edge)); t.Color = Mix(t.Color, blue * 1.15f, .55f * Step(.1f, .9f, s.Up)); t.Color = Mix(t.Color, deep, .55f * Step(.1f, -.7f, s.Up) + .65f * Pow(1 - Abs(Sin(s.P.Y * 52)), 3) * Ribbed(s.P)); t.Color = Mix(t.Color, deep * .4f, .8f * Cracks(s, .17f, .004f, 4, .45f)); t.Color = Mix(t.Color, moss, .65f * Step(.15f, .4f, s.Fbm(.09f, 4, 15)) * (1 - s.Ao + .25f)); t.Rough = .72f; return t; });
        b.Add("body", body, stone.Mouthed(K, ""), "*"); b.Focus(o + V(0, 0, .1f), .2f, 1.8f); foreach (int s in new[] { 1, -1 }) b.Add("horn", Rod((o + V(.085f * s, .125f, .0f), .036f), (o + V(.135f * s, .20f, -.01f), .029f), (o + V(.150f * s, .27f, .01f), .017f), (o + V(.135f * s, .325f, .035f), .003f)).Bump(.004f, p => .004f * Sin(p.Y * 170)), stone, "head").Max = 220; b.Nails("claw", tips, .115f, .022f, deep * .5f, "hand", V(1, .2f, 0), .25f); b.Nails("toe", toes, .075f, .020f, deep * .5f, "foot", Vector3.UnitY, .3f);
        wl.Add(b, "wing", wl.Hide(magenta, wine, magenta * 1.35f, wine * 2.2f, 1.6f)); wr.Add(b, "wing", wr.Hide(magenta, wine, magenta * 1.35f, wine * 2.2f, 1.6f)); var f = new Flyer { Flap = 34, Top = 0, IdleBeats = 2 }; f.Wings(wl, wr); j.Chains.Add(Chain.Wings("wing_*", 0)); return b.Make(size, (r, m) => f.Overlay(j.Clips("Gagram", r, m), r, m));
    }
}
