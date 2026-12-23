using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;

namespace MonsterForge;

/// <summary>四つ足の進み方。Gallop 駆け足（犬・狼・猫）、Trot 速足（馬・牛）、Amble 重い歩き、Hop 両足とび（蛙）、Crawl 体をくねらせて這う（とかげ）。</summary>
public enum Stride { Gallop, Trot, Amble, Hop, Crawl }
/// <summary>四つ足の攻撃。Bite 踏み込んで噛む、Pounce 飛びかかって首を振る、Claw 右の前足で払う、Gore 頭を下げて突き上げる、Stomp 後ろ足で立って前足を落とす、Spit 口から吐く・舌を出す。</summary>
public enum Maul { Bite, Pounce, Claw, Gore, Stomp, Spit }

/// <summary>四つ足の姿勢を表す数の組。長さは m、角度は度（X がおじぎ、Y が左向き、Z が左を上げる傾き）。足の番号は 0 左前・1 右前・2 左後ろ・3 右後ろ。</summary>
public sealed class Posture
{
    public const int Size = 38; public float[] V = new float[Size]; Vector3 G(int i) => new(V[i], V[i + 1], V[i + 2]); void S(int i, Vector3 v) { V[i] = v.X; V[i + 1] = v.Y; V[i + 2] = v.Z; }
    /// <summary>胴の真ん中の移動と、胴全体の回転。</summary>
    public Vector3 Move { get => G(0); set => S(0, value); } public Vector3 Turn { get => G(3); set => S(3, value); }
    /// <summary>背の丸め（正で丸める、負で反らす）と、横への曲げ（正で頭が左）。背骨全体での角度。</summary>
    public float Arch { get => V[6]; set => V[6] = value; } public float Side { get => V[7]; set => V[7] = value; }
    /// <summary>首（骨が何本でも合計）と頭の回転。Jaw は 0 で閉じ、1 で大きく開く。</summary>
    public Vector3 Neck { get => G(8); set => S(8, value); } public Vector3 Head { get => G(11); set => S(11, value); } public float Jaw { get => V[14]; set => V[14] = value; }
    /// <summary>力の抜け具合。1 で胴を床へ下ろし、足も首も投げ出す。</summary>
    public float Limp { get => V[15]; set => V[15] = value; }
    /// <summary>足の付き方。0 は床に置いたまま、1 は体に付いて動く（跳んでいる時）。</summary>
    public float FreeF { get => V[16]; set => V[16] = value; } public float FreeH { get => V[17]; set => V[17] = value; }
    /// <summary>尾を上げる角度と、耳を後ろへ伏せる角度。</summary>
    public float Tail { get => V[18]; set => V[18] = value; } public float Ear { get => V[19]; set => V[19] = value; }
    public Vector3 Paw(int i) => G(20 + i * 3); public float Heel(int i) => V[32 + i];
    /// <summary>足を動かす量（m）と、かかとを上げる角度。</summary>
    public void Paw(int i, float x, float y, float z, float heel = 0) { S(20 + i * 3, new(x, y, z)); V[32 + i] = heel; }
    public Posture With(Action<Posture> f) { var a = new Posture { V = (float[])V.Clone() }; f(a); return a; }
}

/// <summary>四つ足の獣。関節の位置を決めて Build で骨を作り、Clips で 5 つの動きを作る。関節は左（X が正）だけを書く。</summary>
public sealed class Quadruped
{
    /// <summary>脚 1 本の関節。Hip 付け根、Knee ひじ・ひざ、Ankle 手首・かかと、Ball 指の付け根（床に付く所）、Toe 指の先。</summary>
    public record struct Leg(Vector3 Hip, Vector3 Knee, Vector3 Ankle, Vector3 Ball, Vector3 Toe);
    /// <summary>頭 1 つ分の骨。Name は骨の名前の後ろに付く字（真ん中は空、左は _l）。Lag はほかの頭より遅れる秒。</summary>
    public record struct Skull(string Name, Vector3 Neck, Vector3 Head, Vector3 Nose, Vector3 Jaw, Vector3 Chin, float Lag = 0);

    // ───── 体 ─────
    public Vector3 Pelvis, Spine, Chest; public Leg Fore, Hind; public List<Skull> Heads = new(); /// <summary>尾の点。最後は先で、骨にはならない。</summary>
    public Vector3[] Tail = Array.Empty<Vector3>();
    /// <summary>骨の太さ（m）。割り当ての境目を決めるので、実際の半径に近くする。</summary>
    public float RTorso = .10f, RNeck = .085f, RHead = .08f, RFore = .04f, RHind = .06f;
    /// <summary>足の指を別の骨にする（4 本増える）。かかとが上がっても指が床に残る。骨が足りない時は false。</summary>
    public bool Toes = true;

    // ───── 性格 ─────
    public Stride Move = Stride.Gallop; public Maul Attack = Maul.Bite; public Drop Fall = Drop.Side;
    /// <summary>重さ（0 が軽く素早い、1 が重く鈍い）。攻撃で前へ出る長さ（m。0.5 まで）。駆け足で背を曲げる強さ（馬・牛は .3）。</summary>
    public float Weight = .35f, Reach = .42f, Flex = 1;
    public float IdleSec = 3, Cycle = .55f, AttackSec = 1.05f, HurtSec = .5f, DeathSec = 1.5f, Speed = 3.8f, Lift = .16f;
    /// <summary>口を最大に開く角度と、形を作った時に開いていた角度。</summary>
    public float JawMax = 34, JawBind = 0;
    /// <summary>待機の息。1 周に何回か、胸の上下の大きさ（1 で約 1cm。荒い息は 2〜3）。</summary>
    public int Breaths = 2; public float Heave = 1;
    /// <summary>待機の構え。何も書かなければ、まっすぐ立つ。攻撃・食らい・倒れる動きも、ここから始まる。</summary>
    public Action<Posture> Ready;
    public List<Chain> Chains = new();
    /// <summary>攻撃の決めの姿勢を自分で書く。渡されるのは待機の最初の姿勢。長さの単位 U は付け根の高さ。</summary>
    public Func<Posture, List<(float t, Posture a)>> AttackKeys;
    /// <summary>型の姿勢を少しだけ直す。引数は、動きの名前・秒・姿勢。</summary>
    public Action<string, float, Posture> Tune;
    /// <summary>骨を作った後のひと手足し（乗り手・腕など）。引数は、姿勢・動きの名前・0〜1 の時刻・秒。</summary>
    public Action<Pose, string, float, float> Extra;
    /// <summary>脚の付け根の高さ（m）。姿勢の長さは、これの何倍かで書くと、体の大きさが変わっても合う。</summary>
    public float U => (Fore.Hip.Y + Hind.Hip.Y) / 2;

    // ───── 体の割合から関節を決める ─────
    /// <summary>犬・狼・猫・ライオン。high は肩の高さ、length は肩から腰まで、wide は左右の足の間の半分、neck は首の長さ、up は首を起こす角度、head は首の付け根から鼻先まで。</summary>
    public static Quadruped Dog(float high = .8f, float length = .64f, float wide = .115f, float neck = .28f, float up = 40, float head = .28f)
    {
        float h = high / .8f, f = length * .53f, b = -length * .53f; var q = new Quadruped(); Vector3 P(float x, float y, float z) => new(x, y * h, z);
        q.Fore = new(P(wide * .85f, .66f, f - .04f * h), P(wide * .98f, .455f, f - .14f * h), P(wide, .205f, f - .07f * h), P(wide * 1.04f, .035f, f - .02f * h), P(wide * 1.06f, .025f, f + .040f * h));
        q.Hind = new(P(wide * .87f, .66f, b), P(wide * 1.09f, .455f, b + .13f * h), P(wide * 1.04f, .225f, b - .125f * h), P(wide * 1.09f, .035f, b - .06f * h), P(wide * 1.10f, .025f, b + .000f * h));
        q.Pelvis = P(0, .69f, b + .02f * h); q.Chest = P(0, .68f, f - .18f * h); q.Spine = (q.Pelvis + q.Chest) / 2 + P(0, .015f, 0); q.Put(P(0, .72f, f + .04f * h), neck, up, head); q.Radii(h); return q;
    }
    /// <summary>牛・サイ・馬。脚が太くまっすぐで、ひづめで立つ。</summary>
    public static Quadruped Bull(float high = 1.4f, float length = 1.0f, float wide = .22f, float neck = .4f, float up = 15, float head = .5f)
    {
        float h = high / .8f, f = length * .5f, b = -length * .5f; var q = new Quadruped { Toes = false, Flex = .35f, Weight = .8f, Move = Stride.Trot, Attack = Maul.Gore, Cycle = .7f, Lift = .2f }; Vector3 P(float x, float y, float z) => new(x, y * h, z);
        q.Fore = new(P(wide, .60f, f), P(wide * 1.02f, .43f, f - .065f * h), P(wide, .225f, f - .02f * h), P(wide, .06f, f + .015f * h), P(wide, .0f, f + .05f * h));
        q.Hind = new(P(wide * .95f, .62f, b), P(wide * 1.08f, .42f, b + .08f * h), P(wide * 1.02f, .24f, b - .075f * h), P(wide * 1.02f, .06f, b - .04f * h), P(wide * 1.02f, .0f, b - .005f * h));
        q.Pelvis = P(0, .66f, b + .03f * h); q.Chest = P(0, .63f, f - .15f * h); q.Spine = (q.Pelvis + q.Chest) / 2; q.Put(P(0, .67f, f + .08f * h), neck, up, head); q.Radii(h); return q;
    }
    /// <summary>とかげ・わに。ひざを横へ張り、腹が低い。</summary>
    public static Quadruped Lizard(float high = .35f, float length = .7f, float wide = .30f, float neck = .2f, float up = 8, float head = .3f)
    {
        float f = length * .5f, b = -f; var q = new Quadruped { Move = Stride.Crawl, Flex = 0, Cycle = .5f, Fall = Drop.Belly, Lift = .07f, Toes = false }; Leg L(float z, float back) => new(new(wide * .36f, high * .72f, z), new(wide * .80f, high * .80f, z - .10f * wide * back), new(wide * .98f, high * .20f, z + .02f), new(wide * 1.02f, .025f, z + .06f), new(wide * 1.10f, .02f, z + .14f));
        q.Fore = L(f, 1); q.Hind = L(b, -1); q.Pelvis = new(0, high * .72f, b); q.Chest = new(0, high * .72f, f - length * .25f); q.Spine = (q.Pelvis + q.Chest) / 2; q.Put(new(0, high * .76f, f + .08f * length), neck, up, head); q.Radii(high / .8f); q.RTorso = high * .4f; return q;
    }
    void Radii(float h) { RTorso = .10f * h; RNeck = .085f * h; RHead = .08f * h; RFore = .040f * h; RHind = .06f * h; }
    void Put(Vector3 at, float neck, float up, float head) { float a = up * PI / 180; var h = at + new Vector3(0, Sin(a), Cos(a)) * neck; Heads.Clear(); Heads.Add(new("", at, h, h + new Vector3(0, -.2f, .98f) * head, h + new Vector3(0, -.16f, .20f) * head, h + new Vector3(0, -.36f, .85f) * head)); }
    /// <summary>頭を左右に 1 つずつ足す（ケルベロス）。yaw は外へ向ける角度、apart は首の付け根の左右のずれ、lag は噛む時の遅れ（秒）。</summary>
    public void SideHeads(float yaw = 28, float apart = .09f, float back = .04f, float lag = .07f)
    {
        var m = Heads[0]; foreach (int s in new[] { 1, -1 }) { var q = Quaternion.CreateFromAxisAngle(Vector3.UnitY, s * yaw * PI / 180); Vector3 T(Vector3 v) => m.Neck + Vector3.Transform(v - m.Neck, q) + new Vector3(s * apart, 0, -back); Heads.Add(new(s > 0 ? "_l" : "_r", T(m.Neck), T(m.Head), T(m.Nose), T(m.Jaw), T(m.Chin), s > 0 ? lag : lag * 2)); }
    }

