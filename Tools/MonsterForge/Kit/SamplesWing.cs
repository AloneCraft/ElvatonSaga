using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>見本：鳥の羽の翼（Wings.Feathers）と、足の爪で蹴る飛び方。</summary>
public static class KitCrow
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .30f, -.02f), .10f); rig.Add("head", "body", new(0, .42f, .10f), .07f, new(0, .47f, .24f)); rig.Add("jaw", "head", new(0, .445f, .16f), .02f, new(0, .43f, .28f)); rig.Add("tail1", "body", new(0, .20f, -.12f), .04f, new(0, .02f, -.30f));
        foreach (var (s, x) in new[] { ("l", 1f), ("r", -1f) }) { rig.Add($"leg_{s}1", "body", new(.05f * x, .19f, .02f), .03f); rig.Add($"leg_{s}2", $"leg_{s}1", new(.06f * x, .10f, .0f), .015f, new(.065f * x, .02f, .06f)); }
        // 指は 3 本。羽の並ぶ向きを決めるだけなので、節は 1 つでよい。Reach を短くした膜は、羽の下に隠れる下地
        var left = new Wing { Shoulder = new(.08f, .38f, -.02f), Elbow = new(.24f, .50f, -.05f), Wrist = new(.44f, .66f, -.03f), Low = new(.05f, .20f, -.05f), Reach = .42f, Sag = .02f, Scallop = .05f, Tears = 0, Holes = 0, ArmR = .020f, Joints = new[] { 2, 1, 1 }, Fingers = new[] { new Vector3[] { new(.70f, .78f, .02f), new(.98f, .72f, .0f) }, new Vector3[] { new(.62f, .50f, -.02f), new(.74f, .30f, -.05f) }, new Vector3[] { new(.42f, .42f, -.04f), new(.42f, .16f, -.08f) } } };
        var right = left.Other(2); left.Bones(rig); right.Bones(rig); var b = new Builder("KitCrow", rig, 13000); Vector3 ink = new(.12f, .13f, .17f), black = new(.04f, .04f, .055f), sheen = new(.17f, .22f, .30f);
        var body = Join(.05f, Egg(new(0, .29f, -.02f), new(.095f, .12f, .14f)).Turn(Vector3.UnitX, 38, new(0, .29f, -.02f)), Limb(new(0, .36f, .05f), new(0, .44f, .11f), .065f, .055f), Ball(new(0, .455f, .13f), .060f), Limb(new(.05f, .22f, .0f), new(.06f, .11f, .0f), .034f, .013f).Both()); b.Add("body", body, Fur(ink, black, p => Vector3.Normalize(new(0, -.8f, -.6f)), .010f, .04f), "* !wing* !jaw");
        b.Add("beak", Horn(new(0, .462f, .17f), new(0, .475f, .27f), new(0, .425f, .315f), .026f, .8f), Bone(new(.30f, .28f, .26f), black, .3f), "head"); b.Add("beak", Horn(new(0, .443f, .17f), new(0, .442f, .23f), new(0, .432f, .28f), .015f, .8f), Bone(new(.30f, .28f, .26f), black, .3f), "jaw");
        foreach (float x in new[] { 1f, -1f }) b.Eye("eye", new(.045f * x, .475f, .155f), .014f, new(x, .1f, .7f), new(.8f, .25f, .08f), "head"); foreach (var (s, x) in new[] { ("l", 1f), ("r", -1f) }) b.Claws("claw", .07f, .010f, new(.25f, .24f, .24f), Enumerable.Range(0, 3).Select(i => (new Vector3((.045f + i * .018f) * x, .095f, .005f), new Vector3((i - 1) * .35f * x, -1.1f, .6f), Vector3.UnitZ, 1.05f, $"leg_{s}2")).ToArray());
        var cover = Fur(ink, black, p => Vector3.Normalize(new(p.X, -1, 0)), .012f, .05f); foreach (var w in new[] { left, right }) { w.Add(b, "arm", cover, .7f); b.Feathers(w, w.Right ? "fr" : "fl", (ink, black, black * 1.4f), (sheen, black, ink), 15); }
        for (int i = -2; i <= 2; i++) b.Add("tail", Wings.Feather(.235f, .055f, .2f).Place(new(i * .012f, .20f, -.11f + Abs(i) * .004f), new(i * .16f, -1, -.75f), new(0, .5f, -1)), Fur(ink, black, _ => -Vector3.UnitY, .008f, .05f), "tail1");
        b.Tufts("ruff", body, p => p.Y is > .20f and < .43f ? 1 : 0, p => new(p.X, -.9f, -.6f), ink, black, .07f, .035f, .032f, .15f, "body head", max: 110);
        var f = new Flyer { Attack = Dive.Claw, Hover = .8f, Flap = 78, Top = 8, Cycle = .8f, Bob = .05f, Whip = .7f }; f.Wings(left, right); return b.Make(size, (r, m) => f.Clips("KitCrow", r, m));
    }
}

