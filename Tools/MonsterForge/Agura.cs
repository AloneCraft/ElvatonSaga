using System.IO;
using System.Numerics;
using System.Text.Json.Nodes;
using static System.MathF;

namespace MonsterForge;

/// <summary>
/// アグーラ（106）。形と画像は、利用者が用意した Tripo のモデル（アグール.glb）をそのまま使う。
/// モデルに入っている骨の重みを、この道具の人型の骨へまとめ直して、人型の動きを付ける。
/// </summary>
public static class Agura
{
    const string Source = "仕様書/Webからダウンロード/アグール.glb";
    const float Height = 2.55f; // ゲームの記録（monster_models.json）と同じ背の高さ

    public static Creature Make(int size)
    {
        var data = File.ReadAllBytes(Source); int jl = BitConverter.ToInt32(data, 12); var js = JsonNode.Parse(data.AsSpan(20, jl)); int bin = 20 + jl + 8;
        var mesh = Glb.Load(Source)[0];
        float scale = Height / mesh.V.Max(v => v.Y);
        for (int i = 0; i < mesh.V.Count; i++) mesh.V[i] *= scale;

        // 関節の位置。基準の姿勢の逆行列から求める
        var skin = js["skins"][0]; var joints = skin["joints"].AsArray().Select(x => (string)js["nodes"][(int)x]["name"]).ToArray();
        var ibm = Read((int)skin["inverseBindMatrices"], 16);
        var at = new Dictionary<string, Vector3>();
        for (int i = 0; i < joints.Length; i++)
        {
            var m = new Matrix4x4(ibm[i][0], ibm[i][1], ibm[i][2], ibm[i][3], ibm[i][4], ibm[i][5], ibm[i][6], ibm[i][7], ibm[i][8], ibm[i][9], ibm[i][10], ibm[i][11], ibm[i][12], ibm[i][13], ibm[i][14], ibm[i][15]);
            Matrix4x4.Invert(m, out var inv); at[joints[i]] = inv.Translation * scale;
        }
        // この道具は +X が左。左右の平均を取って、左の関節にする
        bool flip = at["clavicle_l"].X < 0;
        Vector3 L(string n) { var a = at[n + (flip ? "_r" : "_l")]; var b = at[n + (flip ? "_l" : "_r")]; return (a + b with { X = -b.X }) / 2; }
        Vector3 C(string n) => at[n] with { X = 0 };

        var j = new Biped
        {
            Pelvis = C("pelvis"), Spine = C("spine_01"), Chest = C("spine_03"), Neck = C("neck_01"), Head = C("head"), Crown = C("head") + new Vector3(0, .30f, 0),
            Clav = L("clavicle"), Shoulder = L("upperarm"), Elbow = L("lowerarm"), Wrist = L("hand"), Knuckle = L("middle_01"),
            Hip = L("thigh"), Knee = L("calf"), Ankle = L("foot"), Ball = L("ball"), Toe = L("ball") + new Vector3(0, -.02f, .16f),
            RTorso = .45f, RArm = .15f, RLeg = .17f, RHead = .2f,
            Attack = Strike.Cast, Death = Fall.Back, Weight = 1, Hunch = 4, Crouch = .03f, Cycle = 1.6f, Lift = .05f, Sway = 1.2f,
            HandR = new(.50f, -.72f, .30f), HandL = new(.50f, -.76f, .24f),
        };
        var rig = j.Build(fingers: false, toes: false);

        // 骨の重みをまとめ直す
        int Map(string n)
        {
            string side = n.EndsWith("_l") ? (flip ? "_r" : "_l") : n.EndsWith("_r") ? (flip ? "_l" : "_r") : "";
            string bone = n.StartsWith("spine_01") || n.StartsWith("spine_02") ? "spine" : n.StartsWith("spine") ? "chest" : n.StartsWith("neck") ? "neck" : n == "head" ? "head"
                : n.StartsWith("clavicle") ? "clav" : n.StartsWith("upperarm") ? "arm" : n.StartsWith("lowerarm") ? "fore" : n.StartsWith("thigh") ? "thigh" : n.StartsWith("calf") ? "shin"
                : n.StartsWith("foot") || n.StartsWith("ball") ? "foot" : side != "" && !n.StartsWith("ik_") ? "hand" : n == "root" ? "root" : "pelvis";
            int k = rig[bone is "spine" or "chest" or "neck" or "head" or "root" or "pelvis" ? bone : bone + side];
            return k >= 0 ? k : throw new Exception($"骨 {n} の行き先がありません");
        }
        var map = joints.Select(Map).ToArray();
        var attr = js["meshes"][0]["primitives"][0]["attributes"];
        var ji = Read((int)attr["JOINTS_0"], 4); var wt = Read((int)attr["WEIGHTS_0"], 4);
        for (int v = 0; v < mesh.V.Count; v++)
        {
            var sum = new Dictionary<int, float>();
            for (int k = 0; k < 4; k++) if (wt[v][k] > 0) { int bone = map[(int)ji[v][k]]; sum[bone] = sum.GetValueOrDefault(bone) + wt[v][k]; }
            var top = sum.OrderByDescending(x => x.Value).Take(4).ToList(); float total = top.Sum(x => x.Value);
            (int b, float w) Get(int k) => k < top.Count ? (top[k].Key, top[k].Value / total) : (0, 0);
            mesh.J.Add((Get(0).b, Get(1).b, Get(2).b, Get(3).b)); mesh.Wt.Add(new(Get(0).w, Get(1).w, Get(2).w, Get(3).w));
        }

        // マントを外して背の穴をふさぎ、布を作り直す
        var original = new Mesh { Mat = mesh.Mat, V = mesh.V.Select(v => v / scale).ToList(), I = mesh.I, T = mesh.T };
        var cape = CapeFaces(original);
        var cloth = Sheet(mesh, cape, rig, scale, Math.Min(size, 1024));
        mesh.I = Enumerable.Range(0, cape.Length).Where(t => !cape[t]).SelectMany(t => new[] { mesh.I[t * 3], mesh.I[t * 3 + 1], mesh.I[t * 3 + 2] }).ToList();
        Close(mesh, scale);
        Compact(mesh);

        // 画像。RM はこの道具の並び（R=くぼみ、G=荒さ、B=光のにじみ、A=1−金属）へ詰め替える
        var src = mesh.Mat; var col = Shrink(src.Base, size); var nrm = Shrink(src.Normal, size); var rough = Shrink(src.Rough, size);
        var rm = new Img(rough.W, rough.H);
        for (int i = 0; i < rm.P.Length; i++) rm.P[i] = new(1, rough.P[i].Y, 0, 1 - rough.P[i].Z);
        for (int i = 0; i < col.P.Length; i++) col.P[i].W = 1;
        Eyes(mesh, col, scale);
        mesh.Name = "body"; mesh.Mat = new Mat { Name = "Body", Base = col, Normal = nrm, Rough = rm };

        var clips = j.Clips("Agura", rig, mesh);
        return new Creature { Name = "Agura", Rig = rig, Clips = clips, Base = col, Normal = nrm, Rm = rm, Parts = new() { mesh, cloth }, Of = mesh.V.Select(_ => "body").Concat(cloth.V.Select(_ => "cape")).ToList() };

        float[][] Read(int acc, int n)
        {
            var a = js["accessors"][acc]; var view = js["bufferViews"][(int)a["bufferView"]]; int cnt = (int)a["count"], type = (int)a["componentType"];
            int o = bin + (int)(view["byteOffset"] ?? 0) + (int)(a["byteOffset"] ?? 0), one = type == 5121 ? 1 : type == 5123 ? 2 : 4, step = (int)(view["byteStride"] ?? n * one);
            bool norm = (bool)(a["normalized"] ?? false);
            return Enumerable.Range(0, cnt).Select(i => Enumerable.Range(0, n).Select(k =>
            {
                int p = o + i * step + k * one;
                return type == 5126 ? BitConverter.ToSingle(data, p) : type == 5123 ? BitConverter.ToUInt16(data, p) / (norm ? 65535f : 1) : data[p] / (norm ? 255f : 1);
            }).ToArray()).ToArray();
        }
    }

