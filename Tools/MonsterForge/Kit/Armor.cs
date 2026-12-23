using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;

namespace MonsterForge;

/// <summary>鎧・剣・盾の部品。形を返す物（Cup・Tube 状の Cuff・Torn など）と、Builder へ足す物（Sword・Shield・Rivets）がある。長さは m。</summary>
public static class Armor
{
    // ───── 質感 ─────
    /// <summary>黒く焼けた古い鉄。角だけ地金が光る。rust は 0〜1。</summary>
    public static Stuff Iron(Vector3? color = null, float rust = .16f, float unit = 1) => Stuffs.Metal(color ?? new(.225f, .225f, .245f), rust, .40f, new(.23f, .125f, .075f), unit).Worn(new(.50f, .50f, .52f), .45f);
    /// <summary>鎖かたびら。map は「位置 → 面に沿った横・縦（m）」の式。筒なら Round(半径) を使う。ring は輪 1 つの大きさ。</summary>
    public static Stuff Mail(Vector3 color, Func<Vector3, Vector2> map, float ring = .015f)
    {
        // 輪を 1 段ごとに半分ずらして重ね、傾きも 1 段ごとに逆にする。線は細く、輪の中は深く暗い穴のまま残す（穴が浅いと、うろこの板に見える）
        (float h, float id) Rings(Vector3 p) { var q = map(p) / ring; float best = 0, id = 0; int r0 = (int)Floor(q.Y / .66f); for (int j = -1; j <= 2; j++) { int r = r0 + j; float ox = (r & 1) * .5f; int c0 = (int)Floor(q.X - ox); for (int i = -1; i <= 2; i++) { var c = new Vector2(c0 + i + ox, r * .66f); var d = q - c; float a = Abs(d.Length() - .43f), h = Stuffs.Step(.155f, .02f, a) * (.72f + .28f * d.X / .43f * ((r & 1) == 0 ? 1 : -1)); if (h > best) { best = h; id = Abs(Sin(c.X * 12.9f + r * 78.2f) * 43758.5f) % 1; } } } return (best, id); }
        return new()
        {
            Height = s => ring * .22f * Rings(s.P).h,
            Paint = s => { var (h, id) = Rings(s.P); float mid = s.Fbm(.05f, 3, 2), ru = Stuffs.Step(.05f, .45f, s.Fbm(.12f, 3, 5) + .25f * id - .05f), wire = Stuffs.Step(.12f, .50f, h); var c = Stuffs.Mix(color * .045f, color * (.85f + .5f * id + .5f * mid), wire * (.35f + .75f * h)); c = Stuffs.Mix(c, new Vector3(.24f, .12f, .06f) * (.15f + h), ru * .6f); return new(c, .42f + .35f * ru, .30f + .70f * wire, 0, 0, wire * (1 - .8f * ru)); }
        };
    }
    /// <summary>縦の筒に沿った、横・縦の長さ。</summary>
    public static Func<Vector3, Vector2> Round(float radius, Vector3 c = default) => p => new(Atan2(p.X - c.X, p.Z - c.Z) * radius, p.Y);

