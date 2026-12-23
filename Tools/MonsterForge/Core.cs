using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace MonsterForge;

/// <summary>RGBA 0〜1 の画像。色は sRGB のまま持ち、必要な所で線形へ直す。</summary>
public sealed class Img
{
    public readonly int W, H; public readonly Vector4[] P;
    public Img(int w, int h) { W = w; H = h; P = new Vector4[w * h]; }
    public ref Vector4 this[int x, int y] => ref P[y * W + x];

    public static Img Load(string path) { using var f = File.OpenRead(path); return Load(f); }
    public static Img Load(Stream s)
    {
        BitmapSource b = BitmapDecoder.Create(s, BitmapCreateOptions.PreservePixelFormat, BitmapCacheOption.OnLoad).Frames[0];
        b = new FormatConvertedBitmap(b, PixelFormats.Bgra32, null, 0);
        var im = new Img(b.PixelWidth, b.PixelHeight); var raw = new byte[im.W * im.H * 4]; b.CopyPixels(raw, im.W * 4, 0);
        for (int i = 0; i < im.P.Length; i++) im.P[i] = new Vector4(raw[i * 4 + 2], raw[i * 4 + 1], raw[i * 4], raw[i * 4 + 3]) / 255f;
        return im;
    }
    public void Save(string path)
    {
        var raw = new byte[W * H * 4];
        for (int i = 0; i < P.Length; i++) { var c = Vector4.Clamp(P[i], Vector4.Zero, Vector4.One) * 255f; raw[i * 4] = (byte)(c.Z + .5f); raw[i * 4 + 1] = (byte)(c.Y + .5f); raw[i * 4 + 2] = (byte)(c.X + .5f); raw[i * 4 + 3] = (byte)(c.W + .5f); }
        var e = new PngBitmapEncoder(); e.Frames.Add(BitmapFrame.Create(BitmapSource.Create(W, H, 96, 96, PixelFormats.Bgra32, null, raw, W * 4)));
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))); using var f = File.Create(path); e.Save(f);
    }
    /// <summary>くり返しありの双線形補間。</summary>
    public Vector4 Sample(float u, float v)
    {
        u = (u - MathF.Floor(u)) * W - .5f; v = (v - MathF.Floor(v)) * H - .5f;
        int x = (int)MathF.Floor(u), y = (int)MathF.Floor(v); float fx = u - x, fy = v - y;
        int x0 = ((x % W) + W) % W, x1 = (x0 + 1) % W, y0 = ((y % H) + H) % H, y1 = (y0 + 1) % H;
        return Vector4.Lerp(Vector4.Lerp(P[y0 * W + x0], P[y0 * W + x1], fx), Vector4.Lerp(P[y1 * W + x0], P[y1 * W + x1], fx), fy);
    }
    /// <summary>端で止める双線形補間（元絵の投影用）。座標は画素。</summary>
    public Vector4 At(float px, float py)
    {
        px = Math.Clamp(px, 0, W - 1.001f); py = Math.Clamp(py, 0, H - 1.001f); int x = (int)px, y = (int)py; float fx = px - x, fy = py - y;
        return Vector4.Lerp(Vector4.Lerp(P[y * W + x], P[y * W + x + 1], fx), Vector4.Lerp(P[(y + 1) * W + x], P[(y + 1) * W + x + 1], fx), fy);
    }
}

public struct Point { public Vector3 P, N, D; public Vector2 Uv, Uv1; public Vector4 C; }
public struct Look { public Vector3 Color, Emissive; public float Alpha; public bool Additive; }

public sealed class Mat
{
    /// <summary>確認画で使う材質の式。UE の材質と同じ考え方で書く。</summary>
    public Func<Point, Look> Fn;
    public string Name = "mat"; public Img Base, Normal, Rough; public Vector4 Color = Vector4.One; public float Roughness = .6f, Emissive; public bool TwoSided, AlphaTest;
}

