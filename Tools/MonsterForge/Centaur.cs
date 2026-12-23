using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ケンタウロス（034）。逆立つ髪とひげの、拳で戦うたくましい男の上半身と、焦げ茶の馬の体。太い尾を高く上げる。</summary>
public static class Centaur
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var q = Quadruped.Bull(1.13f, 1.02f, .18f, .6f, 84, .3f); q.Attack = Maul.Stomp; q.Weight = .6f; q.Cycle = .62f; q.Heads[0] = new("", V(0, 1.10f, .52f), V(0, 1.83f, .55f), V(0, 1.96f, .72f), V(0, 1.86f, .60f), V(0, 1.84f, .70f)); q.RNeck = .19f; q.RHead = .10f; q.RTorso = .20f; q.RFore = .062f; q.RHind = .085f;
        q.Tail = new[] { V(0, 1.06f, -.66f), V(0, 1.40f, -.88f), V(0, 1.62f, -1.12f), V(0, 1.36f, -1.40f), V(0, 1.02f, -1.42f) }; q.Chains.Add(Chain.Tail("tail*", .45f, 10)); var rig = q.Build();
        Vector3 S = V(.285f, 1.655f, .53f), E = V(.43f, 1.35f, .47f), W = V(.40f, 1.10f, .66f), K = V(.385f, 1.02f, .72f); foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * s }; rig.Add("uarm" + e, "neck", X(S), .075f); rig.B[^1].Loose = true; rig.Add("farm" + e, "uarm" + e, X(E), .065f); rig.Add("palm" + e, "farm" + e, X(W), .06f, X(K)); }
        q.Extra = (p, clip, f, t) => { foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "_l" : "_r"; int u = rig["uarm" + e], a = rig["farm" + e]; float up = 0, out_ = 0, bend = 0; float w = 2 * PI * f;
            if (clip == "Idle") { up = .05f * Sin(w); bend = .06f * (1 - Cos(w)); } else if (clip == "Walk") { up = .35f * s * Sin(w) + .15f; bend = .30f; } else if (clip == "Attack") { float r = Step(0, .20f, f) * Step(.40f, .30f, f), d = Step(.28f, .42f, f) * Step(1, .62f, f); up = (s < 0 ? 2.1f : 1.5f) * r + (s < 0 ? .9f : .4f) * d; out_ = .3f * r; bend = .7f * r - .5f * d; } else if (clip == "Hurt") { float k = Sin(PI * Sqrt(f)); up = -.35f * k; out_ = .6f * k; bend = .5f * k; } else { float k = Step(0, .5f, f); up = .75f * k; out_ = .12f * k; bend = -.15f * k; }
            p.Rot(u, Vector3.UnitX, -up); p.Rot(u, Vector3.UnitZ, s * out_); p.Rot(a, Vector3.UnitX, -bend); } };
        var b = new Builder("Centaur", rig, 23500) { AoSize = .16f }; Vector3 hide = new(.36f, .165f, .055f), dark = new(.10f, .044f, .018f), tan = new(.70f, .47f, .31f), pink = new(.33f, .13f, .07f), hair = new(.23f, .105f, .035f);
        // ───── 馬の体 ─────
        var horse = Join(.09f, Egg(V(0, .93f, .36f), V(.225f, .245f, .30f)), Egg(V(0, .88f, -.05f), V(.225f, .215f, .44f)), Egg(V(0, .94f, -.42f), V(.215f, .225f, .27f)), Limb(V(0, 1.07f, .20f), V(0, 1.06f, -.45f), .10f, .11f)); var fore = q.ForeLeg(.100f, .078f, .044f).Add(Quadruped.Hoof(q.Fore, .066f, .085f, false).Tag("hoof"), .008f); var hind = q.HindLeg(.165f, .088f, .046f).Add(Quadruped.Hoof(q.Hind, .062f, .080f, false).Tag("hoof"), .008f);
        // ───── 人の上半身 ─────
        var torso = Join(.07f, Egg(V(0, 1.52f, .525f), V(.245f, .225f, .155f)), Egg(V(0, 1.25f, .515f), V(.180f, .25f, .135f)), Limb(V(0, 1.02f, .42f), V(0, 1.16f, .49f), .20f, .165f), Limb(V(0, 1.68f, .51f), V(0, 1.86f, .56f), .085f, .072f)).Add(Join(.025f, Egg(V(.115f, 1.575f, .635f), V(.125f, .095f, .065f)), Limb(V(.05f, 1.74f, .49f), V(.25f, 1.69f, .51f), .060f, .070f), Egg(V(.165f, 1.44f, .47f), V(.095f, .155f, .10f))).Both(), .035f);
        torso = torso.Bump(.014f, p => { float x = Abs(p.X); if (p.Z < .55f) return 0; float on = Step(1.08f, 1.16f, p.Y) * Step(1.52f, 1.46f, p.Y); return -.010f * Step(.028f, 0, x) * Step(1.10f, 1.2f, p.Y) * Step(1.68f, 1.62f, p.Y) - .010f * on * Step(.125f, .08f, x) * Pow(Abs(Cos((p.Y - 1.10f) / .37f * PI * 3)), 6); });
        var skin = Skin(tan, pink, .55f, .4f, 1); var look = new Folk.Look { Jaw = 1.08f, Brow = 1.35f, Nose = 1.1f, Iris = new(.30f, .16f, .05f), White = new(.55f, .48f, .40f), Tilt = 6 }; var crown = V(0, 1.985f, .585f); var head = b.Head(crown, .27f, look);
        float Man(Vector3 p) => p.Z > .20f ? Step(-.03f, .03f, p.Y - 1.10f + .10f * Step(.42f, .20f, p.Z) + .018f * Sdf.Noise(p * 38) + .02f * Sdf.Noise(p * 9)) * Step(.24f, .32f, p.Z) : 0; float Beard(Vector3 p) { var o = (p - crown) / .27f; return Step(-.10f, -.18f, o.Y + .05f * Sdf.Noise(p * 60) - .10f * Step(.18f, .30f, Abs(o.X))) * Step(-.62f, -.5f, o.Y) * Step(-.05f, .08f, o.Z); }
        var coat = Fur(hide, dark, q.Nap, .008f, .045f).Also(null, (s, t) => { float low = Step(.34f, .14f, s.P.Y + .04f * s.Noise(.03f)); t.Color = Mix(t.Color, new(.46f, .30f, .15f), .75f * low); t.Color = Mix(t.Color, dark * .7f, .5f * Step(-.1f, -.8f, s.Up)); float hoof = Step(.004f, -.002f, s.Dist("hoof")); t.Color = Mix(t.Color, new Vector3(.055f, .042f, .034f) * (1 + .5f * Streak(s.P, Vector3.UnitY, .004f, .06f)), hoof); t.Rough = Mix(t.Rough, .35f, hoof); return t; }).Over(skin.Mouthed(.27f, ""), s => Man(s.P)).Also(null, (s, t) => { if (s.P.Y > 1.8f) { float k = Beard(s.P); t.Color = Mix(t.Color, hair * (.7f + .5f * Streak(s.P, Vector3.UnitY, .004f, .05f)), .9f * k); t.Rough = Mix(t.Rough, .8f, k); } return t; });
        var body = horse.Add(Join(0, fore, hind).Both(), .04f).Add(torso, .06f).Add(head, .03f); var hold = q.Skin(rig); b.Add("body", body, coat, "*").Weight = hold; b.Focus(crown, .20f, 2.2f); b.Focus(V(0, 1.5f, .55f), .3f, 1.2f);
        // ───── 腕と拳 ─────
        var arm = Join(.03f, Egg(S + V(.012f, -.01f, 0), V(.100f, .115f, .098f)), Limb(S, E, .078f, .060f), Egg(default, V(.050f, .105f, .062f)).Place(Vector3.Lerp(S, E, .5f) + V(0, 0, .036f), E - S, Vector3.UnitZ), Egg(default, V(.050f, .11f, .058f)).Place(Vector3.Lerp(S, E, .45f) - V(0, 0, .034f), E - S, Vector3.UnitZ), Limb(E, W, .066f, .043f), Egg(default, V(.068f, .10f, .066f)).Place(Vector3.Lerp(E, W, .28f), W - E, Vector3.UnitZ)); var (fist, _) = Folk.Hand(W, K, V(-1, 0, .1f), .062f, 1); arm = arm.Add(fist, .018f);
        foreach (int s in new[] { 1, -1 }) { string e = s > 0 ? "_l" : "_r"; b.Add("arm" + e, s > 0 ? arm : arm.Flip(), skin, $"uarm{e} farm{e} palm{e}"); Vector3 X(Vector3 v) => v with { X = v.X * s }; var c0 = Vector3.Lerp(E, W, .74f); var c1 = Vector3.Lerp(E, W, .93f); b.Add("band" + e, Cone(X(c0), X(c1), .062f, .056f, .012f), Leather(new(.030f, .026f, .026f)), "farm" + e).Max = 200; }
        // 革の腰帯
        b.Add("belt", torso.Grow(.012f).And(Box(V(0, 1.165f, .5f), V(.4f, .032f, .4f)), .006f), Leather(new(.035f, .028f, .026f)), "neck chest").Weight = hold; b.Add("buckle", Egg(V(0, 1.165f, .665f), V(.040f, .040f, .018f)), Metal(new(.52f, .38f, .18f), .1f), "neck").Max = 120;
        // ───── 髪・ひげ・すね毛・尾 ─────
        b.Tufts("hair", head, p => { var o = (p - crown) / .27f; return o.Y > .12f && o.Z < .30f || o.Z < -.12f && o.Y > -.25f ? 1 : 0; }, p => V((p.X) * 2.2f, 1, -.45f), hair, dark, .125f, .030f, .034f, .72f, "head", p => .7f + .7f * Step(.3f, .5f, (p.Y - crown.Y) / .27f), 74, 3); b.Tufts("beard", head, p => { var o = (p - crown) / .27f; return Beard(p) > .5f && o.Y < -.30f ? 1 : 0; }, p => V(p.X, -1, .35f), hair, dark, .085f, .022f, .026f, .28f, "head", null, 26, 3);
        b.Tufts("fetlock", Join(0, Limb(q.Fore.Ankle, Vector3.Lerp(q.Fore.Ankle, q.Fore.Knee, .18f), .046f, .046f), Limb(q.Hind.Ankle, Vector3.Lerp(q.Hind.Ankle, q.Hind.Knee, .18f), .048f, .046f)).Both(), _ => 1, _ => V(0, -1, -.25f), new(.60f, .42f, .22f), hide, .085f, .026f, .034f, .22f, "* !neck !head", null, 56, 3).Weight = hold;
        var t0 = q.Tail; var tail = Tube((t0[0] + V(0, -.05f, .05f), .062f), (t0[0], .060f), (t0[1], .115f), (t0[2], .145f), (t0[3], .125f), (t0[4], .045f)); Vector3 Along(Vector3 p) { int m = 0; for (int i = 1; i < 4; i++) if (Vector3.Distance(p, (t0[i] + t0[i + 1]) / 2) < Vector3.Distance(p, (t0[m] + t0[m + 1]) / 2)) m = i; return Vector3.Normalize(t0[m + 1] - t0[m]); }
        b.Add("tail", tail, Fur(hair, dark, Along, .010f, .11f), "pelvis tail*"); b.Tufts("brush", tail, p => p.Y > 1.12f || p.Z < -1.2f ? 1 : 0, Along, new(.30f, .15f, .055f), hide, .22f, .046f, .070f, .15f, "tail*", null, 84, 3);
        return b.Make(size, (r, m) => q.Clips("Centaur", r, m));
    }
}
