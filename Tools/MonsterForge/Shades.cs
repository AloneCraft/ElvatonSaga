using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>布をかぶった釣鐘形の亡霊。同じ形の 038 ハイドゴート（橙）と 043 ブラハレット（灰）で共用する。片目だけの十字の光と、画面の右下へ裂けた笑い。</summary>
public static class Shades
{
    public sealed record Look(float High, float Wide, Vector3 Cloth, Vector3 Shade, Vector3 Edge, Vector3 Eye, Vector3 Maw, float Hover, Ooze Move, float Weight, bool Mail);
    public static Creature Make(string name, int size, Look k)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); // 高さ 2 で作り、最後に縮める
        float Hem(Vector3 p) { float a = Atan2(p.X, p.Z); return .10f + .20f * Step(.24f, .06f, Abs(p.X + .06f)) * Step(-.1f, .15f, p.Z + .2f) + .055f * Sin(a * 11 + 1) + .04f * Sin(a * 23) + .06f * Step(-.2f, .5f, p.X); }
        var dome = Join(.22f, Egg(V(-.11f, 1.55f, .0f), V(.43f, .45f, .42f)), Egg(V(.06f, 1.10f, -.05f), V(.61f, .62f, .47f)), Egg(V(.0f, .62f, -.02f), V(.60f, .55f, .48f)), Egg(V(-.36f, .26f, .12f), V(.30f, .32f, .32f)), Egg(V(.40f, .28f, .02f), V(.27f, .30f, .30f)), Egg(V(.52f, .82f, .10f), V(.17f, .27f, .22f)), Egg(V(-.47f, .85f, .08f), V(.15f, .26f, .20f))); // わきの出っ張りは、布の下の曲げた腕
        float Fold(Vector3 p) { float a = Atan2(p.X, p.Z + .1f); return Sin(a * 9 + 1.6f * Sdf.Noise(p * 2.2f) + p.Y * 1.2f); } var body = dome.Bump(.06f, p => .052f * Fold(p) * Sdf.Smooth(1.55f, .35f, p.Y) + .015f * Sdf.Noise(p * 6)).And(Custom(p => (Hem(p) - p.Y) * .6f, V(-2, -.2f, -2), V(2, 3, 2)), .02f);
        if (k.Mail) body = body.Add(Rod((V(-.40f, 1.06f, .24f), .03f), (V(0, .98f, .42f), .03f), (V(.40f, 1.06f, .24f), .03f)), .08f);
        var line = new[] { (-.10f, 1.00f, .012f), (-.02f, .88f, .045f), (.14f, .775f, .095f), (.33f, .755f, .100f), (.47f, .84f, .055f), (.52f, .94f, .012f) }; var mouth = Rod(line.Select(q => (Gel.On(body, q.Item1, q.Item2) + V(0, 0, -.02f), q.Item3)).ToArray()); body = body.Cut(mouth.Stretch(V(1, 1, 1.5f), V(0, 0, .40f)), .025f).Tag("cloth"); var eye = Gel.On(body, -.27f, 1.44f); var blind = Gel.On(body, .12f, 1.42f); body = body.Cut(Ball(eye + V(0, 0, .05f), .085f), .04f).Cut(Ball(blind + V(0, 0, .055f), .085f), .05f);
        var rag = Stuffs.Cloth(k.Cloth, k.Shade, 1, .006f).Also(s => -.0015f * Step(.35f, .1f, Abs(Sin(Fold(s.P) * 3 + s.P.Y * 20 + 4 * s.Noise(.2f)))), (s, t) => { t.Color = Mix(t.Color, k.Shade, .65f * Step(.1f, -.8f, Fold(s.P)) * Step(1.6f, .9f, s.P.Y) + .5f * (1 - s.Ao)); t.Color = Mix(t.Color, k.Edge, .85f * Step(.16f, .0f, s.P.Y - Hem(s.P)) + .5f * Step(.15f, .55f, s.Edge)); t.Color *= .85f + .25f * s.Fbm(.16f, 4, 3); float m = Step(.035f, -.01f, mouth.F(s.P)); t.Color = Mix(t.Color, k.Maw, m); t.Rough = .75f; var d = s.P - eye; float ax = Abs(d.X), ay = Abs(d.Y), cross = Max(Step(.150f, .03f, ax) * Step(.034f, .010f, ay * (1 + 2.5f * ax / .15f)), Step(.170f, .03f, ay) * Step(.034f, .010f, ax * (1 + 2.5f * ay / .17f))) * (s.N.Z > 0 ? 1 : 0), halo = Step(.20f, .02f, d.Length()); t.Color = Mix(Mix(t.Color, k.Shade * .5f, .5f * Step(.11f, .07f, d.Length()) + .55f * Step(.12f, .06f, (s.P - blind).Length())), k.Eye, Max(cross, .30f * halo)); t.Glow = 2.4f * cross + .22f * halo; return t; });
        var rig = new Rig(); rig.Add("root", null, default); var goo = new Blob { Move = k.Move, Attack = Gulp.Engulf, Weight = k.Weight, Hover = k.Hover, Reach = .85f, PuddleHigh = .16f, PuddleWide = 1.25f, Lag = .06f }; goo.Bones(rig, body, 25, V(-.11f, 1.92f, 0), V(.14f, .76f, .44f), V(-.42f, .14f, .25f), V(.44f, .22f, .12f), V(-.3f, .14f, -.25f), V(.35f, .20f, -.25f), eye, V(.45f, .85f, .30f), V(0, .62f, .45f)); var b = new Builder(name, rig, 12500) { AoSize = .20f }; b.Add("body", body, rag).Weight = goo.Soft; var at = Gel.On(body, .25f, .78f, false, .0f);
        // 裂けた口に引く、布の糸
        b.Add("thread", Join(0, new[] { (.02f, .955f, .035f, .81f), (.15f, .885f, .16f, .67f), (.27f, .87f, .255f, .645f), (.40f, .88f, .41f, .69f) }.Select(q => { var a = Gel.On(dome, q.Item1, q.Item2) + V(0, 0, -.01f); var c = Gel.On(dome, q.Item3, q.Item4) + V(0, 0, -.01f); return Rod((a, .017f), ((a + c) / 2 + V(0, 0, -.015f), .006f), (c, .015f)); }).ToArray()), Stuffs.Cloth(k.Shade, k.Shade * .5f)).With(q => q.Max = 260).Weight = goo.Soft; b.Folds("body"); return b.Make(size, (r, m) => goo.Clips(name, r, m));
    }
}

/// <summary>ブラハレット（043）。石灰のような灰色の経かたびらの亡霊。</summary>
public static class BlackHamletGhost { public static Creature Make(int size) => Shades.Make("BlackHamletGhost", size, new(2, 1, new(.56f, .56f, .57f), new(.19f, .19f, .205f), new(.70f, .70f, .68f), new(.95f, .97f, 1), new(.004f, .004f, .006f), .06f, Ooze.Glide, .45f, true)); }
/// <summary>ハイドゴート（038）。橙の重い衣をかぶり、三日月の赤い口で笑う、太い亡霊。</summary>
public static class HideGoat { public static Creature Make(int size) => Shades.Make("HideGoat", size, new(1.6f, 1.1f, new(.95f, .46f, .030f), new(.42f, .10f, .010f), new(.62f, .11f, .008f), new(.35f, .95f, .55f), new(.36f, .018f, .006f), .02f, Ooze.Creep, .6f, false)).Scaled(.82f); }
