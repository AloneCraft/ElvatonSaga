using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>デスアーント（029）。桃色の目と背、黄色い節を持つ、青い鋼のような大アリ。頭を低く、腹を高く構える。</summary>
public static class DeathAnt
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", V(0, .52f, 0), .13f, V(0, .50f, .24f)); rig.Add("head", "body", V(0, .48f, .27f), .12f, V(0, .26f, .52f)); rig.Add("abd", "body", V(0, .56f, -.26f), .15f, V(0, .82f, -.72f));
        foreach (var (n, x) in new[] { ("_l", 1f), ("_r", -1f) }) { rig.Add("jaw" + n, "head", V(.085f * x, .27f, .50f), .03f, V(.03f * x, .13f, .70f)); rig.Add("feel" + n, "head", V(.075f * x, .50f, .44f), .012f, V(.24f * x, .52f, .70f)); }
        var c = new MultiLeg { Attack = Sting.Bite, Death = Husk.Flip, Weight = .2f, Reach = .45f, Cycle = .5f, Lift = .09f, Probe = .4f, Press = 1 };
        c.Legs(rig, "a", "body", V(.09f, .43f, .14f), V(.38f, .72f, .30f), V(.52f, .14f, .46f), V(.56f, .014f, .58f), .032f, 0, fore: true); c.Legs(rig, "b", "body", V(.11f, .42f, .0f), V(.46f, .76f, -.02f), V(.62f, .14f, .0f), V(.70f, .014f, .04f), .032f, .5f); c.Legs(rig, "c", "body", V(.09f, .43f, -.14f), V(.38f, .78f, -.36f), V(.54f, .14f, -.58f), V(.60f, .014f, -.68f), .032f, 0);
        c.Chains.Add(new Chain("feel_*") { Soft = .25f, Wag = 10, Beat = 2 });
        var b = new Builder("DeathAnt", rig, 18000) { AoSize = .12f };
        Vector3 blue = new(.055f, .125f, .300f), deep = new(.012f, .022f, .055f), pink = new(.78f, .115f, .62f), wine = new(.24f, .018f, .20f), yellow = new(.72f, .53f, .055f);
        var steel = Bitoru.Hard(blue, deep, .20f).Also(s => -.0011f * Step(.22f, .05f, Cells(s.P / .016f).d1), (s, t) => { t.Color = Mix(t.Color, new(.30f, .45f, .70f), .45f * s.Edge); return t; });
        // ───── 頭：下へ細くなる逆三角形。大きなつり目 ─────
        var skull = Join(.045f, Egg(V(0, .46f, .38f), V(.200f, .130f, .130f)), Egg(V(0, .345f, .455f), V(.130f, .125f, .105f)), Ball(V(.125f, .505f, .355f), .085f).Both(), Ball(V(0, .265f, .505f), .075f)).Cut(Limb(V(0, .62f, .36f), V(0, .50f, .52f), .016f, .008f), .02f);
        var ball = Egg(default, V(.060f, .092f, .042f)).Turn(Vector3.UnitZ, -34).Turn(Vector3.UnitY, 30).Move(.128f, .435f, .478f); skull = skull.Cut(ball.Grow(.008f).Both(), .012f).Add(Tube((V(.040f, .400f, .555f), .012f), (V(.100f, .490f, .525f), .020f), (V(.185f, .540f, .425f), .012f)).Both(), .015f);
        b.Add("head", skull, steel, "head", detail: 1.4f); b.Add("eye", ball, Quick.Facets(pink, .011f, .12f), "head", detail: 1.4f); b.Add("eye", ball.Flip(), Quick.Facets(pink, .011f, .12f), "head", detail: 1.4f);
        foreach (int x in new[] { 1, -1 })
        {
            var jaw = Horn(V(.085f * x, .275f, .49f), V(.185f * x, .16f, .62f), V(.015f * x, .105f, .735f), .046f, .75f); for (int i = 0; i < 4; i++) jaw = jaw.Add(Horn(V((.115f - .024f * i) * x, .178f - .015f * i, .628f + .022f * i), V((.090f - .024f * i) * x, .180f - .015f * i, .640f + .020f * i), V((.068f - .020f * i) * x, .172f - .013f * i, .652f + .017f * i), .015f), .006f);
            b.Add("jaw", jaw, steel, x > 0 ? "jaw_l" : "jaw_r", detail: 1.5f); b.Add("feel", Tube(5, (V(.07f * x, .50f, .44f), .013f), (V(.15f * x, .585f, .52f), .010f), (V(.20f * x, .565f, .62f), .011f), (V(.25f * x, .500f, .72f), .013f), (V(.255f * x, .455f, .77f), .004f)), steel, x > 0 ? "feel_l" : "feel_r").Max = 260;
        }
        // ───── 胸：ぬれた宝石のような桃色の丸い殻。下は青い体 ─────
        b.Add("chest", Join(.03f, Egg(V(0, .50f, .04f), V(.135f, .115f, .21f)), Ball(V(.09f, .43f, .14f), .055f).Both(), Ball(V(.11f, .42f, 0), .055f).Both(), Ball(V(.09f, .43f, -.14f), .055f).Both(), Limb(V(0, .50f, .18f), V(0, .48f, .30f), .07f, .055f), Ball(V(0, .545f, -.215f), .060f), Ball(V(0, .565f, -.29f), .050f)), steel, "body");
        b.Add("dome", Egg(V(0, .565f, .035f), V(.165f, .135f, .195f)).And(Box(V(0, 1.02f, 0), V(1, .5f, 1)), .02f).Cut(Ring(V(0, .60f, -.10f), V(0, .35f, 1), .16f, .007f), .008f), new Stuff { Height = s => .0008f * s.Noise(.03f), Paint = s => { var k = Mix(pink * .85f, wine, .35f + .6f * s.Fbm(.12f, 3, 2) + .8f * (1 - s.Ao)); k = Mix(k, yellow, .75f * Step(.70f, .98f, Vector3.Dot(s.N, Vector3.Normalize(V(.45f, .75f, .5f))))); return new(k, .10f + .15f * s.Cav, 1, .8f, .04f); } }, "body", detail: 1.3f);
        // ───── 腹：奥へ高く上げた丸い腹。黄の帯 ─────
        var from = V(0, .60f, -.32f); var to = V(0, .86f, -.80f); var axis = Vector3.Normalize(to - from); float Along(Vector3 p) => Vector3.Dot(p - from, axis);
        var abd = Join(.06f, Egg(default, V(.225f, .285f, .205f)).Place(Vector3.Lerp(from, to, .48f), axis, Vector3.UnitX), Limb(Vector3.Lerp(from, to, .75f), to, .11f, .022f)).Bump(.012f, p => { float q = Along(p) / .098f, f = q - Floor(q); return .010f * Step(0, .3f, f) * Step(1, .92f, f); });
        b.Add("abd", abd, steel.Also(null, (s, t) => { float q = Along(s.P) / .098f, f = q - Floor(q); int i = (int)Floor(q); float band = i is 1 or 3 ? Step(.42f, .52f, f + .06f * s.Noise(.02f)) * Step(.95f, .90f, f) : 0; t.Color = Mix(t.Color, yellow * (.7f + .4f * s.Fbm(.03f, 3)), .92f * band); return t; }), "abd", detail: 1.2f);
        // ───── 脚：付け根は桃色、節は黄色 ─────
        Stuff Leg(float a, float z) => steel.Also(null, (s, t) => { t.Color = Mix(t.Color, yellow, .95f * Step(a, a + .012f, s.P.Y) * Step(z, z - .012f, s.P.Y)); return t; });
        b.Add("coxa", Ball(default, .050f), steel.Also(null, (s, t) => { t.Color = Mix(t.Color, pink * .8f, .8f); return t; })).Copies = c.On("thigh", .4f); b.Add("thigh", Quick.Joint(.42f, .030f, .040f, .022f).Add(Ball(V(0, .415f, 0), .034f), .01f), Leg(.375f, .5f)).Copies = c.On("thigh", .42f);
        var shin = Quick.Joint(.60f, .026f, .027f, .015f).Add(Ball(V(0, .59f, 0), .025f), .008f); for (int i = 0; i < 5; i++) shin = shin.Add(Horn(V(0, .12f + .08f * i, .018f), V(0, .14f + .08f * i, .035f), V(0, .165f + .08f * i, .042f), .008f), .004f); b.Add("shin", shin, Leg(.555f, .7f), detail: 1.5f).Copies = c.On("shin", .60f);
        b.Add("foot", Join(.004f, Limb(default, V(0, .10f, 0), .016f, .012f), Horn(V(.005f, .09f, 0), V(.026f, .115f, .006f), V(.030f, .145f, -.004f), .009f).Both()), steel, detail: 1.4f).Copies = c.On("foot", .14f);
        b.Tufts("hair", abd, p => p.Z < -.45f && Cells(p / .09f).d1 < .28f ? 1 : 0, _ => axis, new(.10f, .14f, .22f), deep, .055f, .0055f, .024f, .5f, "abd", null, 60);
        return b.Make(size, (r, m) => c.Clips("DeathAnt", r, m));
    }
}
