using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ビッグビー（047）。人の胴ほどもある大蜂。橙と黒の縞の腹を前へ曲げ、4 枚の白い羽で宙に止まる。</summary>
public static class BigBee
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .86f, 0), .17f, V(0, .92f, .14f)); rig.Add("head", "body", V(0, 1.03f, .15f), .14f, V(0, .98f, .40f)); rig.Add("abd", "body", V(0, .74f, -.12f), .17f, V(0, .16f, -.02f));
        foreach (var (n, x) in new[] { ("_l", 1f), ("_r", -1f) }) { rig.Add("wing" + n + "a", "body", V(.09f * x, 1.00f, -.06f), .02f, V(.84f * x, 1.34f, -.26f)); rig.Add("wing" + n + "b", "body", V(.09f * x, .93f, -.10f), .02f, V(.62f * x, .78f, -.34f)); rig.Add("feel" + n, "head", V(.05f * x, 1.12f, .30f), .012f, V(.17f * x, 1.18f, .52f)); }
        var c = new MultiLeg { Fly = true, Attack = Sting.Dive, Weight = .25f, Reach = .45f, Hover = .60f, Cycle = .6f, Flap = 34 };
        c.Legs(rig, "a", "body", V(.09f, .80f, .11f), V(.26f, .72f, .27f), V(.20f, .52f, .24f), V(.16f, .42f, .22f), .022f, 0, true); c.Legs(rig, "b", "body", V(.11f, .76f, .04f), V(.32f, .64f, .12f), V(.27f, .40f, .06f), V(.24f, .28f, .02f), .022f, .5f); c.Legs(rig, "c", "body", V(.10f, .73f, -.05f), V(.30f, .52f, -.18f), V(.27f, .16f, -.24f), V(.26f, .006f, -.24f), .024f, 0);
        c.Chains.Add(new Chain("feel_*") { Soft = .3f, Wag = 9, Beat = 2 });
        var b = new Builder("BigBee", rig, 19000) { AoSize = .13f };
        Vector3 orange = new(.70f, .34f, .025f), rust = new(.26f, .085f, .012f), black = new(.022f, .017f, .016f), white = new(.80f, .79f, .74f);
        var amber = Bitoru.Hard(orange, rust, .20f); var jet = Bitoru.Hard(black, black * .5f, .14f);
        // ───── 頭：左右へ張る大きな複眼、触角、かむあご ─────
        var eyes = Egg(default, V(.062f, .115f, .080f)).Turn(Vector3.UnitZ, 14).Move(.120f, 1.055f, .275f);
        var skull = Join(.03f, Egg(V(0, 1.05f, .245f), V(.140f, .150f, .110f)), Egg(V(0, .955f, .300f), V(.075f, .070f, .065f)), Ball(V(0, 1.15f, .27f), .055f)).Cut(eyes.Grow(.006f).Both(), .008f).Cut(Limb(V(-.05f, .985f, .37f), V(.05f, .985f, .37f), .006f, .006f), .006f);
        b.Add("head", skull, amber.Also(null, (s, t) => { t.Color = Mix(t.Color, black, .85f * Step(.022f, .008f, Abs(s.P.X)) * Step(1.05f, 1.09f, s.P.Y) + .7f * Step(.93f, .90f, s.P.Y)); return t; }), "head", detail: 1.3f);
        foreach (int x in new[] { 1, -1 }) { b.Add("eye", x > 0 ? eyes : eyes.Flip(), Quick.Facets(new(.075f, .035f, .018f), .010f), "head", detail: 1.3f); b.Add("jaw", Horn(V(.045f * x, .935f, .33f), V(.085f * x, .885f, .38f), V(.008f * x, .855f, .41f), .028f, .75f), jet, "head"); b.Add("feel", Tube(5, (V(.045f * x, 1.12f, .32f), .012f), (V(.10f * x, 1.23f, .40f), .010f), (V(.15f * x, 1.22f, .50f), .011f), (V(.17f * x, 1.14f, .56f), .008f)), jet, x > 0 ? "feel_l" : "feel_r").Max = 220; }
        for (int i = 0; i < 3; i++) b.Add("dot", Ball(V(.022f * (i - 1), 1.185f + (i == 1 ? .012f : 0), .295f), .011f), Flat(black, .08f), "head").Max = 50;
        // ───── 毛深い胸 ─────
        var chest = Join(.04f, Egg(V(0, .885f, 0), V(.170f, .175f, .175f)), Ball(V(0, .97f, .08f), .11f)); b.Add("chest", chest, Fur(new(.50f, .25f, .045f), new(.13f, .05f, .015f), p => p - V(0, 1.0f, .2f), .010f, .05f).Also(null, (s, t) => { t.Color = Mix(t.Color, black * 1.4f, .85f * Step(.06f, .02f, Abs(s.P.Z + .02f + .02f * s.Noise(.03f)))); return t; }), "body");
        b.Tufts("ruff", chest, p => Abs(p.Z + .02f) > .05f && p.Y > .78f ? 1 : 0, p => V(p.X * 3, .1f, p.Z > .05f ? .5f : -1), new(.66f, .40f, .10f), new(.26f, .12f, .03f), .075f, .011f, .026f, .32f, "body", null, 130, 3);
        // ───── 腹：細い腰から太くふくれ、下から前へ曲がる。縞 5 本 ─────
        var line = new (Vector3 p, float r)[] { (V(0, .80f, -.11f), .035f), (V(0, .74f, -.19f), .060f), (V(0, .62f, -.26f), .165f), (V(0, .46f, -.27f), .180f), (V(0, .31f, -.20f), .140f), (V(0, .20f, -.10f), .075f), (V(0, .15f, -.03f), .026f) };
        float Along(Vector3 p) { float best = 9, at = 0, len = 0; for (int i = 0; i + 1 < line.Length; i++) { var a = line[i].p; var e = line[i + 1].p - a; float t = Math.Clamp(Vector3.Dot(p - a, e) / e.LengthSquared(), 0, 1), d = Vector3.Distance(p, a + e * t); if (d < best) { best = d; at = len + t * e.Length(); } len += e.Length(); } return at; }
        const float Band = .118f; var abd = Rod(line).Bump(.010f, p => { float q = Along(p) / Band, f = q - Floor(q); return .009f * Step(0, .25f, f) * Step(1, .93f, f); }); b.Add("abd", abd, amber.Over(jet, s => { float q = Along(s.P) / Band, f = q - Floor(q) + .05f * s.Noise(.03f); return Along(s.P) < .09f ? 1 : Step(.52f, .58f, f); }), "abd", detail: 1.3f);
        b.Tufts("down", abd, p => { float q = Along(p) / Band, f = q - Floor(q); return q > 1 && f > .86f ? 1 : 0; }, p => V(p.X, -1, .3f + (p.Y < .4f ? 1 : 0)), new(.60f, .38f, .12f), new(.20f, .09f, .03f), .035f, .0060f, .018f, .3f, "abd", null, 90, 3);
        b.Add("sting", Horn(V(0, .165f, -.05f), V(0, .115f, .04f), V(0, .085f, .175f), .028f, .85f), Flat(black, .10f), "abd", detail: 1.4f); b.Add("drop", Ball(V(0, .083f, .172f), .010f), Slime(new(.45f, .55f, .12f), new(.2f, .3f, .04f)), "abd").Max = 60;
        // ───── 羽：白く透ける膜と太い脈 ─────
        foreach (var (n, len, wide, at, turn, up) in new[] { ("a", .86f, .175f, V(.08f, 1.00f, -.06f), 14f, 26f), ("b", .60f, .150f, V(.08f, .93f, -.10f), 22f, -14f) })
        {
            var outline = Smooth(new(0, .018f), new(len * .35f, wide * .52f), new(len * .75f, wide * .62f), new(len, wide * .10f), new(len * .88f, -wide * .75f), new(len * .45f, -wide), new(len * .12f, -wide * .35f), new(0, -.018f)); Shape Put(Shape q) => q.Turn(Vector3.UnitZ, up).Turn(Vector3.UnitY, turn).Move(at);
            var vein = Put(Join(.004f, Tube(5, (V(0, .010f, 0), .013f), (V(len * .35f, wide * .47f, 0), .010f), (V(len * .75f, wide * .57f, 0), .008f), (V(len * .985f, wide * .10f, 0), .004f)), Tube(5, (V(0, -.004f, 0), .011f), (V(len * .4f, wide * .06f, 0), .007f), (V(len * .88f, -wide * .20f, 0), .003f)), Tube(5, (V(len * .16f, 0, 0), .007f), (V(len * .42f, -wide * .42f, 0), .006f), (V(len * .66f, -wide * .80f, 0), .003f)), Tube(5, (V(len * .52f, wide * .02f, 0), .005f), (V(len * .60f, wide * .30f, 0), .004f), (V(len * .66f, wide * .52f, 0), .003f))));
            var film = new Stuff { Height = s => .0008f * Veins(s.P, .075f, 16), Paint = s => { float v = Veins(s.P, .075f, 16); return new(Mix(new Vector3(.62f, .64f, .62f), white, v), .22f, 1, 1, .05f); } }; var w = Put(Plate(outline, .0045f, .001f)); var stem = Flat(white, .3f);
            b.Add("wing_l" + n, w, film, "wing_l" + n).AsIs = true; b.Add("wing_r" + n, w.Flip(), film, "wing_r" + n).AsIs = true; b.Add("vein", vein, stem, "wing_l" + n).Max = 420; b.Add("vein", vein.Flip(), stem, "wing_r" + n).Max = 420;
        }
        b.Add("thigh", Quick.Joint(.22f, .024f, .030f, .018f), jet).Copies = c.On("thigh", .22f); b.Add("shin", Quick.Joint(.26f, .018f, .022f, .012f), amber).Copies = c.On("shin", .26f); b.Add("foot", Join(.004f, Limb(default, V(0, .10f, 0), .012f, .008f), Horn(V(0, .09f, 0), V(.016f, .115f, 0), V(.012f, .14f, 0), .007f).Both()), jet).Copies = c.On("foot", .14f);
        return b.Make(size, (r, m) => c.Clips("BigBee", r, m));
    }
}