    // ───── 形の直し ─────
    /// <summary>破れたふち。at を通る平面から out の側を、ぎざぎざにちぎる。jag はぎざぎざの深さ、size は歯の幅。</summary>
    public static Shape Torn(this Shape s, Vector3 at, Vector3 outward, float jag = .02f, float size = .05f, float seed = 0)
    {
        outward = Vector3.Normalize(outward); var u = Vector3.Normalize(Vector3.Cross(outward, Abs(outward.Y) < .8f ? Vector3.UnitY : Vector3.UnitX)); var v = Vector3.Cross(outward, u); float Saw(float x) { x -= Floor(x); return x < .68f ? x / .68f : (1 - x) / .32f; }
        float F(Vector3 p) { var q = p - at; var flat = (u * Vector3.Dot(q, u) + v * Vector3.Dot(q, v)); float n = Sdf.Noise(flat / size + new Vector3(seed * 7.7f)), a = (Vector3.Dot(q, u) + .7f * Vector3.Dot(q, v)) / size + n * .8f + seed; return (jag * (Saw(a) - .5f + .9f * n) - Vector3.Dot(q, outward)) * .55f; }
        return s.Cut(Custom(F, s.Lo - new Vector3(.1f), s.Hi + new Vector3(.1f)));
    }
    /// <summary>平面 at・up より下を切り落とす。</summary>
    public static Shape Trim(this Shape s, Vector3 at, Vector3 up) { up = Vector3.Normalize(up); return s.Cut(Custom(p => Vector3.Dot(p - at, up), s.Lo - new Vector3(.1f), s.Hi + new Vector3(.1f))); }
    /// <summary>だ円の玉から作る、丸い鉄の覆い（肩当て・ひざ当て・兜の鉢）。at・up の平面より下を切り、切り口に太いふちを付ける。</summary>
    public static Shape Cup(Vector3 c, Vector3 r, Vector3 at, Vector3 up, float thick = .008f, float rim = .012f)
    {
        up = Vector3.Normalize(up); var solid = Egg(c, r); var shell = solid.Shell(thick).Trim(at, up); if (rim <= 0) return shell;
        var band = solid.Grow(thick * .5f).Shell(thick * 2).Trim(at, up).Trim(at + up * rim, -up); return shell.Add(band, .003f);
    }
    /// <summary>腕・すねを包む筒の板（籠手・すね当て）。a が付け根、b が先。open の向きを、開く角度 gap（度）だけ開ける。両端のふちは外へ反らす。ridge は open の反対側に立つ稜の高さ。</summary>
    public static Shape Cuff(Vector3 a, Vector3 b, float ra, float rb, Vector3 open, float gap = 120, float thick = .007f, float ridge = .006f)
    {
        var d = Vector3.Normalize(b - a); float len = Vector3.Distance(a, b); open = Vector3.Normalize(open - d * Vector3.Dot(open, d)); var side = Vector3.Cross(d, open); float half = gap * PI / 360, m = Max(ra, rb) * 1.35f + ridge;
        return Custom(p =>
        {
            var q = p - a; float y = Vector3.Dot(q, d), t = Math.Clamp(y / len, 0, 1); var o = q - d * y; float x0 = Vector3.Dot(o, open), x1 = Vector3.Dot(o, side), ang = Atan2(x1, -x0) /* 0 が稜の側 */, lip = Pow(Max(0, 1 - Min(t, 1 - t) / .14f), 2) * .12f, r = (ra + (rb - ra) * t) * (1 + .10f * Sin(PI * t) + lip) + ridge * Stuffs.Step(.35f, 0, Abs(ang));
            float w = Abs(o.Length() - r) - thick * .5f * (1 + 1.6f * lip / .12f), cut = (Abs(ang) - (PI - half)) * r; return Max(Max(w, cut), Max(-y, y - len)) * .8f;
        }, Vector3.Min(a, b) - new Vector3(m), Vector3.Max(a, b) + new Vector3(m), thick);
    }
    /// <summary>重ね板のすそ（草ずり）1 枚。上の端が原点、-Y へ垂れ、表が +Z。</summary>
    public static Shape Lame(float width, float len, float thick = .006f, float bow = .25f) => Plate(Smooth(new(-width * .46f, .008f), new(width * .46f, .008f), new(width * .54f, -len * .55f), new(width * .34f, -len), new(-width * .34f, -len), new(-width * .54f, -len * .55f)), thick, .002f, q => -bow * q.X * q.X / width * 2);
    /// <summary>鋲をまとめて置く。1 個 20 面ほど。</summary>
    public static Piece Rivets(this Builder b, string name, float r, Stuff stuff, string bone, IEnumerable<(Vector3 at, Vector3 face)> at) { var p = b.Add(name, Egg(default, new(r, r, r * .62f)), stuff, bone, r * .42f); p.Copies = at.Select(x => new Copy { At = x.at, Q = Frame(Abs(x.face.Y) < .9f ? Vector3.UnitY : Vector3.UnitX, x.face) }).ToList(); foreach (var c in p.Copies) c.Bone = bone.IndexOfAny(new[] { '*', ' ' }) < 0 ? bone : null; p.Max = 22; p.Shade = false; return p; }
    /// <summary>形の面の上へ点を寄せ、その点と面の向きを返す（鋲や飾りを面に沿わせる）。</summary>
    public static (Vector3 at, Vector3 face) On(Shape s, Vector3 p) { for (int i = 0; i < 12; i++) p -= Sdf.Grad(s.F, p, .001f) * s.F(p) * .9f; return (p, Sdf.Grad(s.F, p, .001f)); }