    /// <summary>骨を作る。root・pelvis・spine・chest・neck・head・jaw、前脚 arm・fore・paw・claw、後ろ脚 thigh・shin・foot・toe（それぞれ _l と _r）、tail0〜。</summary>
    public Rig Build()
    {
        var r = new Rig(); r.Add("root", null, default); r.Add("pelvis", "root", Pelvis, RTorso); r.Add("spine", "pelvis", Spine, RTorso); r.Add("chest", "spine", Chest, RTorso, Heads[0].Neck); r.B[2].Under = r.B[3].Under = .45f; // 胸の下は、足を伸ばしても胸に付いたまま
        foreach (var h in Heads) { r.Add("neck" + h.Name, "chest", h.Neck, RNeck); if (h.Name != "") r.B[^1].Loose = true; r.Add("head" + h.Name, "neck" + h.Name, h.Head, RHead, h.Nose); r.Add("jaw" + h.Name, "head" + h.Name, h.Jaw, RHead * .45f, h.Chin); }
        foreach (var (l, names, up, rad) in new[] { (Fore, new[] { "arm", "fore", "paw", "claw" }, "chest", RFore), (Hind, new[] { "thigh", "shin", "foot", "toe" }, "pelvis", RHind) }) foreach (int s in new[] { 1, -1 })
            {
                string e = s > 0 ? "_l" : "_r"; Vector3 F(Vector3 v) => v with { X = v.X * s }; r.Add(names[0] + e, up, F(l.Hip), rad * 1.2f); r.B[^1].Loose = true; r.Add(names[1] + e, names[0] + e, F(l.Knee), rad); r.Add(names[2] + e, names[1] + e, F(l.Ankle), rad * .8f, Toes ? null : F(l.Toe)); if (Toes) r.Add(names[3] + e, names[2] + e, F(l.Ball), rad * .8f, F(l.Toe));
            }
        for (int i = 0; i + 1 < Tail.Length; i++) r.Add("tail" + i, i == 0 ? "pelvis" : "tail" + (i - 1), Tail[i], RHind * .6f, i + 2 == Tail.Length ? Tail[i + 1] : null); return r;
    }

    // ───── 形の部品（左だけ。Both で右も作る） ─────
    /// <summary>前脚。ひじの後ろの筋、ひじの骨、手首のふくらみまで入れる。up・mid・low は付け根・前腕・足首の半径。足先は Paw か Hoof で足す。</summary>
    public Shape ForeLeg(float up, float mid, float low)
    {
        var (h, k, a, b, _) = Fore; var back = -Vector3.UnitZ; return Join(low * .8f, Limb(h, k, up, mid * 1.05f), Limb(Vector3.Lerp(h, k, .35f) + back * up * .7f, k + back * mid * .35f, up * .70f, mid * .55f), Limb(k, Vector3.Lerp(k, a, .45f), mid * .95f, mid * .80f), Limb(Vector3.Lerp(k, a, .4f), a, mid * .78f, low), Ball(k + back * mid * .75f + new Vector3(0, mid * .25f, 0), mid * .42f), Egg(a + new Vector3(0, 0, low * .15f), new(low * 1.12f, low * 1.35f, low * 1.12f)), Ball(a + new Vector3(0, -low * .5f, -low * .95f), low * .45f), Limb(a, b, low * .92f, low * .95f));
    }
    /// <summary>後ろ脚。平たいもも、ふくらはぎ、かかとの骨と、そこへ張る筋まで入れる。</summary>
    public Shape HindLeg(float up, float mid, float low)
    {
        var (h, k, a, b, _) = Hind; var m = Vector3.Lerp(h, k, .45f); var line = k - h; var heel = a + new Vector3(0, low * .7f, -low * .8f); float t = Atan2(line.Z, -line.Y) * 180 / PI;
        return Join(low * .8f, Egg(default, new(up * .62f, line.Length() * .62f, up)).Turn(Vector3.UnitX, -t).Move(m + new Vector3(0, 0, -up * .12f)), Limb(m, k, up * .60f, mid * .95f), Limb(k, Vector3.Lerp(k, a, .5f), mid * .92f, mid * .62f), Egg(default, new(mid * .62f, Vector3.Distance(k, a) * .30f, mid * .80f)).Turn(Vector3.UnitX, Atan2(a.Z - k.Z, k.Y - a.Y) * -180 / PI).Move(Vector3.Lerp(k, a, .28f) + new Vector3(0, -mid * .15f, -mid * .45f)), Limb(Vector3.Lerp(k, a, .45f), a, mid * .60f, low * .95f), Limb(Vector3.Lerp(k, a, .35f) + new Vector3(0, 0, -mid * .85f), heel, low * .55f, low * .42f), Ball(heel, low * .62f), Limb(a, b, low * .92f, low * .86f));
    }
    /// <summary>獣の足先。指 4 本と、指の間の溝。w は足先の幅の半分。</summary>
    public static Shape Paw(Leg l, float w)
    {
        var b = l.Ball; float len = l.Toe.Z - b.Z, y = Max(b.Y, w * .55f); var all = new List<Shape> { Egg(new(b.X, y * .80f, b.Z + w * .15f), new(w * .84f, y * .78f, w * .86f)) };
        foreach (var (x, z, s) in Fingers) { var k = new Vector3(b.X + x * w * .85f, y * 1.12f, b.Z + len * (.42f + z)); all.Add(Join(w * .10f, Limb(new(b.X + x * w * .45f, y * 1.05f, b.Z), k, w * .33f * s, w * .34f * s), Limb(k, new(b.X + x * w * 1.05f, w * .30f, b.Z + len * (.98f + z)), w * .34f * s, w * .27f * s))); } return Join(w * .11f, all.ToArray());
    }
    static readonly (float x, float z, float s)[] Fingers = { (-.78f, -.16f, .92f), (-.27f, .06f, 1), (.27f, .06f, 1), (.78f, -.16f, .92f) };
    /// <summary>Paw の指先に付ける爪の場所。b.Claws へ渡す。骨の名前は claw（前）か toe（後ろ）。Toes が false なら paw・foot。</summary>
    public (Vector3 at, Vector3 dir, Vector3 up, float size, string bone)[] Nails(bool fore, float w) { var l = fore ? Fore : Hind; string n = fore ? Toes ? "claw" : "paw" : Toes ? "toe" : "foot"; float len = l.Toe.Z - l.Ball.Z; return new[] { 1, -1 }.SelectMany(s => Fingers.Select(f => (new Vector3((l.Ball.X + f.x * w * 1.05f) * s, w * .36f, l.Ball.Z + len * (.98f + f.z) + w * .16f), new Vector3(f.x * .12f * s, -.42f, 1), Vector3.UnitY, f.s, n + (s > 0 ? "_l" : "_r")))).ToArray(); }
    /// <summary>ひづめ。r は底の半径、high は高さ。cloven で二つに割れる。</summary>
    public static Shape Hoof(Leg l, float r, float high, bool cloven = true) { var c = new Vector3(l.Ball.X, 0, (l.Ball.Z + l.Toe.Z) / 2); var s = Cone(c, c + new Vector3(0, high, -r * .35f), r, r * .74f, r * .10f).And(Box(c + new Vector3(0, high, 0), new(r * 3, high, r * 3), 0)); return cloven ? s.Cut(Box(c + new Vector3(0, high * .4f, r * .75f), new(r * .09f, high, r * .8f), r * .05f), r * .06f) : s; }
    /// <summary>関節に合わせた下書き。これに筋・頭・角を足していく。chest は胸の幅の半分、deep は胸の深さの半分、waist は腰まわりの半径、leg は脚の太さの倍率。足先と頭の細かい形は入らない。</summary>
    public Shape Draft(float chest, float deep, float waist, float leg = 1)
    {
        var c = (Chest + Heads[0].Neck) / 2; float len = Fore.Hip.Z - Hind.Hip.Z; var parts = new List<Shape> { Egg(new(0, c.Y - deep * .12f, Fore.Hip.Z - len * .12f), new(chest, deep, len * .36f)), Egg(new(0, Spine.Y, Spine.Z - len * .04f), new(waist * .92f, waist, len * .40f)), Egg(Pelvis with { Z = Hind.Hip.Z }, new(waist * .98f, waist * .98f, len * .20f)) };
        foreach (var h in Heads) { var from = Vector3.Lerp(Chest, h.Neck, .7f); parts.Add(Limb(from, h.Head, RNeck * 1.25f, RNeck * .85f)); parts.Add(Limb(h.Head, Vector3.Lerp(h.Head, h.Nose, .85f), RHead, RHead * .5f)); parts.Add(Limb(h.Jaw, Vector3.Lerp(h.Jaw, h.Chin, .9f), RHead * .45f, RHead * .25f)); }
        if (Tail.Length > 1) parts.Add(Tube(Tail.Select((v, i) => (v, Mix(RHind * .75f, RHind * .15f, i / (Tail.Length - 1f)))).ToArray())); return Join(RTorso * .5f, parts.ToArray()).Add(Join(RFore * .5f, ForeLeg(RFore * 1.1f * leg, RFore * leg, RFore * .60f * leg), HindLeg(RHind * 1.45f * leg, RHind * .8f * leg, RHind * .42f * leg)).Both(), RFore * .5f);
    }
    /// <summary>毛の流れ：胴は後ろへ、頭は鼻から後ろへ、脚は下へ。Fur や Tufts の flow に渡す。境目が線にならないよう、なめらかに混ぜる。</summary>
    public Vector3 Nap(Vector3 p) => Vector3.Normalize(Vector3.Lerp(new(0, -.38f, -1), new(0, -1, -.12f), Sdf.Smooth(U * .92f, U * .62f, p.Y)));

