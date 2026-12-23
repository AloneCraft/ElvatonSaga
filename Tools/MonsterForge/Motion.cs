using System.IO;
using System.Numerics;
using System.Text;
using System.Text.Json.Nodes;
using static System.MathF;

namespace MonsterForge;

/// <summary>1 こまの姿勢。骨ごとの回転（親から見た角度）と、一部の骨の移動。</summary>
public sealed class Pose
{
    public Quaternion[] R; public Vector3[] T; readonly Rig rig;
    public Pose(Rig r) { rig = r; R = new Quaternion[r.B.Count]; Array.Fill(R, Quaternion.Identity); T = new Vector3[r.B.Count]; }
    public void Rot(int b, Vector3 axis, float a) => R[b] = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.Normalize(axis), a) * R[b]);
    /// <summary>世界座標での位置と向き。</summary>
    public (Vector3 p, Quaternion q)[] World()
    {
        var w = new (Vector3, Quaternion)[R.Length];
        for (int i = 0; i < R.Length; i++) { var b = rig.B[i]; if (b.Parent < 0) w[i] = (b.Pos + T[i], R[i]); else { var (pp, pq) = w[b.Parent]; w[i] = (pp + Vector3.Transform(b.Pos - rig.B[b.Parent].Pos + T[i], pq), Quaternion.Normalize(pq * R[i])); } }
        return w;
    }
}
public sealed class Clip { public string Name; public float Fps = 30; public List<Pose> Frames = new(); }

public static class Ik
{
    public static Quaternion Aim(Vector3 a, Vector3 b) { a = Vector3.Normalize(a); b = Vector3.Normalize(b); float d = Vector3.Dot(a, b); if (d < -.9999f) { var o = Abs(a.X) < .9f ? Vector3.UnitX : Vector3.UnitY; return Quaternion.CreateFromAxisAngle(Vector3.Normalize(Vector3.Cross(a, o)), PI); } var c = Vector3.Cross(a, b); return Quaternion.Normalize(new Quaternion(c, 1 + d)); }
    /// <summary>脚を、付け根と足先の位置に合わせて曲げる。もとの曲がり方をできるだけ保つ。</summary>
    public static Vector3[] Solve(Vector3[] rest, Vector3 start, Vector3 target)
    {
        int n = rest.Length; var len = new float[n - 1]; for (int i = 0; i < n - 1; i++) len[i] = Vector3.Distance(rest[i], rest[i + 1]); float sum = len.Sum(); if (Vector3.Distance(start, target) > sum * .995f) target = start + Vector3.Normalize(target - start) * sum * .995f;
        var init = new Vector3[n]; for (int i = 0; i < n; i++) { float t = i / (n - 1f); init[i] = rest[i] + (start - rest[0]) * (1 - t) + (target - rest[n - 1]) * t; } var p = (Vector3[])init.Clone();
        for (int k = 0; k < 24; k++) { if (k < 18) for (int i = 1; i < n - 1; i++) p[i] = Vector3.Lerp(p[i], init[i], .2f); p[n - 1] = target; for (int i = n - 2; i >= 0; i--) p[i] = p[i + 1] + Vector3.Normalize(p[i] - p[i + 1]) * len[i]; p[0] = start; for (int i = 1; i < n; i++) p[i] = p[i - 1] + Vector3.Normalize(p[i] - p[i - 1]) * len[i - 1]; }
        return p;
    }
}

