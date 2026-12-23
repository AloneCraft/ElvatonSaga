using System.Numerics;
using static System.MathF;

namespace MonsterForge;

public static partial class Edda
{
    public const float Cx = -.022f;                     // 顔の中心の x
    static readonly Vector3 Crown = new(Cx, .572f, .042f);
    /// <summary>元絵の画素を、顔の高さを基準にした位置（x, y）へ直す。</summary>
    public static Vector2 FromImage(float px, float py) => new(Cx + (px - 510) * .000945f, .506f - (py - 428) * .000945f);

    /// <summary>髪全体のふくらみ。真ん中の分け目で少しへこみ、下へ行くほど左右へ広がる。</summary>
    public static float HairHull(Vector3 p)
    {
        float x = Abs(p.X - Cx), top = Sdf.Ell(new(x, p.Y, p.Z), new(.050f, .578f, .038f), new(.118f, .200f, .186f)), mid = Sdf.Ell(p, new(Cx, .400f, -.035f), new(.248f, .275f, .188f)), low = Sdf.Ell(p, new(Cx, .215f, -.050f), new(.292f, .200f, .178f));
        return Sdf.SMin(Sdf.SMin(top, mid, .10f), low, .10f);
    }
    /// <summary>顔が見える窓の半分の幅。この内側には髪を入れない。</summary>
    static float Window(float y) { if (y > .642f) return 0; float t = (y - .44f) / .202f; return t > 0 ? .121f * Sqrt(Max(0, 1 - t * t * t)) : .121f + (.44f - y) * .10f; }
    static bool InWindow(Vector3 p, float pad = 0) => p.Z > .005f && Abs(p.X - Cx) < Window(p.Y) + pad;

    /// <summary>髪の下に敷く暗い下地。隙間から向こうが透けるのを防ぐ。</summary>
    public static Mesh UnderHair()
    {
        float F(Vector3 p)
        {
            float h = HairHull(p) + .017f; float w = Window(p.Y) + .006f; float win = Max(Abs(p.X - Cx) - w, .02f - p.Z); if (p.Y > .642f) win = Max(win, 1f * (p.Y - .642f));
            h = Sdf.SMax(h, -win, .03f); return Sdf.SMax(h, .33f - p.Y - Sdf.Smooth(.02f, -.12f, p.Z) * .11f + .035f * Sin(Atan2(p.X - Cx, p.Z) * 13 + 2 * Sin(p.X * 40)), .03f) + .004f * Sdf.Fbm(new(p.X * 40, p.Y * 9, p.Z * 40), 3);
        }
        var m = Sdf.Surface(F, new(-.34f, .10f, -.32f), new(.30f, .84f, .28f), .012f); m.Name = "UnderHair"; m.Mat = new Mat { Name = "ElderHairUnder", Color = new(.018f, .002f, .016f, 1), Roughness = .85f };
        foreach (var v in m.V) m.T.Add(new(Atan2(v.X - Cx, v.Z) / (2 * PI) * 6, v.Y * 2)); return m;
    }

    public sealed class Curve { public List<Vector3> P = new(); public List<Vector3> N = new(); public float Radius = .014f, TipRadius = .004f, CardWidth = .02f; public int Cards = 8; public bool Sparse; public float Tone = 1; }

