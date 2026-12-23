using System.Numerics;
using static MonsterForge.Shape;

namespace MonsterForge;

/// <summary>根で歩き、頭から毒を吐く草。袋の代わりに head と jaw の骨を使う見本。色はごく簡単。</summary>
public static class SampleRoots
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); var k = new Kraken { Attack = Swat.Spit, Weight = .3f, Wave = 1.2f, FallTurn = new(74, 8, 14) }; var dn = -Vector3.UnitY;
        // 根：5 本を放射状に。Phase を 0.4 ずつずらすと、隣どうしが同時に上がらない
        for (int i = 0; i < 5; i++) { float a = (i * 72 + 12) * MathF.PI / 180; var o = V(MathF.Sin(a), 0, MathF.Cos(a)); Vector3 At(float r, float y) => o * r + V(0, y, 0); k.Add(new Tentacle("root" + "abcde"[i], 3, .085f, .012f, dn, 0, 1.2f, At(.08f, .42f), At(.24f, .46f), At(.40f, .34f), At(.50f, .15f), At(.62f, .04f), At(.80f, .03f)) { Cup = 0, Flat = 1, Phase = i * .4f % 1 }); }
        foreach (int s in new[] { 1, -1 }) k.Add(new Tentacle(s > 0 ? "vine_l" : "vine_r", 3, .055f, .008f, dn, 0, 1.2f, Tentacle.Spiral(new[] { V(.08f * s, .80f, 0), V(.28f * s, .92f, .06f), V(.45f * s, 1.15f, .10f), V(.52f * s, 1.38f, .14f) }, V(s, 0, .3f), .07f, .8f, .03f)) { Role = Grip.Air, Cup = 0, Flat = 1 });
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .45f, 0), .2f); rig.Add("head", "body", V(0, 1.10f, .02f), .2f); rig.Add("jaw", "head", V(0, 1.24f, .02f), .15f, V(0, 1.20f, .34f)); k.Bones(rig);
        int body = rig["body"], head = rig["head"], jaw = rig["jaw"]; var stem = Tentacle.Pipe((V(0, .40f, 0), .16f), (V(0, .70f, -.03f), .11f), (V(0, 1.0f, -.02f), .085f), (V(0, 1.22f, 0), .11f));
        var skull = Egg(V(0, 1.38f, .10f), V(.26f, .20f, .30f)); var lip = Egg(V(0, 1.24f, .12f), V(.22f, .09f, .27f)); var hull = Join(.05f, stem, skull, lip);
        var weight = k.Weights(p => { float h = Sdf.Smooth(.85f, 1.15f, p.Y), j = h * Sdf.Smooth(.02f, -.02f, lip.F(p)) * Sdf.Smooth(.0f, .30f, p.Z + .10f * MathF.Min(0, .12f - MathF.Abs(p.X))) * Sdf.Smooth(1.32f, 1.27f, p.Y); return new() { (body, 1 - h), (head, h - j), (jaw, j) }; }, hull);
        var skin = k.Skin(stem, .08f).Add(skull, .05f).Add(lip, .02f).Cut(Egg(V(0, 1.29f, .30f), V(.17f, .035f, .20f)).Tag("mouth"), .015f);
        var hide = new Stuff { Height = s => .004f * s.Noise(.02f), Paint = s => new(Stuffs.Mix(Stuffs.Mix(new Vector3(.22f, .34f, .10f), new(.40f, .30f, .14f), Stuffs.Step(.6f, .2f, s.P.Y)), new(.45f, .10f, .16f), Stuffs.Step(1.12f, 1.30f, s.P.Y) * .8f + s.Near("mouth", .02f) * .5f) * (.8f + .3f * s.Noise(.03f)), .6f) };
        var b = new Builder("SampleRoots", rig, 9000); b.Add("body", skin.And(Box(V(0, 2, 0), V(3, 2, 3)), .01f), hide, cell: .011f).Weight = weight; return b.Make(size, (r, m) => k.Clips("SampleRoots", r, m));
    }
}

/// <summary>首が 3 つの獣。首を Air の触手で、足を Foot の触手で作り、頭は首の最後の骨に付ける見本。攻撃は Slam。</summary>
public static class SampleNecks
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); var k = new Kraken { Attack = Swat.Slam, Weight = .8f, Wave = .7f, Lunge = .35f }; var dn = -Vector3.UnitY; var tips = new List<(string bone, Vector3 at, Vector3 to)>();
        for (int i = -1; i <= 1; i++) { var at = new[] { V(.14f * i, .70f, .25f), V(.22f * i, .95f, .42f), V(.32f * i, 1.22f, .46f), V(.40f * i, 1.42f, .58f), V(.44f * i, 1.44f, .76f) }; var name = "neck" + "abc"[i + 1]; k.Add(new Tentacle(name, 4, .13f, .075f, dn, 0, 1, at) { Role = Grip.Air, Cup = 0, Flat = 1 }); tips.Add((name + "3", at[^1], Vector3.Normalize(at[^1] - at[^2]))); }
        foreach (int s in new[] { 1, -1 }) foreach (int f in new[] { 1, -1 }) k.Add(new Tentacle((f > 0 ? "fore" : "hind") + (s > 0 ? "_l" : "_r"), 3, .13f, .07f, dn, 0, 1, V(.18f * s, .55f, .26f * f), V(.36f * s, .56f, .34f * f), V(.45f * s, .34f, .38f * f), V(.46f * s, .12f, .42f * f), V(.48f * s, .06f, .56f * f)) { Cup = 0, Flat = 1, Phase = s * f > 0 ? 0 : .5f });
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .6f, 0), .3f); k.Bones(rig); int body = rig["body"];
        var trunk = Egg(V(0, .62f, -.02f), V(.30f, .25f, .46f)); var hide = new Stuff { Height = s => .004f * s.Noise(.02f), Paint = s => new(Stuffs.Mix(new Vector3(.20f, .28f, .24f), new(.45f, .42f, .28f), Stuffs.Step(.2f, -.7f, s.N.Y)) * (.8f + .3f * s.Noise(.04f)), .5f) };
        var b = new Builder("SampleNecks", rig, 11000); b.Add("body", k.Skin(trunk, .10f).And(Box(V(0, 2, 0), V(3, 2, 3)), .01f), hide, cell: .013f).Weight = k.Weights(_ => new() { (body, 1) }, trunk, .42f);
        foreach (var (bone, at, to) in tips) b.Add("skull", Egg(at + to * .08f, V(.10f, .085f, .17f)).Cut(Box(at + to * .20f - V(0, .03f, 0), V(.2f, .008f, .10f)), .01f), hide, bone);
        return b.Make(size, (r, m) => k.Clips("SampleNecks", r, m));
    }
}