    /// <summary>マントの面。いちばん多くマントの色を持つ塊のうち、黄色いとげでない面。座標はもとのモデル（背の高さ約 1）。</summary>
    public static bool[] CapeFaces(Mesh m)
    {
        var img = m.Mat.Base; int faces = m.I.Count / 3;
        Vector4 At(Vector2 uv) => img[Math.Clamp((int)(uv.X * img.W), 0, img.W - 1), Math.Clamp((int)(uv.Y * img.H), 0, img.H - 1)];
        var root = Weld(m); int F(int x) { while (root[x] != x) x = root[x] = root[root[x]]; return x; }
        for (int t = 0; t < faces; t++) { root[F(m.I[t * 3])] = F(m.I[t * 3 + 1]); root[F(m.I[t * 3 + 1])] = F(m.I[t * 3 + 2]); }
        var colors = Enumerable.Range(0, faces).Select(t => At((m.T[m.I[t * 3]] + m.T[m.I[t * 3 + 1]] + m.T[m.I[t * 3 + 2]]) / 3)).ToArray();
        bool Cloth(Vector4 p) => p.Z < p.Y * 1.12f && p.X < p.Y * 1.25f + .03f;
        var cape = Enumerable.Range(0, faces).GroupBy(t => F(m.I[t * 3])).Where(g => g.Count() > 1000).MaxBy(g => g.Count(t => Cloth(colors[t]))).ToHashSet();
        return Enumerable.Range(0, faces).Select(t => cape.Contains(t) && !(colors[t].X > .42f && colors[t].X > colors[t].Z * 1.3f)).ToArray();
    }