    static float Lerp(float a, float b, float t) => a + (b - a) * t;
    static Vector3 Catmull(IReadOnlyList<Vector3> k, float t) { t *= k.Count - 1; int i = Math.Clamp((int)t, 0, k.Count - 2); t -= i; var a = k[Math.Max(i - 1, 0)]; var b = k[i]; var c = k[i + 1]; var d = k[Math.Min(i + 2, k.Count - 1)]; return .5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t); }

    /// <summary>頭から流れ落ちる毛束の中心線。分け目から左右へ、顔の窓をよけ、ふくらみの面に沿って波打ちながら落ちる。</summary>
    public static List<Curve> Locks(int seed = 7)
    {
        var rnd = new Random(seed); float R(float a, float b) => a + (b - a) * rnd.NextSingle(); var res = new List<Curve>(); int tries = 0; var roots = new List<Vector3>();
        void Grow(Vector3 root, float len, float layer, float spread, int cards, float width)
        {
            float s = root.X >= Cx ? 1 : -1; var p = root; float back = Sdf.Smooth(.12f, -.1f, root.Z); var g0 = Sdf.Grad(HairHull, root);
            float sideways = Lerp(1.1f, Math.Clamp((root.X - Cx) * 5, -.7f, .7f) * s, back) + R(-.12f, .12f); float flick = R(-.2f, 1); var v = Vector3.Normalize(new Vector3(s * sideways, .34f - back * .4f, R(-.45f, .05f) - back * .5f)); var c = new Curve { Cards = cards, CardWidth = width, Radius = spread, Tone = R(.75f, 1.2f) }; const int n = 44; float step = len / n; var pts = new List<Vector3>();
            for (int i = 0; i <= n; i++)
            {
                pts.Add(p); float t = i / (float)n; var g = Sdf.Grad(HairHull, p); float free = Sdf.Smooth(.30f, .16f, p.Y);
                var want = new Vector3(s * (Lerp(.55f * (1 - t) + .10f, sideways * .25f * (1 - t), back) + .30f * flick * Sdf.Smooth(.62f, 1, t)), -1, -.12f * back - .06f); want -= g * Vector3.Dot(want, g) * (1 - free * .7f); v = Vector3.Normalize(Vector3.Lerp(v, Vector3.Normalize(want), .3f)); p += v * step;
                float h = HairHull(p), off = layer * Sdf.Smooth(0, .25f, t); if (h < off) p += Sdf.Grad(HairHull, p) * (off - h) * .85f; else if (free < .6f) p -= Sdf.Grad(HairHull, p) * (h - off) * .5f * (1 - free);
                if (InWindow(p, .004f)) { float w = Window(p.Y) + .006f; p.X = Cx + s * (Abs(p.X - Cx) * .35f + w * .65f); }
            }
            // 波。近い毛束どうしは同じ調子で波打たせる
            float ph = Sdf.Noise(root * 11) * 5 + s * 1.7f + R(-.6f, .6f), fr = R(1.7f, 2.6f) * len / .5f; float amp = R(.016f, .030f);
            for (int i = 0; i <= n; i++)
            {
                float t = i / (float)n; var tg = Vector3.Normalize(pts[Math.Min(i + 1, n)] - pts[Math.Max(i - 1, 0)]); var g = Sdf.Grad(HairHull, pts[i]); var side = Vector3.Normalize(Vector3.Cross(tg, g)); float a = amp * Sdf.Smooth(.10f, .5f, t) * (1 + .5f * t), w = ph + t * fr * 2 * PI;
                var q = pts[i] + side * (Sin(w) * a) + g * (Cos(w) * a * .55f + a * .3f); if (InWindow(q)) q.X = Cx + s * (Window(q.Y) + .002f); c.P.Add(q); c.N.Add(g);
            }
            res.Add(c);
        }
        while (roots.Count < 185 && tries++ < 90000)
        {
            float u = R(0, 2 * PI), z = R(-.35f, 1); float r = Sqrt(Max(0, 1 - z * z)); var dir = new Vector3(r * Cos(u), z, r * Sin(u)); var p = Crown + dir * new Vector3(.142f, .168f, .166f); if (InWindow(p, .008f) || (p.Z > .06f && p.Y < .60f)) continue;
            if (p.Z > .17f && p.Y < .665f) continue; if (roots.Any(q => Vector3.Distance(p, q) < .0235f)) continue; roots.Add(p);
            float front = Sdf.Smooth(.02f, .12f, p.Z); Grow(p, R(.56f, .80f), R(.0f, .024f), R(.013f, .023f), 8, R(.016f, .025f));
        }
        // 生え際と分け目：額のふちを隠す細い束
        for (int i = 0; i < 26; i++) { float s = i % 2 == 0 ? 1 : -1; float t = (i / 2 + rnd.NextSingle() * .6f) / 13; float x = Cx + s * (.003f + t * .112f); float y = .645f - .075f * t * t; float z0 = .19f - t * .10f; var p = new Vector3(x, y + .012f, z0); for (int k = 0; k < 12; k++) { float h = HairHull(p); p -= Sdf.Grad(HairHull, p) * (h + .012f); } Grow(p, R(.52f, .72f), R(.004f, .014f), R(.008f, .013f), 7, R(.012f, .018f)); }
        for (int i = 0; i < 34; i++) { float s = i % 2 == 0 ? 1 : -1; float a = (i / 2 + rnd.NextSingle()) / 17 * 1.55f + .12f; var p = Crown + new Vector3(s * R(.002f, .012f), Sin(a) * .172f, Cos(a) * .170f); for (int k = 0; k < 12; k++) { float h = HairHull(p); p -= Sdf.Grad(HairHull, p) * (h + .013f); } if (p.Y > .655f) Grow(p, R(.56f, .78f), R(.008f, .022f), R(.009f, .016f), 7, R(.012f, .020f)); }
        // 風に浮く細い毛
        for (int i = 0; i < 46; i++) { var b = res[rnd.Next(res.Count)]; var c = new Curve { Cards = 1, CardWidth = R(.010f, .022f), Radius = .004f, TipRadius = .001f, Tone = R(.8f, 1.2f), Sparse = true }; float amp = R(.02f, .055f), ph2 = R(0, 6); for (int k = 0; k < b.P.Count; k++) { float t = k / (b.P.Count - 1f); c.P.Add(b.P[k] + b.N[k] * (amp * t * (1.1f + .5f * Sin(ph2 + t * 8)))); c.N.Add(b.N[k]); } res.Add(c); }
        return res;
    }

    /// <summary>毛束を、毛の絵を貼った細い帯（カード）の束にする。1 本の帯に 20〜40 本の毛が描いてある。</summary>
    public static Mesh Cards(List<Curve> curves, Mat mat, Func<Vector3, ((int, int, int, int), Vector4)> skin, int seed = 5)
    {
        var rnd = new Random(seed); float R(float a, float b) => a + (b - a) * rnd.NextSingle(); var m = new Mesh { Name = "Hair", Mat = mat };
        foreach (var c in curves)
        {
            int n = c.P.Count - 1;
            for (int k = 0; k < c.Cards; k++)
            {
                float a0 = 2 * PI * k / c.Cards + R(-.4f, .4f), rr = Sqrt(R(.02f, 1f)), tw = R(-.8f, .8f), end = R(.78f, 1f), w0 = c.CardWidth * R(.8f, 1.25f), roll = R(-.6f, .6f); int col = c.Sparse ? 7 : rnd.Next(100) < 74 ? rnd.Next(5) : 5 + rnd.Next(3); float tone = c.Tone * R(.7f, 1.3f); int segs = 32; int b0 = m.V.Count; bool flip = rnd.Next(2) == 0; float ph = R(0, 6);
                for (int i = 0; i <= segs; i++)
                {
                    float t = i / (float)segs, tt = t * end, fi = tt * n; int i0 = Math.Min((int)fi, n - 1); float fr = fi - i0; var p = Vector3.Lerp(c.P[i0], c.P[i0 + 1], fr); var tg = Vector3.Normalize(c.P[i0 + 1] - c.P[i0]); var g = Vector3.Normalize(Vector3.Lerp(c.N[i0], c.N[i0 + 1], fr)); g = Vector3.Normalize(g - tg * Vector3.Dot(g, tg)); var b = Vector3.Cross(tg, g);
                    float rad = Sdf.Smooth(-.5f, .22f, t) * (c.Radius + (c.TipRadius - c.Radius) * Pow(tt, 1.4f)) * rr * (1 + .3f * Sin(t * 7 + ph)); float an = a0 + tw * tt * 3; var o = g * Cos(an) + b * Sin(an); var q = p + o * rad;
                    if (InWindow(q)) { float s = q.X >= Cx ? 1 : -1; q.X = Cx + s * (Window(q.Y) + R(.0f, .003f)); }
                    // 帯の表は、毛束の外側へ向ける
                    var nn = Vector3.Normalize(g * 1.2f + o * .6f); nn = Vector3.Normalize(nn - tg * Vector3.Dot(nn, tg)); var wd = Vector3.Normalize(Vector3.Cross(tg, nn)); wd = Vector3.Normalize(wd * Cos(roll) + nn * Sin(roll)); nn = Vector3.Normalize(Vector3.Cross(wd, tg)); if (Vector3.Dot(nn, g) < 0) nn = -nn;
                    float w = w0 * Sdf.Smooth(-.35f, .12f, t) * (1 - .45f * t * t); var sh = Vector3.Normalize(nn * .55f + g * .8f + o * .35f); var sk = skin(q);
                    for (int e = 0; e < 2; e++) { float u = (col + (e == 0 ^ flip ? .03f : .97f)) / 8f; m.V.Add(q + wd * (w * (e - .5f))); m.N.Add(sh); m.T.Add(new(u, t)); m.C.Add(new(Math.Clamp(tone * .5f, 0, 1), tt, rnd.Next(2) == 0 ? .3f : .7f, 1)); m.J.Add(sk.Item1); m.Wt.Add(sk.Item2); }
                    if (i > 0) { int q0 = b0 + (i - 1) * 2; m.Tri(q0, q0 + 1, q0 + 2); m.Tri(q0 + 1, q0 + 3, q0 + 2); }
                }
            }
        }
        return m;
    }

    /// <summary>毛の絵。8 列で、左 5 列は密、右 3 列はまばら。上が根元、下が毛先。</summary>
    public static Img StrandTexture(int size = 2048)
    {
        var im = new Img(size, size); int cw = size / 8; var z = new float[size * size]; Array.Fill(z, -1);
        Parallel.For(0, 8, new ParallelOptions { MaxDegreeOfParallelism = 8 }, c =>
        {
            var rnd = new Random(100 + c); float R(float a, float b) => a + (b - a) * rnd.NextSingle(); int count = c < 5 ? 78 : c == 7 ? 12 : 30;
            for (int s = 0; s < count; s++)
            {
                float x0 = R(.05f, .95f), x1 = Math.Clamp(x0 + R(-.16f, .16f), .04f, .96f), am = R(0, .022f), f = R(1, 3), ph = R(0, 6), th = R(1.4f, 3.0f) * size / 2048f, depth = rnd.NextSingle(), end = c < 5 ? 1 - .30f * MathF.Pow(rnd.NextSingle(), 1.6f) - .22f * MathF.Pow(MathF.Abs(x0 - .5f) * 2, 3) : R(.6f, 1f), tone = R(.62f, 1.22f), hue = R(0, 1);
                for (int y = 0; y < (int)(end * size); y++)
                {
                    float t = y / (float)size, x = (x0 + (x1 - x0) * t * t + am * Sin(t * f * 2 * PI + ph)) * cw, w = th * (.55f + .45f * Sdf.Smooth(0, .06f, t)) * (1 - .75f * Sdf.Smooth(end * .72f, end, t));
                    for (int xi = Math.Max(0, (int)(x - w - 1)); xi <= Math.Min(cw - 1, (int)(x + w + 1)); xi++)
                    {
                        float d = Abs(xi + .5f - x), a = Math.Clamp(w - d + .5f, 0, 1); if (a <= .02f) continue; ref var o = ref im[c * cw + xi, y]; int zi = y * size + c * cw + xi; float round = Sqrt(Max(0, 1 - d * d / ((w + .6f) * (w + .6f))));
                        float l = tone * (.45f + .55f * depth) * (.55f + .45f * round) * (.55f + .45f * Sdf.Smooth(0, .25f, t)); var col = Vector3.Lerp(new Vector3(.47f, .10f, .50f), new Vector3(.80f, .30f, .78f), hue) * l;
                        if (depth >= z[zi] || o.W < a) { if (depth >= z[zi]) { o = new Vector4(Vector3.Lerp(new(o.X, o.Y, o.Z), col, o.W > .3f ? a : 1), Max(o.W, a)); if (a > .5f) z[zi] = depth; } else o.W = Max(o.W, a); }
                    }
                }
            }
            // 透明な所にも近い色を入れ、縁に黒がにじむのを防ぐ
            for (int y = 0; y < size; y++) for (int x = 0; x < cw; x++) { ref var o = ref im[c * cw + x, y]; if (o.W < .02f) o = new(.36f, .07f, .37f, 0); }
        });
        return im;
    }
}
