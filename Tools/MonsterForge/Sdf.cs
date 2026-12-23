using System.Numerics;
using static System.MathF;

namespace MonsterForge;

/// <summary>距離の式（負が内側）で形を作る部品と、それを面にする処理。</summary>
public static class Sdf
{
    public static float Ell(Vector3 p, Vector3 c, Vector3 r) { var q = (p - c) / r; float k0 = q.Length(); float k1 = (q / r).Length(); return k1 < 1e-6f ? -Min(r.X, Min(r.Y, r.Z)) : k0 * (k0 - 1) / k1; }
    public static float Cap(Vector3 p, Vector3 a, Vector3 b, float ra, float rb) { var ab = b - a; float t = Math.Clamp(Vector3.Dot(p - a, ab) / ab.LengthSquared(), 0, 1); return Vector3.Distance(p, a + ab * t) - (ra + (rb - ra) * t); }
    public static float SMin(float a, float b, float k) { float h = Max(k - Abs(a - b), 0) / k; return Min(a, b) - h * h * k * .25f; }
    public static float SMax(float a, float b, float k) => -SMin(-a, -b, k);
    public static float Smooth(float a, float b, float x) { x = Math.Clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }

    static uint H(int x, int y, int z) { uint h = (uint)x * 374761393u + (uint)y * 668265263u + (uint)z * 2147483647u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
    static float G(int x, int y, int z, float fx, float fy, float fz) { uint h = H(x, y, z) & 15; float u = h < 8 ? fx : fy, v = h < 4 ? fy : h == 12 || h == 14 ? fx : fz; return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v); }
    /// <summary>なめらかな乱数（およそ -1〜1）。period が正なら、その周期でつながる。</summary>
    public static float Noise(Vector3 p, int period = 0)
    {
        int x = (int)Floor(p.X), y = (int)Floor(p.Y), z = (int)Floor(p.Z); float fx = p.X - x, fy = p.Y - y, fz = p.Z - z; float u = fx * fx * fx * (fx * (fx * 6 - 15) + 10), v = fy * fy * fy * (fy * (fy * 6 - 15) + 10), w = fz * fz * fz * (fz * (fz * 6 - 15) + 10);
        int M(int a) => period > 0 ? ((a % period) + period) % period : a; int x0 = M(x), x1 = M(x + 1), y0 = M(y), y1 = M(y + 1), z0 = M(z), z1 = M(z + 1); float L(float a, float b, float t) => a + (b - a) * t;
        return L(L(L(G(x0, y0, z0, fx, fy, fz), G(x1, y0, z0, fx - 1, fy, fz), u), L(G(x0, y1, z0, fx, fy - 1, fz), G(x1, y1, z0, fx - 1, fy - 1, fz), u), v), L(L(G(x0, y0, z1, fx, fy, fz - 1), G(x1, y0, z1, fx - 1, fy, fz - 1), u), L(G(x0, y1, z1, fx, fy - 1, fz - 1), G(x1, y1, z1, fx - 1, fy - 1, fz - 1), u), v), w);
    }
    public static float Fbm(Vector3 p, int oct, int period = 0) { float s = 0, a = .5f; for (int i = 0; i < oct; i++) { s += a * Noise(p, period); p *= 2; period *= 2; a *= .5f; } return s; }
    public static Vector3 Grad(Func<Vector3, float> f, Vector3 p, float e = .002f) { var g = new Vector3(f(p + new Vector3(e, 0, 0)) - f(p - new Vector3(e, 0, 0)), f(p + new Vector3(0, e, 0)) - f(p - new Vector3(0, e, 0)), f(p + new Vector3(0, 0, e)) - f(p - new Vector3(0, 0, e))); float l = g.Length(); return l > 1e-9f ? g / l : Vector3.UnitY; }

