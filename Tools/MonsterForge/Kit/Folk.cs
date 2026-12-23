using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>人の形をした敵の部品：筋肉の付いた体・手・素足・顔。どれも左だけを書き、Both で右も作る。</summary>
public static class Folk
{
    /// <summary>筋肉の付いた胴と手足。手と足先は入らない（Hand・Foot を足す）。arm・leg は太さの半径、chest は胸の（横・縦・前後）の半径、gut は腹の太さ、tone は筋肉の盛り上がり（0〜1.3）。</summary>
    public static Shape Muscle(Biped j, float arm, float leg, Vector3 chest, float gut = .72f, float tone = 1, float neck = 0)
    {
        j.Draft(arm, leg, chest, gut); float cx = chest.X, cy = chest.Y, cz = chest.Z, nk = neck > 0 ? neck : arm * 1.15f, t = tone; Vector3 up = (j.Chest + j.Neck) / 2, S = j.Shoulder, E = j.Elbow, W = j.Wrist, H = j.Hip, K = j.Knee, A = j.Ankle; static Vector3 L(Vector3 a, Vector3 b, float k) => Vector3.Lerp(a, b, k);
        var front = Vector3.UnitZ; var core = Join(cz * .45f, Egg(up, new(cx * .92f, cy, cz * .92f)), Egg(L(j.Spine, j.Chest, .35f) + new Vector3(0, 0, cz * .10f * gut), new(cx * gut, (j.Chest.Y - j.Pelvis.Y) * .72f, cz * gut * 1.05f)), Egg(j.Pelvis, new(H.X + leg * .95f, leg * 1.35f, leg * 1.25f)), Limb(L(j.Chest, j.Neck, .8f), j.Head, nk * 1.15f, nk * .95f));
        var half = Join(arm * .35f, Egg(up + new Vector3(cx * .44f, cy * .16f, cz * .62f), new(cx * .50f, cy * .40f, cz * (.30f + .14f * t))), Limb(j.Neck + new Vector3(nk * .5f, -nk * .1f, -cz * .15f), S + new Vector3(-arm * .2f, arm * .35f, 0), nk * .75f, arm * .85f), Egg(up + new Vector3(cx * .62f, -cy * .28f, -cz * .22f), new(cx * .36f, cy * .62f, cz * .55f)), Egg(j.Pelvis + new Vector3(H.X * .95f, -leg * .35f, -leg * .75f), new(leg * 1.02f, leg * 1.15f, leg * .90f)));
        var limb = Join(arm * .30f, Egg(S + new Vector3(arm * .12f, -arm * .15f, 0), new(arm * (1.18f + .22f * t), arm * (1.35f + .25f * t), arm * (1.18f + .18f * t))), Limb(S, E, arm * .98f, arm * .76f), Egg(default, new(arm * .62f, Vector3.Distance(S, E) * .33f, arm * (.62f + .16f * t))).Place(L(S, E, .52f) + front * arm * .42f, E - S, front), Egg(default, new(arm * .60f, Vector3.Distance(S, E) * .36f, arm * (.58f + .14f * t))).Place(L(S, E, .46f) - front * arm * .42f, E - S, front),
            Limb(E, W, arm * .80f, arm * .52f), Egg(default, new(arm * (.84f + .10f * t), Vector3.Distance(E, W) * .34f, arm * (.80f + .08f * t))).Place(L(E, W, .26f), W - E, front), Ball(E - front * arm * .35f, arm * .50f));
        var limb2 = Join(leg * .30f, Limb(H, K, leg * 1.08f, leg * .74f), Egg(default, new(leg * .82f, Vector3.Distance(H, K) * .40f, leg * (.70f + .16f * t))).Place(L(H, K, .42f) + front * leg * .42f, K - H, front), Egg(default, new(leg * .70f, Vector3.Distance(H, K) * .36f, leg * .62f)).Place(L(H, K, .55f) - front * leg * .38f, K - H, front), Ball(K + front * leg * .30f, leg * .58f), Limb(K, A, leg * .74f, leg * .44f), Egg(default, new(leg * (.66f + .08f * t), Vector3.Distance(K, A) * .30f, leg * (.62f + .14f * t))).Place(L(K, A, .28f) - front * leg * .32f, A - K, front));
        // 胸の真ん中・腹の 6 つの山・背すじの溝
        float top = up.Y - cy * .30f, low = j.Pelvis.Y + leg * .4f, wide = cx * gut; return core.Add(half.Both(), arm * .45f).Add(limb2.Both(), leg * .35f).Add(limb.Both(), arm * .35f).Bump(cz * .10f, p =>
        {
            float x = Abs(p.X), y = p.Y, r = 0; if (t <= 0) return 0; float mid = Step(cx * .16f, 0, x); if (p.Z > cz * .3f) { r -= mid * cz * .055f * Step(low, low + cy * .3f, y) * Step(up.Y + cy * .75f, up.Y + cy * .45f, y); float on = Step(low, low + cy * .2f, y) * Step(top + cy * .1f, top - cy * .08f, y) * Step(wide * .62f, wide * .42f, x); r -= on * cz * .05f * Pow(Abs(Cos((y - low) / Max(.01f, top - low) * PI * 3)), 6); r -= cz * .04f * Step(wide * .10f, 0, Abs(x - wide * .55f)) * Step(low, low + cy * .3f, y) * Step(top + cy * .1f, top - cy * .1f, y); } else if (p.Z < 0) r -= mid * cz * .07f * Step(low, low + cy * .3f, y) * Step(up.Y + cy * .9f, up.Y + cy * .5f, y); return r * t;
        });
    }
    /// <summary>左手。w 手首、k 指の付け根、n 手のひらの向き、r 手の幅の半分。curl は 0 で伸び、1 で握る。戻り値の Tips は指先（爪を付ける所と向き。最後が親指）。</summary>
    public static (Shape S, (Vector3 at, Vector3 dir)[] Tips) Hand(Vector3 w, Vector3 k, Vector3 n, float r, float curl = .4f, int fingers = 4, float longer = 1)
    {
        float len = Vector3.Distance(w, k); var d = Vector3.Normalize(k - w); n = Vector3.Normalize(n - d * Vector3.Dot(n, d)); var s = Vector3.Cross(d, n); if (s.Z < 0 || Abs(s.Z) < .2f && s.X < 0) s = -s; var parts = new List<Shape>(); var tips = new List<(Vector3, Vector3)>(); float f = r * (fingers > 3 ? .31f : .40f);
        for (int i = 0; i < fingers; i++)
        {
            float u = fingers == 1 ? 0 : 1 - 2f * i / (fingers - 1), size = (1 - .16f * Pow(Abs(u - .25f), 1.6f)) * longer; var at = w + d * len * .78f + s * u * r * .72f; parts.Add(Limb(w + d * len * .05f + s * u * r * .35f, at, r * .46f, f * 1.12f)); var q = at; float bend = 0;
            for (int z = 0; z < 3; z++) { bend += (z == 0 ? 62 : z == 1 ? 82 : 52) * curl * PI / 180 + .06f; var dir = d * Cos(bend) + n * Sin(bend) + s * u * .10f * (1 - curl); dir = Vector3.Normalize(dir); var e = q + dir * len * (z == 0 ? .42f : z == 1 ? .30f : .22f) * size; parts.Add(Limb(q, e, f * (1 - .10f * z), f * (.92f - .10f * z))); q = e; if (z == 2) tips.Add((e, dir)); }
        }
        { var a = w + d * len * .22f + s * r * .45f + n * r * .10f; var m = a + Vector3.Normalize(d * .75f + s * .75f + n * (.25f + .3f * curl)) * len * .42f; var dir = Vector3.Normalize(d * .9f + s * .15f * (1 - curl) + n * (.3f + .9f * curl)); var e = m + dir * len * .40f; parts.Add(Limb(a, m, f * 1.5f, f * 1.12f)); parts.Add(Limb(m, e, f * 1.12f, f * .92f)); tips.Add((e, dir)); }
        return (Join(f * .55f, parts.ToArray()), tips.ToArray());
    }
    /// <summary>左の素足。r は足の幅の半分。戻り値の Tips は指先。</summary>
    public static (Shape S, (Vector3 at, Vector3 dir)[] Tips) Foot(Biped j, float r, int toes = 5)
    {
        Vector3 A = j.Ankle, B = j.Ball, T = j.Toe; var d = Vector3.Normalize((T - A) with { Y = 0 }); var s = new Vector3(d.Z, 0, -d.X); var parts = new List<Shape> { Limb(A, (A - d * r * .7f) with { Y = r * .55f }, r * .75f, r * .55f), Limb(A + d * r * .3f, B with { Y = r * .60f }, r * .78f, r * .56f), Limb((A - d * r * .7f) with { Y = r * .45f }, (B - s * r * .3f) with { Y = r * .42f }, r * .45f, r * .42f), Egg(B with { Y = r * .42f }, new(r * .95f, r * .42f, r * .80f)) }; var tips = new List<(Vector3, Vector3)>();
        for (int i = 0; i < toes; i++) { float u = toes == 1 ? 0 : 1 - 2f * i / (toes - 1), f = r * (i == toes - 1 ? .36f : .25f) * (toes < 5 ? 1.35f : 1); var a = (B + s * u * r * .68f + d * r * .3f) with { Y = f * 1.1f }; var e = (T + s * u * r * .86f - d * r * .55f * Step(-1, 1, u)) with { Y = f * .95f }; parts.Add(Limb(a, e, f, f * .88f)); tips.Add((e, d + s * u * .15f)); }
        return (Join(r * .16f, parts.ToArray()), tips.ToArray());
    }
    /// <summary>両手。r は手の幅の半分、left・right は握り具合。戻り値の Tips は左手の指先。</summary>
    public static (Shape S, (Vector3 at, Vector3 dir)[] Tips) Hands(Biped j, float r, float left = .4f, float right = .4f, int fingers = 4, float longer = 1) { var n = new Vector3(-1, 0, .15f); var a = Hand(j.Wrist, j.Knuckle, n, r, left, fingers, longer); var c = left == right ? a : Hand(j.Wrist, j.Knuckle, n, r, right, fingers, longer); return (a.S.Add(c.S.Flip()), a.Tips); }
    /// <summary>両手で握る所（左手。右手は X の符号を変える）。武器はここへ、Z 向きに置く。</summary>
    public static Vector3 Grip(Biped j) => Vector3.Lerp(j.Wrist, j.Knuckle, .72f) + new Vector3(-.10f, 0, 0) * Vector3.Distance(j.Wrist, j.Knuckle);
    /// <summary>短い腰布の割り当て。裾へ行くほど、左右の太ももに付いて動く。揺れ物の衣（Skirt）を使うほど長くない時に使う。</summary>
    public static Func<Vector3, List<(int bone, float w)>> Kilt(Rig r, float top, float low, float follow = .55f) { int p = r["pelvis"], a = r["thigh_l"], c = r["thigh_r"]; return v => { float w = follow * Step(top, low, v.Y), s = Step(-(top - low) * .35f, (top - low) * .35f, v.X); return new() { (p, 1 - w), (a, w * s), (c, w * (1 - s)) }; }; }
    /// <summary>体つき body をふくらませて切り分けた、全身の板鎧。板は 1 枚ずつ別の部品で、継ぎ目に中の体が見える。thick は体からの浮き（m）、flare は縁の反り。trim は縁取りの質感（無ければ付けない）。mark を true にした所だけ作る。</summary>
    public static void Suit(this Builder b, Biped j, Shape body, Stuff plate, float thick, float flare = 1.3f, int lames = 3, Func<string, Stuff> each = null, string skip = "")
    {
        // 式は外箱の外へはみ出すと面を張れないので、外箱の少し内側で必ず閉じる
        static Shape Bound(Func<Vector3, float> f, Vector3 lo, Vector3 hi) => Custom(p => { var q = Vector3.Max(lo + new Vector3(.004f) - p, p - hi + new Vector3(.004f)); return Max(f(p), Max(q.X, Max(q.Y, q.Z))); }, lo, hi);
        float H = j.Crown.Y; Vector3 up = (j.Chest + j.Neck) / 2; Stuff St(string n) => each?.Invoke(n) ?? plate; bool Has(string n) => !skip.Split(' ').Contains(n); static Vector3 L(Vector3 a, Vector3 c, float k) => Vector3.Lerp(a, c, k);
        // 骨 a→c の u0〜u1 の間を覆う筒。両端は反って厚くなる
        Shape Sleeve(Vector3 a, Vector3 c, float u0, float u1, float reach, float g) { var d = Vector3.Normalize(c - a); float len = Vector3.Distance(a, c), lo = u0 * len, hi = u1 * len; var f = body.F; var region = Cone(a + d * lo, a + d * hi, reach, reach, .004f); return Bound(p => { float t = Vector3.Dot(p - a, d), e = Min(t - lo, hi - t); return Max(f(p) - g * (1 + (flare - 1) * Step(.022f * H / 1.8f, .004f, e)), region.F(p)); }, Vector3.Min(a, c) - new Vector3(reach), Vector3.Max(a, c) + new Vector3(reach)); }
        void Both(string name, Shape s, string bone, float detail = 1) { b.Add(name + "_l", s, St(name), string.Join(' ', bone.Split(' ').Select(x => x + "_l")), 0, detail); b.Add(name + "_r", s.Flip(), St(name), string.Join(' ', bone.Split(' ').Select(x => x + "_r")), 0, detail); }
        float arm = Vector3.Distance(j.Shoulder, j.Elbow) * .42f, leg = Vector3.Distance(j.Hip, j.Knee) * .40f;
        if (Has("breast")) b.Add("breast", Bound(p => { float y = p.Y, lo = j.Chest.Y - .045f * H + .10f * Abs(p.X), hi = j.Neck.Y - .012f * H; float e = Min(y - lo, hi - y); return Max(body.F(p) - thick * 1.25f * (1 + (flare - 1) * Step(.03f, .004f, e)) - .010f * H * Step(.05f * H, 0, Abs(p.X)) * (p.Z > 0 ? 1 : .2f), Max(-e, Abs(p.X) - j.Shoulder.X * .84f)); }, new(-j.Shoulder.X * 1.3f, j.Chest.Y - .07f * H, -.3f * H), new(j.Shoulder.X * 1.3f, j.Neck.Y, .3f * H)), St("breast"), "chest spine", 0, 1.2f);
        for (int i = 0; i < lames; i++) { float y1 = Mathf(j.Chest.Y - .03f * H, j.Pelvis.Y + .01f * H, (i) / (float)lames), y0 = Mathf(j.Chest.Y - .03f * H, j.Pelvis.Y + .01f * H, (i + 1.15f) / lames); int z = i; if (Has("lame")) b.Add("lame", Bound(p => { float e = Min(p.Y - y0, y1 - p.Y), u = Math.Clamp((y1 - p.Y) / (y1 - y0), 0, 1); return Max(body.F(p) - thick * (.6f + 1.0f * u), -e); }, new(-.3f * H, y0 - .01f, -.3f * H), new(.3f * H, y1 + .01f, .3f * H)), St("lame"), i < lames / 2f ? "spine chest" : "pelvis spine", 0, .8f); }
        if (Has("tasset")) foreach (int s in new[] { 1, -1 }) b.Add("tasset" + (s > 0 ? "_l" : "_r"), Plate(Smooth(new(-.052f, .01f), new(.052f, .01f), new(.066f, -.06f), new(.050f, -.125f), new(0, -.150f), new(-.050f, -.125f), new(-.066f, -.06f)), .007f, .002f, q => -3.4f * q.X * q.X - .10f * q.Y).Size(H / 1.8f * 1.15f).Turn(Vector3.UnitY, 34 * s).Move(new Vector3(j.Hip.X * 1.05f * s, j.Pelvis.Y + .02f * H, j.RLeg * 1.45f + thick)), St("tasset"), "pelvis thigh" + (s > 0 ? "_l" : "_r"));
        if (Has("pauldron")) { var S = j.Shoulder; for (int i = 0; i < 2; i++) { float r = j.RArm * (1.95f - .20f * i) + thick; var c = S + new Vector3(.010f * H + .012f * H * i, -.004f * H - .034f * H * i, 0); Both("pauldron", Egg(c, new(r, r * .86f, r * 1.02f)).Shell(.008f * H / 1.8f).Cut(Custom(p => (p.Y - c.Y + r * .22f + .35f * (p.X - c.X)) , c - new Vector3(r * 1.4f), c + new Vector3(r * 1.4f)), .002f), i == 0 ? "clav arm" : "arm"); } }
        if (Has("rere")) Both("rere", Sleeve(j.Shoulder, j.Elbow, .38f, .84f, arm * .85f, thick), "arm", .7f); if (Has("couter")) Both("couter", Join(.01f, Egg(j.Elbow - new Vector3(0, 0, .008f * H), new Vector3(1, 1, 1.05f) * (j.RArm * .98f + thick * .8f)), Horn(j.Elbow - new Vector3(0, 0, j.RArm * .6f), j.Elbow - new Vector3(0, 0, j.RArm * 1.3f), j.Elbow + new Vector3(j.RArm * .3f, 0, -j.RArm * 1.9f), j.RArm * .45f)), "fore", .6f); if (Has("vam")) Both("vam", Sleeve(j.Elbow, j.Wrist, .16f, 1.03f, arm * .80f, thick), "fore", .8f);
        if (Has("cuisse")) Both("cuisse", Sleeve(j.Hip, j.Knee, .30f, .90f, leg * .52f, thick), "thigh", .8f); if (Has("poleyn")) Both("poleyn", Join(.012f, Egg(j.Knee + new Vector3(0, 0, .012f * H), new Vector3(1, 1.05f, 1) * (j.RLeg * .84f + thick * .7f)), Horn(j.Knee + new Vector3(0, .01f * H, j.RLeg * .7f), j.Knee + new Vector3(0, .02f * H, j.RLeg * 1.25f), j.Knee + new Vector3(0, .045f * H, j.RLeg * 1.5f), j.RLeg * .4f)), "shin", .6f); if (Has("greave")) Both("greave", Sleeve(j.Knee, j.Ankle, .12f, .96f, leg * .52f, thick), "shin", .9f);
        if (Has("boot")) { var A = j.Ankle; var T = j.Toe; float r = j.RLeg * .62f; var boot = Join(.02f, Limb(A, A + new Vector3(0, -.01f * H, -.012f * H), r * 1.1f, r * .95f), Limb(A with { Y = r * .8f }, j.Ball with { Y = r * .62f }, r, r * .86f), Limb(j.Ball with { Y = r * .60f }, T with { Y = r * .42f }, r * .86f, r * .42f)).Bump(.01f, p => .005f * H / 1.8f * Abs(Sin((p.Z - A.Z) * 85 / H))).And(Box(new(0, H * .5f + .004f, 0), new(H, H * .5f, H)), .006f); Both("boot", boot, b.Rig["toe_l"] >= 0 ? "foot toe" : "foot", .8f); }
        static float Mathf(float a, float c, float k) => a + (c - a) * k;
    }
    /// <summary>顔の作り分け。長さは頭の高さ（あご〜頭頂）を 1 とする割合。</summary>
    public sealed class Look { public float Jaw = 1, Brow = 1, Nose = 1, Mouth = 1, Open = 0, Eye = 1, Cheek = 1, Ear = 1, Tilt = 0; public bool One, NoEars, Pointed; public Vector3 Iris = new(.25f, .35f, .45f), White = new(.62f, .56f, .48f); public float Glow; public bool Slit; public float Fang; }
    /// <summary>人の頭。at は頭の真ん中（両耳の間）、k は頭の高さ（m）。上の形を返すので体へ Add で溶かす。目と歯はここで足す。骨は head、口を開ける時は rig に jaw があればそこへあごを分けずに、形で開けておく。目と口の場所は "eye"・"mouth" の印で読める（Maws.Mouthed に渡せる）。</summary>
    public static Shape Head(this Builder b, Vector3 at, float k, Look f = null, string bone = "head", string n = "")
    {
        f ??= new(); static Vector3 V(float x, float y, float z) => new(x, y, z); var tilt = Quaternion.CreateFromAxisAngle(Vector3.UnitX, f.Tilt * PI / 180); Vector3 P(Vector3 v) => at + Vector3.Transform(v * k, tilt); Shape Put(Shape s) => s.Size(k).Spin(tilt).Move(at); float o = f.Open;
        var s = Join(.10f, Egg(V(0, .13f, -.05f), V(.335f, .385f, .415f)), Egg(V(0, -.17f - .05f * o, .06f), V(.255f * f.Jaw, .27f, .31f)), Egg(V(0, -.385f - .10f * o, .245f), V(.115f * f.Jaw, .080f, .085f))); s = s.Add(Join(.03f, Egg(V(.205f, -.065f, .255f), V(.085f, .060f, .085f) * f.Cheek), Limb(V(.235f * f.Jaw, -.20f, .02f), V(.13f * f.Jaw, -.37f - .08f * o, .20f), .055f, .050f)).Both(), .06f);
        s = f.One ? s.Add(Limb(V(-.17f, .155f, .335f), V(.17f, .155f, .335f), .060f * f.Brow, .060f * f.Brow), .06f) : s.Add(Join(.02f, Limb(V(.045f, .085f, .375f), V(.225f, .125f, .285f), .042f * f.Brow, .034f * f.Brow)).Both(), .05f);
        if (f.Nose > 0) s = s.Add(Join(.03f, Limb(V(0, .055f, .365f), V(0, -.115f, .365f + .105f * f.Nose), .034f, .046f * f.Nose), Ball(V(.045f * f.Nose, -.130f, .385f + .035f * f.Nose), .034f * f.Nose).Both()), .035f).Cut(Egg(V(.028f * f.Nose, -.165f, .405f + .045f * f.Nose), V(.014f, .018f, .020f)).Both(), .01f);
        float er = .066f * f.Eye; var eye = f.One ? V(0, .045f, .385f) : V(.130f, .015f, .345f); var pit = Egg(eye + V(0, .002f, .055f), V(er * 1.28f, er * .80f, er * 1.1f)); s = s.Cut((f.One ? pit : pit.Turn(Vector3.UnitZ, 6, eye).Both()).Tag("eye" + n), .022f);
        float mw = .125f * f.Mouth, my = -.262f; s = s.Add(Join(.015f, Egg(V(0, my + .030f + .02f * o, .365f), V(mw, .026f, .040f)), Egg(V(0, my - .030f - .10f * o, .355f), V(mw * .9f, .028f, .040f))), .03f); var slit = Egg(V(0, my - .04f * o, .40f), V(mw * 1.05f, .009f + .080f * o, .11f + .06f * o)).Tag("mouth" + n); s = s.Cut(slit, .008f);
        if (!f.NoEars) s = s.Add((f.Pointed ? Horn(V(.30f, -.02f, .0f), V(.40f, .08f, -.06f), V(.56f, .22f * f.Ear, -.16f), .075f).Stretch(V(1, 1, .7f)) : Join(.02f, Ring(V(.335f, .015f, -.02f), V(1, .1f, .35f), .062f * f.Ear, .020f), Egg(V(.325f, .01f, -.02f), V(.018f, .070f, .055f) * f.Ear), Ball(V(.325f, -.085f, .0f), .026f))).Both(), .02f);
        foreach (int q in f.One ? new[] { 0 } : new[] { 1, -1 }) b.Eye("eye" + n, P(f.One ? eye + V(0, 0, -er * .35f) : V(eye.X * q, eye.Y, eye.Z - er * .15f)), er * k, Vector3.Transform(V(q * .10f, -.03f, 1), tilt), f.Iris, bone, .52f, slit: f.Slit, glow: f.Glow, white: f.White).Max = f.One ? 420 : 200;
        if (o > .15f) { float w = mw * .85f; b.Teeth("teeth" + n, 10, t => P(V((2 * t - 1) * w, my + .012f + .012f * o, .372f - .06f * Pow(2 * t - 1, 2))), t => Vector3.Transform(V(0, -1, 0), tilt), t => Vector3.Transform(V((2 * t - 1) * .5f, 0, 1), tilt), .040f * k, .013f * k, bone, t => 1 + f.Fang * (Abs(Abs(2 * t - 1) - .55f) < .15f ? 1.2f : 0), new(.76f, .70f, .52f)); b.Teeth("teeth_low" + n, 8, t => P(V((2 * t - 1) * w * .85f, my - .018f - .105f * o, .360f - .06f * Pow(2 * t - 1, 2))), t => Vector3.Transform(V(0, 1, 0), tilt), t => Vector3.Transform(V((2 * t - 1) * .5f, 0, 1), tilt), .036f * k, .012f * k, bone, t => 1 + f.Fang * (Abs(Abs(2 * t - 1) - .8f) < .15f ? 1 : 0), new(.76f, .70f, .52f)); }
        return Put(s);
    }
    /// <summary>人型の背に付けるコウモリの翼の 1 組。骨は片側 5 本。tips は前の縁から順に 3 本の指の先、bulge は指の反り。</summary>
    public static (Wing l, Wing r) Bat(Rig rig, Vector3 root, Vector3 elbow, Vector3 wrist, Vector3 low, Vector3[] tips, float arm = .03f, float bulge = .10f, int tears = 4, int seed = 3)
    {
        Vector3 Mid(Vector3 a, Vector3 b, float k) { var d = b - a; var n = new Vector3(d.Y, -d.X, 0); if (n.X < 0) n = -n; return (a + b) / 2 + n * bulge * k + new Vector3(0, 0, .03f); }
        var l = new Wing { Body = "chest", Hip = "spine", Shoulder = root, Elbow = elbow, Wrist = wrist, Low = low, ArmR = arm, FingerR = arm * .42f, Lead = 1.5f, Tears = tears, Holes = 1, Seed = seed, Joints = new[] { 1, 1, 1 }, Nu = 5, Nt = 7, Fingers = tips.Select((q, i) => new[] { Mid(wrist, q, 1.6f - .7f * i), q }).ToArray() };
        var r = l.Other(seed + 5); l.Bones(rig); r.Bones(rig); return (l, r);
    }
    /// <summary>人型を宙に浮かせる。h は浮く高さ（m）。足は後ろへ流れて垂れ、倒れる時は床へ降りる。</summary>
    public static void Afloat(this Biped j, float h, float thigh = -14, float shin = 34, float foot = 34)
    {
        var old = j.Extra; j.Extra = (p, n, a, t) =>
        {
            old?.Invoke(p, n, a, t); var r = j.Rig; float k = n == "Death" ? 1 - Step(.05f, .42f, t) : 1; float w = n == "Walk" ? 2 * PI * t / j.Cycle : 2 * PI * t / j.IdleSec; if (n is "Attack" or "Hurt" or "Death") w = 0; p.T[0] += new Vector3(0, k * (h + (n is "Idle" or "Walk" ? .03f * h / .2f * Sin(w) : 0)), 0);
            foreach (int s in new[] { 1, -1 }) { string x = s > 0 ? "_l" : "_r"; void Set(string b, float deg) { int i = r[b + x]; if (i >= 0) p.R[i] = Quaternion.Slerp(p.R[i], Quaternion.CreateFromAxisAngle(Vector3.UnitX, deg * PI / 180), k); } float o = s * 5 + 3 * Sin(w + s); Set("thigh", thigh + o + (n == "Walk" ? 16 : 0)); Set("shin", shin - o); Set("foot", foot); }
        };
    }
    /// <summary>左右の手足の爪を、指先の一覧から付ける。</summary>
    public static void Nails(this Builder b, string name, (Vector3 at, Vector3 dir)[] tips, float len, float r, Vector3 color, string bone, Vector3 up, float hook = .05f) => b.Claws(name, len, r, color, hook, tips.SelectMany(t => new[] { 1, -1 }.Select(s => (t.at with { X = t.at.X * s }, t.dir with { X = t.dir.X * s }, up with { X = up.X * s }, 1f, bone + (s > 0 ? "_l" : "_r")))).ToArray());
}
