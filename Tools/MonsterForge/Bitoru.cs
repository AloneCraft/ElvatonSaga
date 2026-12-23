using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ビトル（057）。ひざを高く張った、一本角の大カブトムシ。黒い体に、茶色い殻の背と胸だけが光る。</summary>
public static class Bitoru
{
    public static Creature Make(int size) => Build(size, false);
    /// <summary>king は、058 キングビトルの形（太く長い角・冠のこぶ・高く張ったひざ・赤黒い殻と金色のへり）。</summary>
    internal static Creature Build(int size, bool king)
    {
        // ───── 骨 ─────
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .345f, .06f), .18f, new(0, .345f, .32f)); rig.Add("head", "body", new(0, .32f, .41f), .09f, new(0, .3f, .64f)); rig.Add("abd", "body", new(0, .375f, -.02f), .2f, new(0, .355f, -.60f));
        foreach (var (n, x) in new[] { ("_l", 1f), ("_r", -1f) }) { rig.Add("shell" + n, "abd", new(.05f * x, .615f, .05f), .1f, new(.17f * x, .565f, -.5f)); rig.Add("feel" + n, "head", new(.074f * x, .27f, .590f), .012f, new(.20f * x, .303f, .71f)); }
        var c = new MultiLeg { Attack = Sting.Gore, Death = Husk.Flip, Weight = .35f, Reach = .40f, Nod = .8f, Lift = .07f, Span = .44f, Probe = .3f, Press = 1 }; float up = king ? .11f : 0; if (king) { c.Attack = Sting.Toss; c.Weight = .85f; c.Speed = 3.8f / KingBitoru.Scale; c.Cycle = 2 / 3f; c.Probe = 0; }
        // ももは殻のふちの下から横へ出し、外で立ち上げる。付け根を内や上へ置くと、ももが殻を突き抜ける
        c.Legs(rig, "a", "body", new(.17f, .200f, .31f), new(.44f, .565f + up, .47f), new(.49f, .085f, .66f), new(.53f, .018f, .81f), .045f, 0, fore: true);
        c.Legs(rig, "b", "body", new(.235f, .190f, .11f), new(.59f, .625f + up, .07f), new(.69f, .085f, .11f), new(.82f, .018f, .16f), .045f, .5f);
        c.Legs(rig, "c", "body", new(.245f, .190f, -.17f), new(.60f, .535f + up, -.42f), new(.62f, .085f, -.76f), new(.68f, .018f, -.90f), .045f, 0);
        c.Chains.Add(new Chain("feel_*") { Soft = .25f, Wag = 9, Beat = 2 });
        var b = new Builder(king ? "KingBitoru" : "Bitoru", rig, 19500) { AoSize = .13f };

        // ───── 殻：下のふちは、脚が前後に振れる間だけ持ち上げる ─────
        Vector3 brown = new(.375f, .225f, .078f), deep = new(.115f, .060f, .034f), amber = new(.61f, .395f, .145f), mud = new(.25f, .20f, .145f), black = new(.070f, .050f, .042f); if (king) { brown = new(.205f, .070f, .028f); deep = new(.058f, .018f, .014f); amber = new(.60f, .36f, .085f); }
        var dome = Egg(new(0, .360f, -.265f), new(.400f, .420f, .485f)); var inner = Egg(new(0, .340f, -.265f), new(.370f, .405f, .455f)); var wing = dome.Add(Limb(new(.215f, .51f, .015f), new(.265f, .445f, -.10f), .065f, .03f), .08f).Cut(inner, .01f).And(Box(new(.5025f, .845f, -.425f), new(.5f, .8f, .525f), .02f), .02f).And(Above(p => .315f + .080f * Step(-.56f, -.36f, p.Z) + Hump(p.Z, -.20f, .19f, .028f) + Hump(p.Z, .09f, .08f, .015f)), .014f);
        var shell = Hard(brown, deep, .23f).Also(s => Rows(s), (s, t) => Glaze(s, t, amber, deep)); b.Add("shell_l", wing, shell, "shell_l", detail: 1.2f); b.Add("shell_r", wing.Flip(), shell, "shell_r", detail: 1.2f);
        // 胸の背の板：真ん中の細い稜線が、ドット絵の明るい斜めの線になる。頭の上の筋と角へ、まっすぐ続ける。後ろのふちは羽の殻に沿わせ、間は黒い線に見える細い溝だけにする
        float Hem(Vector3 p) => .283f + Hump(p.Z, .345f, .085f, .075f) + Hump(p.Z, .10f, .06f, .05f);
        float Crest(Vector3 p) { float x = Sqrt(p.X * p.X + .00004f), k = Max(0, 1 - x / .125f); return .040f * k * k * Step(.36f, .43f, p.Y) * Step(.475f, .36f, p.Z); }
        static float Bump4(Vector3 p) { float x = Abs(p.X), k = 0; foreach (var (cx, cz, r) in new[] { (.085f, .30f, .045f), (.165f, .24f, .045f), (.215f, .16f, .040f) }) k = Max(k, Step(r, 0, Sqrt((x - cx) * (x - cx) + (p.Z - cz) * (p.Z - cz)))); return k * Step(.36f, .43f, p.Y); } // 王の冠に見える低いこぶ
        var plate = Egg(new(0, .345f, .225f), new(.335f, .243f, .240f)).Bump(.042f, p => Crest(p) + (king ? .040f * Bump4(p) : 0)).And(Custom(p => .118f - p.Z, new(-2, -1, .118f), new(2, 3, 2)), .028f).And(Above(Hem), .02f).Cut(Ball(new(0, .25f, .55f), .15f), .02f);
        b.Add("plate", plate, Hard(brown * .92f, deep, .21f).Also(s => -.0018f * Pits(s, Sparse(s)) - .0009f * Scratch(s), (s, t) =>
        {
            float x = Abs(s.P.X), top = Step(.37f, .42f, s.P.Y); t.Color = Mix(t.Color, deep * .7f, .30f * Pits(s, Sparse(s)) + .6f * Step(.385f, .305f, s.P.Y) + .48f * Step(.70f, -.05f, s.N.Y) * Step(.02f, .07f, x) + .5f * Step(.150f, .122f, s.P.Z));
            t.Color = Mix(t.Color, amber, top * (.72f * Step(.038f, .002f, x + .012f * s.Noise(.035f, 44)) * Math.Clamp(.85f + .6f * s.Noise(.05f, 4), .3f, 1) + .34f * Step(.11f, .02f, x))); t.Color = Mix(t.Color, new(.50f, .38f, .24f), .60f * Scratch(s)); return t;
        }), "body", .0075f, 1.2f);
        // 羽の付け根の節：胸と羽の間をふさぐ。殻と同じ骨に付け、殻が開いても背景が抜けないようにする
        var back = Egg(new(0, .36f, .030f), new(.262f, .258f, .130f)).Bump(.008f, p => .006f * Sin(p.Z * 170 + 2 * p.X)).And(Above(_ => .345f), .03f); b.Add("back", back, Chitin(new(.23f, .118f, .046f), new(.090f, .046f, .022f), .55f).Also(null, (s, t) => { t.Rough = Max(t.Rough, .82f); t.Soft *= .3f; t.Ao *= .8f; return t; }), "abd", detail: .7f);
        // 羽の合わせ目の付け根の三角の板。厚くして、下の節から生えているように見せる
        b.Add("scute", Plate(Smooth(new(-.044f, .034f), new(0, .044f), new(.044f, .034f), new(.026f, -.016f), new(0, -.070f), new(-.026f, -.016f)), .064f, .007f, q => q.X * q.X * 1.2f).Turn(Vector3.UnitX, 124).Move(0, .651f, .041f), Hard(brown * .78f, deep, .34f).Also(s => -.0008f * Dots(s.P, .008f, .4f)), "abd", .004f, 3);

        // ───── 黒い体 ─────
        var skin = Chitin(new(.150f, .085f, .045f), black * .8f, .28f); var coxa = Join(.02f, Ball(new(.165f, .21f, .305f), .066f), Ball(new(.228f, .195f, .11f), .068f), Ball(new(.238f, .195f, -.165f), .070f)).Both();
        // 腹側の板の継ぎ目。裏返って倒れた時に見える
        float Seam(Vector3 p) => Max(Step(.007f, .0015f, Abs(p.X)), Max(Step(.007f, .0015f, Abs(p.Z - .195f + 1.2f * p.X * p.X)), Step(.007f, .0015f, Abs(p.Z + .030f - 1.0f * p.X * p.X)))) * Step(.255f, .215f, p.Y);
        b.Add("chest", Join(.05f, Egg(new(0, .275f, .21f), new(.22f, .135f, .20f)), Egg(new(0, .275f, -.04f), new(.24f, .135f, .20f))).Add(coxa, .025f).Add(Limb(new(0, .145f, .26f), new(0, .145f, -.10f), .020f, .028f), .03f), Chitin(new(.165f, .086f, .038f), new(.065f, .034f, .018f), .50f).Dirty(mud * .7f, .35f, .3f).Also(s => -.0045f * Seam(s.P), (s, t) => { t.Color = Mix(t.Color, black * .5f, .8f * Seam(s.P));  t.Color = Mix(t.Color, new(.030f, .023f, .020f), .95f * Step(.295f, .355f, s.P.Y)); t.Rough = Max(t.Rough, .55f + .43f * Step(.27f, .33f, s.P.Y)); t.Ao *= 1 - .8f * Step(.295f, .355f, s.P.Y); t.Soft *= 1 - Step(.295f, .355f, s.P.Y); return t; }), "body");
        float Seg(float z) => Sdf.Smooth(0, .22f, Frac(-(z + .02f) / .092f)) * Sdf.Smooth(1, .93f, Frac(-(z + .02f) / .092f));
        b.Add("belly", Egg(new(0, .345f, -.320f), new(.335f, .258f, .385f)).Bump(.012f, p => .011f * Seg(p.Z + .10f * p.X * p.X)), Chitin(new(.16f, .085f, .045f), black * .6f, .36f).Over(Membrane(new(.42f, .25f, .11f), deep), s => Step(.42f, .47f, s.P.Y) * Step(-.10f, -.18f, s.P.Z)).Also(null, (s, t) => { float k = Step(-.16f, -.06f, s.P.Z) * Step(.24f, .32f, s.P.Y); t.Color = Mix(t.Color, new(.030f, .023f, .020f), .95f * k); t.Rough = Mix(t.Rough, .98f, k); t.Ao *= 1 - .8f * k; t.Soft *= 1 - k; return t; }), "abd", detail: .7f); // 前の端は溝の奥にのぞくので、胸の溝と同じ黒にする

        // ───── 頭と角 ─────
        // 角の先は、平たく広がってから二またに分かれる。太い管どうしをつなぐと、股の下が折れ線になる
        var horn = Join(.022f, Rod((new(0, .340f, .49f), .064f), (new(0, .323f, .60f), .049f), (new(0, .313f, .71f), .040f), (new(0, .335f, .79f), .034f), (new(0, .357f, .84f), .027f)), Egg(default, new(.056f, .021f, .046f)).Turn(Vector3.UnitX, -30).Move(0, .366f, .852f), Rod((new(.020f, .365f, .846f), .024f), (new(.050f, .391f, .876f), .026f), (new(.082f, .425f, .899f), .021f), (new(.108f, .464f, .915f), .012f), (new(.128f, .500f, .926f), .001f)).Both(), Rod((new(.064f, .408f, .884f), .017f), (new(.076f, .415f, .908f), .0135f), (new(.087f, .427f, .938f), .008f), (new(.093f, .442f, .968f), .001f)).Both()).Tag("horn");
        if (king) horn = Join(.022f, Rod((new(0, .345f, .47f), .092f), (new(0, .320f, .62f), .074f), (new(0, .290f, .80f), .058f), (new(0, .290f, .98f), .047f), (new(0, .335f, 1.10f), .040f)), Rod((new(.012f, .340f, 1.09f), .034f), (new(.055f, .385f, 1.15f), .034f), (new(.105f, .450f, 1.19f), .025f), (new(.140f, .520f, 1.20f), .002f)).Both(), Rod((new(0, .350f, .60f), .040f), (new(0, .420f, .66f), .026f), (new(0, .470f, .74f), .002f))).Tag("horn");
        var rib = Rod((new(0, .392f, .42f), .014f), (new(0, .396f, .49f), .014f), (new(0, .366f, .60f), .012f), (new(0, .346f, .72f), .010f)); // 胸の稜線を、頭の上から角へつなぐ細い筋
        var skull = Join(.03f, Egg(new(0, .305f, .480f), new(.118f, .090f, .112f)), Ball(new(.084f, .307f, .522f), .040f).Both()).Cut(Ball(new(.130f, .317f, .545f), .027f).Both(), .008f);
        // 目の上のひさし、頭の前へ張り出す平たい板、その下の口。無いと、頭が角の付け根のふくらみに見える
        var brow = Egg(default, new(.036f, .011f, .064f)).Turn(Vector3.UnitZ, -14).Turn(Vector3.UnitX, 12).Move(.104f, .353f, .528f).Both(); var lip = Egg(new(0, .265f, .595f), new(.078f, .016f, .062f)); var maw = Join(.006f, Egg(new(0, .233f, .560f), new(.050f, .022f, .050f)), Horn(new(.040f, .233f, .580f), new(.052f, .22f, .640f), new(.012f, .223f, .660f), .015f, .7f).Both());
        float Ridge(Spot s) { float y = s.P.Z < .71f ? .340f - (s.P.Z - .49f) * .123f : .313f + (s.P.Z - .71f) * .41f, k = Sin(4.5f * Atan2(s.P.X, s.P.Y - y) + 5 * s.Noise(.10f, 51)); return k * k * Step(.56f, .66f, s.P.Z) * Step(.88f, .80f, s.P.Z); }
        b.Add("head", skull.Add(lip, .016f).Add(brow, .020f).Add(horn, .035f).Add(rib, .012f), skin.Over(Hard(brown * .85f, deep, .26f).Also(s => -.0010f * Pits(s, .5f) + .0009f * Ridge(s), (s, t) => { t.Color = Mix(t.Color, amber, .55f * Step(.60f, .95f, s.P.Z) + .4f * Step(.3f, .9f, s.Up) * Step(.5f, .6f, s.P.Z)); t.Color = Mix(t.Color, deep, .28f * (1 - Ridge(s)) * Step(.56f, .66f, s.P.Z) * Step(.88f, .80f, s.P.Z)); return t; }), s => Step(.012f, -.004f, s.Dist("horn")) * Step(.48f, .56f, s.P.Z)).Also(null, (s, t) => { t.Color = Mix(t.Color, amber, .70f * Step(.026f, .005f, Abs(s.P.X) + .008f * s.Noise(.03f, 45)) * Step(.1f, .5f, s.N.Y) * Step(.355f, .37f, s.P.Y + .30f * Max(0, s.P.Z - .54f)) * Step(.80f, .70f, s.P.Z)); return t; }), "head", .005f, 1.6f);
        b.Add("maw", maw, Chitin(new(.21f, .105f, .045f), black, .30f), "head", .004f, 1.6f).Max = 500;
        foreach (int x in new[] { 1, -1 }) b.Add("eye", Ball(new(.117f * x, .317f, .535f), .026f), new Stuff { Height = s => -.0007f * Step(.1f, .02f, Cells(s.P / .0045f).d2 - Cells(s.P / .0045f).d1), Paint = s => new(Mix(new Vector3(.045f, .030f, .028f), new Vector3(.13f, .055f, .035f), .5f + s.Noise(.02f) + .3f * s.Up), .10f, 1, .3f) }, "head", detail: 1.2f);
        // 触角：細い柄の先に、薄い板を 3 枚重ねる（コガネムシの仲間の形）
        foreach (int x in new[] { 1, -1 }) { Vector3 P(float a, float y, float z) => new(a * x, y, z); var fan = Enumerable.Range(0, 3).Select(k => Egg(default, new(.0036f, .013f, .034f)).Turn(Vector3.UnitY, x * (30 + 5 * k)).Move(P(.176f + .0085f * k, .303f, .684f - .006f * k))); b.Add("feel", Join(.003f, new[] { Tube(4, (P(.074f, .270f, .590f), .0070f), (P(.118f, .290f, .612f), .0050f), (P(.144f, .303f, .632f), .0042f), (P(.166f, .303f, .658f), .0055f)) }.Concat(fan).ToArray()), Chitin(new(.25f, .125f, .050f), black, .4f), x > 0 ? "feel_l" : "feel_r").Max = 230; }

        // ───── 脚：3 節を 1 つずつ作り、6 本へ写す ─────
        Stuff Limbs(Func<Vector3, float> dark) => Hard(new(.37f, .220f, .078f), new Vector3(.125f, .066f, .036f), .27f).Also(s => -.0010f * Dots(s.P, .012f, .4f) + .0007f * s.Noise(.02f, 7) - .0008f * Scratch(s), (s, t) => { t.Color = Mix(t.Color, amber * .8f, .5f * s.Edge); t.Color = Mix(t.Color, black * .7f, .22f * Dots(s.P, .012f, .4f)); t.Color = Mix(t.Color, black * .8f, dark(s.P)); return t; });
        // ひざ：ももの先を丸いふたにして、すねの頭へかぶせる。溝は曲がる内側だけに浅く掘る。2 枚の板ではさむと、洗濯ばさみに見える
        b.Add("thigh", Join(.024f, Limb(default, new(0, .47f, 0), .036f, .033f), Egg(new(0, .21f, .006f), new(.044f, .22f, .062f)), Egg(new(0, .445f, .006f), new(.034f, .090f, .040f))).Cut(Egg(new(0, .492f, -.042f), new(.021f, .066f, .034f)), .014f), Limbs(p => .55f * Step(.08f, 0, p.Y) + .75f * Step(.022f, .015f, Abs(p.X)) * Step(-.008f, -.020f, p.Z) * Step(.435f, .455f, p.Y)).Also(null, (s, t) => { t.Color = Mix(t.Color, amber * .85f, .40f * Step(.36f, .50f, s.P.Y) * Step(-.02f, .01f, s.P.Z) * Math.Clamp(.6f + 1.5f * s.Noise(.02f, 41), 0, 1)); return t; }), "*", .0055f, 1.5f).Copies = c.On("thigh", .50f);
        // すねは、先へ広がって外へ反る平たい節。外側に 3 本のとげ、先に 2 本のけづめ
        Shape Thorn(float y, float len, float r) => Horn(new(0, y, .020f), new(0, y + len * .30f, .034f + len * .40f), new(0, y + len * .95f, .028f + len * .85f), r, .75f).Stretch(new(.8f, 1, 1));
        var shin = b.Add("shin", Join(.012f, Egg(default, new(.023f, .029f, .029f)), Tube(5, (new(0, .012f, 0), .021f), (new(0, .06f, .006f), .024f), (new(0, .15f, .016f), .030f), (new(0, .34f, .022f), .034f), (new(0, .50f, .012f), .041f), (new(0, .585f, 0), .035f)).Stretch(new(.85f, 1, 1.15f)), Thorn(.20f, .080f, .019f), Thorn(.335f, .095f, .022f), Thorn(.475f, .110f, .025f), Horn(new(.014f, .575f, -.014f), new(.022f, .615f, -.030f), new(.020f, .650f, -.036f), .012f), Horn(new(-.014f, .575f, -.014f), new(-.022f, .615f, -.030f), new(-.020f, .643f, -.042f), .012f)), Limbs(p => .35f * Step(.050f, .020f, p.Y)).Also(null, (s, t) => { t.Color = Mix(t.Color, amber * .85f, .30f * Step(.36f, .06f, s.P.Y) * Step(-.02f, .02f, s.P.Z)); float k = .5f * Step(.44f, .62f, s.P.Y + .10f * s.Noise(.05f, 21)); t.Color = Mix(t.Color, mud * (.8f + .4f * s.Noise(.015f, 22)), k); t.Rough = Mix(t.Rough, .85f, k); return t; }), "*", detail: 2.2f); shin.Max = 500; shin.Copies = c.On("shin", .60f);
        Shape toe = Limb(default, new(0, .030f, 0), .019f, .015f); for (int i = 0; i < 4; i++) toe = toe.Add(Limb(new(0, .020f + i * .026f, 0), new(0, .040f + i * .026f, 0), .010f, .0165f), .003f); toe = toe.Add(Limb(new(0, .115f, 0), new(0, .150f, .004f), .010f, .014f), .003f).Add(Horn(new(.006f, .148f, .004f), new(.034f, .172f, .012f), new(.038f, .196f, -.006f), .0110f, .8f).Both(), .004f);
        b.Add("foot", toe, Limbs(p => .3f * Step(.05f, 0, p.Y)).Dirty(mud, .45f, .4f), "*", detail: 1.6f).Copies = c.On("foot", .17f);

        // ───── 毛：3〜5 本ずつの束にして、胸の前のふちと脚の付け根へ集める（背の溝に生やすと、羽の殻を突き抜ける） ─────
        var chest = b.Pieces.First(x => x.Name == "chest").Shape; Vector3 hair = new(.20f, .130f, .070f), root = new(.075f, .045f, .028f);
        float Clump(Vector3 p, float size, float keep) { var (d, _, _, id) = Cells(p / size); return d < .34f && id < keep ? 1 : 0; }
        Vector3 Lean(Vector3 p, float size, Vector3 dir) { var (_, _, m, id) = Cells(p / size); return Vector3.Normalize(dir + .5f * new Vector3(Sin(id * 40), 0, Cos(id * 57))) + (m * size - p) * 14; }
        float Long(Vector3 p) => .65f + .7f * Cells(p / .009f).id;
        b.Tufts("fuzz", plate, p => p.Y < Hem(p) + .022f && p.Z > .16f ? Clump(p, .042f, .8f) : 0, p => Lean(p, .042f, new(p.X * .8f, -1, .35f)), hair, root, .056f, .0056f, .0080f, .30f, "body", Long, 130);
        b.Tufts("down", chest, p => p.Y is > .12f and < .265f && Abs(p.X) > .10f ? Clump(p, .050f, .75f) : 0, p => Lean(p, .050f, new(p.X * 1.5f, -1, .1f)), hair * .9f, root, .055f, .0055f, .0095f, .35f, "body", Long, 110);

        b.Focus(new(0, .42f, .91f), .15f, 2.2f); b.Focus(new(0, .325f, .61f), .22f, 1.5f); return b.Make(size, (r, m) => c.Clips(king ? "KingBitoru" : "Bitoru", r, m));
    }

    static float Hump(float z, float at, float wide, float high) { z = (z - at) / wide; return high * Exp(-z * z); }
    /// <summary>式の高さより上だけを残す形。殻のふちの波に使う。</summary>
    static Shape Above(Func<Vector3, float> y) => Custom(p => (y(p) - p.Y) * .8f, new(-2, -1, -2), new(2, 3, 2));
    /// <summary>大小 2 種の点刻。much が大きいほど密。</summary>
    static float Pits(Spot s, float much) => Max(Dots(s.P, .017f, .42f * much), Max(.7f * Dots(s.P + new Vector3(3), .010f, .55f * much), .45f * Dots(s.P + new Vector3(7), .006f, .7f * much)));
    /// <summary>点刻は、ふちと溝ぞいに密、稜線と広い面のまん中はまばら。</summary>
    static float Sparse(Spot s) => .22f + .78f * Max(Step(.485f, .345f, s.P.Y), Step(.24f, .14f, s.P.Z)) * Step(-.005f, .03f, Abs(s.P.X) - .03f);
    static float Frac(float x) => x - Floor(x);
    /// <summary>殻の点刻（1 がくぼみの底）。</summary>
    static float Dots(Vector3 p, float size, float amount) { var (d, _, _, id) = Cells(p / size); return Step(1 - amount, 1.08f - amount, id) * Step(.36f, .10f, d); }
    /// <summary>羽の殻を縦に走る、浅く途切れる筋と、筋に並ぶ点。</summary>
    static float Line(Spot s, out float dot) { float a = Atan2(Abs(s.P.X), s.P.Y - .265f) / .092f + .10f * s.Noise(.16f, 3), f = Abs(Frac(a) - .5f) * 2, on = Step(-.35f, .15f, s.Noise(.11f, 5)), z = s.P.Z / .021f + Floor(a) * .37f + .7f * s.Noise(.04f, 8); dot = Step(.74f, .96f, f + .06f * s.Noise(.02f, 10)) * Step(.42f, .12f, Abs(Frac(z) - .5f) * 2) * Step(-.45f, .25f, s.Noise(.028f, 14)) * (.35f + .65f * on); return Step(.80f, 1f, f) * on * Step(.7f, .5f, Abs(a) < .55f ? 1 : 0); }
    static float Rows(Spot s) { float l = Line(s, out float d); return -.0005f * l - .0014f * d - .0007f * Dots(s.P, .010f, .45f) + .0010f * s.Noise(.045f, 6) - .0009f * Scratch(s); }
    /// <summary>まっすぐで短い、浅い引っかき傷。曲がった線にすると落書きに見える。</summary>
    static float Scratch(Spot s) { float k = 0; for (int i = 0; i < 3; i++) { var d = Vector3.Normalize(new(Sin(i * 2.1f + .4f), .25f, Cos(i * 2.1f + .4f))); k = Max(k, Step(.78f, 1.15f, Streak(s.P, d, Max(.0028f, s.Px * 2), .07f, 20 + i))); } return k * Step(-.1f, .3f, s.Noise(.12f, 12)); }
    /// <summary>磨いた革のような、なめらかで硬い殻。土台の Chitin はむらと波が大きく、木の肌に見えた。</summary>
    internal static Stuff Hard(Vector3 color, Vector3 dark, float gloss) => Weather(Glossy(color, dark, gloss));
    static Stuff Glossy(Vector3 color, Vector3 dark, float gloss) => new()
    {
        Height = s => .0009f * s.Noise(.07f, 2) + .00022f * s.Noise(.006f) - .00030f * Step(.12f, 0, Cells(s.P / .0075f).d2 - Cells(s.P / .0075f).d1), Paint = s =>
        {
            float big = s.Fbm(.20f, 3, 1), mid = s.Fbm(.035f, 3, 2); var c = Mix(color, dark, .22f + .55f * big + .30f * mid); c = Mix(c, dark * .5f, s.Cav * .85f + (1 - s.Ao) * .6f); c = Mix(c, color * 1.3f + new Vector3(.07f, .06f, .04f), s.Edge * .5f); return new(c * (.96f + .08f * s.Noise(.005f, 3)), Math.Clamp(gloss + .16f * mid + .10f * big + .25f * s.Cav, .12f, .8f), 1, .3f);
        }
    };
    /// <summary>殻の色：肩と合わせ目の近くは明るい茶、ふちと尻は黒ずむ。傷は白っぽく擦れる。</summary>
    static Texel Glaze(Spot s, Texel t, Vector3 amber, Vector3 deep)
    {
        float l = Line(s, out float d), ax = Abs(s.P.X); t.Color = Mix(t.Color, deep * .8f, .10f * l + .35f * d + .8f * Step(.42f, .31f, s.P.Y) + .50f * Step(.75f, -.05f, s.N.Y) + .45f * Step(-.45f, -.70f, s.P.Z)); t.Color = Mix(t.Color, amber, .34f * Step(-.22f, .02f, s.P.Z) * Step(.47f, .62f, s.P.Y) * (.8f + .4f * s.Noise(.12f, 9)) + .35f * Step(.030f, .012f, ax)); t.Color = Mix(t.Color, deep * .5f, Step(.0075f, .003f, ax)); t.Color = Mix(t.Color, new(.52f, .38f, .22f), .55f * Scratch(s)); t.Rough = Math.Clamp(t.Rough + .22f * Scratch(s) + .10f * d, .1f, .9f); return t;
    }
    /// <summary>使いこまれた跡：つやの消えた擦れの斑、溝と下側に残る土ぼこり。</summary>
    static Stuff Weather(Stuff a) => a.Also(null, (s, t) =>
    {
        float rub = Step(.0f, .32f, s.Fbm(.075f, 4, 31)), dust = Math.Clamp(Step(.0f, .35f, s.Fbm(.13f, 4, 33) + .10f * s.Noise(.012f, 34)) * .55f + s.Cav * .5f + (1 - s.Ao) * .5f, 0, 1); var gray = new Vector3(.34f, .275f, .20f);
        t.Color = Mix(t.Color, t.Color * .55f + new Vector3(.12f, .085f, .05f), .55f * rub); t.Color = Mix(t.Color, gray * (.8f + .4f * s.Noise(.01f, 35)), .42f * dust + .30f * Step(.365f, .265f, s.P.Y) * Step(-.1f, .25f, s.Fbm(.06f, 4, 36)) * (s.Part is "plate" or "shell_l" or "shell_r" ? 1 : 0)); t.Rough = Math.Clamp(t.Rough + .20f * rub + .30f * dust, .14f, .9f); return t;
    });
    /// <summary>殻の下に畳んだ薄い羽。</summary>
    internal static Stuff Membrane(Vector3 color, Vector3 vein) => new() { Height = s => .0025f * s.Noise(.03f, 3) + .0014f * Veins(s.P, .07f, 7, 2), Paint = s => { float v = Veins(s.P, .07f, 7, 2); return new(Mix(color * (.8f + .4f * s.Noise(.05f, 5)), vein, .7f * v + .5f * s.Cav + (1 - s.Ao) * .4f), .30f, 1, .7f); } };
}
