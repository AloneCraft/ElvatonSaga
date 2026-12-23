using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>首が 3 本に分かれる竜の見本（粗い形）。幹を立て、その先から首を扇に開く。</summary>
public static class KitHydra
{
    public static Creature Make(int size)
    {
        var s = new Serpent { Weight = .8f, IdleSec = 4, Cycle = 1, Amp = .20f, Strike = .42f, AttackSec = 1.1f, HurtSec = .55f, At = new(.30f, -.15f), Rest = new[] { 10f, 60, 95, 70, 20, -20 } };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .2f; var spine = Enumerable.Range(0, 9).Select(i => new Vector3(0, y, -.24f * i)).ToArray(); float Thick(int i) => Max(.014f, .19f - .0030f * i * i);
        s.Trunk(rig, z => Thick((int)(-z / .24f)), spine); var stem = s.AddStem(rig, .19f, new(0, y, 0), new(0, y, .24f), new(0, y, .48f)); stem.Pitch = new[] { 18f, 56, 72 };
        var b = new Builder("KitHydra", rig, 12000); Shape body = Limb(new(0, y, 0), new(0, y, .42f), .19f, .19f).Add(Egg(new(0, y, .50f), new(.30f, .15f, .15f)), .06f); for (int i = 0; i < 8; i++) body = body.Add(Limb(spine[i], spine[i + 1], Thick(i), Thick(i + 1)), .03f);
        // 3 本の首。Delay で左・中央・右の順にかみつき、Phase で別々に揺れる。真ん中は名前を空にして、骨の名前を head にする。基準の形でも扇に開いておくと、付け根の面が混ざらない
        foreach (var (n, side, phase, delay) in new[] { ("", 0, .37f, .05f), ("_l", 1, 0f, 0f), ("_r", -1, .71f, .10f) })
        {
            var d = Vector3.Normalize(new Vector3(side * .85f, 0, 1)); var x = Vector3.Cross(Vector3.UnitY, d); var a = new Vector3(side * .19f, y, .52f); var at = Enumerable.Range(0, 5).Select(i => a + d * .15f * i).Append(a + d * .92f).ToArray(); var k = s.AddNeck(rig, n, .085f, stem, at); k.Phase = phase; k.Delay = delay;
            k.Pitch = side == 0 ? new[] { 84f, 98, 66, 14 } : new[] { 34f, 78, 60, 4 }; k.Yaw = new[] { side * 88f, side * 70, side * 22, side * 6 }; k.Face = new(-6, side * 6, 0); k.Fall = side == 0 ? -20 : side * 40; k.WalkPitch = side == 0 ? new[] { 60f, 62, 40, 5 } : new[] { 20f, 50, 34, 0 };
            Vector3 H(float up, float fwd, float right = 0) => at[4] + d * fwd + x * right + new Vector3(0, up, 0); rig.Add("jaw" + n, "head" + n, H(-.02f, .05f), .03f, H(-.04f, .30f)); var skin = Scales(new(.62f, .52f, .30f), new(.3f, .2f, .1f), _ => -d, .02f);
            body = body.Add(Limb(a, at[4], .11f, .080f), .05f).Add(Egg(default, new(.105f, .070f, .17f)).Place(H(.025f, .12f), Vector3.UnitY, d), .04f).Add(Egg(default, new(.062f, .042f, .12f)).Place(H(.020f, .24f), Vector3.UnitY, d), .03f); b.Add("jaw", Egg(default, new(.070f, .026f, .16f)).Place(H(-.045f, .18f), Vector3.UnitY, d), skin, "jaw" + n); foreach (int e in new[] { -1, 1 }) b.Eye("eye", H(.062f, .20f, e * .066f), .020f, d + x * e, new(.9f, .7f, .1f), "head" + n, slit: true);
        }
        b.Add("body", body, Scales(new(.62f, .24f, .06f), new(.22f, .07f, .03f), _ => -Vector3.UnitZ, .03f), "* !jaw*", .012f); return Serpent.Settle(b.Make(size, (r, m) => s.Clips("KitHydra", r, m)));
    }
}

/// <summary>芋虫の見本（粗い形）。体の山を後ろから前へ送ってはい、前を起こしてのしかかる。</summary>
public static class KitGrub
{
    public static Creature Make(int size)
    {
        // 短く太い体は、前の 3 割を「首」にして起こす。胴は 7 本
        var s = new Serpent { Move = Creep.Inch, Attack = Lunge.Slam, Weight = .6f, Cycle = .8f, Hump = .15f, Humps = 1, Strike = .35f, Belly = 105, Rest = new[] { 0f, 14, 10, -10, -6 }, Slack = new[] { 10f, 26, 20, -10, -24 }, JawOpen = 30, At = new(0, .25f) };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .24f; float R(float z) => z > .5f ? .24f : z > -.8f ? .25f : Max(.05f, .25f + .35f * (z + .8f)); var k = s.Bones(rig, y, .1f, -1.25f, 8, .60f, 3, .85f, R); k.Pitch = new[] { 6f, 26, 18 }; k.Face = new(4, 0, 0); k.Fall = 24; k.Bend = .55f; k.WalkPitch = new[] { 4f, 16, 8 };
        rig.Add("jaw", "head", new(0, y - .06f, .66f), .05f, new(0, y - .08f, .84f)); var b = new Builder("KitGrub", rig, 8000); Shape body = null; for (int i = 0; i < 11; i++) { float z = .66f - i * .17f, r = R(z) * (i == 0 ? .92f : 1); var e = Egg(new(0, y, z), new(r, r * .96f, .13f)); body = body == null ? e : body.Add(e, .03f); }
        b.Add("body", body, Skin(new(.40f, .46f, .58f), new(.18f, .20f, .34f)), "*").Weight = s.Along(.12f); foreach (int e in new[] { -1, 1 }) b.Eye("eye", new(e * .10f, y + .08f, .745f), .035f, new(e * .5f, .2f, 1), new(.5f, .1f, .05f), "head"); b.Add("jaw", Horn(new(.07f, y - .10f, .74f), new(.10f, y - .12f, .86f), new(.02f, y - .13f, .92f), .025f).Both(), Chitin(new(.2f, .12f, .08f), new(.06f, .03f, .02f)), "jaw");
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("KitGrub", r, m)));
    }
}

/// <summary>宙でうねる玉の列の見本（粗い形）。節ごとに固い玉を 1 つずつ付ける。</summary>
public static class KitOrbs
{
    public static Creature Make(int size)
    {
        var s = new Serpent { Move = Creep.Float, Hover = .25f, Amp = .22f, Length = 1.5f, Lift = new[] { .35f, 0, .05f, .75f }, Rest = new[] { 0f, 20, -20, 10 }, Slack = new[] { 30f, -50, 40, -40 }, Strike = .45f, Belly = 40, At = new(0, .45f) };
        var rig = new Rig(); rig.Add("root", null, default); const float r = .14f, step = .29f; var k = s.Bones(rig, r, 0, -step * 5, 5, step, 1, step * 1.5f, _ => r); k.Pitch = new[] { 40f }; k.Face = default; k.Bend = .6f;
        var b = new Builder("KitOrbs", rig, 6000); string[] on = { "head", "neck0", "body0", "body1", "body2", "body3", "body4" }; for (int i = 0; i < 7; i++) b.Add("orb" + i, Ball(new(0, r, step * (1.3f - i)), r * (1 - .05f * i)), Chitin(new(.12f, .30f, .62f), new(.03f, .06f, .16f), .15f), on[i]); return Serpent.Settle(b.Make(size, (r, m) => s.Clips("KitOrbs", r, m)));
    }
}
