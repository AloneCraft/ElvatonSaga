using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>よく使う質感の部品集。色は sRGB、長さは m。どれも位置の式なので、画像の継ぎ目に線が出ない。Over・Dirty・Worn でつなぐ。</summary>
public static class Stuffs
{
    // ───── 模様の素 ─────
    public static Vector3 Rgb(int hex) => new((hex >> 16 & 255) / 255f, (hex >> 8 & 255) / 255f, (hex & 255) / 255f);
    public static Vector3 Mix(Vector3 a, Vector3 b, float k) => Vector3.Lerp(a, b, Math.Clamp(k, 0, 1));
    public static float Mix(float a, float b, float k) => a + (b - a) * Math.Clamp(k, 0, 1);
    public static float Step(float a, float b, float x) => a <= b ? Sdf.Smooth(a, b, x) : 1 - Sdf.Smooth(b, a, x);
    static float R(int x, int y, int z, int s) { uint h = (uint)(x * 73856093 ^ y * 19349663 ^ z * 83492791 ^ s * 1640531527); h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return (h & 0xffffff) / 16777216f; }
    /// <summary>粒の模様。d1 はいちばん近い粒まで、d2 は 2 番目までの距離（粒の間隔が 1）。c は粒の中心、id は粒ごとの乱数（0〜1）。</summary>
    public static (float d1, float d2, Vector3 c, float id) Cells(Vector3 p, float jitter = .9f)
    {
        int x = (int)Floor(p.X), y = (int)Floor(p.Y), z = (int)Floor(p.Z); float a = 9, b = 9; var c = Vector3.Zero; float id = 0;
        for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int X = x + i, Y = y + j, Z = z + k; var q = new Vector3(X + .5f + (R(X, Y, Z, 1) - .5f) * jitter, Y + .5f + (R(X, Y, Z, 2) - .5f) * jitter, Z + .5f + (R(X, Y, Z, 3) - .5f) * jitter); float d = Vector3.DistanceSquared(p, q); if (d < a) { b = a; a = d; c = q; id = R(X, Y, Z, 4); } else if (d < b) b = d; }
        return (Sqrt(a), Sqrt(b), c, id);
    }
    /// <summary>ひび割れ（1 が割れ目の底）。size は割れた塊の大きさ、width は割れ目の幅（どちらも m）。所々で消える。</summary>
    public static float Cracks(Vector3 p, float size, float width, float seed = 0, float amount = .6f)
    {
        var o = new Vector3(seed * 11.7f); var q = p / size + o; q += .13f * new Vector3(Sdf.Noise(q * 2.3f), Sdf.Noise(q * 2.3f + new Vector3(31)), Sdf.Noise(q * 2.3f + new Vector3(67))) + .032f * new Vector3(Sdf.Noise(q * 9), Sdf.Noise(q * 9 + new Vector3(31)), Sdf.Noise(q * 9 + new Vector3(67)));
        var (a, b, _, _) = Cells(q); float w = width / size * (.55f + .9f * Max(0, .5f + Sdf.Noise(q * 1.7f + new Vector3(5)))), there = Step(.5f - amount, .75f - amount, .5f + .8f * Sdf.Noise(q * .8f + new Vector3(90))); return (1 - Sdf.Smooth(0, w * 2, b - a)) * there;
    }
    /// <summary>質感の中で使うひび割れ。画像の 2 点より細い線は、太くして薄くする（ふちのぎざぎざを防ぐ）。</summary>
    public static float Cracks(Spot s, float size, float width, float seed = 0, float amount = .6f) { float w = Max(width, s.Px * 2.2f); return Cracks(s.P, size, w, seed, amount) * width / w; }
    /// <summary>細い山の線の網（血管・しわ）。1 が線の真ん中。</summary>
    public static float Veins(Vector3 p, float size, float thin = 5, float seed = 0) { var q = p / size + new Vector3(seed * 9.1f); float n = Sdf.Noise(q) + .35f * Sdf.Noise(q * 2.7f + new Vector3(40)); return Max(0, 1 - Abs(n) * thin); }
    /// <summary>毛や筋のように、向き dir へ引き伸ばした乱数（およそ -1〜1）。thin は筋の太さ、len は長さ。</summary>
    public static float Streak(Vector3 p, Vector3 dir, float thin, float len, float seed = 0)
    {
        // 流れに沿って乱数をならす。間隔が太さより広い時や、流れが升目とそろう時は、編み目のような模様が出る。だから細かく取り、升目ごと斜めに回す
        int n = Math.Clamp((int)(len / thin * 1.5f), 4, 26); float s = 0, step = len / n; Vector3 T(Vector3 v) => new(.36f * v.X + .48f * v.Y - .8f * v.Z, -.8f * v.X + .6f * v.Y, .48f * v.X + .64f * v.Y + .6f * v.Z); var q = T(p) / thin + new Vector3(seed * 13.3f, seed * 5.9f, seed * 2.7f); var d = T(dir) * (step / thin);
        for (int i = 0; i < n; i++) s += Sdf.Noise(q + d * (i - (n - 1) * .5f)); return s * 1.25f / Sqrt(n);
    }

    // ───── 質感 ─────
    /// <summary>皮膚。きめ・しわ・血管・色むら。wrinkle と vein は強さ（0〜1）。</summary>
    public static Stuff Skin(Vector3 color, Vector3 shade, float wrinkle = .5f, float vein = .3f, float unit = 1) => new()
    {
        Height = s => unit * (.0009f * s.Noise(.012f * unit) + .0016f * s.Noise(.05f * unit, 2) - wrinkle * .0022f * Veins(s.P, .035f * unit, 4, 3) - .0008f * Step(.25f, .5f, Cells(s.P / (.006f * unit)).d2 - Cells(s.P / (.006f * unit)).d1) * -1 + vein * .0022f * Veins(s.P, .11f * unit, 7, 8)),
        Paint = s =>
        {
            float big = s.Fbm(.22f * unit, 3, 1), mid = s.Fbm(.05f * unit, 3, 2), v = Veins(s.P, .11f * unit, 7, 8) * vein; var c = Mix(color, shade, .35f + .9f * big + .5f * mid - .2f * s.Up); c = Mix(c, color * new Vector3(1.12f, .92f, .88f), Step(.05f, .4f, s.Noise(.09f * unit, 6)) * .5f); c = Mix(c, shade * new Vector3(.75f, .7f, .85f), v * .55f); c = Mix(c, shade * .45f, s.Cav * .75f + (1 - s.Ao) * .35f); c = Mix(c, color * 1.18f + new Vector3(.03f), s.Edge * .35f); return new(c * (.94f + .12f * s.Noise(.004f * unit)), Math.Clamp(.52f + .12f * mid - .10f * s.Edge, .3f, .8f), 1, .55f);
        }
    };
    /// <summary>毛並み。flow は毛の流れる向き（位置の式）。strand は毛束の太さ、len は長さ。輪郭の房は Parts.Tufts で足す。</summary>
    public static Stuff Fur(Vector3 color, Vector3 root, Func<Vector3, Vector3> flow, float strand = .010f, float len = .07f) => new()
    {
        Height = s => { var d = Flow(s, flow); return strand * (.30f * Streak(s.P, d, strand, len) + .16f * Streak(s.P, d, strand * .4f, len * .6f, 3) + .35f * Streak(s.P, d, strand * 3, len * 1.6f, 7)); },
        Paint = s => { var d = Flow(s, flow); float a = Streak(s.P, d, strand, len), b = Streak(s.P, d, strand * .4f, len * .6f, 3), big = s.Fbm(.25f, 3, 1); var c = Mix(root, color, .62f + .75f * a + .45f * b + .4f * s.Edge - .55f * s.Cav); c = Mix(c, color * 1.25f + new Vector3(.04f), Step(.15f, .6f, a + b * .6f) * .35f); c *= 1 + .35f * big; return new(Mix(c, root * .5f, (1 - s.Ao) * .5f), .72f - .12f * Math.Clamp(a, 0, 1), 1, .35f); }
    };
    static Vector3 Flow(Spot s, Func<Vector3, Vector3> f) { var d = f(s.P); d -= s.N * Vector3.Dot(d, s.N); return d.LengthSquared() > 1e-8f ? Vector3.Normalize(d) : Vector3.UnitY; }
    /// <summary>うろこ。flow の向きへ瓦のように重なって見える。size はうろこ 1 枚の大きさ。</summary>
    public static Stuff Scales(Vector3 color, Vector3 gap, Func<Vector3, Vector3> flow, float size = .03f, float gloss = .35f) => new()
    {
        Height = s => { var (a, b, c, _) = Cells(s.P / size, .55f); float r = Step(0, .28f, b - a); return size * (.10f * r + .13f * r * Vector3.Dot(s.P / size - c, Flow(s, flow))) + size * .012f * s.Noise(size * .15f); },
        Paint = s => { var (a, b, c, id) = Cells(s.P / size, .55f); float r = Step(.02f, .25f, b - a), tip = Vector3.Dot(s.P / size - c, Flow(s, flow)); var k = Mix(color * (.78f + .40f * id), color * 1.2f + new Vector3(.03f), Step(-.1f, .6f, tip) * .6f); k = Mix(k, gap, Step(.1f, -.5f, tip) * .45f); k *= 1 + .3f * s.Fbm(.25f, 3, 1); k = Mix(gap * .6f, k, r); return new(Mix(k, gap * .4f, (1 - s.Ao) * .5f + s.Cav * .3f), gloss + .35f * (1 - r) + .08f * s.Noise(.02f), 1, .35f); }
    };
    /// <summary>虫の殻。つやがあり、ふちが明るく擦れる。</summary>
    public static Stuff Chitin(Vector3 color, Vector3 dark, float gloss = .28f) => new()
    {
        Height = s => .0012f * s.Noise(.03f, 2) + .0006f * s.Noise(.007f) - .0014f * Step(.62f, .8f, Cells(s.P / .022f).id) * Step(.35f, .1f, Cells(s.P / .022f).d1),
        Paint = s => { float big = s.Fbm(.16f, 3, 1), mid = s.Fbm(.03f, 3, 2); var c = Mix(color, dark, .3f + 1.1f * big + .5f * mid); c = Mix(c, dark * .4f, s.Cav * .85f + (1 - s.Ao) * .5f); c = Mix(c, color * 1.35f + new Vector3(.08f), s.Edge * .55f); return new(c, Math.Clamp(gloss + .12f * mid + .25f * s.Cav + .1f * s.Edge, .12f, .8f), 1, .3f); }
    };
    /// <summary>骨・牙・角。細かい縦の筋と、溝にたまる茶色。</summary>
    public static Stuff Bone(Vector3 color, Vector3 stain, float unit = 1) => new()
    {
        Height = s => unit * (.0012f * s.Noise(.03f * unit) + .0005f * s.Noise(.006f * unit, 2) - .0022f * Cracks(s, .07f * unit, .0014f * unit, 4, .35f) - .0010f * Step(.72f, .9f, Cells(s.P / (.010f * unit)).id) * Step(.4f, .15f, Cells(s.P / (.010f * unit)).d1)),
        Paint = s => { float big = s.Fbm(.12f * unit, 3, 1), mid = s.Fbm(.025f * unit, 3, 2); var c = Mix(color, stain, .22f + .9f * big + .5f * mid); c = Mix(c, stain * .42f, s.Cav * .95f + (1 - s.Ao) * .65f); c = Mix(c, Mix(color, Vector3.One, .25f), s.Edge * .5f); return new(c, Math.Clamp(.50f + .12f * mid - .12f * s.Edge, .25f, .8f), 1, .45f); }
    };
    /// <summary>金属。こまかい傷・へこみ、溝の黒ずみ、角の擦れ、さび。rust は 0〜1（.08 で溝とふちに少し、.25 で 3 割、.5 でほとんど）。gloss は荒さ（小さいほど光る）。unit は模様の大きさ（人の剣で 1、小さな飾りは .4）。</summary>
    public static Stuff Metal(Vector3 color, float rust = .08f, float gloss = .34f, Vector3? rustColor = null, float unit = 1) { var blade = Steel(color, rust, gloss * .85f, rustColor); return new()
    {
        Height = s => s.S?.Keen == true ? blade.Height(s) : unit * (-.0011f * Dent(s, unit) + .0004f * s.Noise(.01f * unit, 2) - .0005f * Veins(s.P, .05f * unit, 26, 5) + .0009f * Rust(s, rust, unit) * s.Noise(.004f * unit, 9)),
        Paint = s =>
        {
            if (s.S?.Keen == true) return blade.Paint(s); // 細い刃では、へこみや傷の線が落書きに見える
            float mid = s.Fbm(.04f * unit, 3, 2), sc = Veins(s.P, .05f * unit, 26, 5), r = Max(Rust(s, rust, unit), Min(1, rust * 3) * Step(.25f, .8f, s.Cav + .7f * (1 - s.Ao) + .25f * s.Edge + .5f * mid)); var c = color * (.80f + .30f * s.Fbm(.12f * unit, 3, 1) + .15f * mid); c = Mix(c, color * .28f, s.Cav * .9f + (1 - s.Ao) * .55f); c = Mix(c, Mix(color, Vector3.One, .4f), Max(s.Edge * .8f, sc * .3f)); var ru = Mix(rustColor ?? new(.36f, .17f, .08f), (rustColor ?? new(.36f, .17f, .08f)) * .5f, .5f + mid * 1.5f);
            return new(Mix(c, ru, r * .85f), Math.Clamp(gloss + .12f * mid + .4f * r + .15f * s.Cav, .12f, .95f), 1, 0, 0, 1 - .92f * r);
        }
    }; }
    /// <summary>研いだ刃物。刃に沿った細い筋と、小さな刃こぼれ、ふちの明るい研ぎ目、点々としたさび。Metal は、Blade を使った部品では自動でこれになる。dir は筋の向き（空なら刃の向き）。</summary>
    public static Stuff Steel(Vector3 color, float rust = .08f, float gloss = .28f, Vector3? rustColor = null, Vector3? dir = null)
    {
        Vector3 Along(Spot s) => dir ?? (s.S?.Grid is Quaternion q ? Vector3.Transform(Vector3.UnitY, q) : Vector3.UnitY); float Grind(Spot s, float w, float seed) => Streak(s.P, Along(s), Max(w, s.Px * 2.2f), Max(w, s.Px * 2.2f) * 18, seed);
        float Pit(Spot s) { var (a, _, _, id) = Cells(s.P / .009f); return Step(.86f, .94f, id) * Step(.42f, .15f, a); } float Spots(Spot s) => rust <= 0 ? 0 : Step(.92f - rust, 1.10f - rust, .5f + s.Fbm(.05f, 4, 7) + .30f * s.Noise(.006f, 8) + .12f * Grind(s, .003f, 9));
        return new()
        {
            Height = s => .00010f * Grind(s, .0016f, 3) + .00025f * s.Noise(.03f, 2) - .0006f * Pit(s) + .0005f * Spots(s) * s.Noise(.003f, 9),
            Paint = s =>
            {
                float g = Grind(s, .0016f, 3), w = Grind(s, .006f, 5), big = s.Fbm(.14f, 3, 1), r = Max(Spots(s), Min(1, rust * 2.5f) * Step(.45f, .9f, s.Cav + .7f * (1 - s.Ao) + .25f * big)); var c = color * (.86f + .16f * g + .18f * w + .22f * big); c = Mix(c, color * .35f, Pit(s) * .7f + s.Cav * .6f + (1 - s.Ao) * .5f); c = Mix(c, Mix(color, Vector3.One, .45f), Step(.35f, .9f, s.Edge) * .7f); var ru = Mix(rustColor ?? new(.36f, .17f, .08f), (rustColor ?? new(.36f, .17f, .08f)) * .5f, .5f + s.Noise(.012f, 4));
                return new(Mix(c, ru, r * .85f), Math.Clamp(gloss + .10f * w + .10f * big + .45f * r + .2f * Pit(s), .12f, .95f), 1, 0, 0, 1 - .92f * r);
            }
        };
    }
    static float Dent(Spot s, float unit) => Step(.1f, .5f, s.Noise(.035f * unit, 4));
    static float Rust(Spot s, float k, float unit) => k <= 0 ? 0 : Step(.78f - k, 1.04f - k, .5f + s.Fbm(.09f * unit, 4, 7) + .35f * s.Noise(.012f * unit, 8));
    /// <summary>布。織り目・縦に流れるしわ・すり切れ。fold はしわの強さ（1 が普通、0 でぴんと張る）、weave は糸の間隔（m）。</summary>
    public static Stuff Cloth(Vector3 color, Vector3 shade, float fold = 1, float weave = .0035f) => new()
    {
        Height = s => .0003f * Weave(s, weave) + fold * (.005f * Streak(s.P, Flow(s, _ => Vector3.UnitY), .045f, .3f, 2) + .0015f * s.Noise(.03f, 3)),
        Paint = s => { float big = s.Fbm(.2f, 3, 1), mid = s.Fbm(.03f, 3, 2), st = fold * Streak(s.P, Flow(s, _ => Vector3.UnitY), .045f, .3f, 2); var c = Mix(color, shade, .30f + .35f * big + .22f * mid - .35f * st); c = Mix(c, shade * .45f, s.Cav * .5f + (1 - s.Ao) * .55f); c = Mix(c, color * 1.2f + new Vector3(.05f), s.Edge * .35f); return new(c * (1 + .04f * Weave(s, weave)), .86f + .08f * mid, 1, .35f); }
    };
    // 織り目は、面の向きに近い平面から写す（空間のしまを曲がった面で切ると、年輪に見える）。画像の点より細かい織り目は消す
    static float Weave(Spot s, float weave) { float k = Step(2.2f, 4.5f, weave / s.Px); if (k <= 0) return 0; var w = s.N * s.N; w *= w; w /= w.X + w.Y + w.Z; float q = 2 * PI / weave, x = Sin(s.P.X * q), y = Sin(s.P.Y * q), z = Sin(s.P.Z * q); return k * .5f * (w.X * (y + z) + w.Y * (x + z) + w.Z * (x + y)); }
    /// <summary>革。</summary>
    public static Stuff Leather(Vector3 color) => new()
    {
        Height = s => { var (a, b, _, _) = Cells(s.P / .007f); return -.0005f * Step(.2f, 0, b - a) + .0014f * s.Noise(.03f) - .0016f * Veins(s.P, .05f, 9, 2); },
        Paint = s => { float mid = s.Fbm(.03f, 3, 2); var c = color * (.85f + .5f * s.Fbm(.12f, 3, 1) + .3f * mid); c = Mix(c, color * .3f, s.Cav * .8f + (1 - s.Ao) * .5f); c = Mix(c, color * 1.5f + new Vector3(.08f, .06f, .04f), s.Edge * .6f); return new(c, Math.Clamp(.55f + .15f * mid - .15f * s.Edge, .3f, .8f), 1, .2f); }
    };
    /// <summary>岩。層と割れ目と欠け。chunk は塊の大きさ。</summary>
    public static Stuff Rock(Vector3 color, Vector3 dark, float chunk = .18f) => new()
    {
        Height = s => .012f * s.Fbm(chunk * .5f, 4, 1) + .0014f * s.Noise(.008f, 2) - .009f * Cracks(s, chunk, .006f, 1, .55f) - .003f * Cracks(s, chunk * .35f, .002f, 2, .35f),
        Paint = s => { float big = s.Fbm(chunk, 3, 3), mid = s.Fbm(.03f, 4, 4), id = Cells(s.P / .009f).id; var c = Mix(color, dark, .30f + .9f * big + .8f * mid); c = Mix(c, id > .5f ? color * 1.2f : dark, Step(.35f, .5f, Abs(id - .5f)) * .35f); c = Mix(c, dark * .35f, s.Cav * .85f + (1 - s.Ao) * .5f); c = Mix(c, Mix(color, Vector3.One, .25f), s.Edge * .6f); return new(c, Math.Clamp(.82f + .1f * mid, .6f, .98f), 1, .1f); }
    };
    /// <summary>乾いた粘土・土。手で押した跡、指でなでた筋、ひび、小石、割れ目の奥の湿った土（wet）。chunk は割れた塊の大きさ、crack はひびの多さ（0〜1）。</summary>
    public static Stuff Clay(Vector3 dry, Vector3 wet, float chunk = .42f, float crack = .45f, float seed = 1, Func<Spot, float> where = null) => new()
    {
        Height = s =>
        {
            var (a, _, c, id) = Cells(s.P / .06f); float thumb = Step(.60f, .10f, a) * Step(.60f, .75f, id), p = Cells(s.P / .016f).id > .92f ? Step(.36f, .12f, Cells(s.P / .016f).d1) : 0;
            return .008f * s.Fbm(.11f, 4, 1) + .0016f * s.Noise(.012f, 2) + .0008f * s.Noise(.005f, 6) - .0050f * thumb - .0036f * Fingers(s) - .0110f * Cracks(s, chunk, .0075f, seed, crack) * (where?.Invoke(s) ?? 1) - .0030f * Cracks(s, chunk * .30f, .0028f, seed + 1, crack - .22f) + .0036f * p;
        },
        Paint = s =>
        {
            float big = s.Fbm(.45f, 3, 3), mid = s.Fbm(.05f, 4, 4), fine = s.Noise(.004f, 5), k1 = Cracks(s, chunk, .010f, seed, crack) * (where?.Invoke(s) ?? 1), k2 = Cracks(s, chunk * .30f, .0036f, seed + 1, crack - .22f); var (d, _, _, id) = Cells(s.P / .016f); float peb = id > .92f ? Step(.36f, .2f, d) : 0;
            var c = Mix(dry, Mix(dry, wet, .42f), .22f + 1.5f * big + .8f * mid); c = Mix(c, dry * new Vector3(.93f, .86f, .74f) * .86f, Step(-.05f, .45f, s.Fbm(.16f, 3, 8)) * .75f); c = Mix(c, dry * .72f, Fingers(s) * .22f); c = Mix(c, Mix(wet, dry * .5f, id * 4 % 1), peb * .75f);
            float damp = Math.Clamp(k1 * 1.05f + k2 * .50f + s.Cav * .35f + (1 - s.Ao) * .85f - .12f, 0, 1); c = Mix(c, wet, damp); c = Mix(c, wet * .52f, Math.Clamp(k1 * 1.3f - .55f, 0, 1) + (1 - s.Ao) * .25f); c = Mix(c, Mix(dry, Vector3.One, .12f), s.Edge * .5f * (1 - damp)); return new(c * (.97f + .06f * fine), Math.Clamp(.90f - .32f * damp + .06f * mid, .4f, .98f), 1, .12f);
        }
    };
    // 3 本の指でなでた、幅の広い浅いくぼみ。細く深くすると洗濯板に見える
    static float Fingers(Spot s) { var (_, _, c, id) = Cells(s.P / .24f, .7f); if (id < .68f) return 0; var d = Vector3.Normalize(new(Sin(id * 91), Sin(id * 57), Sin(id * 133))); d -= s.N * Vector3.Dot(d, s.N); if (d.LengthSquared() < .05f) return 0; d = Vector3.Normalize(d); var q = s.P - c * .24f; float a = Vector3.Dot(q, d), b = Vector3.Dot(q, Vector3.Cross(s.N, d)) + 1.6f * a * a; float k = Round(b / .036f); if (Abs(k) > 1) return 0; float len = .085f - .018f * Abs(k + (id * 40 % 1) - .5f); return Step(len, len * .35f, Abs(a + .02f * k)) * Step(.017f, .002f, Abs(b - k * .036f)) * (.75f + .25f * Sin(id * 70 + k * 2)); }
    /// <summary>粘液・ゼリー。なめらかで、よく光り、奥へ行くほど濃い。</summary>
    public static Stuff Slime(Vector3 color, Vector3 deep, float bubble = .4f) => new()
    {
        Height = s => .0045f * s.Noise(.09f) + .0016f * s.Noise(.025f, 2) + bubble * .004f * Step(.45f, .1f, Cells(s.P / .035f).d1) * Step(.55f, .8f, Cells(s.P / .035f).id),
        Paint = s => { float big = s.Fbm(.2f, 3, 1), v = Veins(s.P, .13f, 4, 3); var c = Mix(color, deep, .35f - .35f * s.Up + .7f * big + .4f * v); c = Mix(c, Mix(color, Vector3.One, .4f), s.Edge * .4f + Step(.3f, .5f, s.Noise(.04f, 6)) * .25f); c = Mix(c, deep * .6f, (1 - s.Ao) * .5f + s.Cav * .4f); return new(c, Math.Clamp(.13f + .10f * s.Noise(.03f, 9), .06f, .4f), 1, .95f); }
    };
    /// <summary>炎・溶岩・魔力。core が明るい芯、edge が外側。heat は光り具合の式（0〜1。無ければ乱数）。</summary>
    public static Stuff Fire(Vector3 core, Vector3 edge, Func<Spot, float> heat = null) => new()
    {
        Height = s => .006f * Streak(s.P, Vector3.UnitY, .03f, .15f), Paint = s => { float h = Math.Clamp((heat?.Invoke(s) ?? .55f) + .8f * Streak(s.P, Vector3.UnitY, .035f, .16f) + .3f * s.Noise(.02f, 4), 0, 1); return new(Mix(edge, core, h), .8f, 1, 1, .25f + .70f * h); }
    };
    /// <summary>木。grain は木目の向き。</summary>
    public static Stuff Wood(Vector3 color, Vector3 dark, Vector3 grain) => new()
    {
        Height = s => .0030f * Streak(s.P, grain, .010f, .18f) + .0012f * Streak(s.P, grain, .003f, .06f, 2), Paint = s => { float a = Streak(s.P, grain, .010f, .18f), b = Streak(s.P, grain, .003f, .06f, 2); var c = Mix(dark, color, .55f + .7f * a + .4f * b); c = Mix(c, dark * .4f, s.Cav * .8f + (1 - s.Ao) * .5f); c = Mix(c, color * 1.3f + new Vector3(.04f), s.Edge * .5f); return new(c * (1 + .3f * s.Fbm(.2f, 2, 1)), .78f + .1f * b, 1, .15f); }
    };
    /// <summary>歯や爪のように、+Y の先へ向かって色が変わる物（Parts.Teeth・Claw の元の形で使う）。len は長さ。</summary>
    public static Stuff Fang(Vector3 tip, Vector3 root, float len) => new()
    {
        Height = s => .0012f * len * 10 * Streak(s.P, Vector3.UnitY, len * .06f, len, 1), Paint = s => { float k = s.P.Y / len; var c = Mix(root, tip, Step(.05f, .55f, k + .25f * s.Noise(len * .2f))); c = Mix(c, root * .5f, s.Cav * .6f + (1 - s.Ao) * .6f); return new(c * (.95f + .1f * Streak(s.P, Vector3.UnitY, len * .06f, len, 1)), .30f + .15f * (1 - k), 1, .5f); }
    };
    /// <summary>1 色に近い物（目の奥・口の中など）。</summary>
    public static Stuff Flat(Vector3 color, float rough = .5f, float glow = 0, float metal = 0) => new() { Paint = s => new(color * (.88f + .3f * s.Fbm(.03f, 3)) * (1 - .4f * s.Cav), rough, 1, .4f, glow, metal) };

    // ───── つなぎ方 ─────
    /// <summary>mask（0〜1）の所だけ、上の質感 top に替える。</summary>
    public static Stuff Over(this Stuff a, Stuff top, Func<Spot, float> mask) => new()
    {
        Height = s => { float k = Math.Clamp(mask(s), 0, 1); return k <= 0 ? a.Height(s) : k >= 1 ? top.Height(s) : a.Height(s) * (1 - k) + top.Height(s) * k; },
        Paint = s => { float k = Math.Clamp(mask(s), 0, 1); if (k <= 0) return a.Paint(s); var y = top.Paint(s); if (k >= 1) return y; var x = a.Paint(s); return new(Mix(x.Color, y.Color, k), Mix(x.Rough, y.Rough, k), Mix(x.Ao, y.Ao, k), Mix(x.Soft, y.Soft, k), Mix(x.Glow, y.Glow, k), Mix(x.Metal, y.Metal, k)); }
    };
    /// <summary>足元と溝へ泥・ほこりを付ける。height は泥が届く高さ（m）。</summary>
    public static Stuff Dirty(this Stuff a, Vector3 color, float amount = .6f, float height = .4f) => new() { Height = a.Height, Paint = s => { var x = a.Paint(s); float k = amount * Math.Clamp(Step(height, 0, s.P.Y + height * .5f * s.Fbm(.08f, 3, 12)) + s.Cav * .5f + (1 - s.Ao) * .35f + Step(.25f, .55f, s.Fbm(.15f, 3, 14)) * .35f, 0, 1); x.Color = Mix(x.Color, color * (.8f + .5f * s.Noise(.02f, 13)), k); x.Rough = Mix(x.Rough, .92f, k); x.Metal *= 1 - k; return x; } };
    /// <summary>角の擦れ。</summary>
    public static Stuff Worn(this Stuff a, Vector3 color, float amount = .7f) => new() { Height = a.Height, Paint = s => { var x = a.Paint(s); float k = amount * Step(.15f, .6f, s.Edge + .5f * s.Noise(.02f, 15)); x.Color = Mix(x.Color, color, k); return x; } };
    /// <summary>高さや色へ、もう一手足す。</summary>
    public static Stuff Also(this Stuff a, Func<Spot, float> height = null, Func<Spot, Texel, Texel> paint = null) => new() { Height = height == null ? a.Height : s => a.Height(s) + height(s), Paint = paint == null ? a.Paint : s => paint(s, a.Paint(s)) };
}