    // ───── 骨への割り当て ─────
    /// <summary>体の割り当て。部品の Weight へ入れる（b.Add(…).Weight = q.Skin(rig)）。自動の割り当てだと、ひじ・ひざの後ろの皮が引き伸びる。ここでは、わき腹の広い皮で少しずつ受ける。grip は、脚に付いていく皮の広さ（脚の太さの何倍か）。</summary>
    public Func<Vector3, List<(int bone, float w)>> Skin(Rig r, float grip = 5)
    {
        static float D(Vector3 p, Vector3 a, Vector3 b) { var ab = b - a; return Vector3.Distance(p, a + ab * Math.Clamp(Vector3.Dot(p - a, ab) / Max(1e-9f, ab.LengthSquared()), 0, 1)); }
        // 折れ線に沿って、近い方の骨へなめらかに移る
        static void Along(List<(int, float)> l, float w, Vector3 p, Vector3[] at, int[] bone, float soft) { for (int i = 0; i < bone.Length; i++) { float k = i + 1 == bone.Length ? 0 : Sdf.Smooth(-soft, soft, D(p, at[i], at[i + 1]) - D(p, at[i + 1], at[i + 2])); l.Add((bone[i], w * (1 - k))); w *= k; if (w < 1e-4f) return; } }
        // 折りたたんだ脚は、つま先がひざの近くへ戻る。隣どうしの比べ方ではつま先が太ももに引かれるので、全部の節から近い物を選ぶ
        static void Nearest(List<(int, float)> l, float w, Vector3 p, Vector3[] at, int[] bone, float soft) { var d = Enumerable.Range(0, bone.Length).Select(i => D(p, at[i], at[i + 1])).ToArray(); float near = d.Min(); var k = d.Select(x => { float y = Max(0, 1 - (x - near) / (soft * 1.5f)); return y * y; }).ToArray(); float sum = k.Sum(); for (int i = 0; i < k.Length; i++) if (k[i] > 0) l.Add((bone[i], w * k[i] / sum)); }
        int N(string s) => r[s] >= 0 ? r[s] : throw new Exception($"骨 {s} がありません"); int[] back = { N("pelvis"), N("spine"), N("chest") }; var legs = new[] { true, false }.SelectMany(f => new[] { 1, -1 }.Select(s => { var l = f ? Fore : Hind; Vector3 F(Vector3 v) => v with { X = v.X * s }; var at = Toes ? new[] { F(l.Hip), F(l.Knee), F(l.Ankle), F(l.Ball), F(l.Toe) } : new[] { F(l.Hip), F(l.Knee), F(l.Ankle), F(l.Toe) }; return (s, l, at, rad: f ? RFore : RHind, bone: (f ? new[] { "arm", "fore", "paw", "claw" } : new[] { "thigh", "shin", "foot", "toe" }).Take(at.Length - 1).Select(x => N(x + (s > 0 ? "_l" : "_r"))).ToArray()); })).ToArray();
        var heads = Heads.Select(h => (h, bone: new[] { N("neck" + h.Name), N("head" + h.Name) })).ToArray(); var tail = Tail.Length > 1 ? Enumerable.Range(0, Tail.Length - 1).Select(i => N("tail" + i)).ToArray() : null;
        // 尾に属する度合い。先に引いておかないと、垂れた尾が後ろ足に付く
        float Behind(Vector3 p) => tail == null ? 0 : Sdf.Smooth(-RHind * .8f, RHind * 1.4f, Vector3.Dot(p - Tail[0], Vector3.Normalize(Tail[1] - Tail[0]))) * Sdf.Smooth(RHind * 3, RHind * 1.5f, Enumerable.Range(0, tail.Length).Min(i => D(p, Tail[i], Tail[i + 1]))) * Max(Sdf.Smooth(Hind.Hip.X * .8f, Hind.Hip.X * .1f, Abs(p.X)), Hind.Knee.X > Hind.Hip.X * 1.5f ? Sdf.Smooth(RHind, RHind * 3, Vector3.Dot(p - Tail[0], Vector3.Normalize(Tail[1] - Tail[0]))) : 0);
        return p =>
        {
            var o = new List<(int, float)>(); float rest = 1;
            foreach (var (s, l, at, rad, bone) in legs)
            {
                if (p.X * s < 0) continue; float d = 1e9f; for (int i = 0; i + 1 < at.Length; i++) d = Min(d, D(p, at[i], at[i + 1])); float x = Abs(p.X);
                // 横へ張り出す脚（とかげ・蛙）は横の位置で、下へ伸びる脚は高さで、体と脚を分ける
                bool wide = l.Knee.X > l.Hip.X * 1.5f; float k = wide ? Sdf.Smooth(l.Hip.X * .5f, Mix(l.Hip.X, l.Knee.X, .7f), x) : Max(Sdf.Smooth(l.Hip.X * .03f, l.Hip.X, x), Sdf.Smooth(l.Knee.Y - rad * .5f, l.Knee.Y - rad * 2.5f, p.Y)) * Sdf.Smooth(l.Hip.Y + rad * 1.4f, l.Hip.Y - (l.Hip.Y - l.Knee.Y) * 1.3f, p.Y);
                float mate = 1; if (wide) { float e = 1e9f; foreach (var g in legs) if (g.s == s && g.l != l) for (int i = 0; i + 1 < g.at.Length; i++) e = Min(e, D(p, g.at[i], g.at[i + 1])); mate = Sdf.Smooth(-rad * .4f, rad * .4f, e - d); } // 畳んだ後ろ足のつま先は体の真ん中より前へ出るので、近い方の脚に付ける
                k *= mate * Max(Sdf.Smooth(rad * grip, rad * .9f, d), !wide && (p.Z > Spine.Z) != (l.Hip.Z > Spine.Z) ? 0 : wide ? Sdf.Smooth(Mix(l.Hip.X, l.Knee.X, .6f), l.Knee.X, x) : Sdf.Smooth(l.Ankle.Y * 1.2f, l.Ankle.Y * .7f, p.Y)) * (1 - Behind(p)); if (k <= 0) continue; k = Min(k, rest); if (wide) Nearest(o, k, p, at, bone, rad * .8f); else Along(o, k, p, at, bone, rad * .8f); rest -= k;
            }
            if (rest < 1e-3f) return o; float near = heads.Min(h => D(p, h.h.Neck, h.h.Head)), sum = 0; var mine = heads.Select(h => { float x = Max(0, 1 - (D(p, h.h.Neck, h.h.Head) - near) / (RNeck * .8f)); sum += x * x; return x * x; }).ToArray(); float left = rest;
            for (int i = 0; i < heads.Length; i++) { var (h, bone) = heads[i]; var u = Vector3.Normalize(h.Head - h.Neck); float w = rest * mine[i] / sum * Sdf.Smooth(-RNeck * .9f, RNeck * 1.1f, Vector3.Dot(p - h.Neck, u)); if (w < 1e-4f) continue; Along(o, w, p, new[] { h.Neck, h.Head, h.Nose }, bone, RHead * .5f); left -= w; }
            if (tail != null) { float w = left * Behind(p); if (w > 1e-4f) { Along(o, w, p, Tail, tail, RHind * .5f); left -= w; } }
            float a = Sdf.Smooth(-1, 1, (p.Z - Spine.Z) / (Spine.Z - Pelvis.Z) * 1.5f), b = Sdf.Smooth(-1, 1, (p.Z - Chest.Z) / (Chest.Z - Spine.Z) * 1.5f); o.Add((back[0], left * (1 - a))); o.Add((back[1], left * a * (1 - b))); o.Add((back[2], left * a * b)); return o;
        };
    }

    // ───── 姿勢を骨へ ─────
    sealed class Limb4 { public int[] Bone; public int Up; public bool Fore; public float Side, L1, L2; public Leg J; public int[] Foot; }
    Rig rig; Mesh skin; Limb4[] legs; int pelvis, spine, chest; int[] trunk, hull, tail, ears; int[][] own; Vector3 mid; int[] neck, head, jaw;

    static Quaternion E(Vector3 d) => Biped.Euler(d); static Quaternion E(float x, float y, float z) => Biped.Euler(new(x, y, z)); static Quaternion Inv(Quaternion q) => Quaternion.Conjugate(q);
    static Vector3 Nz(Vector3 v, Vector3 or) => v.LengthSquared() > 1e-10f ? Vector3.Normalize(v) : or;
    Vector3 At(int v, (Vector3 p, Quaternion q)[] w) { var (a, b, c, d) = skin.J[v]; var k = skin.Wt[v]; var s = Vector3.Zero; void A(int i, float x) { if (x > 0) s += x * (w[i].p + Vector3.Transform(skin.V[v] - rig.B[i].Pos, w[i].q)); } A(a, k.X); A(b, k.Y); A(c, k.Z); A(d, k.W); return s; }
    (float y, Vector3 at) Low(int[] vs, (Vector3, Quaternion)[] w) { float y = 1e9f; Vector3 at = default; foreach (int v in vs) { var q = At(v, w); if (q.Y < y) { y = q.Y; at = q; } } return (y, at); }

