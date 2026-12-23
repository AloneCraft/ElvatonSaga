using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ケムタ（072）。ひざに白い帯のある、毛むくじゃらの太い大グモ。</summary>
public static class Kemuta
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .44f, .16f), .24f, V(0, .42f, .48f)); rig.Add("abd", "body", V(0, .50f, -.10f), .34f, V(0, .58f, -.72f)); foreach (int x in new[] { 1, -1 }) rig.Add(x > 0 ? "jaw_l" : "jaw_r", "body", V(.075f * x, .40f, .50f), .05f, V(.06f * x, .20f, .62f));
        var c = new MultiLeg { Attack = Sting.Pounce, Death = Husk.Flip, Weight = .35f, Reach = .45f, Cycle = .5f, Lift = .10f, Probe = .5f, Press = 1 };
        for (int i = 0; i < 4; i++) { float a = (58 - i * 38) * PI / 180; Vector3 P(float d, float y) => V(.10f + Cos(a) * d, y, .20f + Sin(a) * d - .035f * i); c.Legs(rig, "abcd"[i].ToString(), "body", P(.12f, .38f), P(.50f, i is 0 or 3 ? .86f : .80f), default, P(.98f, .010f), .06f, i % 2 * .5f, i == 0, foot: false); }
        var b = new Builder("Kemuta", rig, 23500) { AoSize = .15f };
        Vector3 brown = new(.40f, .215f, .045f), dark = new(.040f, .022f, .014f), white = new(.74f, .68f, .58f), black = new(.018f, .014f, .013f);
        // ───── 頭胸と丸い腹 ─────
        var front = Join(.05f, Egg(V(0, .45f, .22f), V(.265f, .150f, .275f)), Egg(V(0, .485f, .41f), V(.150f, .115f, .120f))).Cut(Egg(V(0, .60f, .17f), V(.035f, .035f, .06f)), .03f); for (int i = 0; i < 4; i++) { float a = (58 - i * 38) * PI / 180; front = front.Cut(Limb(V(.06f, .60f, .17f), V(.06f + Cos(a) * .24f, .52f, .18f + Sin(a) * .24f), .012f, .020f).Both(), .03f); }
        var fur = Fur(brown, dark, p => V(p.X * .8f, -.25f, p.Z < 0 ? -1 : -.6f), .011f, .06f); b.Add("front", front, fur, "body", detail: 1.1f);
        var abd = Join(.06f, Egg(V(0, .60f, -.45f), V(.375f, .350f, .420f)), Ball(V(0, .49f, -.10f), .13f)).Bump(.012f, p => .010f * Sdf.Noise(p * 6)); b.Add("abd", abd, fur.Also(null, (s, t) => { t.Color = Mix(t.Color, dark, .65f * Step(.02f, .16f, Abs(s.P.X)) * Step(.10f, .30f, Sin(s.P.Z * 26 + Abs(s.P.X) * 12))); return t; }), "abd"); foreach (int x in new[] { 1, -1 }) b.Add("spin", Horn(V(.045f * x, .50f, -.84f), V(.06f * x, .49f, -.92f), V(.05f * x, .53f, -.99f), .030f), Fur(dark, black, _ => -Vector3.UnitZ), "abd").Max = 160;
        // ───── 顔：大きい目 2 つと小さい目 6 つ、下向きの太い牙 ─────
        foreach (int x in new[] { 1, -1 })
        {
            b.Add("eye", Ball(V(.052f * x, .535f, .505f), .036f), Flat(new(.42f, .38f, .32f), .05f, .10f), "body", detail: 1.5f); b.Add("pupil", Ball(V(.056f * x, .536f, .516f), .028f), Flat(black, .05f), "body").Max = 160; foreach (var (p, r) in new[] { (V(.115f, .535f, .470f), .019f), (V(.085f, .585f, .455f), .017f), (V(.135f, .570f, .400f), .016f) }) b.Add("eyes", Ball(p with { X = p.X * x }, r), Flat(black, .05f), "body").Max = 90;
            string j = x > 0 ? "jaw_l" : "jaw_r"; b.Add("base", Egg(default, V(.070f, .105f, .080f)).Turn(Vector3.UnitX, -30).Move(.078f * x, .395f, .545f), Fur(new(.26f, .075f, .025f), dark, _ => -Vector3.UnitY, .009f, .04f), j); b.Add("fang", Horn(V(.080f * x, .335f, .590f), V(.085f * x, .24f, .655f), V(.045f * x, .165f, .600f), .034f, .8f), Fang(black, new(.20f, .05f, .02f), .2f), j, detail: 1.3f);
            b.Add("palp", Tube(5, (V(.15f * x, .38f, .44f), .040f), (V(.22f * x, .46f, .58f), .044f), (V(.21f * x, .36f, .70f), .038f), (V(.17f * x, .23f, .73f), .030f)), fur, "body");
        }
        // ───── 脚：太く毛深い 2 節。ひざに白い帯 ─────
        Stuff Leg(float a, float z) => Fur(brown * .9f, dark, _ => Vector3.UnitY, .009f, .05f).Also(null, (s, t) => { float k = Step(a, a + .015f, s.P.Y + .03f * s.Noise(.02f)) * Step(z, z - .015f, s.P.Y + .03f * s.Noise(.02f, 3)); t.Color = Mix(t.Color, white * (.75f + .35f * s.Noise(.008f)), .9f * k); return t; });
        var thigh = Quick.Joint(.60f, .062f, .078f, .058f); var shin = Join(.02f, Limb(default, V(0, .22f, .012f), .058f, .062f), Limb(V(0, .22f, .012f), V(0, .60f, .010f), .058f, .042f), Limb(V(0, .62f, .010f), V(0, .97f, 0), .046f, .026f)); b.Add("thigh", thigh, Leg(.48f, .57f)).Copies = c.On("thigh", .60f); b.Add("shin", shin, Leg(.06f, .15f), detail: 1.2f).Copies = c.On("shin", 1.0f);
        b.Add("claw", Horn(V(.008f, .96f, 0), V(.024f, .99f, .010f), V(.016f, 1.02f, -.012f), .013f).Both(), Flat(black, .2f)).Copies = c.On("shin", 1.02f);
        // ───── 剛毛：腹、頭胸、脚の節 ─────
        b.Tufts("hair", abd, _ => 1, p => V(p.X * .6f, .15f, -1), new(.52f, .32f, .10f), dark, .110f, .015f, .058f, .34f, "abd", p => .7f + .5f * Abs(Sdf.Noise(p * 9)), 170, 3); b.Tufts("hair2", front, p => p.Y > .42f && p.Z < .42f ? 1 : 0, p => V(p.X, .2f, -.8f), new(.52f, .32f, .10f), dark, .075f, .010f, .046f, .32f, "body", null, 80, 3);
        for (int g = 0; g < 2; g++) { var on = g == 0 ? thigh : shin; float len = g == 0 ? .60f : 1.0f; string part = g == 0 ? "thigh" : "shin"; var each = Parts.Scatter(on, g == 0 ? .10f : .115f, p => p.Y > .05f && p.Y < len - .10f ? 1 : 0, _ => Vector3.UnitY, .42f, 0, null, 5, 12); foreach (var leg in c.On(part, len)) { var t = b.Add("bristle" + g, Horn(default, V(0, .035f, .010f), V(0, .075f, .012f), .0085f), Flat(new(.40f, .24f, .10f), .7f)); t.Copies = each.Select(e => new Copy { At = leg.Do(e.At), Q = leg.Q * e.Q, Scale = e.Scale, Bone = leg.Bone }).ToList(); t.Shade = false; t.Max = 10; } }
        return b.Make(size, (r, m) => c.Clips("Kemuta", r, m));
    }
}