    /// <summary>距離の式が 0 になる所を面にする（surface nets）。</summary>
    public static Mesh Surface(Func<Vector3, float> f, Vector3 lo, Vector3 hi, float cell)
    {
        int nx = (int)((hi.X - lo.X) / cell) + 2, ny = (int)((hi.Y - lo.Y) / cell) + 2, nz = (int)((hi.Z - lo.Z) / cell) + 2; var d = new float[nx * ny * nz]; int Ix(int x, int y, int z) => (z * ny + y) * nx + x;
        Parallel.For(0, nz, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, z => { for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) d[Ix(x, y, z)] = f(lo + new Vector3(x, y, z) * cell); });
        var id = new int[d.Length]; Array.Fill(id, -1); var m = new Mesh();
        for (int z = 0; z < nz - 1; z++) for (int y = 0; y < ny - 1; y++) for (int x = 0; x < nx - 1; x++)
        {
            int mask = 0; for (int c = 0; c < 8; c++) if (d[Ix(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2))] < 0) mask |= 1 << c; if (mask == 0 || mask == 255) continue;
            var s = Vector3.Zero; int n = 0;
            for (int a = 0; a < 8; a++) for (int e = 0; e < 3; e++) { int b = a | 1 << e; if (b == a || ((mask >> a & 1) == (mask >> b & 1))) continue; float da = d[Ix(x + (a & 1), y + (a >> 1 & 1), z + (a >> 2))], db = d[Ix(x + (b & 1), y + (b >> 1 & 1), z + (b >> 2))], t = da / (da - db); var pa = new Vector3(a & 1, a >> 1 & 1, a >> 2); var pb = new Vector3(b & 1, b >> 1 & 1, b >> 2); s += pa + (pb - pa) * t; n++; }
            id[Ix(x, y, z)] = m.V.Count; m.V.Add(lo + (new Vector3(x, y, z) + s / n) * cell);
        }
        for (int z = 1; z < nz - 1; z++) for (int y = 1; y < ny - 1; y++) for (int x = 1; x < nx - 1; x++)
        {
            bool a = d[Ix(x, y, z)] < 0;
            void Q(int i0, int i1, int i2, int i3, bool flip) { if (i0 < 0 || i1 < 0 || i2 < 0 || i3 < 0) return; if (flip) { m.Tri(i0, i2, i1); m.Tri(i0, i3, i2); } else { m.Tri(i0, i1, i2); m.Tri(i0, i2, i3); } }
            if (a != d[Ix(x + 1, y, z)] < 0) Q(id[Ix(x, y - 1, z - 1)], id[Ix(x, y, z - 1)], id[Ix(x, y, z)], id[Ix(x, y - 1, z)], !a);
            if (a != d[Ix(x, y + 1, z)] < 0) Q(id[Ix(x - 1, y, z - 1)], id[Ix(x - 1, y, z)], id[Ix(x, y, z)], id[Ix(x, y, z - 1)], !a);
            if (a != d[Ix(x, y, z + 1)] < 0) Q(id[Ix(x - 1, y - 1, z)], id[Ix(x, y - 1, z)], id[Ix(x, y, z)], id[Ix(x - 1, y, z)], !a);
        }
        m.N = m.V.Select(v => Grad(f, v, cell * .5f)).ToList(); return m;
    }
}

/// <summary>骨 1 本。位置は世界座標（基準の姿勢）。向きは全部そろえ、動きは回転だけで付ける。</summary>
public sealed class Bone { public string Name; public int Parent; public Vector3 Pos;
    /// <summary>Radius は体の太さの半径（0 なら自動）、Tip は子の無い骨の先、Loose は親の割り当ての線分を伸ばさない骨（武器・飾り）。</summary>
    public float Radius; public Vector3? Tip; public bool Loose; /// <summary>Under は、骨より下の点を何倍遠いとみなすか（腰の骨が内ももを引っぱるのを防ぐ）。Own は、名指しした部品だけが使う骨。</summary>
    public float Under = 1; public bool Own; /// <summary>Hang は、尾や翼のように後から揺らす骨。体を床へ下ろす時は数えない。</summary>
    public bool Hang; }
public sealed class Rig
{
    public List<Bone> B = new(); public int Add(string name, int parent, Vector3 pos) { B.Add(new Bone { Name = name, Parent = parent, Pos = pos }); return B.Count - 1; }
    public int Add(string name, string parent, Vector3 pos, float radius = 0, Vector3? tip = null, bool loose = false) { int i = Add(name, parent == null ? -1 : this[parent] is >= 0 and int p ? p : throw new Exception($"骨 {parent} がありません"), pos); B[i].Radius = radius; B[i].Tip = tip; B[i].Loose = loose; return i; }
    public int this[string n] => B.FindIndex(b => b.Name == n);
}