    /// <summary>step は歩きの足の動き（無ければ空）。heads は頭ごとの姿勢（首・頭・口だけを使う）。</summary>
    Pose Solve(Posture a, Posture[] heads, (Vector3 off, float heel, float curl)[] step)
    {
        var p = new Pose(rig); float limp = Math.Clamp(a.Limp, 0, 1); var turn = E(a.Turn);
        // 背骨：腰と胸を逆へ回して曲げ、胴の真ん中が動かないように置き直す
        Quaternion qp = turn * E(-a.Arch / 2, -a.Side / 2, 0), qs = turn, qc = turn * E(a.Arch / 2, a.Side / 2, 0); p.R[pelvis] = Quaternion.Normalize(qp); p.R[spine] = Quaternion.Normalize(Inv(qp) * qs); p.R[chest] = Quaternion.Normalize(Inv(qs) * qc);
        Vector3 On(int b, Vector3 rest, (Vector3 p, Quaternion q)[] w) => w[b].p + Vector3.Transform(rest - rig.B[b].Pos, w[b].q); { var w0 = p.World(); var m = (On(pelvis, Hind.Hip with { X = 0 }, w0) + On(chest, Fore.Hip with { X = 0 }, w0)) / 2; p.T[pelvis] = mid + a.Move - m; }
        // 首：胴が前後左右に傾いても、頭は前を見続ける
        for (int i = 0; i < neck.Length; i++) { var h = heads[i]; float keep = .75f * (1 - limp), side = MathF.Sign(rig.B[neck[i]].Pos.X); p.R[neck[i]] = E(h.Neck + new Vector3(-(a.Turn.X + a.Arch / 2) * keep, -(a.Turn.Y + a.Side / 2) * keep, side * 14 * limp)); p.R[head[i]] = E(h.Head); if (jaw[i] >= 0) p.R[jaw[i]] = E(h.Jaw * JawMax - JawBind, 0, 0); }
        if (tail.Length > 0) for (int i = 0; i < tail.Length; i++) p.R[tail[i]] = E(a.Tail / tail.Length, 0, 0); foreach (int e in ears) p.R[e] = E(-a.Ear, 0, 0);
        // 胴を床へ。力が抜けたら床に寝かせ、立っている間は、もぐった時だけ持ち上げる
        { float y = Low(trunk, p.World()).y; if (y < 0 || limp > 0) p.T[0].Y = y < 0 ? -y : -y * limp; }
        void Feet() { var w = p.World(); for (int i = 0; i < 4; i++) Place(p, w, a, i, step?[i] ?? default, limp); }
        Feet(); if (limp > 0) { var w1 = p.World(); float y = Low(hull, w1).y; p.T[0].Y -= y * limp; Feet(); } // 脚の付け根も含めて、もう一度床に合わせる
        for (int i = 0; i < neck.Length; i++) { float slack = Math.Clamp(heads[i].Limp, 0, 1); Rest(p, neck[i], own[neck[i]], slack, .010f); Rest(p, head[i], jaw[i] >= 0 ? own[head[i]].Concat(own[jaw[i]]).ToArray() : own[head[i]], slack, 0); } // 体の高さが決まってから付ける。先に付けると、脚の分だけ持ち上げた時に浮く
        var w = p.World(); float low = 0; foreach (var vs in own) if (vs.Length > 0 && !rig.B[skin.J[vs[0]].a].Hang) low = Min(low, Low(vs, w).y); if (low < -.016f) p.T[0].Y += -low - .014f; return p; // 倒れた体が毛先やトゲだけで浮かないよう、1.6cm までは沈ませる
    }
    /// <summary>骨の先。首には先が無いので、次の骨（頭）の場所を使う。</summary>
    Vector3 Far(int b) => rig.B[b].Tip ?? rig.B.Find(x => x.Parent == b)?.Pos ?? rig.B[b].Pos;
    /// <summary>倒れる動きの首と頭を、前後のこまでならす。床に当たる点が入れ替わる時の、1 こまだけの跳ねを消す。</summary>
    void Ease(Pose[] fr)
    {
        foreach (int b in neck.Concat(head)) for (int pass = 0; pass < 3; pass++) { var old = fr.Select(x => x.R[b]).ToArray(); for (int i = 1; i + 1 < fr.Length; i++) fr[i].R[b] = Quaternion.Slerp(old[i], Quaternion.Slerp(old[i - 1], old[i + 1], .5f), .5f); }
        var tips = neck.Concat(head).SelectMany(b => own[b]).ToArray(); foreach (var p in fr) { float y = Low(tips, p.World()).y; if (y < -.016f) p.T[0].Y += -y - .014f; }
    }
    /// <summary>首や頭を、力の抜け具合（slack）だけ床へ近づける。体より遅れて抜けると、頭だけ後から落ちて見える。38 度より深くは折らない（首の皮が伸びる）。付け根に近い点は数えない。そこが床に触れると、少し上げるために大きく回り、1 こまだけ頭が跳ねる。</summary>
    void Rest(Pose p, int b, int[] vs, float slack, float sink) { if (slack > 0) { var d = Far(b) - rig.B[b].Pos; vs = vs.Where(v => Vector3.Dot(skin.V[v] - rig.B[b].Pos, d) > .35f * d.LengthSquared()).ToArray(); var held = p.R[b]; Settle(p, b, vs, 1, sink); float turn = 2 * Acos(Min(1, Abs(Quaternion.Dot(held, p.R[b])))) * 180 / PI; p.R[b] = Quaternion.Slerp(held, p.R[b], slack * Min(1, 38 / Max(turn, 1))); } Settle(p, b, vs, 0, sink * slack); }
    /// <summary>首や頭を、付け根で回して床の上へ出す。down が 1 なら、浮いている時も床に付くまで垂らす。</summary>
    void Settle(Pose p, int b, int[] vs, float down, float sink = 0)
    {
        if (vs.Length == 0) return; var far = Far(b);
        for (int it = 0; it < 20; it++) { var w = p.World(); var (y, at) = Low(vs, w); y += sink; if (y > -.001f && (down <= 0 || y < .004f)) return; var tip = w[b].p + Vector3.Transform(far - rig.B[b].Pos, w[b].q); var o = (y > 0 ? tip : at) - w[b].p; if (y > 0 && o.Y < -.85f * o.Length()) return; var flat = o with { Y = 0 }; float l = flat.Length(); if (l < .02f) return; float a = Math.Clamp(-y / l, -.12f, .35f) * (y > 0 ? down : 1.05f); var up = w[rig.B[b].Parent].q; p.R[b] = Quaternion.Normalize(Inv(up) * Quaternion.CreateFromAxisAngle(Vector3.Cross(flat / l, Vector3.UnitY), a) * w[b].q); }
    }
    void Place(Pose p, (Vector3 p, Quaternion q)[] w, Posture a, int i, (Vector3 off, float heel, float curl) s, float limp)
    {
        var l = legs[i]; var j = l.J; var (pp, pq) = w[l.Up]; var hip = pp + Vector3.Transform(j.Hip - rig.B[l.Up].Pos, pq); float free = Math.Clamp(l.Fore ? a.FreeF : a.FreeH, 0, 1), heel = a.Heel(i) + s.heel, curl = Max(s.curl, free); Vector3 pin = Toes ? j.Ball : j.Toe, rel = pin - j.Hip;
        var to = Vector3.Lerp(pin, hip + Vector3.Transform(rel, Quaternion.Slerp(Quaternion.Identity, pq, .6f)), free) + a.Paw(i) + s.off; if (limp < .5f) to.Y = Max(to.Y, pin.Y);
        if (limp > 0) // 投げ出した脚。胴に付いたまま、先が床へ垂れる。上になった脚は少し前へずらし、下の脚と重ねない
        {
            float roll = a.Turn.Z, over = Fall == Drop.Side ? (l.Side * roll > 0 ? 1 : -1) : 0; var r = rel; if (Fall == Drop.Belly) { r = new(l.Side * Max(Abs(rel.X) * 1.5f, U * .62f), rel.Y * .3f, rel.Z + (l.Fore ? .30f : -.40f) * U); } else if (Fall == Drop.Back) r = new(rel.X * 1.5f, rel.Y * (l.Fore ? .58f : .66f), rel.Z + (l.Fore ? .06f : -.10f) * U); else r += new Vector3(0, U * .06f, (over * .08f + (l.Fore ? .08f : -.10f)) * U);
            if (over > 0 && !l.Fore) r += new Vector3(0, .20f, .10f) * U; /* 上になった後ろ脚は、付け根へ引き寄せる。伸びきったままだと、突っ張って宙に浮く */ var loose = hip + Vector3.Transform(r, pq) + a.Paw(i); if (Fall != Drop.Back) loose.Y = Mix(loose.Y, pin.Y * .8f + (over > 0 && l.Fore ? .02f : 0), over > 0 && !l.Fore ? 1 : .92f); to = Vector3.Lerp(to, loose, limp);
        }
        // 前脚は、肩甲骨ごと前後にすべる。横倒しでは、脚の付け根が体の重みで内へ沈む（沈まないと、張り出した腰と肩で胴が浮く）
        var slide = new Vector3(Fall == Drop.Side ? -j.Hip.X * (l.Side * a.Turn.Z > 0 ? .42f : .85f) * limp : 0, 0, l.Fore ? Math.Clamp(Vector3.Dot(to - hip - Vector3.Transform(rel, pq), Vector3.Transform(Vector3.UnitZ, pq)) * .22f, -.07f * U, .09f * U) : 0); hip += Vector3.Transform(slide, pq); p.T[l.Bone[0]] = slide;
        var fq = Quaternion.Slerp(Quaternion.Identity, pq, Max(limp, free * .6f)); var ab = j.Ankle - pin; var bend = j.Knee - j.Hip; var line = Vector3.Normalize(j.Ankle - j.Hip); bend = Nz(bend - line * Vector3.Dot(bend, line), Vector3.UnitZ);
        // 前脚のひじは、体の前後の面の中で後ろへ曲げ、外への開きを 15 度までにする。基準の向きを回すだけだと、脚を深く畳んだ時に、ひじが真横へ張り出す
        static (Vector3 back, Vector3 side) Plane(Vector3 u, Vector3 x) => (Nz(Vector3.Cross(x, u), -Vector3.UnitZ), Nz(x - u * Vector3.Dot(x, u), x)); var rest = Plane(line, Vector3.UnitX); float splay = Math.Clamp(Atan2(Vector3.Dot(bend, rest.side), Vector3.Dot(bend, rest.back)), -.26f, .26f); bool tuck = l.Fore && Abs(j.Knee.X) < Abs(j.Hip.X) * 1.5f;
        Vector3 Elbow(Vector3 ank) { if (!tuck) return Vector3.Transform(bend, pq); var (back, side) = Plane(Nz(ank - hip, -Vector3.UnitY), Vector3.Transform(Vector3.UnitX, pq)); return back * Cos(splay) + side * Sin(splay); }
        for (int it = 0; it < 3; it++)
        {
            float h = Stretch(hip, to, ab, fq, heel, (l.L1 + l.L2) * .975f); var foot = Quaternion.Normalize(fq * E(h, 0, 0)); var ank = to + Vector3.Transform(ab, foot);
            var (q1, q2, _, _) = Biped.Two(j.Hip, j.Knee, j.Ankle, hip, ank, Elbow(ank)); if (limp > 0) foot = Quaternion.Slerp(foot, q2, limp * .6f); // 力の抜けた足首は、すねの向きへ流れる
            p.R[l.Bone[0]] = Quaternion.Normalize(Inv(pq) * q1); p.R[l.Bone[1]] = Quaternion.Normalize(Inv(q1) * q2); p.R[l.Bone[2]] = Quaternion.Normalize(Inv(q2) * foot); if (Toes) p.R[l.Bone[3]] = Quaternion.Normalize(Inv(foot) * Quaternion.Slerp(fq, Quaternion.Normalize(foot * E(14, 0, 0)), Max(curl, limp)));
            float y = Low(l.Foot, p.World()).y; if (y > -.002f) break; to.Y += -y;
        }
    }
    /// <summary>脚が届かない時に、かかとを起こす（または倒す）角度を返す。後ろへ伸びた脚はかかとが上がり、前へ伸びた脚は指先が出る。</summary>
    static float Stretch(Vector3 hip, Vector3 to, Vector3 ab, Quaternion fq, float heel, float max)
    {
        float D(float h) => Vector3.Distance(hip, to + Vector3.Transform(ab, fq * E(h, 0, 0))); if (D(heel) <= max) return heel; float dir = D(heel + 1) < D(heel) ? 1 : -1, far = dir > 0 ? 70 : 40, best = heel, bd = D(heel);
        for (int i = 1; i <= 14; i++) { float h = heel + dir * far * i / 14, d = D(h); if (d <= max) { float a = h - dir * far / 14, b = h; for (int k = 0; k < 8; k++) { float m = (a + b) / 2; if (D(m) <= max) b = m; else a = m; } return b; } if (d < bd) { bd = d; best = h; } } return best;
    }
    static float Mix(float a, float b, float k) => a + (b - a) * k;

