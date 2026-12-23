using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ゴレム（009）。乾いた白い土の塊を手で押し固めた大男。溝と割れ目の奥に、湿ったオリーブ色の土がのぞく。</summary>
public static class Golem
{
    public static Creature Make(int size)
    {
        // 元の絵：頭は肩の高さに埋まり、目の帯は頭の下寄り。肩が広く腰が細い逆三角形
        var j = new Biped
        {
            Pelvis = new(0, 1.00f, 0), Spine = new(0, 1.18f, 0), Chest = new(0, 1.42f, .02f), Neck = new(0, 1.80f, .10f), Head = new(0, 1.90f, .17f), Crown = new(0, 2.38f, .22f), Clav = new(.18f, 1.76f, .02f), Shoulder = new(.60f, 1.76f, 0), Elbow = new(.86f, 1.34f, -.05f), Wrist = new(.99f, .95f, .08f), Knuckle = new(1.03f, .66f, .15f),
            Hip = new(.21f, .96f, 0), Knee = new(.28f, .54f, .07f), Ankle = new(.31f, .16f, -.03f), Ball = new(.33f, .06f, .19f), Toe = new(.34f, .05f, .34f), RTorso = .40f, RArm = .21f, RLeg = .18f, RHead = .24f,
            Weight = 1, Hunch = 13, Crouch = .08f, Wide = .07f, Stagger = .36f, HandL = new(.60f, -.62f, .26f), HandR = new(.62f, -.64f, .12f), ElbowL = new(1, .25f, -.6f), ElbowR = new(1, .25f, -.6f), IdleSec = 3.6f, Cycle = .70f, Lift = .24f, ShoulderLift = 34, AttackLate = .5f, Sway = 1.25f, Swing = .6f, Attack = Strike.Slam, Death = Fall.Forward, AttackSec = 1.1f, HurtSec = .55f, DeathSec = 1.6f
        };
        // 肩が厚いので、振り上げも打ち下ろしも体の外寄りを通す。内へ回し込むと、肩の面が伸びて破れる
        j.Tune = (name, t, b) =>
        {
            var (l, r) = (b.L, b.R); if (name == "Attack" && t < .60f) r.Hand = t < .2f ? new(.66f, .34f, .30f) : t < .3f ? new(.64f, .38f, .16f) : t < .35f ? new(.46f, .16f, .74f) : r.Hand + new Vector3(.30f, -.26f, -.12f);
            // 倒れた後：胴をひねり、頭を横へ向け、右腕は頭の横へ投げ出し、右ひざを外へ折る。左右がそろうと、置いた人形に見える
            if (name == "Death" && t > .7f) { float k = Step(.7f, 1.15f, t); b.HipR += new Vector3(0, 0, 7 * k); b.Chest += new Vector3(0, 9, 6) * k; b.Head = b.Head with { Y = 62 * k }; r.Hand = Vector3.Lerp(r.Hand, new(.62f, .30f, .20f), k); r.Elbow = new(1, -.2f, 0); l.Twist = 80 * k; l.Fist = r.Fist = 0; var fr = b.FR; fr.At = Vector3.Lerp(fr.At, new(.42f, 0, -.80f), k); }
        };
        var rig = j.Build(); foreach (var q in rig.B) if (q.Name.StartsWith("clav")) q.Radius = .19f; // 肩の上の厚い土は、腕だけでなく鎖骨にも付いていかせる
        var b = new Builder("Golem", rig, 15000) { AoSize = .26f };

        // 1つずつ押し付けた土の塊。まず大きな体を溶け合わせ、上に薄い塊を、溝が残るくらい浅く重ねる
        Shape Lump(float x, float y, float z, float rx, float ry, float rz, float tilt = 0) => Egg(default, new(rx, ry, rz)).Turn(Vector3.UnitZ, tilt).Move(x, y, z);
        var trunk = Join(.15f, Lump(0, 1.60f, 0, .47f, .31f, .33f), Lump(0, 1.26f, .02f, .30f, .27f, .24f), Lump(0, 1.00f, 0, .29f, .17f, .22f), Limb(new(-.48f, 1.79f, -.05f), new(.48f, 1.79f, -.05f), .19f, .19f), Lump(0, 1.86f, -.10f, .32f, .17f, .22f), Lump(0, 1.77f, .11f, .24f, .13f, .20f), Limb(new(.33f, 1.56f, -.01f), new(.20f, 1.12f, 0), .15f, .11f), Limb(new(-.33f, 1.55f, -.01f), new(-.20f, 1.11f, 0), .155f, .105f));
        Shape Slab(float x, float y, float z, float rx, float ry, float rz, float tilt = 0) => Box(default, new Vector3(rx, ry, rz) * .88f, Min(rx, Min(ry, rz)) * .62f).Turn(Vector3.UnitZ, tilt).Move(x, y, z); // 角を残した板。丸い塊だと、ぜい肉に見える
        var slabs = Join(.012f, Slab(.25f, 1.67f, .17f, .30f, .16f, .14f, -16), Slab(-.19f, 1.57f, .20f, .34f, .19f, .13f, 11), Slab(.24f, 1.47f, .16f, .20f, .13f, .13f, -20), Slab(.03f, 1.38f, .18f, .23f, .11f, .10f, 7), Slab(-.12f, 1.23f, .16f, .19f, .13f, .10f, -9), Slab(.13f, 1.14f, .13f, .17f, .14f, .10f, 14), Slab(-.10f, 1.02f, .11f, .19f, .10f, .11f, 6), Slab(.25f, 1.64f, -.21f, .25f, .25f, .14f, -20), Slab(-.25f, 1.62f, -.22f, .26f, .23f, .14f, 18), Slab(.10f, 1.36f, -.17f, .17f, .13f, .10f, 17), Slab(-.09f, 1.19f, -.13f, .14f, .16f, .10f, -14));
        // 頭：高い額の下に、顔の幅いっぱいの細く深い目の帯。その下は小さなあご
        var head = Join(.05f, Lump(0, 2.17f, .17f, .235f, .235f, .235f), Lump(0, 1.885f, .175f, .20f, .13f, .205f), Lump(0, 2.02f, .145f, .228f, .14f, .225f), Lump(0, 2.075f, .235f, .20f, .075f, .15f), Lump(.05f, 2.30f, .16f, .15f, .09f, .15f, -14), Lump(-.11f, 2.17f, .27f, .11f, .12f, .10f, 12));
        // 目の帯は顔の丸みに沿わせ、両端に土を残す。まっすぐ深く抜くと、横からはくちばしに見える
        var band = Join(.015f, Box(new(0, 1.985f, .40f), new(.150f, .029f, .22f), .026f).Cut(Cone(new(0, 1.8f, .13f), new(0, 2.2f, .13f), .185f, .185f)), Box(new(0, 1.985f, .38f), new(.105f, .026f, .165f), .024f)).Turn(Vector3.UnitZ, 2, new(0, 1.985f, 0)).Tag("eye");
        head = head.Cut(band, .016f).Cut(Limb(new(-.09f, 1.885f, .372f), new(.095f, 1.893f, .372f), .011f, .011f), .016f).Cut(Limb(new(.004f, 2.20f, .43f), new(-.006f, 2.06f, .43f), .006f, .015f), .02f);
        Shape Side(float s, float turn) // 左右で塊の付き方を少し変えて、手作りの不ぞろいを出す
        {
            var arm = Join(.05f, Lump(.63f, 1.78f, -.01f, .255f, .245f, .25f, -20), Limb(new(.66f, 1.66f, 0), new(.85f, 1.35f, -.05f), .165f, .13f), Lump(.76f, 1.50f, .045f, .12f, .17f, .13f, 28), Limb(new(.86f, 1.34f, -.05f), new(.99f, .97f, .08f), .135f, .155f), Lump(.93f, 1.12f, .02f, .185f, .21f, .18f, 18)).Add(Lump(.70f, 1.885f, .02f, .19f, .095f, .21f, -34 + turn), .02f).Add(Lump(.965f, 1.02f, .03f, .19f, .10f, .185f, 12 + turn), .02f);
            // 大きな手：手のひらの塊と、太い 4 本の指と親指
            var hand = Join(.035f, Lump(1.015f, .82f, .10f, .125f, .155f, .17f, 8), Limb(new(.99f, .95f, .08f), new(1.01f, .85f, .10f), .13f, .13f)); for (int i = 0; i < 4; i++) { float z = .225f - i * .084f, l = i == 0 || i == 3 ? 1.03f : 1; hand = hand.Add(Join(.012f, Limb(new(1.05f, .76f, z), new(1.065f, .655f * l, z + .012f), .051f, .048f), Limb(new(1.065f, .655f * l, z + .012f), new(1.005f, .565f * l, z + .022f), .047f, .041f)), .014f); } hand = hand.Add(Join(.012f, Limb(new(.955f, .84f, .20f), new(.905f, .74f, .265f), .056f, .051f), Limb(new(.905f, .74f, .265f), new(.925f, .66f, .28f), .049f, .041f)), .018f);
            // 脚：ももは細く、すねは足首へ向けて太い。足は大きく平たい
            var leg = Join(.06f, Limb(new(.19f, .96f, 0), new(.275f, .57f, .06f), .185f, .14f), Limb(new(.28f, .54f, .06f), new(.31f, .16f, -.02f), .14f, .118f), Lump(.30f, .37f, -.03f, .145f, .17f, .155f)).Add(Lump(.23f, .79f, .09f, .155f, .20f, .11f, -10 + turn), .02f).Add(Lump(.28f, .555f, .13f, .115f, .10f, .085f, turn), .02f).Add(Slab(.385f, .27f, -.01f, .075f, .10f, .11f, -12 + turn * .6f), .02f);
            // 足は、甲から続く角ばった土の塊を 3 つ。小さな玉を並べると、人の足の指に見える
            var foot = Join(.05f, Lump(.322f, .125f, .02f, .160f, .135f, .22f), Lump(.335f, .085f, .17f, .175f, .095f, .15f)); foreach (var (x, y, w, l, z, yaw, tilt) in new[] { (.222f, .078f, .088f, .150f, .245f, -9f, 5f), (.352f, .068f, .066f, .145f, .275f, 5f, -4f), (.455f, .058f, .058f, .125f, .205f, 20f, -9f) }) foot = foot.Add(Box(default, new(w, y, l), y * .5f).Turn(Vector3.UnitZ, tilt + turn * .3f).Turn(Vector3.UnitX, 8).Turn(Vector3.UnitY, yaw).Move(x, y * .9f, z), .012f);
            var all = Join(.03f, arm.Add(hand, .03f), leg.Add(foot, .03f)); return s < 0 ? all.Flip() : all;
        }
        var body = Join(.045f, trunk.Add(slabs, .020f), Side(1, 0), Side(-1, 14), head).Bump(.018f, p => .020f * Sdf.Noise(p * 5.5f) + .006f * Sdf.Noise(p * 15));
        // 欠け：肩と前腕と頭の横を少しえぐり、中の湿った土を見せる
        foreach (var (c, r) in new[] { (new Vector3(.87f, 1.97f, .10f), .10f), (new(-.67f, 2.07f, -.12f), .09f), (new(-1.12f, 1.20f, .10f), .085f), (new(-.40f, .82f, .22f), .07f), (new(.50f, 1.42f, .30f), .075f) }) body = body.Cut(Ball(c, r).Bump(.02f, p => .03f * Sdf.Noise(p * 22)).Tag("chip"), .008f);
        body = body.And(Box(new(0, 2, 0), new(3, 2, 3)), .02f);

        Vector3 dry = new(.91f, .895f, .84f), wet = new(.44f, .42f, .12f), olive = new(.30f, .28f, .07f); var raw = Rock(new(.50f, .47f, .18f), new(.27f, .25f, .07f), .06f); // raw は欠けた面の粗い土
        // 太いひびは曲がる所だけ。全身を覆うと、土の塊でなく割れた石に見える
        var bends = new[] { (j.Elbow, .20f), (j.Shoulder + new Vector3(-.10f, .02f, 0), .22f), (j.Knee, .17f), (new Vector3(.10f, 1.12f, 0), .20f), (j.Wrist, .12f) }; float Bend(Spot s) { var p = s.P with { X = Abs(s.P.X) }; float k = 0; foreach (var (c, r) in bends) k = Max(k, Step(r * 1.35f, r * .7f, Vector3.Distance(p, c))); return Max(k, .50f * Step(1.9f, 1.8f, p.Y)); }
        var stuff = Clay(dry, wet, seed: 4, where: Bend).Over(raw, s => Step(.010f, -.002f, s.Dist("chip"))).Also(s => .0012f * Straw(s.P), (s, t) =>
        {
            // 元の絵は、白と暗いオリーブが半分ずつ。上を向いた面と角は乾いた白、下側・溝・わき・ももの内側は湿った土まで落とす。境目はひびと細かいむらに沿わせてざらつかせる
            float x = Abs(s.P.X), rag = .55f * s.Fbm(.075f, 4, 21) + .28f * s.Noise(.018f, 22), thigh = Step(.20f, .06f, x) * Step(1.02f, .90f, s.P.Y) * Step(.35f, .6f, s.P.Y), pit = Step(.20f, .05f, Vector2.Distance(new(x, s.P.Y), new(.47f, 1.50f))), low = Step(1.45f, 1.05f, s.P.Y) * Step(.02f, -.10f, s.P.Z) * .22f;
            float dark = Step(.26f, .80f, .70f * Step(.40f, -.58f, s.Up) + 1.0f * (1 - s.Ao) + .55f * s.Cav + .5f * thigh + .5f * pit + low + rag - .30f * s.Edge); t.Color = Mix(t.Color, Mix(wet, olive, dark), dark * .90f); t.Rough -= .12f * dark; t.Color = Mix(t.Color, new(.62f, .52f, .24f), Straw(s.P) * .8f * (1 - dark));
            float eye = s.Near("eye", .010f), deep = Step(.36f, .26f, s.P.Z), lit = Step(.080f, .012f, Vector3.Distance(s.P with { X = x }, new(.062f, 1.985f, .238f))); t.Color = Mix(t.Color, Mix(olive * .55f, olive * .14f, deep), eye * .96f); t.Color = Mix(t.Color, new(.38f, .26f, .07f), eye * lit * .75f); t.Glow = eye * lit * .10f; return t;
        }).Dirty(new(.42f, .38f, .20f), .38f, .16f);
        b.Add("body", body, stuff, cell: .0125f); b.Focus(new(0, 2.08f, .25f), .30f, 1.9f); b.Focus(new(.33f, .08f, .22f), .26f, 1.25f); b.Focus(new(-.33f, .08f, .22f), .26f, 1.25f);
        // 目は、くぼみの奥で鈍く光る土くれ。中心だけ明るく、縁は暗い
        foreach (int e in new[] { -1, 1 }) { var c = new Vector3(.062f * e, 1.985f + .003f * e, .236f); b.Add("eye", Egg(c, new(e < 0 ? .021f : .018f, e < 0 ? .0115f : .013f, .016f)).Bump(.003f, p => .003f * Sdf.Noise(p * 90)), new Stuff { Paint = q => { float k = Step(.95f, .10f, Vector2.Distance(new(q.P.X, q.P.Y * 1.5f), new(c.X, c.Y * 1.5f)) / .020f) * (.8f + .3f * q.Noise(.006f)); return new(Mix(new Vector3(.20f, .13f, .04f), new Vector3(.72f, .60f, .27f), k), .7f, 1, .4f, .03f + .22f * k); } }, "head", .003f, 1.4f); }
        return b.Make(size, (r, m) => j.Clips("Golem", r, m));
    }
    /// <summary>土に混ぜたわら。短い線を、ばらばらの向きに散らす。</summary>
    static float Straw(Vector3 p) { var (_, _, c, id) = Cells(p / .075f); if (id < .45f) return 0; var d = Vector3.Normalize(new(Sin(id * 91), Sin(id * 57), Sin(id * 133))); var q = p - c * .075f; float a = Vector3.Dot(q, d); return Step(.0022f, .0010f, (q - d * a).Length()) * Step(.030f, .022f, Abs(a)); }
}
