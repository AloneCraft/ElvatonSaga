using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ラッドホーン（064）。顔を抱えるように下へ曲がる、白い大角を 2 本持つ、橙色のずんぐりした獣。</summary>
public static class RadHorn
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var q = Quadruped.Bull(1.62f, 1.30f, .33f, .34f, -8, .74f); q.Attack = Maul.Gore; q.Weight = .85f; q.Cycle = .75f; q.JawMax = 22; q.RTorso = .42f; q.RNeck = .34f; q.RHead = .27f; q.RFore = .125f; q.RHind = .15f; q.Tail = new[] { V(0, 1.32f, -.98f), V(0, 1.10f, -1.12f), V(0, .84f, -1.16f) }; q.Chains.Add(Chain.Tail("tail*", .6f, 10));
        q.Heads[0] = new("", V(0, 1.32f, .72f), V(0, 1.16f, 1.02f), V(0, .84f, 1.72f), V(0, .92f, 1.16f), V(0, .70f, 1.58f)); var rig = q.Build(); var b = new Builder("RadHorn", rig, 22500) { AoSize = .24f }; Vector3 orange = new(.95f, .47f, .035f), rust = new(.55f, .21f, .02f), olive = new(.065f, .085f, .010f), ivory = new(.80f, .75f, .62f);
        // 肩がいちばん高く、後ろへ下がる巨体
        var trunk = Join(.16f, Egg(V(0, 1.22f, .34f), V(.56f, .66f, .56f)), Egg(V(0, 1.55f, .22f), V(.34f, .40f, .50f)), Egg(V(0, 1.08f, -.22f), V(.53f, .50f, .66f)), Egg(V(0, 1.12f, -.66f), V(.46f, .48f, .44f)), Limb(V(0, 1.26f, .55f), V(0, 1.14f, 1.02f), .42f, .33f));
        var o = V(0, 1.10f, 1.10f); var face = Join(.09f, Egg(o + V(0, .06f, .02f), V(.32f, .31f, .33f)), Limb(o + V(0, -.02f, .20f), o + V(0, -.20f, .56f), .24f, .175f), Egg(o + V(0, -.215f, .58f), V(.19f, .135f, .14f)), Egg(o + V(.21f, -.10f, .14f), V(.12f, .16f, .20f)).Both()).Add(Limb(o + V(.10f, .17f, .32f), o + V(.27f, .16f, .20f), .055f, .060f).Both(), .06f).Cut(Egg(o + V(.085f, -.17f, .705f), V(.034f, .042f, .05f)).Both().Tag("nostril"), .02f); var eye = o + V(.205f, .055f, .335f); face = face.Cut(Egg(eye + V(.02f, 0, .02f), V(.050f, .036f, .055f)).Both().Tag("eye"), .02f);
        var gap = Limb(o + V(0, -.36f, .10f), o + V(0, -.345f, .74f), .15f, .075f).Tag("mouth"); face = face.Cut(gap, .03f);
        Shape fore = q.ForeLeg(.21f, .165f, .118f).Add(Quadruped.Hoof(q.Fore with { Ball = q.Fore.Ball }, .155f, .15f).Tag("hoof"), .015f), hind = q.HindLeg(.29f, .175f, .118f).Add(Quadruped.Hoof(q.Hind, .15f, .15f).Tag("hoof"), .015f); var body = trunk.Add(Join(0, fore, hind).Both(), .08f).Add(face, .08f); var plain = body; body = body.Bump(.03f, p => .020f * Sdf.Noise(p * 2.6f) + .010f * Sdf.Noise(p * 6.5f) - .016f * Pow(Max(0, Sin((p.Z * 1.0f + p.Y * .35f) * 13)), 8) * Step(.62f, .95f, p.Y) * Step(.75f, .55f, p.Z) - .006f * Pow(Max(0, Sin(p.Y * 34)), 6) * Step(.34f, .46f, p.Y) * Step(.9f, .75f, p.Y));
        var hide = Skin(orange, rust, 1.1f, .1f, 2.6f).Also(s => -.007f * Cracks(s, .13f, .010f, 2, .5f), (s, t) => { t.Color = Mix(t.Color, olive, .5f * Cracks(s, .13f, .010f, 2, .5f)); t.Color = Mix(t.Color, olive * 1.4f, .60f * Step(-.05f, -.75f, s.Up)); t.Color = Mix(t.Color, rust * .8f, .45f * Step(.15f, .5f, s.Fbm(.35f, 3, 4))); t.Color = Mix(t.Color, olive, .5f * Step(.42f, .16f, s.P.Y)); float h = Step(.006f, -.002f, s.Dist("hoof")); t.Color = Mix(t.Color, ivory * (.72f + .3f * Streak(s.P, Vector3.UnitY, .008f, .1f)), h); t.Color = Mix(t.Color, new(.03f, .02f, .02f), .9f * Max(s.Near("nostril", .02f), s.Near("eye", .015f))); float m = Step(.0f, -.02f, s.Dist("mouth")); t.Color = Mix(t.Color, new(.16f, .05f, .05f), m); t.Rough = Mix(.62f, .40f, h); return t; });
        var skin = q.Skin(rig, 3); b.Add("body", body, hide, "*").Weight = skin; b.Focus(o + V(0, 0, .3f), .5f, 1.6f);
        b.Add("jaw", Join(.05f, Limb(o + V(.13f, -.30f, .02f), o + V(.07f, -.385f, .46f), .115f, .080f).Both(), Egg(o + V(0, -.385f, .50f), V(.14f, .085f, .11f)), Limb(o + V(0, -.36f, .05f), o + V(0, -.40f, .45f), .13f, .09f)).Bump(.01f, p => .008f * Sdf.Noise(p * 9)), hide, "jaw");
        foreach (int s in new[] { 1, -1 }) { b.Eye("eye", (eye with { X = eye.X * s }) + V(-.012f * s, 0, -.012f), .046f, V(.9f * s, 0, 1), new(.30f, .06f, .01f), "head", .8f, glow: .15f, white: new(.10f, .04f, .02f)).Max = 200; }
        // 大角：頭の脇から外へ張り、前下へ曲がって、あごの横で先を内へ向ける
        var path = new[] { (o + V(.20f, .20f, .06f), .150f), (o + V(.42f, .235f, .12f), .146f), (o + V(.545f, .10f, .26f), .128f), (o + V(.535f, -.12f, .42f), .098f), (o + V(.43f, -.30f, .56f), .062f), (o + V(.31f, -.385f, .66f), .012f) }; var horn = Tube(path).Tag("horn");
        var bone = Bone(ivory, new(.36f, .27f, .13f), 2.2f).Also(s => { float u = Vector3.Distance(s.P with { X = Abs(s.P.X) }, path[0].Item1); return .008f * Sin(u * 105 + 2 * s.Noise(.1f)) * Step(.85f, .55f, u) - .004f * Cracks(s, .16f, .006f, 5, .4f); }, (s, t) => { float u = Vector3.Distance(s.P with { X = Abs(s.P.X) }, path[0].Item1); t.Color = Mix(t.Color, new(.20f, .14f, .06f), .6f * Step(.30f, .05f, u)); return t; }); foreach (int s in new[] { 1, -1 }) b.Add("horn", s > 0 ? horn : horn.Flip(), bone, "head", 0, 1.2f); b.Add("boss", Join(.05f, Egg(o + V(.13f, .245f, .06f), V(.17f, .085f, .14f)).Both()).Bump(.01f, p => .010f * Sdf.Noise(p * 14)), bone, "head");
        // 首と肩の剛毛
        b.Tufts("mane", plain, p => p.Y > 1.42f && p.Z > -.55f && p.Z < .80f && Abs(p.X) < .22f ? 1 : 0, _ => V(0, .35f, -1), new(.42f, .16f, .02f), olive, .20f, .055f, .085f, .42f, "* !jaw", null, 90, 3).Weight = skin; b.Tufts("chin", Limb(o + V(0, -.42f, .15f), o + V(0, -.46f, .50f), .07f, .06f), p => p.Y < o.Y - .42f ? 1 : 0, _ => V(0, -1, -.3f), new(.36f, .14f, .02f), olive, .17f, .045f, .055f, .3f, "jaw", null, 22, 3);
        b.Add("tail", Tube((q.Tail[0] + V(0, 0, .08f), .07f), (q.Tail[1], .045f), (q.Tail[2], .028f)), hide, "pelvis tail*"); b.Tufts("brush", Ball(q.Tail[2], .045f), _ => 1, _ => V(0, -1, 0), olive, olive * .6f, .22f, .05f, .04f, .15f, "tail1", null, 14, 3);
        return b.Make(size, (r, m) => q.Clips("RadHorn", r, m));
    }
}
