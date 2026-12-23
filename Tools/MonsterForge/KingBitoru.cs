namespace MonsterForge;

/// <summary>キングビトル（058）。ビトルの王。骨組みと部品はビトルと同じで、角・ひざ・色を変え、1.45 倍にする。</summary>
public static class KingBitoru
{
    internal const float Scale = 1.45f;
    public static Creature Make(int size) => Bitoru.Build(size, true).Scaled(Scale);
}