    // ───── 歩き ─────
    /// <summary>1 歩の中の足の位置。床に付いている間は、進む速さで真っすぐ後ろへ流す。u が 0 で着地。</summary>
    (Vector3 off, float heel, float curl) Step(float u, float duty, float span, float ahead, float lift, bool fore)
    {
        u -= Floor(u); if (u < duty) { float k = u / duty; return (new(0, 0, span * (.5f - k) + ahead), 28 * Sdf.Smooth(.55f, 1, k), .0f); }
        float g = (u - duty) / (1 - duty), v = -span * (1 - duty) / duty, g2 = g * g, g3 = g2 * g, z = -.5f * span * (2 * g3 - 3 * g2 + 1) + v * (g3 - 2 * g2 + g) + .5f * span * (3 * g2 - 2 * g3) + v * (g3 - g2);
        float y = lift * Pow(Sin(PI * Pow(g, .85f)), 1.15f), h = 28 + (fore ? 58 : 34) * Sdf.Smooth(0, .35f, g) - (fore ? 86 : 62) * Sdf.Smooth(.35f, .92f, g); return (new(0, y, z + ahead), h, Sdf.Smooth(0, .15f, g) * Sdf.Smooth(1, .75f, g));
    }
    float M => .7f + .5f * Weight;
    (Posture, (Vector3, float, float)[]) Walk(float t)
    {
        float ph = t / Cycle, w = 2 * PI * ph, u = U, L = u * .92f, duty = Math.Clamp(L / (Speed * Cycle), .2f, .70f), span = Min(Speed * Cycle * duty, u * 1.05f); var a = new Posture { Jaw = .35f }; float C(float at, int n = 1) => Cos(2 * PI * n * (ph - at));
        // 着地の順番：左前・右前・左後ろ・右後ろ
        float[] land = Move switch { Stride.Gallop => new[] { .46f, .58f, 0, .11f }, Stride.Amble => new[] { .25f, .75f, 0, .5f }, Stride.Hop => new[] { .60f, .63f, 0, 0 }, _ => new[] { 0f, .5f, .5f, 0 } }; float hop = Move == Stride.Hop ? 1 : 0; if (hop > 0) duty = Min(duty, .34f);
        switch (Move)
        {
            case Stride.Gallop: // 後ろ足が前へ来る時に背を丸め、けった時に伸ばす。前が浮く→前へ落ちる、の順に胴が揺れる
                a.Arch = (6 + 30 * C(-.02f)) * Flex; a.Turn = new(-1 + 8.5f * Sin(2 * PI * (ph - .47f)), 0, 3 * C(.3f)); a.Move = new(0, (-.10f + .035f * C(-.05f) + .030f * C(-.05f, 2)) * u, .03f * u * Sin(w)); a.Neck = new(8 - 9 * C(.62f), 0, 0); a.Head = new(-2 + 5 * C(.68f), 0, 0); a.Tail = 14 + 14 * C(.35f); a.Ear = 22 + 8 * C(.1f); break;
            case Stride.Hop: a.Arch = 14 * C(-.05f) * Flex; a.Turn = new(-12 * C(.27f), 0, 0); a.Move = new(0, (-.10f + .24f * Max(0, C(.42f)) - .05f * C(0, 2)) * u, 0); a.Neck = new(-4 * C(.3f), 0, 0); break;
            case Stride.Crawl: a.Side = 26 * Sin(w + .5f); a.Turn = new(0, -5 * Sin(w + .5f), 3 * Cos(w)); a.Move = new(.05f * u * Cos(w), (-.04f + .03f * C(.1f, 2)) * u, 0); a.Neck = new(0, 6 * Sin(w), 0); break;
            default: a.Arch = 5 * C(.1f, 2) * Flex; a.Side = 4 * Sin(w); a.Turn = new(1 + 2.5f * C(.2f, 2), 2.5f * Sin(w), 3 * C(.05f)); a.Move = new(.02f * u * C(0) * M, (-.06f + .035f * M * C(.32f, 2)) * u, 0); a.Neck = new(4 + 5 * C(.25f, 2) * M, -2 * Sin(w), 0); a.Head = new(-3 * C(.32f, 2), 0, 0); break;
        }
        Tune?.Invoke("Walk", t, a); var s = new (Vector3, float, float)[4]; for (int i = 0; i < 4; i++) { bool f = i < 2; s[i] = Step(ph - land[i], duty, span, (f ? .05f : Move == Stride.Gallop ? .10f : 0) * u, Lift * u * (f ? 1 : .9f), f); if (Move == Stride.Hop) s[i].Item1.Y += Max(0, a.Move.Y) * .8f; } return (a, s);
    }

