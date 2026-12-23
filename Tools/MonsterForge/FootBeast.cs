using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>フットビスト（014）。胴も腕も無く、平たい大きな頭からじかに長い 2 本の足が生えた、青い革の獣。だいだい色の目が飛び出している。</summary>
public static class FootBeast
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 blue = new(.075f, .10f, .90f), deep = new(.018f, .016f, .26f), light = new(.22f, .32f, 1);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, 1.22f, 0), .24f, V(0, 1.45f, 0)); rig.Add("jaw", "body", V(0, 1.13f, .16f), .05f, V(0, 1.05f, .38f)); var c = new Critter { Attack = Hit.Claw, Fall = Drop.Belly, Weight = .4f, Cycle = .75f, Lift = .22f, Reach = .3f };
        Vector3 H = V(.21f, 1.10f, -.02f), K = V(.37f, .68f, .15f), A = V(.33f, .17f, -.10f), T = V(.36f, .035f, .20f); c.Legs(rig, "a", "body", H, K, A, T, .07f, 0, true); var b = new Builder("FootBeast", rig, 16500) { AoSize = .16f };
        var head = Join(.09f, Egg(V(0, 1.27f, -.02f), V(.34f, .20f, .30f)), Egg(V(0, 1.38f, -.03f), V(.31f, .085f, .27f)), Rod((V(0, 1.24f, .16f), .15f), (V(0, 1.16f, .34f), .10f), (V(0, 1.10f, .42f), .062f)), Ball(V(.235f, 1.31f, .17f), .135f).Both()).Cut(Ball(V(.25f, 1.315f, .235f), .118f).Both(), .015f).Cut(Limb(V(-.09f, 1.075f, .36f), V(.09f, 1.075f, .36f), .035f, .035f).Stretch(V(1, .6f, 1.6f), V(0, 1.075f, .36f)), .012f).Cut(Limb(V(.035f, 1.155f, .45f), V(.02f, 1.17f, .37f), .012f, .008f).Both(), .008f);
        foreach (float y in new[] { 1.405f, 1.44f }) head = head.Add(Rod((V(-.22f, y - .02f, .17f), .010f), (V(0, y, .20f), .020f), (V(.22f, y - .02f, .17f), .010f)), .02f);
        var toes = new[] { V(.24f, .035f, .17f), V(.37f, .036f, .24f), V(.49f, .035f, .13f) }; Shape foot = Join(.03f, toes.Select(t => Rod((A + V(0, -.05f, .03f), .060f), (Vector3.Lerp(A, t, .5f) + V(0, -.02f, .02f), .050f), (t, .040f))).Append(Rod((A, .058f), (A + V(0, -.09f, -.06f), .055f), (A + V(0, -.135f, -.15f), .034f))).ToArray());
        var leg = Join(.045f, Rod((H + V(-.03f, .05f, 0), .125f), (Vector3.Lerp(H, K, .35f) + V(.02f, 0, .02f), .105f), (Vector3.Lerp(H, K, .8f), .062f), (K, .078f)), Egg(K + V(.005f, .0f, .035f), V(.060f, .070f, .055f)), Rod((K, .070f), (Vector3.Lerp(K, A, .32f) + V(0, 0, -.045f), .085f), (Vector3.Lerp(K, A, .75f), .050f), (A, .056f)), Limb(Vector3.Lerp(K, A, .4f) + V(0, 0, -.10f), A + V(0, -.02f, -.06f), .020f, .017f), foot); var body = head.Add(leg.Both(), .06f);
        var hide = Skin(blue, deep, 1, .55f, 1.5f).Also(s => -.005f * Step(.35f, .1f, Abs(Sin(s.P.Y * 75 + 3 * s.Noise(.08f)))) * Step(1.33f, 1.42f, s.P.Y), (s, t) => { t.Color = Mix(t.Color, light, .5f * Step(.2f, .9f, s.Up) + .4f * Step(.15f, .5f, s.Edge)); t.Color = Mix(t.Color, deep, .55f * Step(.1f, .45f, s.Fbm(.10f, 4, 3)) + .5f * Step(.0f, -.8f, s.Up)); t.Rough = .42f; return t; }); b.Add("body", body, hide, "* !jaw"); b.Focus(V(0, 1.25f, .25f), .35f);
        b.Add("jaw", Rod((V(-.085f, 1.10f, .20f), .028f), (V(-.055f, 1.055f, .34f), .026f), (V(0, 1.045f, .395f), .028f), (V(.055f, 1.055f, .34f), .026f), (V(.085f, 1.10f, .20f), .028f)).Add(Egg(V(0, 1.075f, .28f), V(.08f, .024f, .10f)), .02f), hide, "jaw").Max = 700; b.Add("maw", Egg(V(0, 1.095f, .30f), V(.085f, .028f, .10f)), Flat(new(.05f, .006f, .02f), .5f), "body").Max = 120;
        foreach (int s in new[] { 1, -1 }) b.Eye(s > 0 ? "eye_l" : "eye_r", V(.25f * s, 1.315f, .20f), .118f, V(.35f * s, .02f, 1), new(1, .27f, .015f), "body", .62f, true, .35f, new(.80f, .30f, .10f)); b.Teeth("teeth", 12, s => V(.075f * Sin((s - .5f) * PI), 1.068f, .30f + .10f * Cos((s - .5f) * PI)), s => V(0, 1, .05f), s => V((s - .5f) * 2, 0, .7f), .034f, .008f, "jaw");
        b.Claws("claw", .10f, .024f, new(.05f, .04f, .06f), .25f, toes.SelectMany(t => new[] { 1, -1 }.Select(s => (V((t.X + .0f) * s, t.Y, t.Z + .02f), Vector3.Normalize(V((t.X - A.X) * s, -.05f, t.Z - A.Z)), Vector3.UnitY, 1f, s > 0 ? "foot_al" : "foot_ar"))).Concat(new[] { 1, -1 }.Select(s => (A with { X = A.X * s } + V(0, -.137f, -.165f), V(0, -.1f, -1), Vector3.UnitY, .7f, s > 0 ? "foot_al" : "foot_ar"))).ToArray());
        return b.Make(size, (r, m) => c.Clips("FootBeast", r, m));
    }
}
