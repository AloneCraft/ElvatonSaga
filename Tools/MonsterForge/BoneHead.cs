using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ボーンヘッド（077）。宙に浮く、巨大な人の頭の骨。ひびと虫食いの穴だらけで、目の奥は底の見えない闇。</summary>
public static class BoneHead
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); const float K = 4.15f; var at = V(0, 1.14f, 0); var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", at, .4f, at + V(0, .3f, 0)); rig.Add("jaw", "body", at + V(0, -.020f, -.012f) * K, .2f, at + V(0, -.14f, .10f) * K); var b = new Builder("BoneHead", rig, 19000) { AoSize = .22f }; var (skull, jaw) = DeathMaster.Skull();
        skull = skull.Cut(Egg(V(-.093f, .055f, .010f), V(.020f, .018f, .024f)).Bump(.004f, p => .004f * Sdf.Noise(p * 160)).Tag("hole"), .002f); foreach (var (x, y, z, r) in new[] { (.030f, .152f, .040f, .0070f), (.052f, .138f, .035f, .0045f), (-.020f, .158f, -.010f, .0055f), (.060f, .115f, .070f, .0060f), (-.045f, .125f, .078f, .0050f), (.010f, .130f, .098f, .0045f), (.085f, .090f, -.035f, .0060f), (-.070f, .125f, -.040f, .0065f) }) skull = skull.Cut(Ball(V(x, y, z), r).Bump(.002f, p => .002f * Sdf.Noise(p * 300)).Tag("hole"), .0015f);
        var bone = Bone(new(.90f, .87f, .79f), new(.42f, .33f, .22f), .7f).Also(s => -.010f * Cracks(s, .42f, .0065f, 5, .42f) + .0035f * s.Fbm(.05f, 4, 3) - .006f * Step(.006f, .001f, Abs(s.P.Z - at.Z - .10f - .05f * Sin(s.P.X * 40) * .3f)) * Step(1.55f, 1.65f, s.P.Y), (s, t) => { float deep = Max(s.Near("socket", .014f), s.Near("nose", .010f)); t.Color = Mix(t.Color, new(.12f, .075f, .045f), .85f * Cracks(s, .42f, .0065f, 5, .42f)); t.Color = Mix(t.Color, new(.42f, .36f, .28f), .45f * Step(.05f, .45f, s.Fbm(.17f, 4, 31))); t.Color = Mix(t.Color, new(.34f, .35f, .38f), .40f * Step(.05f, .32f, s.P.X) * Step(.3f, .8f, s.N.X)); t.Color = Mix(t.Color, V(.010f, .010f, .014f), .95f * Max(deep, s.Near("hole", .006f))); t.Color = Mix(t.Color, new(.16f, .11f, .07f), .6f * Step(.75f, .30f, s.Ao)); return t; });
        b.Add("skull", skull.Size(K).Move(at), bone, "body", 0, 1.1f).Max = 9000; b.Add("jaw", jaw.Size(K).Move(at), bone, "jaw").Max = 4200; b.Add("dark", Egg(at + V(0, .02f, -.01f) * K, V(.070f, .070f, .080f) * K), Flat(V(.004f, .004f, .006f), 1), "body").Max = 200;
        var ivory = Fang(new(.90f, .85f, .70f), new(.48f, .36f, .20f), .10f); foreach (bool up in new[] { true, false }) { var p = b.Add(up ? "teeth" : "teeth_low", Box(default, V(.0044f, .0105f, .0040f) * K, .0022f * K), new Stuff { Paint = s => new(Mix(V(.90f, .85f, .72f), V(.45f, .33f, .18f), Math.Clamp(.35f + .5f * s.Noise(.03f) + .4f * Step(.0f, .03f, s.P.Y), 0, 1)), .28f, 1, .6f, 0) }, up ? "body" : "jaw"); p.Copies = new(); int n = 14; for (int i = 0; i < n; i++) { if (up ? i is 4 : i is 9 or 10) continue; float a = (i / (n - 1f) - .5f) * 2.75f; var q = V(.0385f * Sin(a), up ? -.0895f : -.1085f, .045f + .0640f * Cos(a)); p.Copies.Add(new Copy { At = at + q * K, Q = Frame(V(.05f * Sin(i * 3f), up ? 1 : -1, .04f * Sin(i * 5f)), V(Sin(a), 0, Cos(a))), Scale = .92f + .16f * Abs(Sin(i * 2.7f)), Bone = up ? "body" : "jaw" }); } p.Max = p.Min = 44; }
        foreach (int s in new[] { 1, -1 }) b.Add("glim", Ball(at + V(.036f * s, .004f, .072f) * K, .020f), new Stuff { Paint = _ => new(new(.45f, .75f, 1), .5f, 1, 0, 2.2f) }, "body").Max = 60;
        var f = new Props { IdleSec = 3.2f, Cycle = .9f, DeathSec = 1.6f, Crumbles = false }; var h = new Hovering { Bob = .06f, Tilt = 6, Lean = 20, Reach = .42f, Fall = 1.4f, Lie = V(-14, 30, 74) }; f.Act = (p, n, t) =>
        {
            var e = h.Move(p, f, n, t); float chat = n == "Idle" ? 3.5f * Max(0, Sin(8 * e.W)) * Props.Bell(t, .3f, .6f, 1.6f, 2) : 0; p.R[rig["jaw"]] = Props.Rx(chat + 4 * e.Walk * (1 - Cos(e.W)) + 12 * e.Back + 31 * e.Hit + 12 * e.Hurt + 20 * e.Down) * Props.Ry(13 * e.Hurt - 12 * e.Down); p.T[rig["jaw"]] = V(.05f * e.Hurt, -.02f * e.Hit, 0) + V(.05f, -.03f, .05f) * e.Down; if (e.Hit > .1f) { p.T[1] += V(.010f * Sin(t * 95), .008f * Sin(t * 121), 0) * e.Hit; p.R[1] *= Props.Rz(1.6f * e.Hit * Sin(t * 110)); }
        }; return b.Make(size, (r, q) => f.Clips("BoneHead", r, q));
    }
}