/// <summary>見本：チョウの 4 枚羽（骨を書かない扇形の Wing を 2 組）と、その場で粉を打ち付ける攻撃。</summary>
public static class KitMoth
{
    public static Creature Make(int size)
    {
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("body", "root", new(0, .42f, 0), .07f); rig.Add("head", "body", new(0, .54f, .03f), .05f, new(0, .60f, .06f)); rig.Add("tail1", "body", new(0, .33f, -.01f), .05f); rig.Add("tail2", "tail1", new(0, .20f, -.02f), .04f, new(0, .02f, -.03f)); foreach (var (s, x) in new[] { ("l", 1f), ("r", -1f) }) rig.Add("horn_" + s, "head", new(.02f * x, .60f, .06f), .01f, new(.16f * x, .80f, .10f));
        // 前の縁の脈から順に、付け根から扇に書く。Scallop を負にすると、縁が外へふくらむ
        var front = new Wing { Shoulder = new(.04f, .50f, -.02f), Scallop = -.10f, Sag = .015f, Tears = 0, Holes = 0, Thick = .0035f, FingerR = .007f, Nu = 6, Nt = 8, Fingers = new[] { new Vector3[] { new(.32f, .80f, .0f), new(.68f, .98f, .0f) }, new Vector3[] { new(.40f, .72f, 0), new(.78f, .80f, -.01f) }, new Vector3[] { new(.40f, .62f, 0), new(.76f, .58f, -.01f) }, new Vector3[] { new(.32f, .50f, -.01f), new(.58f, .42f, -.02f) } } };
        var back = new Wing { Name = "wingb", Shoulder = new(.04f, .44f, -.04f), Scallop = -.14f, Sag = .015f, Tears = 1, Holes = 0, Thick = .0035f, FingerR = .006f, Nu = 6, Nt = 8, Seed = 5, Fingers = new[] { new Vector3[] { new(.30f, .46f, -.03f), new(.56f, .38f, -.04f) }, new Vector3[] { new(.28f, .32f, -.04f), new(.50f, .16f, -.05f) }, new Vector3[] { new(.14f, .24f, -.04f), new(.22f, .04f, -.05f) } } };
        var (fr, br) = (front.Other(2), back.Other(6)); foreach (var w in new[] { front, fr, back, br }) w.Bones(rig); var b = new Builder("KitMoth", rig, 11000); Vector3 gold = new(.66f, .54f, .22f), rust = new(.30f, .17f, .10f), blue = new(.18f, .22f, .55f);
        // 模様は span（脈の間の位置）と along（付け根から縁）で描く。羽の形を変えても付いていく
        Vector3 Eye(Spot s, float g, float t, Vector3 c) { float d = Vector2.Distance(new((g - 1.5f) * .30f, t), new(0, .62f)); c = Mix(c, rust, Step(.80f, .92f, t + .04f * s.Noise(.03f)) * .8f); c = Mix(c, new(.62f, .30f, .42f), Step(.05f, .02f, Abs(t - .84f + .02f * Sin(g * 14)))); c = Mix(c, rust * .5f, Step(.165f, .145f, d)); c = Mix(c, blue, Step(.125f, .105f, d)); return Mix(c, new(.85f, .84f, .74f), Step(.035f, .022f, d)); }
        foreach (var w in new[] { front, fr, back, br }) { bool f0 = w.Name == "wing"; w.Add(b, f0 ? "front" : "back", w.Gauze(gold, rust, gold * 1.15f, f0 ? Eye : (s, g, t, c) => Mix(c, rust, Step(.7f, .9f, t))).Also(s => .0008f * Cells(s.P / .006f).d1)); }
        var body = Join(.02f, Egg(new(0, .45f, 0), new(.055f, .085f, .055f)), Ball(new(0, .57f, .04f), .045f), Egg(new(0, .28f, -.015f), new(.048f, .11f, .048f)), Limb(new(0, .22f, -.02f), new(0, .012f, -.03f), .040f, .012f)).Bump(.004f, p => .004f * Sin(p.Y * 190) * Step(.38f, .33f, p.Y)); b.Add("body", body, Fur(gold * .8f, rust, _ => -Vector3.UnitY, .006f, .03f), "body head tail*"); b.Tufts("fluff", body, p => p.Y is > .38f and < .56f ? 1 : 0, p => new(p.X, -1, .1f), gold, rust, .05f, .022f, .022f, .4f, "body", max: 90);
        foreach (var (s, x) in new[] { ("l", 1f), ("r", -1f) }) { b.Add("eye", Egg(new(.030f * x, .585f, .068f), new(.020f, .026f, .020f)), Chitin(new(.20f, .05f, .07f), new(.05f, .01f, .02f), .12f), "head"); b.Add("horn", Horn(new(.018f * x, .60f, .065f), new(.05f * x, .78f, .10f), new(.17f * x, .80f, .10f), .007f, .5f), Chitin(rust, rust * .4f), "horn_" + s); }
        var f = new Flyer { Attack = Dive.Gust, Fall = Crash.Back, Hover = .5f, Flap = 40, Top = 4, Sweep = 60, Pitch = 10, Tuck = 0, IdleBeats = 4, Bob = .06f, Drift = .16f, Whip = .5f, Lean = 12 }; f.Wings(front, fr); f.Wings(back, br, .8f, .035f); f.Chains.Add(Chain.Tail("horn_*", .4f, 5)); return b.Make(size, (r, m) => f.Clips("KitMoth", r, m));
    }
}