    // ───── 待機・攻撃・食らい・倒れる ─────
    Posture Idle(float t)
    {
        float w = 2 * PI * t / IdleSec, u = U, br = Sin(Breaths * w + .4f) * Heave, sl = Sin(w - .3f); var a = new Posture { Jaw = .10f }; Ready?.Invoke(a); // 息は 1 周に Breaths 回。頭と体の揺れは 1 回にして、そろわないようにする
        a.Move += new Vector3(.018f * u * sl * M, (.011f * br - .006f * sl) * u, .010f * u * Sin(w + 1)); a.Turn += new Vector3(.8f * br, 1.3f * sl, 1.3f * sl); a.Arch += 2.2f * br; a.Side += 2.5f * Sin(w - .6f); a.Neck += new Vector3(1.8f * Sin(Breaths * w - .3f) * Heave, 4.5f * Sin(w - .9f), 0); a.Head += new Vector3(1.6f * Sin(Breaths * w - .9f), 5 * Sin(w - 1.3f), 2.5f * Sin(w + .8f)); a.Jaw += .05f + .05f * Sin(Breaths * w); a.Ear += 6 * Pow(Max(0, Sin(w + 2)), 6); Tune?.Invoke("Idle", t, a); return a;
    }
    List<(float, Posture)> Strikes(Posture o)
    {
        float u = U, r = Reach; var k = new List<(float, Posture)> { (0, o) };
        // z 前後（Reach の何倍か）、y 上下（U の何倍か）、x 胴のおじぎ、arch 背の丸め、n 首、hd 頭、jaw 口
        void K(float t, float z, float y, float x, float arch, Vector3 n, Vector3 hd, float jaw, Action<Posture> f = null) => k.Add((t, o.With(a => { a.Move += new Vector3(0, y * u, z * r); a.Turn += new Vector3(x, 0, 0); a.Arch += arch; a.Neck += n; a.Head += hd; a.Jaw = jaw; a.Ear += 25 * Math.Clamp(t / .2f, 0, 1) * Math.Clamp((AttackSec - t) / .3f, 0, 1); f?.Invoke(a); })));
        void Go(Posture a, int i, float x, float y, float z, float heel = 0) { var q = a.Paw(i); a.Paw(i, q.X + x * u, q.Y + y * u, q.Z + z, a.Heel(i) + heel); } static Vector3 V(float x, float y = 0, float z = 0) => new(x, y, z);
        switch (Attack)
        {
            case Maul.Pounce:
                K(.10f, -.16f, -.07f, 1, 8, V(-8), V(3), .5f); K(.20f, -.30f, -.13f, -5, 14, V(-13), V(4), .8f, a => { Go(a, 0, 0, .03f, -.08f, 12); Go(a, 1, 0, .02f, -.04f, 8); });
                K(.27f, .28f, .17f, -34, -14, V(-2), V(-2), 1, a => { a.FreeF = .5f; Go(a, 0, 0, .40f, r * .50f, 40); Go(a, 1, 0, .33f, r * .40f, 36); Go(a, 2, 0, 0, 0, 50); Go(a, 3, 0, 0, 0, 50); });
                K(.335f, .88f, .15f, -9, -20, V(10, 12, 8), V(-6, 4, 6), 1.05f, a => { a.FreeF = .3f; a.FreeH = .55f; Go(a, 0, .02f, .16f, r * 1.05f, 6); Go(a, 1, -.02f, .10f, r * .95f, 6); Go(a, 2, 0, .16f, -.10f * u, 60); Go(a, 3, 0, .12f, -.04f * u, 60); a.Tail += 24; });
                K(.395f, 1.10f, -.05f, 0, -2, V(34, -18, -18), V(-4, -12, -14), .75f, a => { Go(a, 0, .02f, 0, r * 1.12f); Go(a, 1, -.02f, 0, r * 1.0f); Go(a, 2, 0, .12f, r * .40f, 40); Go(a, 3, 0, .05f, r * .45f, 34); a.Side += -8; a.Turn += new Vector3(0, 3, -4); });
                K(.49f, 1.02f, -.06f, 0, 9, V(26, 20, 18), V(-4, 14, 16), .6f, a => { Go(a, 0, .02f, 0, r * 1.12f); Go(a, 1, -.02f, 0, r * 1.0f); Go(a, 2, 0, 0, r * .85f, 6); Go(a, 3, 0, 0, r * .75f, 8); a.Side += 9; a.Turn += new Vector3(0, -3, 5); });
                K(.57f, .92f, -.05f, 0, 7, V(12, -12, -10), V(-2, -8, -8), .5f, a => { Go(a, 0, .02f, 0, r * 1.1f); Go(a, 1, -.02f, 0, r * .98f); Go(a, 2, 0, 0, r * .85f); Go(a, 3, 0, 0, r * .75f); a.Side += -5; });
                K(.70f, .55f, -.05f, -5, 9, V(2, 3, 0), V(0), .4f, a => { Go(a, 0, 0, .06f, r * .72f, 22); Go(a, 1, 0, .04f, r * .60f, 18); Go(a, 2, 0, 0, r * .8f); Go(a, 3, 0, 0, r * .7f); });
                K(.82f, .15f, -.05f, 1, 5, V(0), V(0), .3f, a => { Go(a, 0, 0, 0, r * .10f); Go(a, 1, 0, 0, 0); Go(a, 2, 0, .07f, r * .35f, 20); Go(a, 3, 0, .04f, r * .22f, 15); }); break;
            case Maul.Claw:
                K(.10f, -.20f, -.03f, -4, 4, V(-4), V(2), .5f, a => Go(a, 1, 0, .12f, 0, 40)); K(.20f, -.30f, .0f, -14, 2, V(2, -8), V(6), .85f, a => { Go(a, 1, -.10f, .62f, u * .02f, 60); a.Turn += new Vector3(0, -12, -6); });
                K(.28f, .1f, .05f, -16, 0, V(4, -4), V(6), 1, a => { Go(a, 1, -.12f, .80f, u * .40f, 25); a.Turn += new Vector3(0, -10, -6); }); K(.35f, .9f, -.04f, 4, 4, V(6, 6), V(0), .9f, a => { Go(a, 1, .18f, .22f, r + u * .42f, 0); Go(a, 0, 0, 0, r * .8f); a.Turn += new Vector3(0, 14, 5); }); K(.43f, 1, -.10f, 9, 6, V(4, 10), V(-4), .7f, a => { Go(a, 1, .24f, 0, r + u * .18f); Go(a, 0, 0, 0, r * .8f); a.Turn += new Vector3(0, 18, 6); });
                K(.56f, .8f, -.07f, 5, 5, V(0, 6), V(0), .5f, a => { Go(a, 1, .16f, 0, r + u * .10f); Go(a, 0, 0, 0, r * .8f); a.Turn += new Vector3(0, 11, 3); }); K(.80f, .2f, -.02f, 0, 2, V(0), V(0), .3f, a => { Go(a, 1, 0, .05f, r * .3f, 20); Go(a, 0, 0, 0, r * .2f); }); break;
            case Maul.Gore:
                K(.10f, -.18f, -.04f, 2, 5, V(10), V(4), .1f); K(.20f, -.34f, -.07f, 5, 9, V(17), V(9), .1f, a => Go(a, 1, 0, .05f, -.04f, 25)); K(.28f, .35f, -.06f, 9, -4, V(26), V(10), .15f, a => { Go(a, 0, 0, .10f, r * .7f, 20); Go(a, 1, 0, .06f, r * .5f, 20); Go(a, 2, 0, 0, 0, 20); Go(a, 3, 0, 0, 0, 20); });
                K(.35f, 1.05f, -.03f, 2, -8, V(6), V(-6), .4f, a => { Go(a, 0, 0, 0, r * 1.1f); Go(a, 1, 0, .02f, r * .95f); Go(a, 2, 0, 0, r * .1f, 35); Go(a, 3, 0, .02f, r * .25f, 35); }); K(.42f, 1, .04f, -10, -6, V(-22, 6, 6), V(-20), .6f, a => { Go(a, 0, 0, 0, r * 1.1f); Go(a, 1, 0, 0, r * .95f); Go(a, 2, 0, 0, r * .3f, 15); Go(a, 3, 0, 0, r * .45f, 15); }); K(.56f, .8f, -.03f, -3, 2, V(-8, 3, 3), V(-6), .4f, a => { Go(a, 0, 0, 0, r); Go(a, 1, 0, 0, r * .9f); Go(a, 2, 0, 0, r * .3f); Go(a, 3, 0, 0, r * .45f); });
                K(.80f, .2f, -.02f, 1, 1, V(0), V(0), .2f, a => { Go(a, 0, 0, .05f, r * .3f, 15); Go(a, 1, 0, 0, r * .1f); Go(a, 2, 0, 0, r * .1f); Go(a, 3, 0, .03f, r * .1f); }); break;
            case Maul.Stomp:
                K(.10f, -.12f, -.07f, -2, 9, V(-4), V(4), .3f); K(.20f, -.15f, .04f, -18, 2, V(-2), V(8), .7f, a => { a.FreeF = .7f; Go(a, 0, 0, .10f, .05f * u, 40); Go(a, 1, 0, .16f, .08f * u, 45); }); K(.29f, .25f, .20f, -38, -8, V(6), V(14), 1, a => { a.FreeF = 1; Go(a, 0, 0, .22f, .14f * u, 45); Go(a, 1, 0, .30f, .18f * u, 40); }); K(.37f, .9f, -.04f, 2, 4, V(14), V(0), .8f, a => { Go(a, 0, 0, 0, r + .10f * u); Go(a, 1, 0, 0, r + .16f * u); });
                K(.44f, .95f, -.14f, 8, 8, V(18), V(-6), .5f, a => { Go(a, 0, 0, 0, r + .10f * u); Go(a, 1, 0, 0, r + .16f * u); }); K(.58f, .8f, -.05f, 2, 3, V(4), V(0), .4f, a => { Go(a, 0, 0, 0, r + .06f * u); Go(a, 1, 0, 0, r + .10f * u); }); K(.80f, .2f, -.02f, 0, 1, V(0), V(0), .2f, a => { Go(a, 0, 0, .06f, r * .4f, 20); Go(a, 1, 0, 0, r * .15f); }); break;
            case Maul.Spit:
                K(.10f, -.14f, -.05f, -3, 5, V(-8), V(4), .2f); K(.20f, -.28f, -.08f, -7, 9, V(-17), V(9), .35f); K(.28f, .1f, -.02f, -2, 0, V(-4), V(0), .9f); K(.34f, .55f, -.05f, 5, -4, V(16), V(-10), 1.15f); K(.50f, .50f, -.06f, 5, -3, V(14, 3), V(-9), 1.1f); K(.62f, .35f, -.04f, 2, 1, V(5), V(-3), .5f); K(.82f, .1f, -.01f, 0, 0, V(0), V(0), .2f); break;
            default:
                K(.10f, -.20f, -.06f, 0, 6, V(-9), V(4), .5f); K(.20f, -.42f, -.10f, -4, 11, V(-15), V(6), .95f, a => Go(a, 0, 0, .03f, .02f, 15)); K(.27f, .30f, .02f, -7, -6, V(2), V(0), 1.15f, a => { Go(a, 0, 0, .16f, r * .7f, 30); Go(a, 1, 0, .06f, r * .4f, 25); Go(a, 2, 0, 0, 0, 20); Go(a, 3, 0, 0, 0, 20); });
                K(.34f, 1, -.05f, 5, -8, V(18), V(-8), 1.1f, a => { Go(a, 0, 0, 0, r * 1.2f); Go(a, 1, 0, 0, r * .8f); Go(a, 2, 0, 0, 0, 45); Go(a, 3, 0, .02f, r * .2f, 45); }); K(.39f, 1.05f, -.08f, 8, -3, V(24), V(-4), .05f, a => { Go(a, 0, 0, 0, r * 1.2f); Go(a, 1, 0, 0, r * .8f); Go(a, 2, 0, 0, r * .05f, 42); Go(a, 3, 0, 0, r * .4f, 20); });
                K(.47f, .95f, -.07f, 5, 2, V(15, 13, 6), V(2, 9, 8), .08f, a => { Go(a, 0, 0, 0, r * 1.2f); Go(a, 1, 0, 0, r * .8f); Go(a, 2, 0, 0, r * .1f, 30); Go(a, 3, 0, 0, r * .4f); }); K(.55f, .85f, -.05f, 3, 3, V(8, -9, -5), V(-2, -8, -6), .1f, a => { Go(a, 0, 0, 0, r * 1.2f); Go(a, 1, 0, 0, r * .8f); Go(a, 2, 0, 0, r * .1f, 20); Go(a, 3, 0, 0, r * .4f); });
                K(.80f, .2f, -.02f, 0, 2, V(0), V(0), .3f, a => { Go(a, 0, 0, .06f, r * .4f, 20); Go(a, 1, 0, 0, r * .2f); Go(a, 3, 0, 0, r * .1f); }); break;
        }
        k = k.Select(x => (x.Item1 <= .6f ? x.Item1 : .6f + (x.Item1 - .6f) * (AttackSec - .6f) / .4f, x.Item2)).ToList(); k.Add((AttackSec, o)); return k;
    }
    List<(float, Posture)> Hurts(Posture o)
    {
        float p = 1.15f - .4f * Weight, u = U, T = HurtSec / .5f; var k = new List<(float, Posture)> { (0, o) };
        // a は体、n は首、lag は遅れて振れる尾と耳。step は踏み直した足のずれ（0〜1）で、fore・hind はその足を上げる高さ。右の前足は体の下へ引き、右の後ろ足は後ろへ踏みこらえる
        void K(float t, float a, float n, float lag, float step, float fore, float hind) => k.Add((t * T, o.With(x => { x.Move += new Vector3(-.12f, -.06f * Max(0, a), -.21f) * a * p * u; x.Turn += new Vector3(-10, 10, 8) * a * p; x.Arch += -10 * a; x.Side += 16 * a * p; x.Neck += new Vector3(-17, 17, 4) * n * p; x.Head += new Vector3(-16, 13, 12) * n * p; x.Jaw += .85f * Max(0, a); x.Ear += 38 * Max(0, lag); x.Tail += -26 * lag; var q = x.Paw(1); x.Paw(1, q.X + .03f * u * step, q.Y + fore * u, q.Z - .20f * u * step, 45 * fore / .08f); q = x.Paw(3); x.Paw(3, q.X - .08f * u * step, q.Y + hind * u, q.Z - .20f * u * step, x.Heel(3) + 30 * hind / .08f); })));
        K(.033f, .70f, .55f, .05f, .30f, .05f, .07f); K(.080f, 1, 1.10f, .50f, .85f, .08f, .06f); K(.14f, .80f, .92f, 1, 1, 0, 0); K(.24f, .30f, .36f, .65f, 1, 0, 0); K(.33f, -.20f, -.20f, -.10f, .55f, .05f, .06f); K(.42f, -.05f, -.06f, -.15f, 0, 0, 0); k.Add((HurtSec, o)); return k;
    }
    List<(float, Posture)> Deaths(Posture o)
    {
        float s = DeathSec / 1.5f, u = U; var k = new List<(float, Posture)> { (0, o) }; void K(float t, float x, float y, float z, Vector3 turn, float limp, Action<Posture> f = null) => k.Add((t * s, o.With(a => { a.Move = o.Move * (1 - limp) + new Vector3(x, y, z) * u; a.Turn = o.Turn * (1 - limp) * .4f + turn; a.Limp = limp; a.Arch = o.Arch * (1 - limp); for (int i = 0; i < 4; i++) { var q = o.Paw(i) * (1 - limp); a.Paw(i, q.X, q.Y, q.Z); } a.Tail = o.Tail * (1 - limp); a.Ear = o.Ear + (48 - o.Ear) * limp; f?.Invoke(a); })));
        void Bow(Posture a, float n, float side, float jaw) { a.Neck = new(n, side, 0); a.Head = new(n * .4f, side * .7f, 0); a.Jaw = jaw; }
        K(.08f, -.03f, -.02f, -.12f, new(-8, 6, 5), 0, a => { Bow(a, -16, 10, 1); a.Arch -= 8; });
        if (Fall == Drop.Belly) { K(.30f, 0, -.25f, 0, new(8, 3, 4), .25f, a => Bow(a, 10, 4, .5f)); K(.52f, .03f, -.7f, .05f, new(2, 6, 3), 1, a => { Bow(a, 14, 10, .4f); a.Side = 14; }); K(.62f, .03f, -.68f, .05f, new(-2, 7, 0), 1, a => { Bow(a, 2, 12, .5f); a.Side = 16; }); K(.80f, .03f, -.7f, .05f, new(0, 8, 2), 1, a => { Bow(a, 10, 14, .45f); a.Side = 20; }); }
        else
        {
            float end = Fall == Drop.Back ? 172 : 86; // 前足が折れて前へつんのめり、横へ倒れ、軽くはねて、後ろ足を一度けって止まる
            K(.28f, .02f, -.26f, .06f, new(12, 4, 6), .12f, a => { Bow(a, 18, 6, .6f); a.Arch += 8; var f = a.Paw(0); a.Paw(0, f.X, f.Y, f.Z - .16f * u, 50); f = a.Paw(1); a.Paw(1, f.X, f.Y, f.Z - .22f * u, 60); }); K(.44f, -.10f, -.44f, .10f, new(12, 8, end * .42f), .55f, a => { Bow(a, 10, 4, .6f); a.Arch = 8; }); K(.58f, -.26f, -.6f, .10f, new(2, 11, end * .98f), 1, a => { Bow(a, 4, -6, .7f); a.Arch = 4; a.Side = 8; }); K(.66f, -.28f, -.57f, .10f, new(-6, 12, end * .93f), .92f, a => { Bow(a, -6, 4, .6f); a.Arch = 0; a.Side = 14; });
            K(.76f, -.28f, -.6f, .10f, new(-3, 12, end), 1, a => { Bow(a, 0, 8, .5f); a.Arch = 4; a.Side = 16; }); K(.92f, -.28f, -.6f, .10f, new(-3, 12, end), 1, a => { Bow(a, -2, 9, .55f); a.Arch = 9; a.Side = 16; a.Paw(2, 0, .03f * u, .20f * u); a.Paw(3, 0, 0, .10f * u); }); K(1.04f, -.28f, -.6f, .10f, new(-3, 12, end), 1, a => { Bow(a, -8, 8, .5f); a.Arch = -5; a.Side = 16; a.Paw(2, 0, .02f * u, -.16f * u); a.Paw(3, 0, 0, -.06f * u); });
        }
        var z = k[^1].Item2; k.Add((1.24f * s, z.With(a => { if (Fall != Drop.Belly) { a.Arch = 0; for (int i = 2; i < 4; i++) a.Paw(i, 0, 0, 0); } a.Jaw = .42f; }))); k.Add((DeathSec, k[^1].Item2)); return k;
    }

