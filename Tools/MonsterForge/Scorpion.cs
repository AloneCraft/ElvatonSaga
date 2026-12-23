using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>スコーピオン（006）。体と同じくらい太い尾を、頭の上まで巻き上げた深紅の大サソリ。</summary>
public static class Scorpion
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .32f, .05f), .2f, V(0, .30f, .42f));
        var c = new MultiLeg { Attack = Sting.Tail, Death = Husk.Slump, Weight = .35f, Reach = .40f, Low = .02f, Lift = .09f };
        var at = new[] { V(0, .38f, -.40f), V(0, .60f, -.66f), V(0, .88f, -.72f), V(0, 1.10f, -.58f), V(0, 1.19f, -.32f), V(0, 1.15f, -.08f), V(0, .98f, .10f) };
        for (int i = 0; i < 6; i++) rig.Add("tail" + i, i == 0 ? "body" : "tail" + (i - 1), at[i], .11f, i == 5 ? at[6] : null);
        c.Pincers(rig, "body", V(.17f, .28f, .36f), V(.45f, .36f, .50f), V(.42f, .27f, .74f), V(.30f, .23f, 1.06f), .05f);
        for (int i = 0; i < 4; i++) { float a = (36 - i * 29) * PI / 180; Vector3 P(float d, float y) => V(.13f + Cos(a) * d, y, .06f + Sin(a) * d - .07f * i); c.Legs(rig, "abcd"[i].ToString(), "body", P(.06f, .25f), P(.34f, .46f), default, P(.66f, .008f), .03f, i % 2 * .5f, foot: false); }

        var b = new Builder("Scorpion", rig, 21000) { AoSize = .14f };
        Vector3 red = new(.40f, .040f, .058f), deep = new(.105f, .010f, .020f), pink = new(.80f, .34f, .40f), sand = new(.40f, .29f, .19f), joint = new(.045f, .010f, .014f);
        // 節のふちを桃色に光らせ、溝へ砂を詰める
        Stuff Shell(float rough = .22f) => Bitoru.Hard(red, deep, rough).Also(s => -.0016f * Step(.25f, .05f, Cells(s.P / .030f).d1) , (s, t) => { t.Color = Mix(t.Color, pink, .40f * s.Edge + .22f * Step(.75f, 1, s.Up) * Step(-.1f, .3f, s.Noise(.09f, 4))); t.Color = Mix(t.Color, sand, .45f * s.Cav); return t; });
        // ───── 胴：頭胸の盾と、重なる 6 枚の背板 ─────
        var body = Join(.03f, Egg(V(0, .315f, .22f), V(.215f, .125f, .25f)), Egg(V(0, .285f, .36f), V(.14f, .085f, .13f)));
        for (int i = 0; i < 6; i++) { float w = .245f - .012f * Abs(i - 1.5f) * (i > 1 ? 1.7f : 1), z = .02f - .088f * i; body = body.Add(Egg(default, V(w, .150f - .008f * i, .078f)).Turn(Vector3.UnitX, -14).Move(0, .325f + .006f * i, z), .010f); }
        body = body.Add(Limb(V(0, .455f, .30f), V(0, .43f, .10f), .022f, .016f), .03f).Cut(Limb(V(0, .43f, .47f), V(0, .47f, .22f), .010f, .006f), .01f).Bump(.006f, p => .005f * Sdf.Noise(p * 13)).And(Box(V(0, 1.12f, 0), V(2, .93f, 3)), .02f);
        b.Add("body", body, Shell(), "body", detail: 1.2f);
        // 口：はさみ状の小さな角と、頭の上の 2 つの目、横に並ぶ小さい目
        foreach (int x in new[] { 1, -1 }) { b.Add("fang", Horn(V(.045f * x, .27f, .44f), V(.060f * x, .27f, .52f), V(.018f * x, .235f, .56f), .036f, .7f), Bitoru.Hard(red * .6f, deep, .25f), "body", detail: 1.3f); b.Add("eye", Ball(V(.036f * x, .452f, .300f), .021f), Flat(new(.02f, .012f, .014f), .06f), "body"); for (int i = 0; i < 3; i++) b.Add("eyes", Ball(V((.105f + .012f * i) * x, .345f + .008f * i, .445f - .028f * i), .010f), Flat(new(.02f, .012f, .014f), .06f), "body").Max = 60; }
        // ───── 尾：節ごとに張り出す太い玉。先は半透明の毒袋と曲がった針 ─────
        for (int i = 0; i < 5; i++)
        {
            float r = .148f - .007f * i, len = Vector3.Distance(at[i], at[i + 1]); var seg = Join(.02f, Egg(V(0, len * .48f, 0), V(r, len * .50f, r)), Egg(V(0, len * .72f, .0f), V(r * 1.05f, len * .26f, r * 1.05f)));
            foreach (float a in new[] { -1f, 1f }) seg = seg.Add(Limb(V(.45f * r * a, len * .15f, -r * .82f), V(.52f * r * a, len * .88f, -r * .98f), .012f, .020f), .02f).Add(Horn(V(.52f * r * a, len * .84f, -r * .95f), V(.56f * r * a, len * .96f, -r * 1.15f), V(.58f * r * a, len * 1.08f, -r * 1.22f), .020f), .010f);
            seg = seg.Cut(Ring(V(0, len * .30f, 0), Vector3.UnitY, r * 1.0f, .010f), .012f); b.Add("tail", seg.Place(at[i], at[i + 1] - at[i], i < 4 ? V(0, .3f, 1) : V(0, -1, .2f)), Shell(), "tail" + i, detail: 1.1f);
            b.Add("ring", Ball(at[i], r * .78f), Flat(joint, .7f), "tail" + i, detail: .5f).Max = 160;
        }
        var tip = at[6]; var bulb = Join(.03f, Egg(default, V(.165f, .165f, .19f)).Turn(Vector3.UnitX, 40).Move(0, 1.12f, .02f), Ball(V(0, 1.03f, .10f), .075f)).Bump(.008f, p => .006f * Sdf.Noise(p * 16));
        b.Add("bulb", bulb, Shell(.14f).Also(null, (s, t) => { float k = Step(.2f, -.5f, s.N.Y) * .8f + .5f * Step(0, .3f, s.Fbm(.09f, 3, 6)); t.Color = Mix(t.Color, new(.10f, .008f, .04f), .75f * k); t.Soft = .9f; return t; }), "tail5", detail: 1.3f);
        b.Add("sting", Horn(V(0, 1.03f, .10f), V(0, .93f, .23f), V(0, .75f, .21f), .052f, .8f), Fang(new(.05f, .015f, .02f), red * .8f, .3f), "tail5", detail: 1.6f);
        // ───── はさみ ─────
        b.Add("arm", Quick.Joint(.32f, .040f, .058f, .046f), Shell()).Copies = c.On("arm", .32f); b.Add("fore", Quick.Joint(.26f, .044f, .068f, .050f).Add(Horn(V(0, .12f, .055f), V(0, .15f, .09f), V(0, .20f, .10f), .018f), .01f), Shell()).Copies = c.On("fore", .26f);
        var claw = Join(.018f, Egg(V(0, .125f, 0), V(.088f, .135f, .108f)), Horn(V(0, .19f, .062f), V(0, .32f, .115f), V(0, .43f, .035f), .056f, .8f), Horn(V(0, .19f, -.052f), V(0, .30f, -.115f), V(0, .41f, -.030f), .046f, .8f)); for (int i = 0; i < 4; i++) claw = claw.Add(Ball(V(0, .245f + .035f * i, .062f - .004f * i * i), .013f), .006f);
        b.Add("claw", claw, Shell(), detail: 1.4f).Copies = c.On("hand", .34f);
        // ───── 脚 ─────
        b.Add("thigh", Quick.Joint(.36f, .034f, .044f, .028f), Shell()).Copies = c.On("thigh", .36f); b.Add("shin", Quick.Joint(.56f, .030f, .029f, .006f, .012f).Add(Horn(V(0, .10f, .02f), V(0, .13f, .05f), V(0, .17f, .055f), .010f), .006f).Add(Horn(V(0, .22f, .02f), V(0, .25f, .045f), V(0, .29f, .05f), .009f), .006f), Shell().Also(null, (s, t) => { t.Color = Mix(t.Color, sand * .6f, .6f * Step(.35f, .52f, s.P.Y)); return t; }), detail: 1.3f).Copies = c.On("shin", .56f);
        // 節の境から生える短い毛
        b.Tufts("hair", body, p => p.Y > .24f && p.Y < .36f && Abs(p.X) > .16f && Cells(p / .10f).d1 < .30f ? 1 : 0, p => V(Sign(p.X), .25f, -.35f), new(.32f, .12f, .10f), deep, .060f, .0060f, .022f, .55f, "body", null, 60);
        return b.Make(size, (r, m) => c.Clips("Scorpion", r, m));
    }
}
