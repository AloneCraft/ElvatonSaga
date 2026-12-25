using System.Diagnostics;
using System.Numerics;
using MonsterForge;

Console.OutputEncoding = new System.Text.UTF8Encoding(false); // 既定のままだと、出力を grep で拾えない
Thread.CurrentThread.Priority = ThreadPriority.BelowNormal; Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;
var sw = Stopwatch.StartNew(); if (int.TryParse(Environment.GetEnvironmentVariable("MF_THREADS"), out int threads)) Tracer.Threads = threads; string cmd = args.Length > 0 ? args[0] : "";
static Vector3 P(string q) { var c = q.Split(',').Select(float.Parse).ToArray(); return new(c[0], c[1], c[2]); }
// 視点の書き方は「目x,y,z:先x,y,z:画角[:clay]」
static void Shots(List<Mesh> ms, string file, IEnumerable<string> views, int size = 720, float exposure = 1.15f)
{
    var t = new Tracer(ms); var vs = views.ToList(); if (vs.Count == 0) throw new Exception("視点がありません。「目x,y,z:先x,y,z:画角」を 1 つ以上書いてください"); int cols = Math.Min(vs.Count, 2), rows = (vs.Count + cols - 1) / cols; var sheet = new Img(size * cols, size * rows);
    for (int i = 0; i < vs.Count; i++) { var a = vs[i].Split(':'); var im = t.Render(P(a[0]), P(a[1]), float.Parse(a[2]), size, size, 6, a.Length > 3, exposure); for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) sheet[x + i % cols * size, y + i / cols * size] = im[x, y]; }
    sheet.Save(file);
}
static Func<int, Creature> Find(string n) => Creature.All.TryGetValue(n, out var f) ? f : throw new Exception($"{n} がありません。使える名前：{string.Join(" ", Creature.All.Keys.OrderBy(x => x))}");
AppDomain.CurrentDomain.UnhandledException += (_, e) => { var x = (Exception)e.ExceptionObject; while (x is AggregateException or System.Reflection.TargetInvocationException && x.InnerException != null) x = x.InnerException; var at = System.Text.RegularExpressions.Regex.Match(x.StackTrace ?? "", @"(\w+\.cs):\D*(\d+)"); Console.WriteLine($"だめ: {(x is IndexOutOfRangeException ? "引数が足りないか、番号が外れています（" + x.Message + "）" : x.Message)}{(at.Success ? $"（{at.Groups[1].Value} の {at.Groups[2].Value} 行目）" : "")}"); Environment.Exit(1); };
switch (cmd)
{
    case "view": Shots(Glb.Load(args[1]), args[2], args.Skip(3)); break;
    case "agul-parts": // マントの切り分けの確認：入力.glb 出力.png 視点…
    {
        var m = Glb.Load(args[1])[0]; var cape = Agura.CapeFaces(m);
        var root = Enumerable.Range(0, m.V.Count).ToArray(); int F(int x) { while (root[x] != x) x = root[x] = root[root[x]]; return x; }
        var same = new Dictionary<(int, int, int), int>(); for (int i = 0; i < m.V.Count; i++) { var k = ((int)MathF.Round(m.V[i].X * 4000), (int)MathF.Round(m.V[i].Y * 4000), (int)MathF.Round(m.V[i].Z * 4000)); if (same.TryGetValue(k, out int o)) root[F(i)] = F(o); else same[k] = i; }
        for (int t = 0; t < m.I.Count; t += 3) { root[F(m.I[t])] = F(m.I[t + 1]); root[F(m.I[t + 1])] = F(m.I[t + 2]); }
        foreach (var g in Enumerable.Range(0, m.I.Count / 3).GroupBy(t => F(m.I[t * 3])).OrderByDescending(g => g.Count()).Take(12)) Console.WriteLine($"塊 {g.Count()} 面 うちマント {g.Count(t => cape[t])}");
        Mesh Pick(bool c) => new() { Mat = m.Mat, V = m.V, N = m.N, T = m.T, I = Enumerable.Range(0, m.I.Count / 3).Where(t => cape[t] == c).SelectMany(t => new[] { m.I[t * 3], m.I[t * 3 + 1], m.I[t * 3 + 2] }).ToList() };
        Shots(new() { Pick(false) }, args[2], args.Skip(3)); Shots(new() { Pick(true) }, System.IO.Path.ChangeExtension(args[2], ".cape.png"), args.Skip(3)); break;
    }
    case "edda-parts": // 部位分けの確認：入力.glb 出力の頭 視点…
    {
        var m = Glb.Load(args[1])[0]; var c = Edda.Classify(m); foreach (var g in c.GroupBy(x => x)) Console.WriteLine($"{g.Key} {g.Count()} 面");
        Shots(new() { Edda.Extract(m, i => c[i] == Edda.Part.Skin, 40), Edda.Extract(m, i => c[i] == Edda.Part.Chitin, 40) }, args[2], args.Skip(3)); break;
    }
    case "edda-look": // 完成形の確認：入力.glb 出力.png 視点…
    {
        var md = Edda.Build(Glb.Load(args[1])[0], 1024); foreach (var q in md.Parts) Console.WriteLine($"{q.Name} {q.I.Count / 3} 面"); Console.WriteLine($"骨 {md.Rig.B.Count} 本");
        Shots(md.Parts, args[2], args.Skip(3)); break;
    }
    case "edda-pose": // 動きの確認：入力.glb 出力.png 視点 動き:割合…
    {
        var md = Edda.Build(Glb.Load(args[1])[0], 512); var clips = Edda.Clips(md); var list = args.Skip(4).ToList(); int size = 520, cols = 4; var sheet = new Img(size * cols, size * ((list.Count + cols - 1) / cols)); var v = args[3].Split(':');
        for (int i = 0; i < list.Count; i++) { var a = list[i].Split(':'); var c = clips.First(x => x.Name.EndsWith(a[0])); var pose = c.Frames[(int)(float.Parse(a[1]) * (c.Frames.Count - 1))]; var im = new Tracer(Export.Posed(md.Parts, md.Rig, pose)).Render(P(v[0]), P(v[1]), float.Parse(v[2]), size, size, 3); for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) sheet[x + i % cols * size, y + i / cols * size] = im[x, y]; }
        sheet.Save(args[2]); break;
    }
    case "look": // 形の確認：名前 出力.png 視点…
    {
        var c = Find(args[1])(1024); Report(c.Parts, c.Rig); if (c.Log != "") Console.WriteLine(c.Log); foreach (var k in c.Clips) Console.WriteLine($"{k.Name} {(k.Frames.Count - 1) / k.Fps:0.00} 秒"); Shots(c.Parts, args[2], args.Skip(3), 720, .6f); break;
    }
    case "check" when Find(args[1])(8).Flat: return Checks.Flat(Find(args[1])(8)) ? 0 : 2; // 平らな面だけの形は、画像と丸い体の検査が当てはまらない
    case "check": return Check.Run(Find(args[1])(512)) == 0 ? 0 : 2; // 形・骨・動きの問題を数字で出す：名前
    case "maps": { var c = Find(args[1])(1024); c.Base.Save(args[2] + "/color.png"); c.Normal.Save(args[2] + "/normal.png"); c.Rm.Save(args[2] + "/rm.png"); break; } // 焼いた画像の確認：名前 出力フォルダー
    case "pose": // 動きの確認：名前 出力.png 視点 動き:割合…（「動き:*8」は 8 こまを等間隔に並べる）
    {
        var c = Find(args[1])(512); var v = args[3].Split(':'); var list = args.Skip(4).SelectMany(a => { var q = a.Split(':'); int n = q[1][0] == '*' ? int.Parse(q[1][1..]) : 0; return n > 0 ? Enumerable.Range(0, n).Select(i => (q[0], i / (n - 1f))) : new[] { (q[0], float.Parse(q[1])) }; }).ToList();
        int size = 400, cols = 4; var sheet = new Img(size * cols, size * ((list.Count + cols - 1) / cols));
        for (int i = 0; i < list.Count; i++) { var k = c.Clips.First(x => x.Name.EndsWith(list[i].Item1)); var im = new Tracer(FlatNormals(c, Export.Posed(c.Parts, c.Rig, k.Frames[(int)MathF.Round(Math.Clamp(list[i].Item2, 0, 1) * (k.Frames.Count - 1))])).Append(Ground()).ToList()).Render(P(v[0]), P(v[1]), float.Parse(v[2]), size, size, 3, false, .6f); for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) sheet[x + i % cols * size, y + i / cols * size] = im[x, y]; }
        sheet.Save(args[2]); break;
    }
    case "probe": // 絵の 1 点に写っている物を、手前から並べる：名前 視点 動き:割合 横の割合,縦の割合
    {
        var c = Find(args[1])(512); var v = args[2].Split(':'); var q = args[3].Split(':'); var k = c.Clips.First(x => x.Name.EndsWith(q[0])); var m = Export.Posed(c.Parts, c.Rig, k.Frames[(int)MathF.Round(float.Parse(q[1]) * (k.Frames.Count - 1))])[0]; var at = P(args[4] + ",0");
        var o = P(v[0]); var f = Vector3.Normalize(P(v[1]) - o); var r = Vector3.Normalize(Vector3.Cross(f, Vector3.UnitY)); var up = Vector3.Cross(r, f); float tf = MathF.Tan(float.Parse(v[2]) * MathF.PI / 360); var d = Vector3.Normalize(f + r * ((at.X * 2 - 1) * tf) + up * ((1 - at.Y * 2) * tf)); var hits = new List<(float t, string s)>();
        for (int t = 0; t < m.I.Count; t += 3) { int a = m.I[t], b = m.I[t + 1], e = m.I[t + 2]; var e1 = m.V[b] - m.V[a]; var e2 = m.V[e] - m.V[a]; var pv = Vector3.Cross(d, e2); float det = Vector3.Dot(e1, pv); if (MathF.Abs(det) < 1e-14f) continue; var tv = o - m.V[a]; float u = Vector3.Dot(tv, pv) / det; var qv = Vector3.Cross(tv, e1); float w = Vector3.Dot(d, qv) / det; if (u < 0 || w < 0 || u + w > 1) continue; var n = m.N[a] * (1 - u - w) + m.N[b] * u + m.N[e] * w; hits.Add((Vector3.Dot(e2, qv) / det, $"{c.Of[a]} 基準 {c.Parts[0].V[a]:0.00} 面の向き {Vector3.Normalize(Vector3.Cross(e1, e2)):0.00} 点の向き {n:0.00} 右 {m.Tan[a]:0.0} 高さ {(o + d * (Vector3.Dot(e2, qv) / det)).Y:0.0000}")); }
        foreach (var (t, s) in hits.OrderBy(x => x.t).Take(8)) Console.WriteLine($"{t:0.0000} {s}"); break;
    }
    case "dots": // 元のドット絵との見比べ：名前 出力.png 視点 元絵.png 左上のx,y 横のマス数,縦のマス数。左から、元絵・同じ粗さにした絵・そのままの絵
    {
        var c = Find(args[1])(1024); var v = args[3].Split(':'); var src = Img.Load(args[4]); var o = P(args[5] + ",0"); var g = P(args[6] + ",0"); int w = (int)g.X, h = (int)g.Y, cell = 560 / Math.Max(w, h), n = cell * Math.Max(w, h); Tracer.Background = default;
        var idle = c.Clips.FirstOrDefault(k => k.Name.EndsWith("_Idle")); // 元の絵は構えた姿なので、待機の最初のこまで比べる
        var im = new Tracer(idle == null ? c.Parts : Export.Posed(c.Parts, c.Rig, idle.Frames[0])).Render(P(v[0]), P(v[1]), float.Parse(v[2]), n, n, 6, false, .6f); var sheet = new Img(n * 3 + 40, n); Array.Fill(sheet.P, new Vector4(.2f, .2f, .2f, 1)); int ox = (n - w * cell) / 2, oy = (n - h * cell) / 2;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++)
        {
            int cx = (int)MathF.Floor((x - ox) / (float)cell), cy = (int)MathF.Floor((y - oy) / (float)cell); sheet[x + n * 2 + 40, y] = im[x, y]; sheet[x, y] = cx < 0 || cy < 0 || cx >= w || cy >= h ? new(0, 0, 0, 1) : src[(int)o.X + cx * 3 + 1, (int)o.Y + cy * 3 + 1];
            var s = Vector4.Zero; int k = 0; for (int yy = 0; yy < cell; yy += 4) for (int xx = 0; xx < cell; xx += 4) { int ax = ox + cx * cell + xx, ay = oy + cy * cell + yy; if (ax >= 0 && ay >= 0 && ax < n && ay < n) { s += im[ax, ay]; k++; } } sheet[x + n + 20, y] = k > 0 ? s / k : new(0, 0, 0, 1);
        }
        sheet.Save(args[2]); break;
    }
    case "export": // 書き出し：名前 出力フォルダー
    {
        var c = Find(args[1])(2048); Export.Write($"{args[2]}/SK_{c.Name}.glb", c.Parts, c.Rig, c.Clips); if (!c.Flat) { c.Base.Save($"{args[2]}/T_{c.Name}_BaseColor.png"); c.Normal.Save($"{args[2]}/T_{c.Name}_Normal.png"); c.Rm.Save($"{args[2]}/T_{c.Name}_RM.png"); } foreach (var q in c.Parts.Where(q => q.Mat.Name == "Cape")) { q.Mat.Base.Save($"{args[2]}/T_{c.Name}_Cape_BaseColor.png"); q.Mat.Rough.Save($"{args[2]}/T_{c.Name}_Cape_RM.png"); q.Mat.Normal.Save($"{args[2]}/T_{c.Name}_Cape_Normal.png"); } Report(c.Parts, c.Rig); if (c.Log != "") Console.WriteLine(c.Log); break;
    }
    case "ido-look": // イドの骨組みの確認（煙は出ない）：出力.png 視点…
    {
        Tracer.Background = new(.008f, .009f, .010f); Shots(new() { Ido.Lines(), Ido.Body(), Ido.Fire(), Ido.Teeth() }, args[1], args.Skip(2)); Ido.Puffs(1024).Save(System.IO.Path.ChangeExtension(args[1], ".puffs.png")); break;
    }
    case "export-elda": // エルダの書き出し：入力.glb 出力フォルダー
    {
        var src = Glb.Load(args[1])[0]; var md = Edda.Build(src, 2048); Export.Write(args[2] + "/SK_Elda.glb", md.Parts, md.Rig, Edda.Clips(md));
        Parallel.Invoke(new ParallelOptions { MaxDegreeOfParallelism = 4 }, () => src.Mat.Base.Save(args[2] + "/T_Elda_BaseColor.png"), () => src.Mat.Normal.Save(args[2] + "/T_Elda_Normal.png"), () => src.Mat.Rough.Save(args[2] + "/T_Elda_RM.png"), () => md.Parts[^1].Mat.Base.Save(args[2] + "/T_Elda_Hair.png"));
        Report(md.Parts, md.Rig); break;
    }
    case "export-ido": // イドの書き出し：出力フォルダー。煙が湧く線と面、光る目と口、牙、煙の絵
    {
        var lines = Ido.Lines(); var body = Ido.Body(); var fire = Ido.Fire(); var teeth = Ido.Teeth(); Export.Write(args[1] + "/SM_Ido_Lines.glb", new() { lines }, null, null); Export.Write(args[1] + "/SM_Ido_Body.glb", new() { body }, null, null); Export.Write(args[1] + "/SM_Ido_Fire.glb", new() { fire, teeth }, null, null);
        Ido.SmokeTile(1024).Save(args[1] + "/T_Ido_Smoke.png"); Ido.Puffs(2048).Save(args[1] + "/T_Ido_Puffs.png"); Report(new() { lines, body, fire, teeth }, null); break;
    }
    default: Console.WriteLine("使い方: look / check / maps / pose / dots / export（名前 出力 …） / export-elda 入力.glb 出力 / export-ido 出力 / edda-look / edda-pose / ido-look / view"); return 1;
}
Console.WriteLine($"終わり {sw.Elapsed.TotalSeconds:0.0} 秒"); return 0;

// 影の落ちる床。無いと、倒れた体が浮いていても絵で気づけない
static Mesh Ground()
{
    var m = new Mesh { Name = "floor", Mat = new Mat { Name = "floor", Color = new(.055f, .058f, .062f, 1), Roughness = .95f } }; const float r = 6; m.V.AddRange(new Vector3[] { new(-r, 0, -r), new(r, 0, -r), new(r, 0, r), new(-r, 0, r) }); for (int i = 0; i < 4; i++) { m.N.Add(Vector3.UnitY); m.T.Add(new(.5f, .5f)); }
    m.Tri(0, 2, 1); m.Tri(0, 3, 2); return m;
}
static IEnumerable<Mesh> FlatNormals(Creature c, List<Mesh> ms) { if (c.Flat) foreach (var m in ms) m.SmoothNormals(); return ms; }
static void Report(List<Mesh> parts, Rig rig) { foreach (var m in parts) { var (lo, hi) = m.Bounds(); Console.WriteLine($"{m.Name} {m.I.Count / 3} 面 {m.V.Count} 点 {m.Mat.Name} {lo:0.00} 〜 {hi:0.00}"); } if (rig != null) Console.WriteLine($"骨 {rig.B.Count} 本"); }
