using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>獣の頭の部品（犬・とかげ）。上の頭の形を返すので、体へ Add で溶かす。あご・歯・舌・目・耳は、ここで部品として足す。at は頭の骨の場所、turn は顔の向き、k は鼻先までの長さ（m）、n は骨の名前の後ろ（"_l" など）、open は形を作る時に口を開けておく角度（型の JawBind へ同じ数を渡す）。</summary>
public static class Maws
{
    public static Stuff Wet(Vector3 a, Vector3 b) => new() { Height = s => .001f * s.Noise(.006f), Paint = s => new(Mix(a, b, .25f + .5f * s.Fbm(.03f) + s.Cav * .7f + (1 - s.Ao) * .6f), .24f, 1, .6f) };
    static readonly Vector3 Ivory = new(.80f, .74f, .56f);
    sealed record Spot3(Vector3 At, Quaternion Q, float K) { public Vector3 P(Vector3 v) => At + Vector3.Transform(v * K, Q); public Vector3 D(Vector3 v) => Vector3.Transform(v, Q); public Shape S(Shape s) => s.Size(K).Spin(Q).Move(At); }
    static void Rows(Builder b, Spot3 h, string n, float open, Vector3 hinge, int count, float back, float front, float wide, float tip, float yUp, float yLow, float len, float fang, Vector3? color = null)
    {
        // 歯の並びは、前が丸い V の字。u は -1〜1
        Vector3 L(float t, float y, float w) { float u = 2 * t - 1, a = Abs(u), z = front - (front - back) * Pow(a, 1.35f); return new(Sign(u) * Mix(tip, wide, a) * w * Step(0, .12f, a), y, z); } var jaw = Quaternion.CreateFromAxisAngle(Vector3.UnitX, open * PI / 180); Vector3 J(Vector3 v) => hinge + Vector3.Transform(v - hinge, jaw);
        float Big(float t) { float a = Abs(2 * t - 1); return a is > .16f and < .40f ? fang : a < .16f ? .6f : 1 - .35f * a; }
        b.Teeth("teeth" + n, count, t => h.P(L(t, yUp, 1)), t => h.D(new((2 * t - 1) * .12f, -1, .05f)), t => h.D(new(2 * t - 1, 0, .6f)), len * h.K, len * .24f * h.K, "head" + n, Big, color ?? Ivory, -.10f); b.Teeth("teeth_low" + n, count - 2, t => h.P(J(L(t, yLow, .90f) - new Vector3(0, 0, .025f))), t => h.D(Vector3.Transform(new((2 * t - 1) * .12f, 1, .05f), jaw)), t => h.D(new(2 * t - 1, 0, .6f)), len * .85f * h.K, len * .21f * h.K, Jaw(b, n), Big, color ?? Ivory, -.10f);
    }
    /// <summary>犬・狼の頭。coat は体と同じ毛。鼻・まぶた・口の中の色は中で付ける。ears が false なら耳を付けない。</summary>
    public static Shape Hound(this Builder b, Vector3 at, Quaternion turn, float k, string n, Stuff coat, float open, Vector3 iris, float glow = 0, bool ears = true, Vector3? inEar = null, Vector3? teeth = null)
    {
        var h = new Spot3(at, turn, k); static Vector3 V(float x, float y, float z) => new(x, y, z);
        var skull = Join(.08f, Egg(V(0, .10f, .12f), V(.27f, .245f, .35f)), Limb(V(0, .06f, .42f), V(0, .005f, .88f), .165f, .110f), Tube((V(0, .20f, .20f), .10f), (V(0, .12f, .45f), .095f), (V(0, .06f, .78f), .080f)), Egg(V(.21f, -.03f, .18f), V(.115f, .19f, .23f)).Both(), Limb(V(.15f, -.055f, .40f), V(.075f, -.075f, .86f), .080f, .066f).Both());
        skull = skull.Add(Join(.04f, Tube((V(.05f, .155f, .52f), .028f), (V(.11f, .215f, .43f), .048f), (V(.19f, .235f, .32f), .050f), (V(.25f, .20f, .19f), .028f))).Both(), .08f).Cut(Limb(V(0, .37f, .13f), V(0, .28f, .42f), .018f, .004f), .05f);
        var eye = V(.150f, .150f, .375f); skull = skull.Cut(Egg(eye + V(.035f, 0, .035f), V(.050f, .034f, .052f)).Both().Tag("eye" + n), .02f); var roof = Limb(V(0, -.21f, .30f), V(0, -.165f, .92f), .105f, .058f).Tag("mouth" + n); skull = skull.Cut(roof, .03f);
        var hinge = V(0, -.115f, .22f); var jaw = Join(.05f, Limb(V(.15f, -.165f, .20f), V(.070f, -.205f, .74f), .085f, .054f).Both(), Egg(V(0, -.205f, .78f), V(.082f, .058f, .082f)), Limb(V(0, -.245f, .25f), V(0, -.235f, .74f), .09f, .05f)).Cut(Limb(V(0, -.10f, .22f), V(0, -.135f, .80f), .095f, .045f).Tag("mouth" + n), .025f); Shape Drop(Shape s) => s.Turn(Vector3.UnitX, open, hinge);
        var skin = Lined(coat, h, n); b.Add("jaw" + n, h.S(Drop(jaw)), skin, Jaw(b, n), 0, 1.2f); b.Add("tongue" + n, h.S(Drop(Join(.04f, Limb(V(0, -.180f, .28f), V(0, -.155f, .58f), .070f, .062f), Limb(V(0, -.155f, .58f), V(0, -.175f, .74f), .062f, .044f)).Stretch(new(1, .5f, 1), V(0, -.17f, 0)))), Wet(new(.58f, .20f, .19f), new(.28f, .07f, .08f)), Jaw(b, n)).Max = 260;
        b.Add("nose" + n, h.S(Join(.025f, Box(V(0, .055f, .955f), V(.060f, .034f, .050f), .03f), Egg(V(.040f, .035f, .965f), V(.034f, .034f, .038f)).Both()).Cut(Egg(V(.040f, .030f, 1.0f), V(.016f, .013f, .026f)).Both(), .008f)), Wet(new(.05f, .045f, .05f), new(.02f, .02f, .02f)), "head" + n).Max = 260;
        foreach (int s in new[] { 1, -1 })
        {
            b.Eye("eye" + n, h.P(eye with { X = eye.X * s } + V(-.004f * s, 0, -.008f)), .052f * k, h.D(V(.62f * s, .05f, 1)), iris, "head" + n, .62f, glow: glow, white: new(.34f, .16f, .10f)).Max = 170; if (!ears) continue;
            var line = Smooth(new(-.125f, 0), new(-.110f, .20f), new(-.020f, .47f), new(.020f, .47f), new(.105f, .22f), new(.130f, 0), new(0, -.05f)); var ear = Plate(line, .030f, .012f, q => -7f * q.X * q.X + .14f * q.Y * q.Y, .010f).Place(V(.175f * s, .235f, -.02f), V(.42f * s, 1, -.42f), Vector3.Normalize(V(1.0f * s, .25f, 1))); var inside = inEar ?? new Vector3(.20f, .13f, .11f); var face = h.D(Vector3.Normalize(V(1.0f * s, .25f, 1))); var root = h.P(V(.175f * s, .235f, -.02f));
            string bone = b.Rig["ear" + n + (s > 0 ? "_l" : "_r")] >= 0 ? "ear" + n + (s > 0 ? "_l" : "_r") : "head" + n; b.Add("ear" + n, h.S(ear), coat.Also(null, (q, t) => { t.Color = Mix(t.Color, inside, .85f * Step(.2f, .5f, Vector3.Dot(q.N, face)) * Step(.05f, .13f, Vector3.Distance(q.P, root) / k)); return t; }), bone).Max = 260;
        }
        Rows(b, h, n, open, hinge, 14, .40f, .88f, .125f, .075f, -.115f, -.165f, .085f, 1.95f, teeth); return h.S(skull);
    }
    /// <summary>口のふちを黒く、中を赤くした皮。体の質感にも同じ物を渡すと、頭の継ぎ目が出ない。</summary>
    static Stuff Lined(Stuff coat, Spot3 h, string n) => Mouthed(coat, h.K, n);
    /// <summary>体の質感に、口の中の赤・黒いくちびる・まぶたの線を足す。n は頭の骨の名前の後ろ（複数可）、k は頭の長さ。</summary>
    public static Stuff Mouthed(this Stuff coat, float k, params string[] n) => Mouthed(coat, k, new(.30f, .075f, .07f), new(.028f, .020f, .022f), 0, n);
    public static Stuff Mouthed(this Stuff coat, float k, Vector3 flesh, Vector3 lip, float glow, params string[] n) => coat.Also(null, (s, t) =>
    {
        float m = 0, r = 0, e = 0; foreach (var x in n) { m = Max(m, s.Near("mouth" + x, .012f * k)); r = Max(r, Step(.25f, .7f, s.Near("mouth" + x, .055f * k))); e = Max(e, s.Near("eye" + x, .02f * k)); }
        t.Color = Mix(t.Color, Mix(flesh, flesh * .3f, .3f + (1 - s.Ao) + .5f * s.Noise(.02f)), m); t.Color = Mix(t.Color, lip, Max(r * (1 - m) * .9f, e * .85f)); t.Rough = Mix(t.Rough, .28f, m); t.Glow = Max(t.Glow, glow * m * (.4f + .6f * (1 - s.Ao))); return t;
    });
    /// <summary>あごの骨。無ければ（骨の数を減らしたい敵は）頭に付ける。口は open の角度のまま開いている。</summary>
    static string Jaw(Builder b, string n) => b.Rig["jaw" + n] >= 0 ? "jaw" + n : "head" + n;
    /// <summary>とかげ・竜・蛇の頭。平たく、口が頭の後ろまで裂ける。wide は幅の倍率。horn が true なら後ろ向きの角を 2 本付ける。</summary>
    public static Shape Drake(this Builder b, Vector3 at, Quaternion turn, float k, string n, Stuff hide, float open, Vector3 iris, float glow = 0, float wide = 1, int teeth = 20, float fang = 1.7f, bool fork = false, Vector3? tongue = null)
    {
        var h = new Spot3(at, turn, k); static Vector3 V(float x, float y, float z) => new(x, y, z); Shape W(Shape s) => wide == 1 ? s : s.Stretch(new(wide, 1, 1));
        var skull = Join(.07f, Egg(V(0, .06f, .10f), V(.25f, .185f, .32f)), Limb(V(0, .050f, .32f), V(0, .005f, .87f), .150f, .095f), Limb(V(.12f, .0f, .28f), V(.055f, -.012f, .86f), .095f, .070f).Both(), Egg(V(.19f, -.02f, .08f), V(.100f, .15f, .22f)).Both()); skull = skull.Add(Tube((V(.055f, .125f, .56f), .025f), (V(.120f, .185f, .40f), .050f), (V(.165f, .200f, .24f), .056f), (V(.185f, .165f, .08f), .030f)).Both(), .06f).Add(Egg(V(.050f, .065f, .88f), V(.036f, .032f, .048f)).Both(), .03f).Cut(Egg(V(.060f, .080f, .925f), V(.012f, .010f, .022f)).Both(), .01f);
        var eye = V(.155f, .115f, .345f); skull = skull.Cut(Egg(eye + V(.03f, 0, .02f), V(.045f, .036f, .060f)).Both().Tag("eye" + n), .015f); skull = skull.Cut(Join(.03f, Limb(V(0, -.155f, .06f), V(0, -.105f, .95f), .135f, .055f), Limb(V(.09f, -.155f, .06f), V(.03f, -.115f, .90f), .09f, .045f).Both()).Tag("mouth" + n), .02f);
        var hinge = V(0, -.075f, .04f); var jaw = Join(.05f, Limb(V(.150f, -.130f, .04f), V(.055f, -.145f, .82f), .085f, .050f).Both(), Limb(V(0, -.175f, .06f), V(0, -.165f, .82f), .110f, .055f)).Cut(Join(.03f, Limb(V(0, -.045f, .08f), V(0, -.090f, .90f), .105f, .045f), Limb(V(.08f, -.05f, .08f), V(.03f, -.090f, .84f), .075f, .035f).Both()).Tag("mouth" + n), .02f); Shape Drop(Shape s) => s.Turn(Vector3.UnitX, open, hinge);
        b.Add("jaw" + n, h.S(W(Drop(jaw))), hide, Jaw(b, n), 0, 1.2f); var red = tongue ?? new Vector3(.55f, .14f, .13f); var lick = fork ? Tube((V(0, -.10f, .15f), .038f), (V(0, -.09f, .55f), .032f), (V(0, -.075f, .80f), .024f)).Add(Horn(V(0, -.075f, .78f), V(.025f, -.07f, .92f), V(.075f, -.055f, 1.04f), .021f, .6f).Both(), .01f) : Join(.04f, Limb(V(0, -.13f, .12f), V(0, -.10f, .55f), .085f, .070f), Limb(V(0, -.10f, .55f), V(0, -.125f, .76f), .070f, .040f)); b.Add("tongue" + n, h.S(Drop(lick.Stretch(new(1, .55f, 1), V(0, -.10f, 0)))), Wet(red, red * .4f), Jaw(b, n)).Max = 260;
        foreach (int s in new[] { 1, -1 }) b.Eye("eye" + n, h.P(V((eye.X - .012f) * s * wide, eye.Y, eye.Z)), .050f * k, h.D(V(1.0f * s, .16f, .75f)), iris, "head" + n, .75f, slit: true, glow: glow, white: iris * .5f).Max = 170;
        Rows(b, h, n, open, hinge, teeth, .16f, .90f, .175f * wide, .070f * wide, -.040f, -.115f, .062f, fang); return h.S(W(skull));
    }
}
