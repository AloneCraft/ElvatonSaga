using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>オクトクルース（016）。海を渡る大ダコ。1 本の触手を高く振り上げ、残りで床をつかんで立つ。</summary>
public static class OctoCruise
{
    public static Creature Make(int size)
    {
        // 元の絵：袋は体の上半分。目は袋のすぐ下。左上に高く上げた 1 本、右上に短い 1 本、左右へ弓なりに張る 2 本、床へ下りて先を巻く 4 本
        var k = new Kraken { Weight = .55f, Whip = 0, Wrap = 4, Cycle = .7f, FallBag = new(-20, 0, -8), Droop = .24f, Flatten = 3.1f, FallSlip = new(.05f, 0, -.26f), FallTurn = new(5, 10, -3) }; Vector3 V(float x, float y, float z) => new(x, y, z); var dn = -Vector3.UnitY;
        void Arm(string n, int bones, float r0, Vector3 under, Grip role, float phase, Vector3 curl, float size, float turns, float shift, params Vector3[] at) => k.Add(new Tentacle(n, bones, r0, .013f, under, n == "whip" ? 75 : 0, n == "whip" ? 2.2f : 1.5f, Tentacle.Spiral(at, curl, size, turns, shift)) { Role = role, Phase = phase, Sole = n is "fore" or "mid" or "rear" ? .10f : 1, Late = n switch { "whip" => .33f, "back" => .20f, "hook" => .08f, "reach" => .12f, "rear" => .05f, _ => 0 } }); // 振り上げた 1 本は先まで太く、裏を袋の側へねじって、背のだいだいも見せる
        Arm("whip", 4, .118f, V(0, .35f, 1), Grip.Air, 0, V(.1f, -1, .2f), .080f, .72f, .03f, V(-.20f, .86f, .03f), V(-.44f, .90f, .10f), V(-.63f, 1.06f, .22f), V(-.75f, 1.27f, .32f), V(-.80f, 1.47f, .38f), V(-.82f, 1.66f, .42f), V(-.90f, 1.81f, .46f), V(-1.03f, 1.86f, .50f));
        Arm("back", 3, .110f, dn, Grip.Air, 0, V(-1, .1f, 0), .065f, .75f, .03f, V(.15f, .87f, -.20f), V(.34f, .86f, -.42f), V(.52f, .95f, -.58f), V(.65f, 1.10f, -.65f), V(.76f, 1.14f, -.62f), V(.82f, 1.05f, -.58f), V(.84f, .91f, -.56f));
        Arm("fore", 3, .118f, dn, Grip.Foot, .11f, V(0, 1, -.15f), .095f, .80f, -.05f, V(-.11f, .85f, .21f), V(-.29f, .855f, .39f), V(-.47f, .75f, .47f), V(-.53f, .56f, .50f), V(-.47f, .36f, .50f), V(-.42f, .20f, .52f), V(-.45f, .09f, .55f), V(-.55f, .045f, .58f), V(-.67f, .05f, .59f));
        Arm("mid", 3, .116f, dn, Grip.Foot, .26f, V(.3f, .12f, -1), .085f, .80f, .02f, V(.02f, .86f, .24f), V(.02f, .87f, .46f), V(.07f, .73f, .61f), V(.05f, .50f, .63f), V(.01f, .32f, .61f), V(.01f, .17f, .61f), V(.07f, .075f, .65f), V(.17f, .045f, .70f), V(.29f, .045f, .74f));
        Arm("hook", 3, .118f, dn, Grip.Foot, .14f, V(-.1f, 1, -.1f), .105f, .85f, .05f, V(.20f, .86f, .14f), V(.38f, .86f, .24f), V(.52f, .71f, .32f), V(.55f, .48f, .36f), V(.60f, .27f, .35f), V(.72f, .09f, .34f), V(.90f, .035f, .32f));
        Arm("side", 3, .116f, dn, Grip.Foot, .32f, V(.2f, 1, 0), .080f, .75f, .04f, V(.23f, .89f, -.03f), V(.42f, .84f, -.10f), V(.59f, .84f, -.18f), V(.76f, .87f, -.25f), V(.91f, .80f, -.31f), V(1.00f, .65f, -.35f), V(1.05f, .47f, -.37f), V(1.13f, .31f, -.40f));
        Arm("reach", 3, .118f, dn, Grip.Foot, .76f, V(0, 1, 0), .080f, .75f, -.04f, V(-.21f, .90f, -.10f), V(-.44f, .88f, -.20f), V(-.67f, .93f, -.24f), V(-.89f, .97f, -.25f), V(-1.05f, .87f, -.24f), V(-1.09f, .68f, -.23f), V(-1.10f, .50f, -.22f), V(-1.17f, .33f, -.21f));
        Arm("rear", 3, .112f, dn, Grip.Foot, .52f, V(-.2f, .12f, 1), .085f, .80f, .02f, V(-.05f, .84f, -.24f), V(-.10f, .83f, -.47f), V(-.21f, .69f, -.62f), V(-.24f, .47f, -.66f), V(-.20f, .28f, -.69f), V(-.19f, .14f, -.75f), V(-.24f, .065f, -.83f), V(-.34f, .045f, -.91f), V(-.47f, .045f, -.96f));

        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .92f, 0), .3f); var sack = k.Sack(rig, V(0, 1.10f, -.04f), V(.03f, 1.98f, -.32f), .50f, drape: .3f); k.Bones(rig); 
        var b = new Builder("OctoCruise", rig, 24500) { AoSize = .22f };

        // 袋：重みで下がふくれ、少し後ろへ傾く。左右をそろえず、片側へたるませる
        var bag = Join(.16f, Egg(V(.01f, 1.44f, -.17f), V(.50f, .43f, .48f)), Egg(V(.03f, 1.68f, -.24f), V(.38f, .30f, .37f)), Egg(V(0, 1.20f, -.06f), V(.36f, .22f, .32f)), Egg(V(.22f, 1.36f, -.12f), V(.29f, .27f, .33f)), Egg(V(.06f, 1.50f, -.40f), V(.36f, .33f, .40f)), Egg(V(.12f, 1.27f, -.54f), V(.27f, .22f, .26f)), Egg(V(-.23f, 1.32f, -.46f), V(.22f, .19f, .24f)));
        var headShape = Join(.10f, Egg(V(0, 1.06f, .02f), V(.29f, .20f, .30f)), Egg(V(0, .90f, 0), V(.33f, .15f, .33f)), Egg(V(.02f, 1.05f, -.17f), V(.29f, .19f, .27f)));
        var trunk = headShape; // 袋の後ろの下から、後ろの触手の付け根へ流れる皮のひだ
        foreach (var (a, m, z) in new[] { (V(-.04f, 1.24f, -.55f), V(-.08f, 1.05f, -.50f), V(-.10f, .88f, -.44f)), (V(-.29f, 1.24f, -.40f), V(-.31f, 1.06f, -.31f), V(-.31f, .92f, -.20f)) }) trunk = trunk.Add(Tentacle.Pipe((a, .060f), (m, .045f), (z, .050f)), .09f);
        foreach (int s in new[] { -1, 1 })
        {
            var e = Eye(s); var l = Look(s); trunk = trunk.Add(Ball(e - l * .012f, .128f), .06f);
            // 重いまぶた：上は太い肉のひさしで、鼻の側ほど低い。にらむ目つきになる
            trunk = trunk.Add(Tentacle.Pipe((V(.075f * s, 1.125f, .325f), .030f), (V(.17f * s, 1.158f, .325f), .044f), (V(.28f * s, 1.190f, .245f), .046f), (V(.345f * s, 1.175f, .14f), .034f), (V(.355f * s, 1.13f, .06f), .022f)), .035f).Add(Tentacle.Pipe((V(.12f * s, 1.030f, .285f), .014f), (V(.21f * s, .998f, .305f), .022f), (V(.31f * s, 1.005f, .21f), .020f), (V(.35f * s, 1.04f, .10f), .014f)), .03f);
            trunk = trunk.Cut(Egg(default, V(.090f, .042f, .12f)).Spin(Frame(V(.20f * s, 1, 0), l)).Move(e + l * .085f).Tag("slot"), .014f);
        }
        // 水を吐く管：左の目の後ろから横へ出る
        var pipe = V(.465f, 1.085f, .065f); var o = Vector3.Normalize(V(.72f, .02f, .62f)); var across = Vector3.Normalize(Vector3.Cross(Vector3.UnitY, o)); var above = Vector3.Cross(o, across); Vector3 Lip(float deg, float r) => pipe + (across * Cos(deg * PI / 180) * .052f + above * Sin(deg * PI / 180) * .036f) * r + o * .012f;
        trunk = trunk.Add(Tentacle.Pipe((V(.17f, 1.05f, -.07f), .115f), (V(.29f, 1.065f, -.045f), .090f), (V(.39f, 1.08f, 0), .062f), (pipe, .046f)), .07f); // 口はつぶれた形で、下の後ろ側だけ厚くめくれる
        trunk = trunk.Add(Tentacle.Pipe((Lip(120, .85f), .012f), (Lip(185, 1), .015f), (Lip(250, 1.05f), .019f), (Lip(315, 1), .015f), (Lip(380, .85f), .012f)), .018f).Cut(Egg(default, V(.046f, .021f, .10f)).Spin(Frame(above + across * .25f, o)).Move(pipe + o * .055f).Tag("pipe"), .014f);
        var hull = trunk.Add(bag, .07f); var weight = k.Weights(sack, hull, .42f); var body = k.Skin(trunk, .085f).Add(bag, .07f).Cut(Egg(V(0, .73f, .02f), V(.15f, .09f, .15f)).Tag("mouth"), .05f);
        body = body.Bump(.030f, p => { float up = Step(1.05f, 1.30f, p.Y) * Step(.62f, .50f, Abs(p.X)), low = up * Step(1.72f, 1.30f, p.Y) * Step(.12f, .27f, Vector3.Distance(p with { X = Abs(p.X) }, new(.17f, 1.13f, .27f))); /* まゆの上でしわが急だと、皮が折り返して裂ける */ float rear = Step(.05f, -.30f, p.Z); return up * (.034f * Sdf.Noise(p * 3.1f + V(4, 1, 7)) + .007f * Sdf.Noise(p * V(7, 9, 7) + V(2, 6, 1)) * Step(1.12f, 1.35f, p.Y)) + low * (.015f + .008f * rear) * Sdf.Noise(p * V(5, 15, 5) + V(1, 8, 2) + V(0, 2.2f * Sdf.Noise(p * 3), 0)) - rear * Sag(p) + .005f * Sdf.Noise(p * 13) + Wart(p); }).And(Box(V(0, 2, 0), V(3, 2, 3)), .012f);

        var skin = Hide(k); b.Add("body", body, skin, cell: .0112f).Weight = weight; b.Focus(V(0, 1.08f, .24f), .30f, 2.1f); foreach (var a in k.Arms) { b.Focus(a.P[Tentacle.N * 7 / 8], .15f, 2.2f); if (a.Role == Grip.Foot) b.Focus(a.P[Tentacle.N * 2 / 3], .13f, 1.5f); } // 渦と、床の近くの曲がりは、面が足りないと角張る
        k.Cups(b, body, CupStuff(), weight, .11f, .42f, 8);
        foreach (int s in new[] { -1, 1 }) { var e = Eye(s); var l = Look(s); var p = b.Add("eye", Ball(e, .092f), Iris(e, l, s), "body", .009f, 1.6f); p.Min = 220; p.Max = 420; }
        // くちばし：触手の付け根の裏
        b.Add("beak", Horn(V(0, .86f, -.03f), V(0, .74f, -.05f), V(0, .70f, .035f), .060f, .7f).Add(Horn(V(0, .86f, .05f), V(0, .76f, .10f), V(0, .725f, .045f), .046f, .7f)), Fang(V(.07f, .05f, .045f), V(.24f, .15f, .10f), .16f), "body").Max = 300;
        b.Folds("body"); return b.Make(size, (r, m) => k.Clips("OctoCruise", r, m));
    }
    static Vector3 Eye(int s) => new(.222f * s, 1.085f, .200f);
    static Vector3 Look(int s) => Vector3.Normalize(new(.62f * s, -.06f, .80f));

    /// <summary>いぼの高さ（m）。袋にだけ、大小をまぜて片寄せて出す。触手では面が足りず三角に欠けるので、画像の凹凸だけにする。</summary>
    static float Wart(Vector3 p) { float on = OnBag(p) * Stuffs.Step(-.34f, -.05f, Sdf.Noise(p * 2.3f + new Vector3(3, 8, 1))); return on <= 0 ? 0 : on * Dome(p, .170f, .26f, .52f); }
    static float OnBag(Vector3 p) => Stuffs.Step(1.28f, 1.12f, ((p - new Vector3(.02f, 1.48f, -.26f)) / new Vector3(.54f, .48f, .62f)).Length()) * Stuffs.Step(1.12f, 1.27f, p.Y);
    /// <summary>袋の上から左前で、皮が張ってなめらかな所（0〜1）。ここだけ粒を弱くして、照りを大きくまとめる。元の絵の左上の、薄桃のつやに当たる。</summary>
    static float Sleek(Vector3 p) => OnBag(p) * Stuffs.Step(-.05f, .60f, Vector3.Dot(Vector3.Normalize(p - new Vector3(.02f, 1.42f, -.22f)), new(-.32f, .66f, .68f)) + .22f * Sdf.Noise(p * 5 + new Vector3(3, 1, 8)));
    static float Dome(Vector3 p, float size, float few, float tall) { var (d, d2, _, id) = Stuffs.Cells(p / size, .8f); if (id < few) return 0; float r = .15f + .27f * Stuffs.Step(few, 1, id), x = Max(0, 1 - d * d / (r * r)); return x * x * r * size * tall * Stuffs.Step(0, .14f, d2 - d); } // いぼどうしの境で高さが切れると、皮に裂け目ができる
    /// <summary>袋の後ろの、重みで寄った深いしわ（m）。</summary>
    static float Sag(Vector3 p)
    {
        // 弓なりのひだを数式で並べると、笑った口や巻いた布に見える。ゆがめた乱数の谷を使い、途切れて枝分かれする寄りじわにする
        var q = p + .10f * new Vector3(0, Sdf.Noise(p * 2.6f + new Vector3(7, 2, 5)), 0); q.Y += .30f * Abs(p.X - .05f) * Stuffs.Step(1.9f, 1.2f, p.Y); float a = Sdf.Noise(q * new Vector3(2.1f, 6.5f, 2.1f) + new Vector3(2, 9, 4)), b = Sdf.Noise(q * new Vector3(4.2f, 12, 4.2f) + new Vector3(6, 1, 3)), low = Stuffs.Step(1.85f, 1.35f, p.Y) * OnBag(p); return low * (.017f * Exp(-a * a * 26) * Stuffs.Step(-.35f, .15f, Sdf.Noise(p * 2 + new Vector3(1, 5, 8))) + .006f * Exp(-b * b * 50));
    }

    /// <summary>画像で描く吸盤。付け根より内側では中心線が終わり、口へ向かって伸びるので描かない。</summary>
    static bool Drawn(float t) => t > .42f || t is < .11f and > .05f;
    /// <summary>皮。濃いだいだいに赤茶の斑、細かい粒、裏は薄桃色で、先の細い所の吸盤は画像で描く。</summary>
    static Stuff Hide(Kraken k)
    {
        Vector3 orange = new(.84f, .345f, .040f), deep = new(.40f, .085f, .025f), pale = new(.95f, .52f, .22f), pink = new(.86f, .55f, .44f), rose = new(.62f, .25f, .19f);
        static float Rough(Spot s) => Step(-.35f, .45f, s.Fbm(.13f, 3, 6)); // 粒の目立つ所と、なめらかな所を作る
        static float Grain(Vector3 p, float s) { var (a, b, _, id) = Stuffs.Cells(p / s); return Step(0, .45f, b - a) * (.5f + .5f * id); }
        return new Stuff
        {
            Height = s =>
            {
                var w = k.Where(s.P); float sleek = Sleek(s.P), rough = 1 - .72f * sleek, bag = OnBag(s.P), under = w.On * Step(.05f, .45f, w.Down), h = (1 - under) * (.8f * w.On * Dome(s.P, .075f, .62f, .5f) + .45f * Dome(s.P, .052f, .60f, .5f) * (1 - w.On) + rough * (.0026f * Rough(s) * Grain(s.P, .019f) + .0017f * Grain(s.P, .0092f))) - .0032f * rough * Veins(s.P, .055f, 4, 3) * (1 - under) + .0010f * rough * s.Noise(.010f, 5) + bag * (.0016f * Veins(s.P, .15f, 5, 2) + .0022f * s.Noise(.11f, 7));
                float hole = s.Near("pipe", .045f); if (hole > 0) h += .0022f * hole * Sin(11 * Atan2(s.P.Y - 1.085f, .62f * (s.P.X - .465f) - .72f * (s.P.Z - .065f)) + 3 * s.Noise(.04f)); // 口のまわりの、放射のしわ
                if (under > 0) { h += under * .0016f * Sin(w.T * 190 + 2 * s.Noise(.05f)); if (Drawn(w.CupT)) h += under * Kraken.CupHeight(w.Cup, w.CupR); } return h;
            },
            Paint = s =>
            {
                var w = k.Where(s.P); float sleek = Sleek(s.P), under = w.On * Step(-.05f, .42f, w.Down + .16f * s.Noise(.05f, 8)), big = s.Fbm(.30f, 3, 1), mid = s.Fbm(.075f, 3, 2), grain = Mix(1, Grain(s.P, .019f), .35f + .65f * Rough(s)), fine = Grain(s.P, .0092f), wart = Min(1, Wart(s.P) / .012f + w.On * Dome(s.P, .075f, .62f, .5f) / .008f * .7f);
                float blot = Step(.02f, .26f, s.Fbm(.17f, 4, 9) + .25f * s.Noise(.022f, 4)); // 斑は大小をまぜ、ふちをざらつかせる
                var c = Mix(orange, deep, .10f + .54f * blot + .32f * mid - .10f * s.Up); c = Mix(c, orange * new Vector3(1.10f, 1.45f, 1.6f), Step(.05f, .40f, big) * .45f); c = Mix(c, pale, fine * fine * .14f + wart * .50f + .30f * s.Edge); c = Mix(c, deep * .7f, ((1 - grain) * .34f + (1 - fine) * .16f) * (1 - .6f * sleek)); c = Mix(c, new(.56f, .10f, .05f), OnBag(s.P) * Veins(s.P, .15f, 6, 2) * .38f); c = Mix(c, new(.92f, .50f, .34f), sleek * sleek * Step(.0f, .5f, s.Noise(.12f, 21) + .4f * s.Noise(.03f, 5)) * .45f); // 薄い血管と、薄桃のつや
                c = Mix(c, pale, Step(.72f, .80f, Stuffs.Cells(s.P / .040f).id) * Step(.30f, .12f, Stuffs.Cells(s.P / .040f).d1) * .35f); // 色素の細かい点
                var u = Mix(pink, rose, .30f + .8f * mid + .25f * w.T); u = Mix(u, rose * .7f, Step(.8f, .1f, w.Down) * .35f); if (Drawn(w.CupT)) { u = Mix(u, pink * 1.10f, Step(1.15f, .85f, w.Cup) * .8f); u = Mix(u, rose * .45f, Step(.55f, .20f, w.Cup) * .9f); } else u = Mix(u, rose * .6f, Step(1.5f, 1.05f, w.Cup) * Step(.03f, .07f, w.CupT) * .6f);
                float web = Step(.86f, .74f, s.P.Y) * Step(-.45f, -.85f, s.N.Y) * Step(.42f, .30f, new Vector2(s.P.X, s.P.Z).Length()); c = Mix(c, u, Max(under, web)); float mouth = s.Near("mouth", .03f), slot = s.Near("slot", .012f), pipe = s.Near("pipe", .006f);
                c = Mix(c, new(.30f, .06f, .05f), mouth * .7f); c = Mix(c, new(.20f, .035f, .03f), slot * .75f); c = Mix(c, new(.30f, .055f, .040f), pipe * .85f); c = Mix(c, new(.80f, .36f, .26f), (s.Near("pipe", .022f) - pipe) * .40f); c = Mix(c, new(.86f, .40f, .28f), (s.Near("slot", .032f) - slot) * .45f); // まぶたのふちは薄桃
                c = Mix(c, deep * .42f, s.Cav * .65f + (1 - s.Ao) * .55f + Step(.10f, .42f, s.Fbm(.42f, 3, 17)) * .30f); c = Mix(c, new(.20f, .13f, .08f), Step(.22f, .0f, s.P.Y + .1f * s.Fbm(.08f, 3, 12)) * .40f); return new(c * (.93f + .14f * s.Noise(.005f, 3)), Math.Clamp(.29f + .13f * mid + .10f * (1 - grain) * (1 - .7f * sleek) + .06f * under - .06f * sleek, .19f, .6f), 1, .75f);
            }
        };
    }
    static Stuff CupStuff() { Vector3 rim = new(.80f, .47f, .38f), pit = new(.36f, .12f, .10f); return new Stuff { Height = s => .0010f * Sin(Atan2(s.P.X, s.P.Z) * 14) * Step(.004f, .016f, new Vector2(s.P.X, s.P.Z).Length()) + .0006f * s.Noise(.006f), Paint = s => { float d = new Vector2(s.P.X, s.P.Z).Length() / .037f; var c = Mix(pit, rim, Step(.25f, .72f, d) + .25f * s.Noise(.012f)); c = Mix(c, pit * 1.3f, Step(.004f, -.006f, s.P.Y) * .7f + s.Cav * .4f); return new(c, .30f, Mix(.45f, 1, Step(.1f, .6f, d)), .8f); } }; }
    /// <summary>金色の目。横長の黒いひとみと、放射のすじ。上はまぶたの影で暗い。</summary>
    static Stuff Iris(Vector3 c, Vector3 look, int s)
    {
        look = Vector3.Normalize(look); var up = new Vector3(.20f * s, 1, 0); var x = Vector3.Normalize(Vector3.Cross(up, look)); var y = Vector3.Cross(look, x);
        return new Stuff
        {
            Paint = q =>
            {
                var d = Vector3.Normalize(q.P - c); float u = Vector3.Dot(d, x), v = Vector3.Dot(d, y), a = Sqrt(u * u + v * v); float ray = Sdf.Noise(new(Atan2(v, u) * 7, a * 5, 2)) + .5f * Sdf.Noise(new(Atan2(v, u) * 19, a * 7, 5)), wob = .014f * Sdf.Noise(new(u * 9, v * 9, 4)) + .006f * Sdf.Noise(new(u * 26, v * 26, 1)), end = Sqrt(Max(0, 1 - u * u / .235f)), bar = Max(Abs(v + .045f - .34f * u * u) - (.112f - .034f * Exp(-u * u * 34)) * end, Abs(u) - .47f) + wob; // ひとみは端が丸く、中ほどがくびれて下へたわむ
                var col = Mix(new Vector3(.86f, .55f, .10f), new(.40f, .165f, .028f), Step(.15f, .74f, a) + .85f * ray); col = Mix(col, new(.74f, .50f, .15f), Step(.16f, .03f, bar) * Step(-.1f, .5f, ray) * .45f); col = Mix(col, new(.13f, .045f, .018f), Step(.075f, .0f, bar) * .75f); col = Mix(col, new(.014f, .010f, .012f), Step(.018f, -.022f, bar)); col = Mix(col, new(.085f, .022f, .016f), Step(.62f, .90f, a));
                col *= 1 - .62f * Step(.0f, .42f, v); // まぶたの影
                float shine = Step(1, .25f, new Vector2((u + .20f) / .15f, (v - .17f - .15f * u) / .055f).Length() + .25f * Sdf.Noise(new(u * 14, v * 14, 7))) + .5f * Step(1, .4f, new Vector2((u - .22f) / .05f, (v + .22f) / .03f).Length()); col = Mix(col, new(.72f, .70f, .66f), shine * .42f); // ぬれた照り
                return new(col, .07f, 1, .4f, .012f * Step(.8f, .5f, a) * Step(-.01f, .05f, bar));
            }
        };
    }
}
