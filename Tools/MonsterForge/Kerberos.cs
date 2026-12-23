using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ケルベロス（039）。黄の短い毛に、燃える橙の縁取りを持つ三つ首の番犬。</summary>
public static class Kerberos
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var q = Quadruped.Dog(1.24f, 1.00f, .235f, .38f, 40, .40f); q.Toes = false; q.Weight = .5f; q.Attack = Maul.Pounce; q.JawBind = 20; q.Cycle = .6f; q.RTorso = .19f; q.RNeck = .125f; q.RHead = .115f; q.RFore = .062f; q.RHind = .090f; q.SideHeads(34, .125f, .02f); q.Tail = new[] { V(0, 1.10f, -.60f), V(0, 1.34f, -.72f), V(0, 1.60f, -.64f) }; q.Chains.Add(Chain.Tail("tail*", .4f, 8)); q.Ready = a => { a.Turn = V(6, 0, 0); a.Move = V(0, -.05f, 0); a.Arch = 8; a.Jaw = .4f; a.Paw(0, 0, 0, .16f); a.Paw(3, 0, 0, .08f); };
        var rig = q.Build(); var b = new Builder("Kerberos", rig, 24500) { AoSize = .17f }; Vector3 gold = new(.80f, .55f, .055f), ochre = new(.22f, .145f, .020f), shade = new(.10f, .055f, .014f), hot = new(1f, .23f, .02f), core = new(1f, .62f, .12f); const float K = .40f;
        // 虎のようなむらと、腹の影
        float Stripe(Vector3 p) => Step(.30f, .75f, Sin(p.Z * 26 + 5 * Sdf.Noise(p * 3.2f) + p.Y * 5) * .6f + .7f * Sdf.Noise(p * V(5, 2, 9))) * Step(.55f, .80f, p.Y);
        var coat = Fur(gold, ochre, q.Nap, .009f, .055f).Also(null, (s, t) => { t.Color = Mix(t.Color, ochre * (1 + .3f * s.Noise(.01f)), .62f * Stripe(s.P)); t.Color = Mix(t.Color, shade, .65f * Step(.05f, -.7f, s.Up) * Step(.4f, .6f, s.P.Y)); float foot = Step(.24f, .06f, s.P.Y + .05f * s.Noise(.05f)); t.Color = Mix(t.Color, hot * .55f, .7f * foot); t.Glow = Max(t.Glow, .22f * foot * Step(.0f, .5f, s.Noise(.018f, 3))); return t; }).Mouthed(K, new(.80f, .16f, .04f), new(.05f, .025f, .02f), .45f, "", "_l", "_r");
        var body = Join(.10f, Egg(V(0, .98f, .32f), V(.215f, .265f, .36f)), Egg(V(0, .88f, .40f), V(.165f, .20f, .20f)), Egg(V(0, 1.02f, -.10f), V(.160f, .170f, .40f)), Egg(V(0, 1.05f, -.46f), V(.170f, .165f, .24f)), Limb(V(0, 1.18f, .32f), V(0, 1.16f, -.40f), .060f, .055f)); var plain = body;
        body = body.Bump(.014f, p => { float slant = p.Z + (p.Y - .9f) * .4f, on = Step(-.16f, -.04f, slant) * Step(.34f, .24f, slant) * Step(.80f, .90f, p.Y) * Step(1.14f, 1.05f, p.Y) * Step(.05f, .12f, Abs(p.X)); return on * .010f * Sin(slant * 2 * PI / .085f) + .004f * Sdf.Noise(p * 9); });
        foreach (var h in q.Heads) { var f = h.Nose - h.Head; var turn = Quaternion.CreateFromAxisAngle(Vector3.UnitY, Atan2(f.X, f.Z)) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, h.Name == "" ? .10f : .16f); var neck = Limb(Vector3.Lerp(V(0, 1.0f, .32f), h.Neck, .8f), h.Head, .165f, .118f); plain = plain.Add(neck, .07f); body = body.Add(neck, .07f).Add(b.Hound(h.Head, turn, K, h.Name, coat, q.JawBind, new(1f, .42f, .04f), .85f, inEar: hot * .5f), .035f); }
        var fore = q.ForeLeg(.090f, .076f, .046f).Add(Quadruped.Paw(q.Fore, .078f), .025f); var hind = q.HindLeg(.165f, .080f, .042f).Add(Quadruped.Paw(q.Hind, .070f), .025f); body = body.Add(hind.Both(), .07f).Add(fore.Both(), .025f).Add(Tube((q.Tail[0] + V(0, -.06f, .08f), .060f), (q.Tail[0], .055f), (q.Tail[1], .045f), (q.Tail[2], .020f)), .05f); plain = plain.Add(hind.Both(), .07f);
        var skin = q.Skin(rig); b.Add("body", body, coat, "*").Weight = skin; foreach (var h in q.Heads) b.Focus(h.Head + (h.Nose - h.Head) * .4f, .24f, 1.6f);
        // ───── 燃える毛：たてがみ・背すじ・尾・足首 ─────
        void Flame(string name, Shape on, Func<Vector3, bool> where, Func<Vector3, Vector3> flow, float len, float width, float gap, float lift, string bones, int max, Func<Vector3, float> big = null)
        {
            var t = b.Tufts(name, on, p => where(p) ? 1 : 0, flow, gold, hot, len, width, gap, lift, bones, big ?? (p => .75f + .5f * Abs(Sdf.Noise(p * 14))), max, 1); t.Max = t.Min = 26; if (bones[0] == '*') t.Weight = skin;
            t.Stuff = new Stuff { Paint = s => { float k = s.P.Y / len, a = Streak(s.P, Vector3.UnitY, width * .2f, len); var c = Mix(Mix(gold * .7f, hot, Step(.0f, .45f, k + .2f * a)), core, Step(.75f, .35f, k) * Step(.2f, .5f, k) * .5f); return new(c, .65f, 1, .4f, .75f * Step(.05f, .6f, k + .15f * a)); } };
        }
        Flame("mane", plain, p => p.Y > 1.08f && p.Z > .10f && p.Z < .62f && Abs(p.X) < .30f, p => V(p.X * 1.2f, .55f, -1), .165f, .050f, .068f, .55f, "* !jaw*", 80); Flame("back", plain, p => p.Y > 1.12f && Abs(p.X) < .05f && p.Z <= .10f && p.Z > -.62f, _ => V(0, .5f, -1), .12f, .042f, .055f, .5f, "* !jaw* !tail*", 28);
        Flame("ruff", plain, p => p.Y < .98f && p.Y > .70f && p.Z > .44f && Abs(p.X) < .20f, p => V(p.X, -1, .1f), .12f, .040f, .070f, .25f, "* !jaw*", 26); var brush = Tube((q.Tail[0], .050f), (q.Tail[1], .044f), (Vector3.Lerp(q.Tail[1], q.Tail[2], .9f), .024f)); Flame("brush", brush, _ => true, _ => V(0, 1, .25f), .15f, .046f, .055f, .30f, "tail*", 46);
        foreach (var (l, name) in new[] { (q.Fore, "paw"), (q.Hind, "foot") }) { var cuff = Limb(l.Ankle, Vector3.Lerp(l.Ankle, l.Knee, .22f), .050f, .050f).Both(); Flame("cuff_" + name, cuff, p => p.Z < l.Ankle.Z + .02f, p => V((p.X > 0 ? 1 : -1) * .3f, .5f, -1), .10f, .036f, .045f, .5f, name + "*", 18); }
        b.Claws("claw", .045f, .013f, new(.06f, .045f, .04f), q.Nails(true, .078f).Concat(q.Nails(false, .070f)).ToArray());
        return b.Make(size, (r, m) => q.Clips("Kerberos", r, m));
    }
}