    /// <summary>5 つの動きを作る。Builder.Make の最後へ渡す。</summary>
    public List<Clip> Clips(string name, Rig r, Mesh mesh)
    {
        if (Enum.TryParse<Maul>(Environment.GetEnvironmentVariable("MF_MAUL"), out var ma)) Attack = ma; if (Enum.TryParse<Stride>(Environment.GetEnvironmentVariable("MF_STRIDE"), out var st)) Move = st; if (Enum.TryParse<Drop>(Environment.GetEnvironmentVariable("MF_DROP"), out var dr)) Fall = dr; // 型だけ変えて見比べる時に使う
        rig = r; skin = mesh; var solid = Dynamics.Solid(r, mesh, Chains); int Must(string n) => r[n] >= 0 ? r[n] : throw new Exception($"Quadruped: 骨「{n}」がありません"); pelvis = Must("pelvis"); spine = Must("spine"); chest = Must("chest"); mid = (Hind.Hip with { X = 0 } + Fore.Hip with { X = 0 }) / 2;
        var by = Enumerable.Range(0, mesh.V.Count).Where(v => solid[v]).GroupBy(v => mesh.J[v].a).ToDictionary(g => g.Key, g => g.ToArray()); own = Enumerable.Range(0, r.B.Count).Select(i => by.GetValueOrDefault(i, Array.Empty<int>())).ToArray(); trunk = own[pelvis].Concat(own[spine]).Concat(own[chest]).ToArray();
        neck = Heads.Select(h => Must("neck" + h.Name)).ToArray(); head = Heads.Select(h => Must("head" + h.Name)).ToArray(); jaw = Heads.Select(h => r["jaw" + h.Name]).ToArray(); int[] Named(string s) => Enumerable.Range(0, r.B.Count).Where(i => r.B[i].Name.StartsWith(s)).ToArray(); tail = Named("tail"); ears = Named("ear");
        legs = Enumerable.Range(0, 4).Select(i => { bool f = i < 2; int s = i % 2 == 0 ? 1 : -1; var l = f ? Fore : Hind; Vector3 F(Vector3 v) => v with { X = v.X * s }; var n = (f ? new[] { "arm", "fore", "paw", "claw" } : new[] { "thigh", "shin", "foot", "toe" }).Take(Toes ? 4 : 3).Select(x => Must(x + (s > 0 ? "_l" : "_r"))).ToArray(); return new Limb4 { Bone = n, Up = f ? chest : pelvis, Fore = f, Side = s, J = new(F(l.Hip), F(l.Knee), F(l.Ankle), F(l.Ball), F(l.Toe)), L1 = Vector3.Distance(l.Hip, l.Knee), L2 = Vector3.Distance(l.Knee, l.Ankle), Foot = n.Skip(1).SelectMany(b => own[b]).ToArray() }; }).ToArray();
        hull = trunk.Concat(legs.SelectMany(l => own[l.Bone[0]])).ToArray(); var start = Idle(0); Posture Of(float[] v) => new() { V = v };
        Clip Make(string n, float sec, bool loop, Func<float, Posture> body, Func<float, int, Posture> heads, Func<float, (Vector3, float, float)[]> step = null) { int c = (int)Round(sec * 30); var fr = new Pose[c + 1]; Parallel.For(0, c + 1, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, i => { float t = loop && i == c ? 0 : i * sec / c; fr[i] = Solve(body(t), Enumerable.Range(0, Heads.Count).Select(h => heads(t, h)).ToArray(), step?.Invoke(t)); }); if (n == "Death") Ease(fr); for (int i = 0; i <= c; i++) Extra?.Invoke(fr[i], n, loop && i == c ? 0 : i / (float)c, i / 30f); return new Clip { Name = $"AS_{name}_{n}", Frames = fr.ToList() }; }
        // 首と頭は、体より少し遅れて動く。頭がいくつもある時は、頭ごとに Lag だけさらに遅らせる
        Clip Keys(string n, float sec, List<(float t, Posture a)> k)
        {
            if (Tune != null) k = k.Select((x, i) => i == 0 || i == k.Count - 1 && n != "Death" ? x : (x.t, x.a.With(a => Tune(n, x.t, a)))).ToList(); var tr = Track.Of(k.Select(x => (x.t, x.a.V))); float Late(float t, float d) => Max(0, t - d * Math.Clamp((sec - t) / .2f, 0, 1) * Math.Clamp(t / .1f, 0, 1));
            return Make(n, sec, false, t => Of(tr(t)), (t, h) => { float lag = Heads[h].Lag + (n == "Death" ? .045f * Sdf.Smooth(.3f, .5f, t) : 0), q = n == "Hurt" ? .5f : 1; var v = (float[])tr(Late(t, .018f * q + lag)).Clone(); Array.Copy(tr(Late(t, .034f * q + lag)), 11, v, 11, 3); return Of(v); });
        }
        var all = new List<Clip> { Make("Idle", IdleSec, true, Idle, (t, h) => h == 0 ? Idle(t) : Mixed(start, Idle(t + IdleSec * .37f * h), Idle(IdleSec * .37f * h))), Make("Walk", Cycle, true, t => Walk(t).Item1, (t, h) => Walk(t + Cycle * .12f * h).Item1, t => Walk(t).Item2), Keys("Attack", AttackSec, AttackKeys?.Invoke(start) ?? Strikes(start)), Keys("Hurt", HurtSec, Hurts(start)), Keys("Death", DeathSec, Deaths(start)) };
        if (Chains.Count > 0) new Dynamics(r, mesh).Run(all, Chains); return all;
        // 横の頭の待機は、時間をずらした動きを、最初の姿勢が全部の頭でそろう形へ直す
        static Posture Mixed(Posture o, Posture now, Posture first) => new() { V = o.V.Select((x, i) => x + now.V[i] - first.V[i]).ToArray() };
    }
}

