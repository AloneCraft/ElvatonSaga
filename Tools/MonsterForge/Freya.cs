using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>フレイア（028）。青白い炎の髪に包まれて浮く、白い磁器のような女の顔。目と唇だけが赤い。ここで作るのは顔と、その後ろの火の芯だけ。炎の髪・火の粉・吐く火は ue_freya_niagara.py の NS_Freya が描く。</summary>
public static class Freya
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 pale = new(.88f, .89f, .95f), shade = new(.40f, .46f, .78f), blue = new(.055f, .075f, .95f), deep = new(.010f, .014f, .30f), ice = new(.62f, .82f, 1), red = new(.62f, .010f, .035f); const float K = 1.12f; var c = V(0, 1.10f, .06f);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", c, .3f);
        var b = new Builder("Freya", rig, 11000) { AoSize = .16f }; var face = b.Lady(c, K, "body", V(1, .08f, .10f), V(.40f, .004f, .02f), 1.2f, 17, 1.45f); var plain = pale.LadySkin(shade * .8f, red, K, .85f);
        var skin = plain.Also(null, (s, t) => { var q = (s.P - c) / K; float x = Abs(q.X); t.Color = Mix(t.Color, shade, .30f * Step(.055f, .0f, Seg(new(x, q.Y), new(.165f, -.06f), new(.125f, -.21f)))); float rim = Max(Step(.255f, .315f, x + .012f * Sin(q.Y * 30)), Step(.225f, .30f, q.Y + .55f * x - .20f * Step(.09f, 0, x) + .02f * Sin(q.X * 34))); t.Color = Mix(t.Color, Vector3.Lerp(deep, blue, .35f), .92f * rim); t.Glow = .25f * rim + .03f; return t; });
        b.Add("face", face.Cut(Box(c + V(0, 0, -.62f), V(1, 1, .42f), .05f), .05f), skin, "body", 0, 1.3f).Max = 5200;
        var fire = new Stuff { Paint = s => { var q = s.P - c; float r = new Vector2(q.X / .62f, (q.Y - .05f) / .72f).Length(), a = s.Noise(.09f), k = Math.Clamp(Step(.55f, 1.55f, r) + .10f * a, 0, 1); return new(Mix(Mix(deep, blue, .4f * Step(0, .6f, k)), ice, Step(.60f, 1.0f, k)), .7f, 1, .5f, .25f + .5f * k); } };
        b.Add("flame", Join(.10f, Egg(c + V(0, .10f, -.16f), V(.37f, .44f, .27f)), Egg(c + V(0, -.18f, -.14f), V(.29f, .32f, .23f))).Bump(.03f, p => .024f * Sdf.Noise(p * V(9, 3, 9))), fire, "body").Max = 2200;
        var f = new Props { IdleSec = 3, Cycle = .9f, DeathSec = 1.6f, Crumbles = false }; var h = new Hovering { Bob = .05f, Tilt = 3, Fall = 1.0f, Lie = V(-38, 14, 16) }; f.Act = (p, n, t) =>
        {
            h.Move(p, f, n, t);
        }; return b.Make(size, (r, q) => f.Clips("Freya", r, q));
    }
    static float Seg(Vector2 p, Vector2 a, Vector2 b) { var d = b - a; return Vector2.Distance(p, a + d * Math.Clamp(Vector2.Dot(p - a, d) / d.LengthSquared(), 0, 1)); }
}