public static class Export
{
    /// <summary>部位・骨・動きを 1 つの GLB に書く。画像は別に渡し、材質は名前だけ書く。rig が null なら骨の無い形だけを書く。</summary>
    public static void Write(string path, List<Mesh> parts, Rig rig, List<Clip> clips)
    {
        var bin = new MemoryStream(); var w = new BinaryWriter(bin); var views = new JsonArray(); var acc = new JsonArray();
        int Acc(int count, int comp, string type, Action write, int target = 0, float[] mn = null, float[] mx = null) { while (bin.Length % 4 != 0) w.Write((byte)0); long o = bin.Length; write(); w.Flush(); var v = new JsonObject { ["buffer"] = 0, ["byteOffset"] = o, ["byteLength"] = bin.Length - o }; if (target > 0) v["target"] = target; views.Add(v); var a = new JsonObject { ["bufferView"] = views.Count - 1, ["componentType"] = comp, ["count"] = count, ["type"] = type }; if (mn != null) { a["min"] = new JsonArray(mn.Select(x => (JsonNode)x).ToArray()); a["max"] = new JsonArray(mx.Select(x => (JsonNode)x).ToArray()); } acc.Add(a); return acc.Count - 1; }
        void V3(Vector3 v) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
        var prims = new JsonArray(); var mats = new JsonArray(); var mi = new Dictionary<string, int>();
        foreach (var m in parts)
        {
            if (!mi.TryGetValue(m.Mat.Name, out int id)) { mi[m.Mat.Name] = id = mats.Count; mats.Add(new JsonObject { ["name"] = m.Mat.Name, ["doubleSided"] = m.Mat.TwoSided }); } var (lo, hi) = m.Bounds(); int n = m.V.Count;
            var at = new JsonObject { ["POSITION"] = Acc(n, 5126, "VEC3", () => m.V.ForEach(V3), 34962, new[] { lo.X, lo.Y, lo.Z }, new[] { hi.X, hi.Y, hi.Z }), ["NORMAL"] = Acc(n, 5126, "VEC3", () => m.N.ForEach(V3), 34962) };
            void Uv(string name, List<Vector2> t) => at[name] = Acc(n, 5126, "VEC2", () => { for (int i = 0; i < n; i++) { var q = t.Count == n ? t[i] : default; w.Write(q.X); w.Write(q.Y); } }, 34962);
            Uv("TEXCOORD_0", m.T); if (parts.Any(p => p.T1.Count > 0)) Uv("TEXCOORD_1", m.T1); if (parts.Any(p => p.T2.Count > 0)) Uv("TEXCOORD_2", m.T2);
            if (parts.Any(p => p.C.Count > 0)) at["COLOR_0"] = Acc(n, 5126, "VEC4", () => { for (int i = 0; i < n; i++) { var c = m.C.Count == n ? m.C[i] : Vector4.One; w.Write(c.X); w.Write(c.Y); w.Write(c.Z); w.Write(c.W); } }, 34962);
            if (rig != null)
            {
            at["JOINTS_0"] = Acc(n, 5123, "VEC4", () => m.J.ForEach(j => { w.Write((ushort)j.a); w.Write((ushort)j.b); w.Write((ushort)j.c); w.Write((ushort)j.d); }), 34962); at["WEIGHTS_0"] = Acc(n, 5126, "VEC4", () => m.Wt.ForEach(q => { w.Write(q.X); w.Write(q.Y); w.Write(q.Z); w.Write(q.W); }), 34962);
            if (m.J.Count != n || m.Wt.Count != n) throw new Exception($"{m.Name}: 骨の割り当てが頂点の数と合いません");
            }
            prims.Add(new JsonObject { ["attributes"] = at, ["indices"] = Acc(m.I.Count, 5125, "SCALAR", () => m.I.ForEach(i => w.Write((uint)i)), 34963), ["material"] = id });
        }
        var nodes = new JsonArray(); int nb = rig?.B.Count ?? 0; for (int i = 0; i < nb; i++) { var b = rig.B[i]; var p = b.Pos - (b.Parent < 0 ? Vector3.Zero : rig.B[b.Parent].Pos); var nd = new JsonObject { ["name"] = b.Name, ["translation"] = new JsonArray(p.X, p.Y, p.Z) }; var ch = Enumerable.Range(0, nb).Where(c => rig.B[c].Parent == i).Select(c => (JsonNode)c).ToArray(); if (ch.Length > 0) nd["children"] = new JsonArray(ch); nodes.Add(nd); }
        var bodyNode = new JsonObject { ["name"] = Path.GetFileNameWithoutExtension(path), ["mesh"] = 0 }; if (rig != null) bodyNode["skin"] = 0; nodes.Add(bodyNode);
        int ibm = rig == null ? -1 : Acc(nb, 5126, "MAT4", () => { foreach (var b in rig.B) { float[] f = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -b.Pos.X, -b.Pos.Y, -b.Pos.Z, 1 }; foreach (var x in f) w.Write(x); } });
        var anims = new JsonArray();
        foreach (var c in clips ?? new())
        {
            int nf = c.Frames.Count; int ti = Acc(nf, 5126, "SCALAR", () => { for (int i = 0; i < nf; i++) w.Write(i / c.Fps); }, 0, new[] { 0f }, new[] { (nf - 1) / c.Fps }); var ss = new JsonArray(); var cs = new JsonArray();
            for (int b = 0; b < nb; b++)
            {
                void Track(string p, int o) { ss.Add(new JsonObject { ["input"] = ti, ["output"] = o, ["interpolation"] = "LINEAR" }); cs.Add(new JsonObject { ["sampler"] = ss.Count - 1, ["target"] = new JsonObject { ["node"] = b, ["path"] = p } }); }
                var baseP = rig.B[b].Pos - (rig.B[b].Parent < 0 ? Vector3.Zero : rig.B[rig.B[b].Parent].Pos); int bi = b;
                if (c.Frames.Any(f => f.T[bi] != Vector3.Zero)) Track("translation", Acc(nf, 5126, "VEC3", () => { foreach (var f in c.Frames) V3(baseP + f.T[bi]); }));
                if (c.Frames.Any(f => f.R[bi] != Quaternion.Identity) || b == 0) Track("rotation", Acc(nf, 5126, "VEC4", () => { var prev = Quaternion.Identity; foreach (var f in c.Frames) { var q = f.R[bi]; if (Quaternion.Dot(q, prev) < 0) q = -q; prev = q; w.Write(q.X); w.Write(q.Y); w.Write(q.Z); w.Write(q.W); } }));
            }
            anims.Add(new JsonObject { ["name"] = c.Name, ["samplers"] = ss, ["channels"] = cs });
        }
        while (bin.Length % 4 != 0) w.Write((byte)0); w.Flush();
        var j = new JsonObject { ["asset"] = new JsonObject { ["version"] = "2.0", ["generator"] = "MonsterForge" }, ["scene"] = 0, ["scenes"] = new JsonArray(new JsonObject { ["nodes"] = rig == null ? new JsonArray(0) : new JsonArray(0, nb) }), ["nodes"] = nodes, ["meshes"] = new JsonArray(new JsonObject { ["name"] = Path.GetFileNameWithoutExtension(path), ["primitives"] = prims }), ["materials"] = mats, ["accessors"] = acc, ["bufferViews"] = views, ["buffers"] = new JsonArray(new JsonObject { ["byteLength"] = bin.Length }) };
        if (rig != null) j["skins"] = new JsonArray(new JsonObject { ["joints"] = new JsonArray(Enumerable.Range(0, nb).Select(x => (JsonNode)x).ToArray()), ["inverseBindMatrices"] = ibm, ["skeleton"] = 0 });
        if (anims.Count > 0) j["animations"] = anims; var js = Encoding.UTF8.GetBytes(j.ToJsonString()); int pad = (4 - js.Length % 4) % 4; Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path)));
        using var o2 = new BinaryWriter(File.Create(path)); o2.Write(0x46546C67u); o2.Write(2u); o2.Write((uint)(12 + 8 + js.Length + pad + 8 + bin.Length)); o2.Write((uint)(js.Length + pad)); o2.Write(0x4E4F534Au); o2.Write(js); for (int i = 0; i < pad; i++) o2.Write((byte)32); o2.Write((uint)bin.Length); o2.Write(0x004E4942u); o2.Write(bin.ToArray());
    }
    /// <summary>姿勢を当てた形（確認画用）。</summary>
    public static List<Mesh> Posed(List<Mesh> parts, Rig rig, Pose pose)
    {
        var w = pose.World(); return parts.Select(m => { var o = new Mesh { Name = m.Name, Mat = m.Mat, T = m.T, I = m.I, C = m.C }; bool tan = m.Tan.Count == m.V.Count; for (int i = 0; i < m.V.Count; i++) { var v = Vector3.Zero; var n = Vector3.Zero; var j = m.J[i]; var k = m.Wt[i]; void A(int b, float s) { if (s <= 0) return; v += (w[b].p + Vector3.Transform(m.V[i] - rig.B[b].Pos, w[b].q)) * s; n += Vector3.Transform(m.N[i], w[b].q) * s; } A(j.a, k.X); A(j.b, k.Y); A(j.c, k.Z); A(j.d, k.W); o.V.Add(v); o.N.Add(Vector3.Normalize(n)); if (tan) { var t = new Vector3(m.Tan[i].X, m.Tan[i].Y, m.Tan[i].Z); var q = Vector3.Zero; void B(int b, float s) { if (s > 0) q += Vector3.Transform(t, w[b].q) * s; } B(j.a, k.X); B(j.b, k.Y); B(j.c, k.Z); B(j.d, k.W); o.Tan.Add(new(q, m.Tan[i].W)); } } return o; }).ToList();
    }
}