    // ───── 腰の鉄板 ─────
    /// <summary>腰から下がる鉄板（草ずり）の骨 tass_l・tass_r を足し、ももが前や外へ上がった分だけ板も開かせる。Build と Extra の後に呼ぶ。hinge は左の板の付け根。前の板は "tass_l" に付け、横の板は HalfHip で半分だけ付ける。</summary>
    public static void HipPlates(Biped j, Vector3 hinge, float follow = .70f)
    {
        var rig = j.Rig; var sides = new[] { (1, "_l"), (-1, "_r") }.Select(q => { Vector3 S(Vector3 v) => v with { X = v.X * q.Item1 }; rig.Add("tass" + q.Item2, "pelvis", S(hinge), .04f, S(hinge - new Vector3(0, .18f, 0)), true); return (side: q.Item1, bone: rig["tass" + q.Item2], leg: rig["thigh" + q.Item2], rest: S(j.Knee - j.Hip)); }).ToArray(); var before = j.Extra;
        j.Extra = (p, n, k, t) =>
        {
            before?.Invoke(p, n, k, t); foreach (var q in sides)
            {
                var d = Vector3.Transform(q.rest, p.R[q.leg]); float fwd = Atan2(d.Z, -d.Y) - Atan2(q.rest.Z, -q.rest.Y), wide = Atan2(d.X, -d.Y) * q.side - Atan2(q.rest.X, -q.rest.Y) * q.side, open = Max(-.05f, follow * fwd);
                p.R[q.bone] = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, q.side * (.25f * Max(0, open) + .6f * Max(0, wide))) * Quaternion.CreateFromAxisAngle(Vector3.UnitX, -open);
            }
        };
    }
    /// <summary>横の鉄板の割り当て：半分は骨盤、半分は tass。前の板の半分だけ振れる。</summary>
    public static Func<Vector3, List<(int, float)>> HalfHip(Rig rig, string side) => _ => new() { (rig["pelvis"], .5f), (rig["tass_" + side], .5f) };

    // ───── 剣 ─────
    /// <summary>まっすぐな両刃の剣。at は握りの真ん中、dir は刃の向き、edge は刃の付いた向き。len は握りより先の刃の長さ、width は刃の幅。刃は、つば・柄とは別の部品になる。</summary>
    public static void Sword(this Builder b, string name, Vector3 at, Vector3 dir, Vector3 edge, float len, float width, string bone, Stuff blade, Stuff hilt, Stuff grip, float guard = .10f, float hand = .062f)
    {
        var face = Vector3.Cross(edge, dir); // 刃の幅が X、平たい面が Z になる向きで作ってから置く
        var steel = Blade(len, width, width * .24f, len * .20f, 0, false, .72f).Move(0, hand + .012f, 0); b.Add(name, steel.Place(at, dir, face), blade, bone, 0, 1.2f);
        // つば：真ん中が厚く、両端が刃の側へ少し反って太る
        var cross = Join(.006f, Box(new(0, hand + .006f, 0), new(width * .62f, .013f, .013f), .004f), Tube((new(-guard, hand + .020f, 0), .0085f), (new(-guard * .6f, hand + .008f, 0), .0070f), (new(0, hand + .005f, 0), .0095f), (new(guard * .6f, hand + .008f, 0), .0070f), (new(guard, hand + .020f, 0), .0085f)), Ball(new(-guard, hand + .021f, 0), .0125f), Ball(new(guard, hand + .021f, 0), .0125f));
        var pommel = Join(.004f, Cone(new(0, -hand - .046f, 0), new(0, -hand - .006f, 0), .018f, .0145f, .005f).Stretch(new(1, 1, .8f)), Ball(new(0, -hand - .048f, 0), .010f)); b.Add(name + "hilt", Join(0, cross, pommel).Place(at, dir, face), hilt, bone);
        b.Add(name + "grip", Tube((new(0, -hand - .010f, 0), .0120f), (new(0, -.01f, 0), .0142f), (new(0, hand, 0), .0122f)).Bump(.002f, p => .0016f * Sin((p.Y + .16f * p.X) * 560)).Place(at, dir, face), grip, bone, 0, .6f);
    }

    // ───── 盾 ─────
    /// <summary>反った木の盾：板・鉄のふち・裏の帯・鋲。outline は XY に書いた外形、dome は真ん中のふくらみ。at は握りの位置、center は握りから見た盾の中心（X が盾の右、Y が上）、gap は手と板の間。arm は前腕の途中の点・前腕の向き・前腕の骨で、書くと籠手を巻く革帯が付く。戻り値の式は、盾の上の位置（X・Y）と浮かせる高さから、体の位置と表の向きを返す。</summary>
    public static Func<float, float, float, (Vector3 at, Vector3 face)> Shield(this Builder b, string name, Vector2[] outline, Vector3 at, Vector3 up, Vector3 face, Vector2 center, string bone, Stuff front, Stuff iron, Stuff strap, float dome = .06f, float gap = .035f, float rim = .016f, int rivets = 20, (Vector3 at, Vector3 dir, string bone)? arm = null)
    {
        up = Vector3.Normalize(up); face = Vector3.Normalize(face - up * Vector3.Dot(face, up)); var size = outline.Aggregate(Vector2.Max); float Bow(Vector2 q) => dome * (1 - Min(1.4f, q.X * q.X / (size.X * size.X) + q.Y * q.Y / (size.Y * size.Y)));
        var org = at + face * gap; var X = Vector3.Cross(up, face); Vector3 At(float x, float y, float z) => org + X * (center.X + x) + up * (center.Y + y) + face * z; Shape Put(Shape s) => s.Place(At(0, 0, 0), up, face);
        b.Add(name, Put(Plate(outline, .016f, .004f, Bow)), front, bone, .0060f, 1.3f);
        // ふち：外形をなぞる鉄の帯。始まりと終わりを重ねて輪にする
        int n = outline.Length; b.Add(name + "rim", Put(Bones.Strip(Enumerable.Range(0, n + 2).Select(i => { var q = outline[i % n]; var o = q / Max(1e-5f, q.Length()); var p = q - o * rim * .55f; return (new Vector3(p, Bow(p)), new Vector3(o * rim, -2 * dome * q.Length() / size.Y * rim * .5f), .0125f); }).ToArray())), iron, bone, 0, 1);
        (Vector3, Vector3) On(float x, float y, float lift) { var g = new Vector3(2 * dome * x / (size.X * size.X), 2 * dome * y / (size.Y * size.Y), 1); g = Vector3.Normalize(g); return (At(x, y, Bow(new(x, y)) + .008f) + (X * g.X + up * g.Y + face * g.Z) * lift, X * g.X + up * g.Y + face * g.Z); }
        if (rivets > 0) b.Rivets(name + "stud", .0085f, iron, bone, Enumerable.Range(0, rivets).Select(i => { var q = outline[i * n / rivets]; q *= 1 - rim * .7f / q.Length(); return On(q.X, q.Y, .006f); }));
        // 裏：握る縦の棒と、板の反りに沿う 2 本の横木。横木は端まで同じ厚みで浮かせ、鋲で留める
        var bar = Tube((up * -.075f + face * (gap - .004f), .009f), (up * -.055f, .0095f), (up * .055f, .0095f), (up * .075f + face * (gap - .004f), .009f)).Move(at); float half = size.X * .70f, sit = -.0155f; Shape Bat(float y) => Put(Plate(new Vector2[] { new(-half, y - .017f), new(half, y - .017f), new(half, y + .017f), new(-half, y + .017f) }, .017f, .004f, q => Bow(q) + sit));
        b.Add(name + "back", Join(0, bar, Bat(size.Y * .50f), Bat(-size.Y * .50f)), strap, bone, 0, .9f);
        b.Rivets(name + "nail", .0080f, iron, bone, from y in new[] { size.Y * .50f, -size.Y * .50f } from x in new[] { -.88f, -.05f, .88f } select (At(x * half, y, Bow(new(x * half, y)) + sit - .0085f), -face));
        // 前腕を巻く革帯。前腕は盾に対してねじれるので、板まで届く輪にすると端が宙へ突き出る。籠手を一周する帯だけにする
        if (arm is (Vector3 c, Vector3 d, string on)) { d = Vector3.Normalize(d); var u = Vector3.Normalize(face - d * Vector3.Dot(face, d)); var v = Vector3.Cross(d, u); b.Add(name + "strap", Bones.Strip(Enumerable.Range(0, 18).Select(i => { float a = i * PI / 8; var o = u * Cos(a) + v * Sin(a); return (c + o * .0485f, d * .0165f, .0034f); }).ToArray()).Grow(.0001f), strap, on, 0, .9f); }
        return On;
    }
    /// <summary>だ円の外形。n は点の数。</summary>
    public static Vector2[] Oval(float w, float h, int n = 40) => Enumerable.Range(0, n).Select(i => new Vector2(Sin(2 * PI * i / n) * w * .5f, Cos(2 * PI * i / n) * h * .5f)).ToArray();
}