    /// <summary>同じ位置の点を 1 つにまとめた番号（画像の継ぎ目で分かれた点をつなぐ）。</summary>
    static int[] Weld(Mesh m)
    {
        var root = Enumerable.Range(0, m.V.Count).ToArray(); var same = new Dictionary<(int, int, int), int>();
        for (int i = 0; i < m.V.Count; i++) { var k = ((int)MathF.Round(m.V[i].X * 4000), (int)MathF.Round(m.V[i].Y * 4000), (int)MathF.Round(m.V[i].Z * 4000)); if (same.TryGetValue(k, out int o)) root[i] = o; else same[k] = i; }
        return root;
    }

    /// <summary>マントを外した後の、背の穴をふさぐ。穴の縁を 1 周ずつたどり、中心へ三角形を張る。</summary>
    static void Close(Mesh m, float scale)
    {
        var w = Weld(m); var edges = new HashSet<(int, int)>(); var raw = new Dictionary<(int, int), (int a, int b)>();
        for (int t = 0; t < m.I.Count; t += 3) for (int k = 0; k < 3; k++) { int a = m.I[t + k], b = m.I[t + (k + 1) % 3]; if (w[a] == w[b]) continue; edges.Add((w[a], w[b])); raw[(w[a], w[b])] = (a, b); }
        var next = new Dictionary<int, int>(); foreach (var (a, b) in edges) if (!edges.Contains((b, a))) next[a] = b;
        var done = new HashSet<int>();
        foreach (var start in next.Keys.ToList())
        {
            var loop = new List<int>(); int x = start; while (next.ContainsKey(x) && done.Add(x)) { loop.Add(x); x = next[x]; }
            if (x != start || loop.Count < 3) continue;
            var mid = loop.Aggregate(Vector3.Zero, (s, i) => s + m.V[i]) / loop.Count; var u = mid / scale;
            if (u.Z > -.02f || u.Y < .15f || u.Y > .78f) continue;
            // 色は縁の 1 点の色にそろえる（画像の別の場所が伸びて写らないようにする）
            int seed = loop.MinBy(i => m.T[i].X + m.T[i].Y);
            int c = m.V.Count; m.V.Add(mid); m.N.Add(-Vector3.UnitZ); m.T.Add(m.T[seed]); m.J.Add(m.J[seed]); m.Wt.Add(m.Wt[seed]);
            for (int k = 0; k < loop.Count; k++)
            {
                int a = loop[k], b = loop[(k + 1) % loop.Count], n = m.V.Count;
                foreach (var i in new[] { b, a }) { m.V.Add(m.V[i]); m.N.Add(m.N[i]); m.T.Add(m.T[seed]); m.J.Add(m.J[i]); m.Wt.Add(m.Wt[i]); }
                m.Tri(n, n + 1, c);
            }
        }
    }

