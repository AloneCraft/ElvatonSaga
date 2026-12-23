using System.Numerics;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>骸骨の最短の見本。鎧なし・身長 1.45m・錆びた剣だけ。KIT_skeleton.md の写し元。</summary>
public static class KitSkeleton
{
    public static Creature Make(int size)
    {
        var j = Bones.Body(1.45f); j.Attack = Strike.Slash; j.Cycle = .6f; j.DeathSec = 1.5f; j.Hunch = 16; j.Crouch = .12f; j.HandR = new(.42f, -.60f, .40f); j.HandL = new(.40f, -.62f, .40f); j.AimR = new(.15f, .8f, .6f); j.EdgeR = new(0, -.6f, .8f); // 関節・性格・構え
        var bn = Bones.Of(j, head: 1.35f); bn.Broken[-4] = .5f; bn.Broken[6] = .7f; bn.Eye = new(1, .35f, .10f); var (along, knuckle, _) = bn.Axes(-1); j.GripR = (along, knuckle);
        var rig = Bones.Build(j, heldL: false); j.Extra = Bones.Rattle(rig); j.Loose.Drop = new() { new("head", .5f, new(.5f, .3f, .9f)), new("held_r", .4f, new(-.7f, .2f, .2f)) };
        var b = new Builder("KitSkeleton", rig, 12000) { AoSize = .10f }; bn.Add(b, Bones.Old().Dirty(new(.17f, .125f, .085f), .5f, .25f));
        b.Sword("sword", bn.Grip(-1), along, knuckle, .62f, .05f, "held_r", Steel(new(.55f, .54f, .52f), .35f, .4f), Armor.Iron(rust: .4f), Leather(new(.17f, .12f, .09f)), guard: .08f, hand: .055f);
        return b.Make(size, (r, m) => j.Clips("KitSkeleton", r, m));
    }
}
