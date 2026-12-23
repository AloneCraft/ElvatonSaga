using System.Numerics;
using static System.MathF;
using static MonsterForge.Shape;
using static MonsterForge.Stuffs;

namespace MonsterForge;

/// <summary>アグーラの刃（107）。あごの骨から生まれた、先の曲がった白い 2 枚の刃が、青く光る黒い軸のまわりを回って飛ぶ。</summary>
public static class AguraBlade
{
    public static Creature Make(int size)
    {
        static Vector3 V(float x, float y, float z) => new(x, y, z); Vector3 white = new(.90f, .89f, .84f), ash = new(.36f, .34f, .36f), blue = new(.18f, .38f, 1), black = new(.022f, .022f, .030f), c = V(0, .55f, 0);
        var rig = new Rig(); rig.Add("root", null, default); rig.Add("axle", "root", c, .06f, c + V(0, .15f, 0)); foreach (var (s, x) in new[] { ("_l", 1), ("_r", -1) }) rig.Add("blade" + s, "axle", c + V(.05f * x, 0, 0), .06f, c + V(.45f * x, 0, 0)); var b = new Builder("AguraBlade", rig, 6500) { AoSize = .08f };
        // 刃（左）：緩い弓なりで、先は下へかぎ形。内側に歯のようなぎざぎざ
        var line = new List<Vector2>(); for (int i = 0; i <= 14; i++) { float t = i / 14f; line.Add(new(.05f + .40f * t, .062f - .012f * t + .035f * Sin(PI * t))); } var inner = new List<Vector2>(); for (int i = 0; i <= 15; i++) { float t = 1 - i / 15f; inner.Add(new(.05f + .37f * t, -.055f + .035f * t + .035f * Sin(PI * t) + (i % 2 == 0 ? .016f : 0))); } var blade = Plate(line.Concat(inner).ToArray(), .030f, .012f).Turn(Vector3.UnitX, 90).Move(c).Bump(.004f, p => .004f * Sdf.Noise(p * 22)); var hook = Rod((c + V(.40f, .0f, -.02f), .030f), (c + V(.452f, -.012f, -.01f), .026f), (c + V(.465f, -.09f, .02f), .017f), (c + V(.435f, -.165f, .045f), .002f)).Stretch(V(1, 1, 1.5f), c); var one = blade.Add(hook, .016f);
        var bone = Bone(white, ash, .4f).Also(s => -.0025f * Cracks(s, .09f, .003f, 3, .4f), (s, t) => { t.Color = Mix(t.Color, blue, .75f * Step(.14f, .05f, Abs(s.P.X)) * (.4f + .6f * Veins(s.P, .05f, 10, 3))); t.Color = Mix(t.Color, new(1, 1, 1), .7f * Step(.12f, .5f, s.Edge)); t.Rough = .24f; t.Glow = .06f + .5f * Step(.13f, .05f, Abs(s.P.X)) * Veins(s.P, .05f, 10, 3); return t; }); foreach (int s in new[] { 1, -1 }) b.Add("blade", s > 0 ? one : one.Turn(Vector3.UnitY, 180, c), bone, s > 0 ? "blade_l" : "blade_r");
        // 軸：黒い金属。割れ目が稲妻の形に青く光る
        float Zig(Vector3 p) { float a = Atan2(p.X, p.Z), z = Abs((p.Y * 13 % 1 + 1) % 1 * 2 - 1) * .5f; float d = a * 1.5f / PI * 2; d -= Round(d); return Abs(d - z * .5f + .12f); } b.Add("axle", Join(.012f, Rod((c + V(0, .165f, 0), .004f), (c + V(0, .125f, 0), .034f), (c + V(0, .05f, 0), .050f), (c, .070f), (c + V(0, -.05f, 0), .050f), (c + V(0, -.125f, 0), .034f), (c + V(0, -.165f, 0), .004f)), Ring(c + V(0, .055f, 0), Vector3.UnitY, .055f, .014f), Ring(c + V(0, -.055f, 0), Vector3.UnitY, .055f, .014f)), Metal(black * 2, .1f, .3f).Also(s => -.004f * Step(.09f, .04f, Zig(s.P)), (s, t) => { float k = Step(.08f, .04f, Zig(s.P)); t.Color = Mix(t.Color, blue, k); t.Metal *= 1 - k; t.Glow = 2.4f * k; return t; }), "axle", 0, 1.2f);
        var f = new Props { IdleSec = 3, Cycle = .6f, DeathSec = 1.5f }; f.Fall.Start = .55f; f.Fall.Drop = new() { new("blade_l", .85f, V(.5f, .6f, .3f)), new("blade_r", .95f, V(-.4f, .7f, .2f)) }; f.Act = (p, n, t) =>
        {
            float w = n == "Idle" ? 2 * PI * t / 3 : n == "Walk" ? 2 * PI * t / f.Cycle : 0, spin = n switch { "Idle" => 720 * t / 3, "Walk" => 360 * t / f.Cycle, "Attack" => 1800 * Sdf.Smooth(.02f, .98f, t), "Hurt" => 360 * Sdf.Smooth(0, .5f, t), _ => 500 * Sdf.Smooth(-.1f, .6f, t) - 500 * Sdf.Smooth(-.1f, .6f, 0) }; float stop = n == "Attack" ? Props.Bell(t, 0, .16f, .22f, .36f) : 0, fly = n == "Attack" ? Props.Bell(t, .22f, .40f, .46f, .96f) : 0, hit = n == "Hurt" ? Props.Bell(t, 0, .07f, .12f, .48f) : 0, die = n == "Death" ? Sdf.Smooth(0, .55f, t) : 0;
            float tilt = 32 * (n == "Walk" ? .35f : 1) * (1 - die); p.T[1] = V(0, .04f * Sin(w) + .32f, 0) + V(0, .12f, -.22f) * stop + V(0, -.05f, 1.25f) * fly + V(.06f, .06f, -.35f) * hit + V(0, -.62f * die * die, .30f * die); p.R[1] = Props.Rz(80 * fly + 60 * stop + 22 * hit * Sin(t * 38)) * Props.Rx(tilt - 20 * stop + 30 * hit * Cos(t * 31) - 0) * Props.Ry(spin);
        }; return b.Make(size, (r, m) => f.Clips("AguraBlade", r, m));
    }
}