/// <summary>1 つの材質を持つ面の集まり。座標は右手系・Y 上・+Z 正面（glTF と同じ）。単位は m。</summary>
public sealed class Mesh
{
    public string Name = "part"; public Mat Mat = new();
    public List<Vector3> V = new(), N = new(); public List<Vector2> T = new(), T1 = new(), T2 = new(); public List<Vector4> C = new();
    /// <summary>画像の右向き（W は下向きの符号）。空なら三角形ごとに求める。Src は減らした形の点の番号（作業用）。</summary>
    public List<Vector4> Tan = new(); public List<int> Src;
    public List<(int a, int b, int c, int d)> J = new(); public List<Vector4> Wt = new(); public List<int> I = new();
    public void Tri(int a, int b, int c) { I.Add(a); I.Add(b); I.Add(c); }
    public void SmoothNormals()
    {
        var n = new Vector3[V.Count];
        for (int i = 0; i < I.Count; i += 3) { var c = Vector3.Cross(V[I[i + 1]] - V[I[i]], V[I[i + 2]] - V[I[i]]); n[I[i]] += c; n[I[i + 1]] += c; n[I[i + 2]] += c; }
        N = n.Select(x => x.LengthSquared() > 1e-20f ? Vector3.Normalize(x) : Vector3.UnitY).ToList();
    }
    public (Vector3 lo, Vector3 hi) Bounds() { var lo = new Vector3(1e9f); var hi = new Vector3(-1e9f); foreach (var v in V) { lo = Vector3.Min(lo, v); hi = Vector3.Max(hi, v); } return (lo, hi); }
}

public static class Glb
{
    public static List<Mesh> Load(string path, bool textures = true)
    {
        var data = File.ReadAllBytes(path); int jl = BitConverter.ToInt32(data, 12); var j = JsonNode.Parse(data.AsSpan(20, jl)); int bin = 20 + jl + 8;
        int Off(int view) => bin + (int)(j["bufferViews"][view]["byteOffset"] ?? 0); 
        float[] F(int acc, int n) { var a = j["accessors"][acc]; int view = (int)a["bufferView"], cnt = (int)a["count"], o = Off(view) + (int)(a["byteOffset"] ?? 0), st = (int)(j["bufferViews"][view]["byteStride"] ?? n * 4); var r = new float[cnt * n]; for (int i = 0; i < cnt; i++) MemoryMarshal.Cast<byte, float>(data.AsSpan(o + i * st, n * 4)).CopyTo(r.AsSpan(i * n, n)); return r; }
        Img Tex(JsonNode t) { if (t == null || !textures) return null; int im = (int)j["textures"][(int)t["index"]]["source"]; int v = (int)j["images"][im]["bufferView"]; return Img.Load(new MemoryStream(data, Off(v), (int)j["bufferViews"][v]["byteLength"])); }
        var res = new List<Mesh>(); var mats = new Dictionary<int, Mat>();
        foreach (var m in j["meshes"].AsArray()) foreach (var p in m["primitives"].AsArray())
        {
            var k = new Mesh { Name = (string)m["name"] ?? "part" }; var at = p["attributes"];
            var v = F((int)at["POSITION"], 3); for (int i = 0; i < v.Length; i += 3) k.V.Add(new(v[i], v[i + 1], v[i + 2]));
            if (at["NORMAL"] != null) { v = F((int)at["NORMAL"], 3); for (int i = 0; i < v.Length; i += 3) k.N.Add(new(v[i], v[i + 1], v[i + 2])); }
            if (at["TEXCOORD_0"] != null) { v = F((int)at["TEXCOORD_0"], 2); for (int i = 0; i < v.Length; i += 2) k.T.Add(new(v[i], v[i + 1])); }
            var ia = j["accessors"][(int)p["indices"]]; int io = Off((int)ia["bufferView"]) + (int)(ia["byteOffset"] ?? 0), ct = (int)ia["componentType"], ic = (int)ia["count"];
            for (int i = 0; i < ic; i++) k.I.Add(ct == 5125 ? (int)BitConverter.ToUInt32(data, io + i * 4) : BitConverter.ToUInt16(data, io + i * 2));
            if (p["material"] != null) { int mi = (int)p["material"]; if (!mats.TryGetValue(mi, out var mt)) { var q = j["materials"][mi]; var pb = q["pbrMetallicRoughness"]; mats[mi] = mt = new Mat { Name = (string)q["name"], Base = Tex(pb?["baseColorTexture"]), Normal = Tex(q["normalTexture"]), Rough = Tex(pb?["metallicRoughnessTexture"]), Roughness = (float)(pb?["roughnessFactor"] ?? .6f) }; } k.Mat = mt; }
            if (k.N.Count == 0) k.SmoothNormals(); res.Add(k);
        }
        return res;
    }
}
