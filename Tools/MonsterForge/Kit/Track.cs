using static System.MathF;

namespace MonsterForge;

/// <summary>決めの時刻と数の列を、行き過ぎずなめらかにつなぐ。どの動きの型でも使う部品。</summary>
public static class Track
{
    /// <summary>keys は（秒, 数の列）。列の長さはそろえる。戻り値に秒を渡すと、その時の数の列が返る。</summary>
    public static Func<float, float[]> Of(IEnumerable<(float t, float[] v)> keys)
    {
        var k = keys.OrderBy(x => x.t).ToArray(); int n = k.Length, size = k[0].v.Length; if (n == 1) return _ => k[0].v; var m = new float[n][]; for (int i = 0; i < n; i++) m[i] = new float[size];
        for (int c = 0; c < size; c++)
        {
            var h = new float[n - 1]; var d = new float[n - 1]; for (int i = 0; i < n - 1; i++) { h[i] = Max(1e-5f, k[i + 1].t - k[i].t); d[i] = (k[i + 1].v[c] - k[i].v[c]) / h[i]; } for (int i = 1; i < n - 1; i++) m[i][c] = d[i - 1] * d[i] <= 0 ? 0 : (h[i - 1] + h[i]) * 3 / ((2 * h[i] + h[i - 1]) / d[i - 1] + (h[i] + 2 * h[i - 1]) / d[i]); m[0][c] = d[0] * .8f;
        }
        return t => { if (t <= k[0].t) return k[0].v; if (t >= k[^1].t) return k[^1].v; int i = 0; while (t > k[i + 1].t) i++; float h = k[i + 1].t - k[i].t, u = (t - k[i].t) / h, u2 = u * u, u3 = u2 * u; var r = new float[size]; for (int c = 0; c < size; c++) r[c] = (2 * u3 - 3 * u2 + 1) * k[i].v[c] + (u3 - 2 * u2 + u) * h * m[i][c] + (3 * u2 - 2 * u3) * k[i + 1].v[c] + (u3 - u2) * h * m[i + 1][c]; return r; };
    }
}