/// <summary>見本：角のある重い獣（ひづめ・突き上げ）。</summary>
public static class KitBull
{
    public static Creature Make(int size)
    {
        var q = Quadruped.Bull(1.3f, 1.0f, .23f); q.JawBind = 6; q.Tail = new Vector3[] { new(0, 1.12f, -.60f), new(0, .95f, -.74f), new(0, .72f, -.78f), new(0, .50f, -.78f) }; q.Chains.Add(Chain.Tail("tail*", .6f, 10)); q.Ready = a => { a.Neck = new(10, 0, 0); a.Paw(0, 0, 0, .10f); a.Paw(3, 0, 0, .08f); }; var rig = q.Build(); var b = new Builder("KitBull", rig, 12000); var h = q.Heads[0];
        var body = q.Draft(.24f, .32f, .21f).Add(Egg(new(0, 1.17f, .34f), new(.16f, .19f, .30f)), .10f).Add(Join(0, Quadruped.Hoof(q.Fore, .078f, .10f), Quadruped.Hoof(q.Hind, .072f, .10f)).Both(), .010f); // 肩のこぶとひづめ
        b.Add("body", body, Stuffs.Fur(new(.30f, .20f, .13f), new(.10f, .07f, .05f), q.Nap, .012f, .06f)).Weight = q.Skin(rig); b.Add("horn", Horn(h.Head + new Vector3(.08f, .06f, .05f), h.Head + new Vector3(.34f, .04f, .12f), h.Head + new Vector3(.30f, .26f, .34f), .045f).Both(), Stuffs.Bone(new(.75f, .68f, .52f), new(.35f, .24f, .15f)), "head"); foreach (float x in new[] { -.085f, .085f }) b.Eye("eye", h.Head + new Vector3(x, .035f, .15f), .022f, new(x * 9, 0, 1), new(.7f, .25f, .05f), "head");
        return b.Make(size, (r, m) => q.Clips("KitBull", r, m));
    }
}
/// <summary>見本：頭が三つの獣。頭ごとに少し遅れて噛む。</summary>
public static class KitTriple
{
    public static Creature Make(int size)
    {
        var q = Quadruped.Dog(1.05f, .85f, .19f, .34f, 35, .36f); q.Toes = false; q.Weight = .5f; q.SideHeads(30, .10f); q.Tail = new Vector3[] { new(0, .95f, -.55f), new(0, .98f, -.75f), new(0, 1.10f, -.92f) }; q.Chains.Add(Chain.Tail("tail*", .4f, 8)); q.Ready = a => { a.Turn = new(5, 0, 0); a.Move = new(0, -.04f, 0); a.Paw(0, 0, 0, .12f); a.Paw(3, 0, 0, .06f); }; var rig = q.Build(); var b = new Builder("KitTriple", rig, 13000);
        var body = q.Draft(.19f, .24f, .14f).Add(Join(.015f, Quadruped.Paw(q.Fore, .058f), Quadruped.Paw(q.Hind, .054f)).Both(), .02f); b.Add("body", body, Stuffs.Fur(new(.24f, .22f, .22f), new(.08f, .07f, .07f), q.Nap, .008f, .05f)).Weight = q.Skin(rig); foreach (var h in q.Heads) foreach (int s in new[] { 1, -1 }) { var f = Vector3.Normalize(h.Nose - h.Head); var x = Vector3.Normalize(Vector3.Cross(Vector3.UnitY, f)) * s; b.Eye("eye", h.Head + f * .10f + x * .062f + new Vector3(0, .045f, 0), .017f, f + x * .5f, new(.9f, .3f, .05f), "head" + h.Name, glow: .5f); }
        return b.Make(size, (r, m) => q.Clips("KitTriple", r, m));
    }
}
/// <summary>見本：腹の低い大とかげ。胴をくねらせて這い、腹ばいに死ぬ。</summary>
public static class KitLizard
{
    public static Creature Make(int size)
    {
        var q = Quadruped.Lizard(.42f, .80f, .32f, .16f, 6, .34f); q.Tail = new Vector3[] { new(0, .29f, -.50f), new(0, .22f, -.78f), new(0, .14f, -1.06f), new(0, .07f, -1.34f), new(0, .05f, -1.60f) }; q.Chains.Add(Chain.Tail("tail*", .5f, 12)); var rig = q.Build(); var b = new Builder("KitLizard", rig, 10000);
        var body = q.Draft(.17f, .125f, .12f, 1.7f).Add(Join(.015f, Quadruped.Paw(q.Fore, .045f), Quadruped.Paw(q.Hind, .045f)).Both(), .02f); b.Add("body", body, Stuffs.Scales(new(.28f, .36f, .20f), new(.08f, .10f, .06f), q.Nap, .024f)).Weight = q.Skin(rig); foreach (float x in new[] { -.05f, .05f }) b.Eye("eye", q.Heads[0].Head + new Vector3(x, .030f, .07f), .016f, new(x * 20, .2f, .6f), new(.8f, .5f, .1f), "head", slit: true);
        return b.Make(size, (r, m) => q.Clips("KitLizard", r, m));
    }
}

/// <summary>見本：背に翼のある獣。翼の骨は Build の後に胸へ足し、Chain.Wings に渡す。</summary>
public static class KitWinged
{
    public static Creature Make(int size)
    {
        var q = Quadruped.Dog(1.1f, .85f, .17f, .36f, 48, .32f); q.Toes = false; q.Weight = .5f; q.Attack = Maul.Claw; q.Tail = new Vector3[] { new(0, 1.0f, -.55f), new(0, .86f, -.78f), new(0, .74f, -1.0f) }; q.Chains.Add(Chain.Tail("tail*", .5f, 8)); q.Chains.Add(Chain.Wings("wing*_l", 14)); q.Chains.Add(Chain.Wings("wing*_r", 14)); var rig = q.Build();
        var at = new Vector3(.09f, 1.08f, .20f); var span = Vector3.Normalize(new Vector3(.74f, .60f, -.30f)); foreach (int s in new[] { 1, -1 }) for (int i = 0; i < 3; i++) { Vector3 W(float k) { var v = at + span * k; return v with { X = v.X * s }; } string e = s > 0 ? "_l" : "_r"; rig.Add("wing" + i + e, i == 0 ? "chest" : "wing" + (i - 1) + e, W(i * .32f), .05f, W(i * .32f + .32f)); }
        foreach (var x in rig.B) if (x.Name.StartsWith("wing")) x.Loose = true; var b = new Builder("KitWinged", rig, 13000);
        b.Add("body", q.Draft(.17f, .22f, .14f).Add(Join(.015f, Quadruped.Paw(q.Fore, .056f), Quadruped.Paw(q.Hind, .052f)).Both(), .02f), Stuffs.Fur(new(.42f, .30f, .16f), new(.14f, .09f, .05f), q.Nap, .008f, .05f)).Weight = q.Skin(rig);
        var wing = Plate(Shape.Smooth(new(0, 0), new(.45f, -.05f), new(.95f, .04f), new(.90f, .22f), new(.60f, .42f), new(.25f, .44f), new(.0f, .22f)), .016f, .004f).Turn(Vector3.UnitX, -90).Turn(Vector3.UnitZ, 39).Turn(Vector3.UnitY, 17).Move(at);
        b.Add("wing_l", wing, Stuffs.Fur(new(.50f, .42f, .30f), new(.20f, .14f, .08f), _ => new(.5f, .3f, -1), .012f, .08f), "wing*_l"); b.Add("wing_r", wing.Flip(), Stuffs.Fur(new(.50f, .42f, .30f), new(.20f, .14f, .08f), _ => new(-.5f, .3f, -1), .012f, .08f), "wing*_r");
        return b.Make(size, (r, m) => q.Clips("KitWinged", r, m));
    }
}
