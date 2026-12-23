using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>
/// 衣を着た人型をまとめて組む。関節は左（X が正）の数字で書く。順番：数字を決める → Bones → Builder を作る → Wear（胴・袖）→ Hands → 顔や飾り → Clips。
/// 足を見せる時は Foot に足首の位置を入れる。足は床に残り、体の前後だけに付いていく。
/// </summary>
public sealed class Gown
{
    public Vector3 Head = new(0, 1.52f, .06f), Shoulder = new(.19f, 1.30f, .0f), ElbowL = new(.33f, 1.03f, .06f), WristL = new(.27f, .96f, .33f), ElbowR = new(.33f, 1.03f, .06f), WristR = new(.27f, .96f, .33f), KnuckleL = new(0, -.02f, .10f), KnuckleR = new(0, -.02f, .10f), PalmL = new(-1, -.2f, 0), PalmR = new(-1, -.2f, 0);
    public Ring[] Rings; public Pleats Folds = new(11, .045f, .22f, 14, .7f, 5); public Func<float, float> Low; public float Tear = .10f; public int Tears = 9, Cols = 6; public Func<float, float, float> More; public float Waist = .88f;
    public float Cuff = .115f, Upper = .085f, Droop = .16f; public bool Sleeves = true, Tool, Jaw; public Vector3? Foot; public float HandR = .042f, Curl = .4f, CurlR = .4f, Longer = 1.1f;
    public Rig Rig; public Drape Robe, SleeveL, SleeveR; public Skirt Skirt; /// <summary>布ごとに色を直す。渡された Drape の Read で、縁からの長さが分かる。</summary>
    public Func<Drape, Stuff, Stuff> Trim; public (Vector3 at, Vector3 dir)[] TipsL, TipsR; static Vector3 M(Vector3 v) => v with { X = -v.X };
    public Vector3 Axis = Vector3.UnitY; public Vector3 Grip => M(WristR + KnuckleR * .92f + Vector3.Normalize(PalmR) * HandR * .62f);
    public Rig Bones()
    {
        var r = Rig = new Rig(); r.Add("root", null, default); r.Add("body", "root", new(0, .85f, 0), .20f); r.B[^1].Under = 1; r.Add("chest", "body", new(0, 1.16f, 0), .18f); r.Add("neck", "chest", new(Head.X * .5f, Head.Y - .17f, Head.Z * .5f), .07f); r.Add("head", "neck", Head + new Vector3(0, -.08f, -.03f), .13f, Head + new Vector3(0, .22f, 0));
        if (Jaw) r.Add("jaw", "head", Head + new Vector3(0, -.05f, 0), .05f, Head + new Vector3(0, -.12f, .10f)); if (Tool) r.Add("tool", "root", Grip, 0, Grip + Axis * .5f);
        foreach (int q in new[] { -1, 1 }) { string s = q > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * q }; var (e, w, k) = q > 0 ? (ElbowL, WristL, KnuckleL) : (ElbowR, WristR, KnuckleR); r.Add("arm" + s, "chest", X(Shoulder), .065f); r.Add("fore" + s, "arm" + s, X(e), .055f); r.Add("hand" + s, "fore" + s, X(w), .035f, X(w + k)); if (Sleeves) { var c = X(Vector3.Lerp(e, w, .7f)); r.Add("cuff" + s, "fore" + s, c, .05f, c + new Vector3(0, -.12f - Droop * .8f, 0)); } if (Foot is Vector3 f) r.Add("foot" + s, "root", X(f), .06f, X(f + new Vector3(0, -.04f, .16f))); }
        Robe = MonsterForge.Robe.Body(Rings, Folds, Low, Tear, Tears, .011f, More); Skirt = MonsterForge.Robe.Columns(r, Robe, "body", Waist, Cols); return r;
    }
    /// <summary>胴と袖を足す。dye は布の色を後から直す（胴・袖の両方に掛かる）。</summary>
    public void Wear(Builder b, Vector3 main, Vector3 shade, Vector3 lining, Func<Stuff, Stuff> dye = null, float glow = .02f, float fade = .08f, float streak = .2f, float worn = .4f)
    {
        dye ??= s => s; Stuff C(Drape d) { var s = dye(MonsterForge.Robe.Fabric(main, shade, lining, MonsterForge.Robe.On(d), glow, fade, streak, worn, d)); return Trim == null ? s : Trim(d, s); } b.Add("robe", Robe.Shape, C(Robe)).Weight = Skirt.Weight(Rig); b.Folds("robe"); if (!Sleeves) return;
        foreach (int q in new[] { -1, 1 }) { string s = q > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * q }; var (e, w) = q > 0 ? (ElbowL, WristL) : (ElbowR, WristR); var d = MonsterForge.Robe.Sleeve(new[] { (X(Shoulder), Upper * .82f), (X(Vector3.Lerp(Shoulder, e, .5f)), Upper), (X(e), (Upper + Cuff) * .5f), (X(w), Cuff) }, new(6, .018f, .1f, 30, .7f, q > 0 ? 9 : 4), Droop, .04f, Tear * .5f, 6); if (q > 0) SleeveL = d; else SleeveR = d; b.Add("sleeve" + s, d.Shape, C(d)).Weight = MonsterForge.Robe.SleeveWeight(Rig, d, "chest", "arm" + s, "fore" + s, "cuff" + s); }
    }
    /// <summary>手と前腕。nail が 0 より大きければ、その長さの爪を付ける。</summary>
    public void Hands(Builder b, Stuff skin, float nail = 0, Vector3 nailColor = default, int fingers = 4)
    {
        foreach (int q in new[] { -1, 1 })
        {
            string s = q > 0 ? "_l" : "_r"; Vector3 X(Vector3 v) => v with { X = v.X * q }; var (e, w, k, n, c) = q > 0 ? (ElbowL, WristL, KnuckleL, PalmL, Curl) : (ElbowR, WristR, KnuckleR, PalmR, CurlR); var (h, tips) = Folk.Hand(w, w + k, n, HandR, c, fingers, Longer); var all = h.Add(Limb(Vector3.Lerp(e, w, .35f), w, HandR * .78f, HandR * .62f), .012f); b.Add("hand" + s, q > 0 ? all : all.Flip(), skin, $"hand{s} fore{s}", 0, 1.2f).Max = 1100;
            tips = tips.Select(t => (X(t.at), X(t.dir))).ToArray(); if (q > 0) TipsL = tips; else TipsR = tips; if (nail > 0 && !(Tool && q < 0)) foreach (var (at, dir) in tips) { var up = X(-n); b.Add("nail", Horn(at - dir * HandR * .12f, at + dir * nail * .5f + Vector3.Normalize(up) * nail * .10f, at + dir * nail, HandR * .24f, .8f), Bone(nailColor, nailColor * .4f, .3f), "hand" + s).Max = 50; }
        }
    }
    /// <summary>裾の上の場所へ付ける飾りの割り当て（その場所の布と一緒に動く）。</summary>
    public Func<Vector3, List<(int, float)>> On(Vector3 at) { var w = Skirt.Weight(Rig)(at); return _ => w; }
    public Floater Moves(Blow attack, float weight = .4f) => new() { Attack = attack, Skirt = Skirt, Hang = Sleeves ? new[] { "cuff_r", "cuff_l" } : Array.Empty<string>(), Weight = weight, Hover = Foot == null ? .06f : .0f, Bob = Foot == null ? .03f : .012f, Weapon = Tool ? "tool" : null, Two = false, Axis = Vector3.Normalize(Axis), Edge = Abs(Vector3.Normalize(Axis).Y) > .8f ? Vector3.UnitZ : -Vector3.UnitY };
    /// <summary>床に残る足。歩きでは左右を交互に出す。step は歩幅の半分（m）。</summary>
    public Action<Pose, string, float, float> Feet(float step = .16f, Action<Pose, string, float, float> more = null) => (p, n, u, t) =>
    {
        if (Foot != null) foreach (int q in new[] { 1, -1 }) { int k = Rig[q > 0 ? "foot_l" : "foot_r"]; var body = p.T[1]; float w = 2 * PI * u + (q > 0 ? 0 : PI), walk = n == "Walk" ? 1 : 0, d = n == "Death" ? Sdf.Smooth(.25f, .75f, u) : 0; float tilt = -16 * Cos(w) * walk * (Sin(w) > 0 ? 1 : .4f), up = Sin(Abs(tilt) * PI / 180) * (tilt > 0 ? .21f : .12f); p.T[k] = new Vector3(body.X, 0, body.Z) * (n == "Attack" ? .75f : n == "Hurt" ? .5f : 1) + new Vector3(.05f * q * d, .07f * Max(0, Cos(w)) * walk + up, step * Sin(w) * walk - .06f * d); p.R[k] = Props.Rx(tilt) * Props.Ry(24 * q * d); }
        more?.Invoke(p, n, u, t);
    };
}
