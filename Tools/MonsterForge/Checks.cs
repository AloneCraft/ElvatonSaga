using System.Numerics;

namespace MonsterForge;

/// <summary>平らな面だけでできた、移動だけの骨の形（エレメンタル）の検査。</summary>
public static class Checks
{
    public static bool Flat(Creature c)
    {
        bool all = true; void Say(bool ok, string s) { all &= ok; Console.WriteLine((ok ? "○ " : "× ") + s); }
        Vector3[] Points(Pose p) => Export.Posed(c.Parts, c.Rig, p).SelectMany(m => m.V).ToArray(); float Far(Vector3[] a, Vector3[] b) => a.Zip(b, Vector3.Distance).Max() * 100;
        var start = Points(c.Clips[0].Frames[0]); Say(c.Parts.Sum(m => m.I.Count / 3) <= 25000, $"三角形 {c.Parts.Sum(m => m.I.Count / 3)}・骨 {c.Rig.B.Count} 本・待機の高さ {start.Min(v => v.Y):0.00} 〜 {start.Max(v => v.Y):0.00} m");
        // 四分の一回ると同じ形に戻るが、角の番号は入れ替わる。終わりの形は、点の集まりとして比べる
        float Same(Vector3[] a, Vector3[] b) { float d = 0; for (int i = 0; i < a.Length; i += 7) { float best = 1e9f; foreach (var v in b) best = MathF.Min(best, Vector3.DistanceSquared(a[i], v)); d = MathF.Max(d, best); } return MathF.Sqrt(d) * 100; }
        foreach (var k in c.Clips)
        {
            var f = k.Frames.Select(Points).ToArray(); float low = f.Min(x => x.Min(v => v.Y)), step = 0; for (int i = 1; i < f.Length; i++) step = MathF.Max(step, Far(f[i - 1], f[i])); bool death = k.Name.EndsWith("Death"); float a = k.Name.EndsWith("Walk") ? 0 : Same(f[0], start), b = death ? 0 : Same(f[^1], f[0]);
            Say(low > -.02f && a < .5f && b < .5f, $"{k.Name} {(k.Frames.Count - 1) / k.Fps:0.00} 秒、いちばん低い点 {low * 100:0.0} cm、1 こまの最大の動き {step:0} cm、待機の始めとのずれ {a:0.0} cm、始めと終わりのずれ {b:0.0} cm、終わりの高さ {f[^1].Max(v => v.Y):0.00} m");
        }
        return all;
    }
}
