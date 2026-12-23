using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>ゲト（027）。橙のとげ毛が段になって寝た、太く短い茶色の毛虫。</summary>
public static class GetoCaterpillar
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var s = new Serpent { Supple = .45f, Move = Creep.Inch, Attack = Lunge.Slam, Weight = .5f, Cycle = .7f, Hump = .07f, Humps = 1, Strike = .38f, Belly = 165, Lift = new[] { 0, .03f, .14f, .26f }, Rest = new[] { 0f, 12, -8, -14 }, Slack = new[] { 14f, 26, 4, -20 }, At = new(0, .10f), JawOpen = 22 };
        var rig = new Rig(); rig.Add("root", null, default); const float y = .325f; var bar = new[] { (.66f, 0f), (.62f, .12f), (.52f, .205f), (.30f, .270f), (.02f, .290f), (-.28f, .280f), (-.52f, .215f), (-.66f, .110f), (-.70f, 0f) };
        var k = s.Bones(rig, y, .05f, -.70f, 4, .38f, 1, .66f, z => Quick.At(z, bar)); k.Pitch = new[] { 8f }; k.Face = new(6, 0, 0); k.Bend = .5f; k.Fall = 18; k.WalkPitch = new[] { 4f }; rig.Add("jaw", "head", V(0, y - .06f, .50f), .04f, V(0, y - .10f, .70f));
        var b = new Builder("GetoCaterpillar", rig, 23500) { AoSize = .13f }; Vector3 brown = new(.225f, .105f, .035f), dark = new(.050f, .024f, .014f), orange = new(.80f, .36f, .035f), black = new(.018f, .013f, .012f);
        float[] cut = { .43f, .24f, .05f, -.14f, -.33f, -.51f }; var plain = Quick.Bar(y, bar); var body = plain.Bump(.035f, p => -.020f * Quick.Groove(p.Z + .02f * Sdf.Noise(p * 5), .045f, cut) + .008f * Sdf.Noise(p * 11));
        foreach (float z in new[] { .33f, .14f, -.05f, -.24f, -.42f }) body = body.Add(Limb(V(.12f, .15f, z), V(.15f, .030f, z), .060f, .042f).Both(), .02f); // いぼの足
        var skin = Skin(brown, dark, .8f, .1f, .7f).Also(null, (s, t) => { float g = Quick.Groove(s.P.Z, .035f, cut); t.Color = Mix(t.Color, black, .9f * g); t.Rough = Mix(t.Rough, .22f, g); t.Color = Mix(t.Color, dark, .5f * Step(.18f, .06f, s.P.Y)); return t; });
        var hide = b.Add("body", body, skin, "*"); hide.Weight = s.Along(.30f); hide.Max = 6000;
        // 顔：とげに半ば埋もれた、黒くつやのある小さな頭
        var face = Join(.02f, Egg(V(0, y + .01f, .585f), V(.120f, .115f, .075f)), Egg(V(0, y - .06f, .625f), V(.070f, .050f, .050f))).Cut(Limb(V(0, y + .12f, .64f), V(0, y, .67f), .006f, .010f), .012f); b.Add("face", face, Bitoru.Hard(new(.065f, .035f, .022f), black, .20f), "head", detail: 1.3f);
        foreach (int x in new[] { 1, -1 }) { for (int i = 0; i < 3; i++) b.Add("eye", Ball(V((.050f + .026f * i) * x, y + .012f + .020f * (i % 2), .652f - .014f * i), .0125f), Flat(new(.20f, .08f, .03f), .05f), "head").Max = 70; b.Add("jaw", Horn(V(.040f * x, y - .075f, .645f), V(.065f * x, y - .11f, .70f), V(.006f * x, y - .125f, .72f), .024f, .75f), Bitoru.Hard(new(.14f, .055f, .02f), black, .2f), "jaw").Max = 220; }
        // ───── とげ：節ごとの帯に、後ろへ寝かせて生やす。根元は焦げ茶、先は橙 ─────
        var along = s.Along(.30f); void Spikes(string name, Func<Vector3, bool> where, float len, float width, float gap, float lift, int max) { var t = b.Tufts(name, plain, p => where(p) && Quick.Groove(p.Z, .045f, cut) < .5f ? 1 : 0, p => V(p.X * .9f, .12f + .4f * (p.Y - y), -1), orange, dark, len, width, gap, lift, "*", p => .75f + .5f * Abs(Sdf.Noise(p * 17)), max, 2); t.Weight = along; t.Max = t.Min = 34; }
        Spikes("spike", p => p.Y > .17f && p.Z < .52f, .20f, .046f, .050f, .42f, 170); Spikes("collar", p => p.Z >= .44f && p.Z < .60f && p.Y > .12f, .12f, .030f, .040f, .55f, 50); Spikes("under", p => p.Y > .10f && p.Y <= .22f && p.Z < .5f, .11f, .030f, .060f, .3f, 46);
        return Serpent.Settle(b.Make(size, (r, m) => s.Clips("GetoCaterpillar", r, m)));
    }
}
