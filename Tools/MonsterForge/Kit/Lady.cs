using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>能面のように整った、細い目の女の顔。Folk の頭は骨ばった男の顔なので、それとは別に作る。名札は "eye"（目のふち）と "lip"（唇）。</summary>
public static class LadyFace
{
    /// <summary>at は頭の真ん中、k は頭の高さ（m）。目は中で足し、顔の形を返す。slant は目じりの上がり（度）、big は目の大きさの倍率。</summary>
    public static Shape Lady(this Builder b, Vector3 at, float k, string bone, Vector3 iris, Vector3 white, float glow = .6f, float slant = 15, float big = 1, float smile = .016f)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = Join(.11f, Egg(V(0, .12f, -.06f), V(.330f, .385f, .40f)), Egg(V(0, -.10f, .055f), V(.262f, .350f, .300f)), Egg(V(0, -.385f, .205f), V(.075f, .060f, .080f))).Add(Egg(V(.145f, -.060f, .205f), V(.095f, .085f, .105f)).Both(), .09f);
        s = s.Add(Rod((V(.050f, .092f, .325f), .022f), (V(.135f, .118f, .300f), .024f), (V(.225f, .108f, .215f), .018f)).Both(), .06f); // なだらかな眉の山
        s = s.Add(Rod((V(0, .070f, .330f), .020f), (V(0, -.030f, .372f), .020f), (V(0, -.108f, .408f), .026f)).Add(Ball(V(.026f, -.120f, .372f), .019f).Both(), .018f), .030f).Cut(Egg(V(.016f, -.142f, .392f), V(.008f, .010f, .014f)).Both(), .006f);
        foreach (int q in new[] { 1, -1 })
        {
            var p = s.Front(.128f * q, .010f); s = s.Cut(Egg(p + V(0, .004f, .040f), V(.090f, .048f, .046f)).Turn(Vector3.UnitZ, slant * q, p), .035f); p = s.Front(.128f * q, .010f);
            Vector3 W(float x, float y, float z) => V(x * q, y, z); Shape Slit(float g, float z) => Join(.004f, Rod((W(-.074f, -.012f, z), .003f), (W(-.040f, .000f, z), .015f * g), (W(0, .006f, z), .020f * g), (W(.040f, .006f, z - .008f), .015f * g), (W(.082f, .010f, z - .026f), .002f))).Turn(Vector3.UnitZ, slant * q).Move(p);
            var lid = Rod((W(-.070f, .008f, .002f), .008f), (W(-.030f, .030f, .004f), .012f), (W(.020f, .034f, .0f), .012f), (W(.085f, .020f, -.022f), .006f)).Turn(Vector3.UnitZ, slant * q).Move(p); s = s.Add(lid, .012f).Cut(Slit(big, .0f).Stretch(V(1, 1, 2.2f), p).Tag("eye"), .004f);
            var o = at + (p + V(-.004f * q, .003f, 0)) * k; b.Add("eye", Slit(big * 1.25f, -.016f).Size(k).Move(at), new Stuff { Paint = u => { float r = new Vector2(u.P.X - o.X, u.P.Y - o.Y).Length() / k; float i = Step(.0215f, .0185f, r); return new(Mix(Mix(white, iris * (.7f + .5f * Step(.006f, .02f, r)), i), V(.004f, .002f, .006f), Max(Step(.0085f, .0065f, r), .7f * Step(.0185f, .0205f, r) * Step(.0235f, .0215f, r))), .08f, 1, .8f, glow * i * Step(.0065f, .0085f, r)); } }, bone, 0, 1.5f).Max = 200;
        }
        var u0 = s.Front(0, -.226f); var u1 = s.Front(.030f, -.219f); var u2 = s.Front(.092f, -.226f + smile); var l0 = s.Front(0, -.252f); var l2 = s.Front(.072f, -.240f + smile * .6f); Vector3 In(Vector3 v, float d) => v - V(0, 0, d);
        var lips = Join(.007f, Rod((In(u0, .007f), .0105f), (In(u1, .006f), .0145f), (In(u2, .006f), .0035f)).Both(), Rod((In(l0, .006f), .0175f), (In(s.Front(.035f, -.249f), .007f), .0145f), (In(l2, .006f), .004f)).Both()).Tag("lip"); s = s.Add(lips, .006f);
        s = s.Cut(Rod((s.Front(0, -.2385f), .0032f), (s.Front(.045f, -.2355f + smile * .35f), .0028f), (s.Front(.098f, -.231f + smile * 1.15f), .0010f)).Both().Tag("seam"), .003f); return s.Size(k).Move(at);
    }
    /// <summary>白い肌と色のある唇。shadow は目の周りとくぼみの色。</summary>
    public static Stuff LadySkin(this Vector3 skin, Vector3 shadow, Vector3 lip, float k, float lids = .7f) => new() { Height = s => .0006f * k * s.Noise(.02f * k), Paint = s => { float l = Step(.004f * k, -.001f * k, s.Dist("lip")), e = s.Near("eye", .018f * k); var c = Mix(skin * (.97f + .04f * s.Noise(.15f * k)), shadow, Math.Clamp(lids * e + .55f * (1 - s.Ao), 0, 1)); c = Mix(c, lip, l); c = Mix(c, lip * .15f, s.Near("seam", .004f * k)); return new(c, Mix(.34f, .16f, l), 1, .6f, 0) { Soft = .5f }; } };
}