    /// <summary>元のマントを背の側（−Z）から写し取って、布の計算に向いた 1 枚の格子にする。破れと穴は画像の透明で残す。</summary>
    static Mesh Sheet(Mesh src, bool[] cape, Rig rig, float scale, int size)
    {
        var tris = Enumerable.Range(0, cape.Length).Where(t => cape[t]).Select(t => (a: src.I[t * 3], b: src.I[t * 3 + 1], c: src.I[t * 3 + 2])).ToArray();
        float x0 = tris.Min(t => src.V[t.a].X), x1 = tris.Max(t => src.V[t.a].X), y0 = tris.Min(t => src.V[t.a].Y), y1 = tris.Max(t => src.V[t.a].Y);
        const int Cells = 48; var bins = new List<int>[Cells * Cells];
        int Bin(float v, float lo, float hi) => Math.Clamp((int)((v - lo) / (hi - lo) * Cells), 0, Cells - 1);
        for (int k = 0; k < tris.Length; k++)
        {
            var (a, b, c) = tris[k]; var p = new[] { src.V[a], src.V[b], src.V[c] };
            for (int y = Bin(p.Min(v => v.Y), y0, y1); y <= Bin(p.Max(v => v.Y), y0, y1); y++)
                for (int x = Bin(p.Min(v => v.X), x0, x1); x <= Bin(p.Max(v => v.X), x0, x1); x++) (bins[y * Cells + x] ??= new()).Add(k);
        }
        // 後ろから見て、いちばん手前（Z がいちばん小さい）の点
        (float z, Vector2 uv)? Hit(float px, float py)
        {
            (float z, Vector2 uv)? best = null;
            foreach (var k in bins[Bin(py, y0, y1) * Cells + Bin(px, x0, x1)] ?? new())
            {
                var (a, b, c) = tris[k]; var p = src.V[a]; var q = src.V[b]; var r = src.V[c];
                float area = (q.X - p.X) * (r.Y - p.Y) - (r.X - p.X) * (q.Y - p.Y); if (Abs(area) < 1e-9f) continue;
                float u = ((px - p.X) * (r.Y - p.Y) - (r.X - p.X) * (py - p.Y)) / area, v = ((q.X - p.X) * (py - p.Y) - (px - p.X) * (q.Y - p.Y)) / area;
                if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
                float z = p.Z + (q.Z - p.Z) * u + (r.Z - p.Z) * v;
                if (best == null || z < best.Value.z) best = (z, src.T[a] + (src.T[b] - src.T[a]) * u + (src.T[c] - src.T[a]) * v);
            }
            return best;
        }

        // 画像。格子の平らな座標（左右と高さ）をそのまま画像の座標にする
        var col = new Img(size, size); var rm = new Img(size, size); var nrm = new Img(size, size); var deep = new float[size * size];
        var img = src.Mat.Base; var rough = src.Mat.Rough;
        Parallel.For(0, size, new ParallelOptions { MaxDegreeOfParallelism = Tracer.Threads }, y =>
        {
            for (int x = 0; x < size; x++)
            {
                var h = Hit(x0 + (x1 - x0) * (x + .5f) / size, y1 - (y1 - y0) * (y + .5f) / size);
                nrm[x, y] = new(.5f, .5f, 1, 1); deep[y * size + x] = h?.z ?? float.NaN;
                if (h is not { } t) { col[x, y] = new(.02f, .025f, .02f, 0); rm[x, y] = new(1, .9f, 0, 1); continue; }
                var p = img[Math.Clamp((int)(t.uv.X * img.W), 0, img.W - 1), Math.Clamp((int)(t.uv.Y * img.H), 0, img.H - 1)];
                var q = rough[Math.Clamp((int)(t.uv.X * rough.W), 0, rough.W - 1), Math.Clamp((int)(t.uv.Y * rough.H), 0, rough.H - 1)];
                col[x, y] = p with { W = 1 }; rm[x, y] = new(1, MathF.Max(q.Y, .85f), 0, 1);
            }
        });
        var solid = Solid(col);
        for (int i = 0; i < col.P.Length; i++) if (!solid[i]) col.P[i].W = 0;

        // 格子。奥行きの無い所は、隣の値で埋める
        const int W = 44, H = 52; var z = new float?[W + 1, H + 1]; var used = new bool[W, H];
        float Px(float i) => x0 + (x1 - x0) * i / W; float Py(float j) => y1 - (y1 - y0) * j / H;
        for (int j = 0; j <= H; j++) for (int i = 0; i <= W; i++) z[i, j] = Hit(Px(i), Py(j))?.z;
        for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) for (int y = j * size / H; y < (j + 1) * size / H && !used[i, j]; y++) for (int x = i * size / W; x < (i + 1) * size / W; x++) used[i, j] |= solid[y * size + x];
        // 穴や裂け目では格子を切らない。切ると角が細い帯でぶら下がり、布の計算で紐のように伸びる。破れは画像の透明で見せる
        for (int i = 0; i < W; i++) { bool on = false; for (int j = 0; j < H; j++) { on |= used[i, j]; used[i, j] = on; } }
        while (Enumerable.Range(0, (W + 1) * (H + 1)).Any(k => z[k % (W + 1), k / (W + 1)] == null))
        {
            var add = new List<(int, int, float)>();
            for (int j = 0; j <= H; j++) for (int i = 0; i <= W; i++)
            {
                if (z[i, j] != null) continue; float sum = 0; int n = 0;
                foreach (var (a, b) in new[] { (i - 1, j), (i + 1, j), (i, j - 1), (i, j + 1) }) if (a >= 0 && b >= 0 && a <= W && b <= H && z[a, b] is float v) { sum += v; n++; }
                if (n > 0) add.Add((i, j, sum / n));
            }
            foreach (var (i, j, v) in add) z[i, j] = v;
        }
        // 裾の角などで、布の奥の面を拾って体の側へ飛んだ点を、隣から続く位置まで戻す。飛んだままだと布の計算で細く伸びる
        for (int pass = 0; pass < W + H; pass++)
            for (int j = 0; j <= H; j++) for (int i = 0; i <= W; i++)
                foreach (var (a, b, step) in new[] { (i - 1, j, (x1 - x0) / W), (i + 1, j, (x1 - x0) / W), (i, j - 1, (y1 - y0) / H), (i, j + 1, (y1 - y0) / H) })
                    if (a >= 0 && b >= 0 && a <= W && b <= H) z[i, j] = MathF.Min(z[i, j].Value, z[a, b].Value + step * Steep);
        Folds(col, nrm, deep, size, (x, y) =>
        {
            float gx = Math.Clamp((x + .5f) / size * W, 0, W - .001f), gy = Math.Clamp((y + .5f) / size * H, 0, H - .001f); int i = (int)gx, j = (int)gy; gx -= i; gy -= j;
            return (z[i, j].Value * (1 - gx) + z[i + 1, j].Value * gx) * (1 - gy) + (z[i, j + 1].Value * (1 - gx) + z[i + 1, j + 1].Value * gx) * gy;
        }, (x1 - x0) / size, (y1 - y0) / size);
        var m = new Mesh { Name = "cape", Mat = new Mat { Name = "Cape", Base = col, Normal = nrm, Rough = rm, TwoSided = true, AlphaTest = true } };
        var index = new Dictionary<(int, int), int>(); int chest = rig["chest"], spine = rig["spine"], pelvis = rig["pelvis"];
        int V(int i, int j)
        {
            if (index.TryGetValue((i, j), out int v)) return v;
            v = m.V.Count; index[(i, j)] = v; m.V.Add(new(Px(i), Py(j), z[i, j].Value)); m.T.Add(new(i / (float)W, j / (float)H));
            // 骨は高さで分ける。下は布の計算が動かすので、胸・背・腰だけに付ける
            float h = Py(j) / scale, c = Math.Clamp((h - .45f) / .2f, 0, 1), p = Math.Clamp((.4f - h) / .15f, 0, 1);
            m.J.Add((chest, spine, pelvis, 0)); m.Wt.Add(new(c, 1 - c - p, p, 0));
            return v;
        }
        for (int j = 0; j < H; j++) for (int i = 0; i < W; i++)
        {
            if (!used[i, j]) continue;
            int a = V(i, j), b = V(i + 1, j), c = V(i + 1, j + 1), d = V(i, j + 1);
            m.Tri(a, b, c); m.Tri(a, c, d); // 表は背の側（−Z）
        }
        m.SmoothNormals();
        Console.WriteLine($"マント {m.I.Count / 3} 面 いちばん長い辺 {Enumerable.Range(0, m.I.Count).Max(k => Vector3.Distance(m.V[m.I[k]], m.V[m.I[k / 3 * 3 + (k + 1) % 3]])):0.000}m 縦横のます {(x1 - x0) / W:0.000}・{(y1 - y0) / H:0.000}m");
        return m;
    }

    /// <summary>布の格子が、隣の点までに奥へ下がってよい傾き。</summary>
    const float Steep = 1.1f;

    /// <summary>布の本体につながっている所。細い糸だけでつながった切れ端は、計算で離れて飛ぶので外す。</summary>
    static bool[] Solid(Img col)
    {
        int n = col.W, r = Math.Max(1, n / 200); var on = col.P.Select(p => p.W > .5f).ToArray();
        bool[] Spread(bool[] a, bool want, int by)
        {
            for (int pass = 0; pass < by; pass++)
            {
                var b = (bool[])a.Clone();
                for (int y = 0; y < n; y++) for (int x = 0; x < n; x++)
                    if (a[y * n + x] != want && ((x > 0 && a[y * n + x - 1] == want) || (x < n - 1 && a[y * n + x + 1] == want) || (y > 0 && a[(y - 1) * n + x] == want) || (y < n - 1 && a[(y + 1) * n + x] == want))) b[y * n + x] = want;
                a = b;
            }
            return a;
        }
        var thin = Spread(on, false, r); var part = new int[n * n]; int best = 0, most = 0, id = 0;
        for (int k = 0; k < thin.Length; k++)
        {
            if (!thin[k] || part[k] != 0) continue;
            int count = 0; id++; var todo = new Stack<int>(); todo.Push(k); part[k] = id;
            while (todo.Count > 0)
            {
                int c = todo.Pop(), x = c % n, y = c / n; count++;
                foreach (var (a, b) in new[] { (x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1) }) if (a >= 0 && b >= 0 && a < n && b < n && thin[b * n + a] && part[b * n + a] == 0) { part[b * n + a] = id; todo.Push(b * n + a); }
            }
            if (count > most) (best, most) = (id, count);
        }
        var body = Spread(part.Select(p => p == best).ToArray(), true, r + 2);
        return on.Select((v, k) => v && body[k]).ToArray();
    }

    /// <summary>格子では表せない細かいひだを、面の向きの画像と、谷の暗さに写す。</summary>
    static void Folds(Img col, Img nrm, float[] deep, int n, Func<int, int, float> grid, float dx, float dy)
    {
        var h = new float[n * n]; // 格子の面から背の側への高さ
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) h[y * n + x] = float.IsNaN(deep[y * n + x]) ? 0 : Math.Clamp(grid(x, y) - deep[y * n + x], -.05f, .05f);
        float[] Blur(float[] a, int r)
        {
            var b = new float[n * n]; var c = new float[n * n];
            for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { float s = 0; for (int k = -r; k <= r; k++) s += a[y * n + Math.Clamp(x + k, 0, n - 1)]; b[y * n + x] = s / (2 * r + 1); }
            for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { float s = 0; for (int k = -r; k <= r; k++) s += b[Math.Clamp(y + k, 0, n - 1) * n + x]; c[y * n + x] = s / (2 * r + 1); }
            return c;
        }
        h = Blur(h, 3); var wide = Blur(h, n / 40);
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++)
        {
            float u = (h[y * n + Math.Min(x + 1, n - 1)] - h[y * n + Math.Max(x - 1, 0)]) / (2 * dx), v = (h[Math.Max(y - 1, 0) * n + x] - h[Math.Min(y + 1, n - 1) * n + x]) / (2 * dy);
            var d = Vector3.Normalize(new Vector3(-u, -v, 1)); nrm[x, y] = new(d.X * .5f + .5f, d.Y * .5f + .5f, d.Z * .5f + .5f, 1);
            float dark = Math.Clamp(1 + (h[y * n + x] - wide[y * n + x]) * 60, .45f, 1.15f); var p = col[x, y]; col[x, y] = new(p.X * dark, p.Y * dark, p.Z * dark, p.W);
        }
    }

    /// <summary>使わなくなった点を捨てる。</summary>
    static void Compact(Mesh m)
    {
        var to = Enumerable.Repeat(-1, m.V.Count).ToArray(); var keep = new List<int>();
        for (int k = 0; k < m.I.Count; k++) { int v = m.I[k]; if (to[v] < 0) { to[v] = keep.Count; keep.Add(v); } m.I[k] = to[v]; }
        m.V = keep.Select(i => m.V[i]).ToList(); m.N = keep.Select(i => m.N[i]).ToList(); m.T = keep.Select(i => m.T[i]).ToList(); m.J = keep.Select(i => m.J[i]).ToList(); m.Wt = keep.Select(i => m.Wt[i]).ToList();
    }

    static Img Shrink(Img s, int size)
    {
        if (s.W <= size) return s;
        int n = s.W / size; var r = new Img(s.W / n, s.H / n);
        for (int y = 0; y < r.H; y++) for (int x = 0; x < r.W; x++) { var sum = Vector4.Zero; for (int v = 0; v < n; v++) for (int u = 0; u < n; u++) sum += s[x * n + u, y * n + v]; r[x, y] = sum / (n * n); }
        return r;
    }

    /// <summary>目の辺りの赤い所だけを光らせる（色の画像の A は 1−光る強さ）。</summary>
    static void Eyes(Mesh m, Img col, float scale)
    {
        for (int t = 0; t < m.I.Count; t += 3)
        {
            int a = m.I[t], b = m.I[t + 1], c = m.I[t + 2]; var mid = (m.V[a] + m.V[b] + m.V[c]) / 3 / scale;
            if (mid.Y < .752f || mid.Y > .800f || Abs(mid.X) > .065f || mid.Z < .02f) continue;
            var (p, q, r) = (m.T[a] * col.W, m.T[b] * col.W, m.T[c] * col.W); float area = (q.X - p.X) * (r.Y - p.Y) - (r.X - p.X) * (q.Y - p.Y); if (Abs(area) < 1e-6f) continue;
            for (int y = (int)Min(p.Y, Min(q.Y, r.Y)); y <= (int)Max(p.Y, Max(q.Y, r.Y)); y++)
                for (int x = (int)Min(p.X, Min(q.X, r.X)); x <= (int)Max(p.X, Max(q.X, r.X)); x++)
                {
                    float u = ((x + .5f - p.X) * (r.Y - p.Y) - (r.X - p.X) * (y + .5f - p.Y)) / area, v = ((q.X - p.X) * (y + .5f - p.Y) - (x + .5f - p.X) * (q.Y - p.Y)) / area;
                    if (u < -.02f || v < -.02f || u + v > 1.02f || x < 0 || y < 0 || x >= col.W || y >= col.H) continue;
                    var px = col[x, y];
                    if (px.X > .35f && px.X > px.Y * 2.6f && px.X > px.Z * 2.2f) col[x, y] = px with { W = .15f };
                }
        }
    }
}