/// <summary>見本：人型の型（Biped）に翼だけを重ねる。悪魔・羽のある戦士・竜の巨人は、これを写す。</summary>
public static class KitGargoyle
{
    public static Creature Make(int size)
    {
        var j = Biped.Human(1.6f, .26f, .46f, .46f, .16f, .18f); j.Attack = Strike.Slash; j.Death = Fall.Forward; j.Hunch = 14; j.Cycle = .7f; var rig = j.Build(fingers: false, toes: false);
        var left = new Wing { Body = "chest", Hip = "chest", Shoulder = new(.08f, 1.32f, -.12f), Elbow = new(.34f, 1.62f, -.20f), Wrist = new(.60f, 2.02f, -.18f), Low = new(.05f, 1.02f, -.12f), Tears = 3, Joints = new[] { 1, 1, 1 }, Fingers = new[] { new Vector3[] { new(.92f, 1.86f, -.16f), new(1.14f, 1.36f, -.20f) }, new Vector3[] { new(.76f, 1.70f, -.20f), new(.80f, 1.12f, -.26f) }, new Vector3[] { new(.54f, 1.60f, -.22f), new(.44f, 1.06f, -.26f) } } };
        var right = left.Other(4); left.Bones(rig); right.Bones(rig); var b = new Builder("KitGargoyle", rig, 12000); Vector3 stone = new(.36f, .37f, .42f), dark = new(.13f, .13f, .17f), pink = new(.52f, .26f, .36f);
        var body = j.Draft(.040f, .050f, new(.13f, .12f, .10f)).Add(Horn(new(.05f, 1.55f, 0), new(.14f, 1.62f, .02f), new(.16f, 1.76f, .04f), .022f).Both(), .01f); b.Add("body", body, Stuffs.Skin(stone, dark), "* !wing*"); foreach (var w in new[] { left, right }) w.Add(b, "wing", w.Hide(pink * .7f, dark, pink, pink));
        // 型の側にも翼の鎖を入れておくと、倒れた体の高さに翼が数えられない。動きは Overlay が上書きする
        j.Chains.Add(Chain.Wings("wing_l* wing_r*", 0)); var f = new Flyer { Flap = 34, Top = 0, Sweep = 26, Tuck = .3f, IdleBeats = 1, WalkBeats = 1, IdleSec = 3 }; f.Wings(left, right); return b.Make(size, (r, m) => f.Overlay(j.Clips("KitGargoyle", r, m), r, m));
    }
}
