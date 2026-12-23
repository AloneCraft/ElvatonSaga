using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>アグーラ（106）。黒いマントを広げて道をふさぐ、太った青い巨人。三日月の角の兜の下は闇で、白いあごと歯だけが前へ出る。右手の上に白い弧の刃が浮く。</summary>
public static class Agura
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z);
        var j = Biped.Human(2.16f, .56f, .34f, .46f, .15f, .30f).Spread(20); j.Attack = Strike.Cast; j.Death = Fall.Back; j.Weight = 1; j.Hunch = 6; j.Crouch = .03f; j.Cycle = 1.6f; j.Lift = .05f; j.Sway = 1.2f; j.HandR = V(.66f, -.06f, .52f); j.HandL = V(.44f, -.80f, .24f); j.Head += V(0, -.02f, .14f); j.Neck += V(0, 0, .06f);
        var rig = j.Build(fingers: false, toes: false); var b = new Builder("Agura", rig, 24800) { AoSize = .24f }; Vector3 blue = new(.17f, .33f, .92f), deep = new(.030f, .050f, .26f), pale = new(.45f, .60f, 1), white = new(.90f, .89f, .84f), ash = new(.38f, .36f, .36f), black = new(.016f, .015f, .024f);
        var gut = Join(.10f, Egg(V(0, 1.02f, .16f), V(.52f, .50f, .46f)), Egg(V(0, .64f, .24f), V(.41f, .46f, .39f)), Egg(V(0, .40f, .26f), V(.25f, .32f, .25f))); var body = Folk.Muscle(j, .155f, .165f, V(.50f, .36f, .33f), .95f, .3f, .17f).Add(gut, .14f); var (hand, tips) = Folk.Hand(j.Wrist, j.Knuckle, V(-1, 0, .15f), .10f, .25f, 4, 1.3f); body = body.Add(hand.Both(), .03f);
        float Bony(Vector3 p) { bool r = p.X < 0; p.X = Abs(p.X); return r && p.X > .5f ? Step(-.05f, .05f, Vector3.Dot(p - j.Wrist, Vector3.Normalize(j.Wrist - j.Elbow)) + .03f * Sdf.Noise(p * 20)) : 0; }
        var skin = Skin(blue, deep, .9f, .9f, 2.4f).Also(s => .006f * Veins(s.P, .24f, 9, 5), (s, t) => { t.Color = Mix(t.Color, pale, .55f * Step(.05f, .55f, s.Fbm(.28f, 4, 3)) * Step(-.2f, .6f, s.Up)); t.Color = Mix(t.Color, deep, .55f * Step(.1f, .5f, s.Fbm(.22f, 4, 11)) + .4f * Step(0, -.8f, s.Up)); t.Color = Mix(t.Color, deep * 1.5f, .6f * Veins(s.P, .24f, 9, 5)); t.Rough = .30f; return t; }); var bone = Bone(white, ash, .4f); b.Add("body", body.And(Box(V(0, 2, 0), V(3, 2, 3)), .01f), skin.Over(bone, s => Bony(s.P)), "* !foot* !shin*"); b.Nails("claw", tips, .19f, .034f, white, "hand", V(1, .2f, 0), .25f);
        // 白い大きな足。外向き
        var (foot, toes) = Folk.Foot(j, .155f, 3); b.Add("foot", foot.Add(Egg(j.Ankle + V(0, -.02f, .02f), V(.15f, .13f, .17f)), .05f).Both().And(Box(V(0, 1, 0), V(3, 1, 3)), .005f), bone, "foot* shin*"); b.Nails("toe", toes, .09f, .036f, ash, "foot", Vector3.UnitY, .2f);
        // 兜：三日月の角。顔は闇で、白いあごが前へ張り出す
        var o = V(0, 2.03f, .27f); var steel = Metal(blue * .75f, .2f, .4f).Worn(pale, .8f); var helm = Join(.03f, Egg(o + V(0, .06f, -.03f), V(.19f, .17f, .20f))).Shell(.020f).Cut(Egg(o + V(0, -.07f, .16f), V(.17f, .13f, .20f)), .01f).Cut(Box(o + V(0, -.17f, 0), V(.4f, .10f, .4f))); b.Add("helm", helm, steel, "head", 0, 1.2f); b.Add("horn", Rod((o + V(0, .19f, 0), .055f), (o + V(.12f, .20f, 0), .058f), (o + V(.235f, .27f, .01f), .048f), (o + V(.275f, .39f, .02f), .031f), (o + V(.245f, .52f, .03f), .004f)).Both(), steel, "head").Max = 620; b.Add("void", Egg(o + V(0, -.01f, .0f), V(.155f, .15f, .165f)), Flat(black, 1), "head").Max = 200;
        var jaw = Join(.04f, Limb(o + V(.125f, -.085f, .02f), o + V(.075f, -.175f, .19f), .045f, .050f).Both(), Limb(o + V(-.07f, -.185f, .20f), o + V(.07f, -.185f, .20f), .060f, .060f)); b.Add("jaw", jaw, bone, "head", 0, 1.2f).Max = 700; var upper = Limb(o + V(-.09f, -.055f, .165f), o + V(.09f, -.055f, .165f), .028f, .028f); b.Add("upper", upper, bone, "head").Max = 160; b.Teeth("teeth", 9, t => o + V((t - .5f) * .19f, -.070f, .19f - .22f * Pow(t - .5f, 2)), _ => -Vector3.UnitY, t => V((t - .5f) * .5f, 0, 1), .055f, .014f, "head", color: white); b.Teeth("teeth2", 9, t => o + V((t - .5f) * .19f, -.140f, .225f - .22f * Pow(t - .5f, 2)), _ => Vector3.UnitY, t => V((t - .5f) * .5f, 0, 1), .050f, .014f, "head", color: white);
        foreach (int s in new[] { 1, -1 }) b.Add("ember", Egg(o + V(.055f * s, .015f, .150f), V(.017f, .007f, .010f)), new Stuff { Paint = _ => new(new(.40f, .65f, 1), .4f, 1, 0, 1.6f) }, "head").Max = 50;
        // 青い布の肩と、背の黒いマント。すそはぼろぼろ
        float Rag(Vector3 p) => .10f * Sdf.Noise(p * V(9, 0, 9)) + .05f * Sdf.Noise(p * V(27, 0, 27)); var cloak = Join(.08f, Cone(V(0, .10f, -.16f), V(0, 1.72f, -.06f), .86f, .52f, .05f), Egg(V(0, 1.70f, -.04f), V(.74f, .22f, .40f))).Stretch(V(1, 1, .70f)).Bump(.05f, p => .035f * Sin(Atan2(p.X, p.Z) * 17 + 2 * Sdf.Noise(p * 3)) * Step(1.6f, .8f, p.Y)).Shell(.026f).Cut(Custom(p => Min(1, .52f - Abs(Atan2(p.X, -(p.Z + .02f))) * .33f - Step(1.45f, 1.62f, p.Y) * .20f), V(-1.2f, -.1f, -1.1f), V(1.2f, 1.95f, 1.1f)), .01f).Cut(Custom(p => p.Y - .12f - Rag(p), V(-1.2f, -.4f, -1.2f), V(1.2f, .45f, 1.2f))).Cut(Egg(V(0, 1.95f, .16f), V(.30f, .22f, .34f)), .01f);
        var cloth = Cloth(black * 1.3f, black * .5f, .8f, .010f).Also(null, (s, t) => { float top = Step(1.52f, 1.62f, s.P.Y + .04f * s.Noise(.12f)) * Step(-.2f, .3f, s.Up); t.Color = Mix(t.Color, s.P.X > 0 ? blue * .8f : blue * .42f, top); t.Color = Mix(t.Color, new(.10f, .10f, .13f), .5f * Step(.2f, .6f, s.Edge)); return t; }); b.Add("cloak", cloak, cloth, "*", 0, 1).Weight = p => { float c = Step(1.05f, 1.55f, p.Y), low = Step(.9f, .15f, p.Y) * .45f; return new() { (rig["chest"], c), (rig["pelvis"], (1 - c) * (1 - low)), (rig["root"], (1 - c) * low) }; };
        b.Add("knot", Join(.02f, Ball(V(0, 1.62f, .42f), .075f), Egg(V(.09f, 1.52f, .46f), V(.055f, .13f, .035f)).Turn(Vector3.UnitZ, 22, V(.09f, 1.52f, .46f)).Both()), cloth.Also(null, (_, t) => { t.Color = blue * .75f; return t; }), "chest").Max = 340;
        // 手の上に浮く、白い弧の刃（第 2 形態の刃の小さい物）
        var f0 = Vector3.Lerp(j.Wrist, j.Knuckle, 1.0f) with { X = -Vector3.Lerp(j.Wrist, j.Knuckle, 1.0f).X }; var arc = Enumerable.Range(0, 13).Select(i => { float a = -1.2f + 2.4f * i / 12; return new Vector2(Sin(a) * .25f, Cos(a) * .25f); }).Concat(Enumerable.Range(1, 11).Select(i => { float a = 1.2f - 2.4f * i / 12; return new Vector2(Sin(a) * .235f, Cos(a) * .235f - .075f * Cos(a / 1.2f * PI / 2)); })).ToArray(); b.Add("arc", Plate(arc, .022f, .010f).Move(0, -.18f, 0).Place(f0 + V(-.30f, .05f, .12f), V(-1, .25f, .2f), Vector3.UnitZ), new Stuff { Paint = s => new(Mix(white, pale, .3f), .2f, 1, .5f, .35f + .3f * s.Edge) }, "hand_r").Max = 300;
        return b.Make(size, (r, m) => j.Clips("Agura", r, m));
    }
}
