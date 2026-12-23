using System.Numerics;
using static System.MathF;

namespace MonsterForge;

public static partial class Edda
{
    /// <summary>宙に浮く生首の動き。待機（4 秒）・進む（1 秒）・攻撃（1.1 秒）・食らい（0.5 秒）・倒れる（1.5 秒）。</summary>
    public static List<Clip> Clips(Model md)
    {
        var rig = md.Rig; int body = md.Body, head = md.Head;
        Clip Make(string name, float sec, bool loop, Action<Pose, float> f) { var c = new Clip { Name = name }; int n = (int)Round(sec * 30); for (int i = 0; i <= n; i++) { float t = i / (float)n; if (loop && i == n) t = 0; var p = new Pose(rig); f(p, t); c.Frames.Add(p); } return c; }
        // 髪：根元から先へ波が伝わる。open は外へ広がる角度、back は後ろへなびく角度
        void Hair(Pose p, float t, int n, float amp, float open, float back)
        {
            for (int i = 0; i < Chains; i++)
            {
                var o = md.HangOut[i]; var lift = Vector3.Cross(Vector3.UnitY, o) * -1; for (int k = 0; k < 3; k++)                // lift のまわりに回すと、先が外へ開く
                {
                    float x = 2 * PI * n * t + i * 1.9f - k * .95f, a = amp * (.6f + .55f * k); p.Rot(md.Hang[i][k], lift, open * (.5f + .25f * k) + a * Sin(x)); p.Rot(md.Hang[i][k], o, a * .8f * Cos(x + i)); p.Rot(md.Hang[i][k], Vector3.UnitX, back * (.7f + .2f * k) * (o.Z > .5f ? .75f : 1));
                }
            }
        }
        void Spine(Pose p, float t, int n, float amp, float back) { for (int k = 0; k < 4; k++) { float x = 2 * PI * n * t - k * .8f; p.Rot(md.Spine[k], Vector3.UnitZ, amp * (.6f + .3f * k) * Sin(x)); p.Rot(md.Spine[k], Vector3.UnitX, amp * .6f * Cos(x + .7f) + back); } }
        static float Pulse(float t, float a, float b) => t <= a || t >= b ? 0 : Pow(Sin(PI * (t - a) / (b - a)), 2);
        return new()
        {
            Make("AS_Elda_Idle", 4, true, (p, t) =>
            {
                float w = 2 * PI * t; p.T[body] = new(.022f * Sin(w), .038f * Sin(2 * w), .012f * Cos(w)); p.Rot(body, Vector3.UnitZ, .035f * Sin(w + .5f)); p.Rot(head, Vector3.UnitY, .16f * Sin(w)); p.Rot(head, Vector3.UnitZ, .10f * Sin(w + 1.1f)); p.Rot(head, Vector3.UnitX, .035f * Sin(2 * w + .8f));
                Hair(p, t, 1, .055f, .03f + .02f * Sin(2 * w), 0); Spine(p, t, 2, .075f, 0);
            }),
            Make("AS_Elda_Walk", 1, true, (p, t) =>
            {
                float w = 2 * PI * t; p.T[body] = new(.030f * Sin(w), .030f * Cos(2 * w), 0); p.Rot(body, Vector3.UnitX, .24f); p.Rot(body, Vector3.UnitZ, -.06f * Sin(w)); p.Rot(head, Vector3.UnitX, -.20f + .03f * Sin(2 * w)); p.Rot(head, Vector3.UnitY, .05f * Sin(w));
                Hair(p, t, 1, .075f, .05f, .26f); Spine(p, t, 1, .10f, .12f);
            }),
            Make("AS_Elda_Attack", 1.1f, false, (p, t) =>
            {
                // 引いて髪を逆立て、噛みつきに飛び込み、髪を前へ叩きつける
                float wind = Sdf.Smooth(0, .27f, t) * (1 - Sdf.Smooth(.30f, .41f, t)), hit = Sdf.Smooth(.31f, .43f, t) * (1 - Sdf.Smooth(.56f, .95f, t)), whip = Sdf.Smooth(.34f, .50f, t) * (1 - Sdf.Smooth(.58f, .92f, t)), ends = Sdf.Smooth(0, .12f, t) * (1 - Sdf.Smooth(.85f, 1, t));
                p.T[body] = new(0, .13f * wind - .12f * hit, -.20f * wind + .48f * hit); p.Rot(body, Vector3.UnitX, -.32f * wind + .40f * hit); p.Rot(head, Vector3.UnitX, -.16f * wind - .34f * hit); p.Rot(head, Vector3.UnitZ, .16f * wind + .20f * Sin(t * 58) * Pulse(t, .42f, .66f));
                Hair(p, t, 2, .07f * ends, .62f * wind + .16f * hit, -.05f * wind - .34f * whip); Spine(p, t, 2, .10f * ends, .10f * wind - .22f * hit);
            }),
            Make("AS_Elda_Hurt", .5f, false, (p, t) =>
            {
                // 殴られて後ろへはじかれ、横へねじれる。髪と首の骨は遅れて前に残り、行き過ぎて戻る
                float hit = Sdf.Smooth(0, .18f, t) * (1 - Sdf.Smooth(.26f, .74f, t)), sway = Pulse(t, .60f, 1), lag = Sdf.Smooth(.02f, .24f, t) * (1 - Sdf.Smooth(.34f, .62f, t)), swing = Pulse(t, .46f, .98f), ends = Sdf.Smooth(0, .1f, t) * (1 - Sdf.Smooth(.8f, 1, t));
                p.T[body] = new(-.05f * hit, .05f * hit - .02f * sway, -.30f * hit + .035f * sway); p.Rot(body, Vector3.UnitX, -.52f * hit + .09f * sway); p.Rot(body, Vector3.UnitZ, .16f * hit); p.Rot(head, Vector3.UnitY, -.42f * hit + .08f * sway); p.Rot(head, Vector3.UnitX, -.22f * hit);
                Hair(p, t, 2, .05f * ends, .30f * hit + .10f * swing, -.44f * lag + .24f * swing); Spine(p, t, 2, .07f * ends, -.26f * lag + .12f * swing);
            }),
            Make("AS_Elda_Death", 1.5f, false, (p, t) =>
            {
                float jolt = Pulse(t, 0, .26f), fall = Sdf.Smooth(.16f, .50f, t); fall *= fall; float land = Pulse(t, .50f, .64f), roll = Sdf.Smooth(.30f, .72f, t), rest = Sdf.Smooth(.45f, .9f, t);
                p.T[body] = new(.05f * roll, .07f * jolt - .665f * fall + .05f * land, -.08f * jolt); p.Rot(body, Vector3.UnitX, -.38f * jolt - .10f * rest); p.Rot(body, Vector3.UnitZ, 1.30f * roll); p.Rot(head, Vector3.UnitY, .25f * rest); p.Rot(head, Vector3.UnitX, -.25f * jolt);
                Hair(p, t, 1, .05f * (1 - rest), .55f * jolt + .40f * fall * (1 - rest) + .16f * rest, 0); Spine(p, t, 1, .08f * (1 - rest), .20f * rest);
            }),
        };
    }
}
