// オーケストラ風の合成器。外部の音源・録音は使わず、すべて計算で音を作る。
// 曲は輪になっている（終わりの余韻は頭へ回り込む）ので、書き出した波形はそのまま繰り返せる。
'use strict';
const SR = 48000;
const TAU = Math.PI * 2;
const TABLE = 2048;

// 種の決まった乱数。同じ譜からは、いつも同じ波形ができる。
function makeRandom(seed) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const midiHz = m => 440 * Math.pow(2, (m - 69) / 12);
const peak = (f, center, width, gain) => gain * Math.exp(-Math.pow(Math.log2(f / center) / width, 2));

// 倍音 k・周波数 f の強さ。胴の響きは周波数で決まるので、音の高さが変わっても楽器らしさが残る。
// bright は 0（弱い音）〜 1（強い音）。
const SPECTRA = {
  strings: (k, f, b) => Math.pow(k, -1.15 + 0.2 * b) * (0.55 + peak(f, 300, 0.7, 0.6) + peak(f, 1100, 0.8, 0.5) + peak(f, 2800, 0.6, 0.35)) / (1 + Math.pow(f / (3800 + 4200 * b), 2.2)),
  low: (k, f, b) => Math.pow(k, -1.1 + 0.15 * b) * (0.6 + peak(f, 180, 0.8, 0.7) + peak(f, 600, 0.8, 0.5)) / (1 + Math.pow(f / (1300 + 1900 * b), 2.4)),
  horn: (k, f, b) => (k === 1 ? 0.9 : Math.pow(k, -0.7)) * (0.5 + peak(f, 420, 0.9, 0.9)) / (1 + Math.pow(f / (650 + 1300 * b), 3)),
  brass: (k, f, b) => Math.pow(k, -0.45) * (0.4 + peak(f, 1200, 0.9, 0.9)) / (1 + Math.pow(f / (1500 + 4200 * b), 2.6)),
  tuba: (k, f, b) => Math.pow(k, -0.6) * (0.5 + peak(f, 240, 0.9, 0.8)) / (1 + Math.pow(f / (420 + 1100 * b), 2.8)),
  choir: (k, f, b) => Math.pow(k, -0.9) * (0.05 + peak(f, 640, 0.36, 1.1) + peak(f, 1080, 0.24, 0.65) + peak(f, 2700, 0.2, 0.28 + 0.2 * b) + (k === 1 ? 0.45 : 0)),
  flute: (k, f, b) => [0, 1, 0.32 + 0.3 * b, 0.13, 0.05, 0.025][k] || 0,
  oboe: (k, f, b) => Math.pow(k, -0.55) * (0.12 + peak(f, 1100, 0.45, 1) + peak(f, 2900, 0.3, 0.35)) / (1 + Math.pow(f / 4200, 3)),
};

// 楽器ごとの設定。players は重ねる人数、spread は左右の広がり、detune は音程のばらつき（セント）。
const INSTRUMENTS = {
  violins: { spec: 'strings', gain: 0.25, players: 7, detune: 9, spread: 0.45, pan: -0.38, attack: 0.09, release: 0.28, vibrato: 11, send: 0.42 },
  violins2: { spec: 'strings', gain: 0.19, players: 6, detune: 9, spread: 0.4, pan: 0.1, attack: 0.1, release: 0.28, vibrato: 9, send: 0.42 },
  violas: { spec: 'strings', gain: 0.19, players: 5, detune: 8, spread: 0.35, pan: 0.3, attack: 0.11, release: 0.3, vibrato: 8, send: 0.4 },
  celli: { spec: 'low', gain: 0.19, players: 5, detune: 7, spread: 0.3, pan: 0.4, attack: 0.1, release: 0.3, vibrato: 8, send: 0.36 },
  basses: { spec: 'low', gain: 0.2, players: 3, detune: 5, spread: 0.2, pan: 0.45, attack: 0.09, release: 0.25, vibrato: 3, send: 0.25 },
  spiccato: { spec: 'strings', gain: 0.6, players: 5, detune: 8, spread: 0.6, pan: -0.1, attack: 0.012, release: 0.1, vibrato: 0, send: 0.3, decay: 0.16 },
  spiccatoLow: { spec: 'low', gain: 0.46, players: 4, detune: 6, spread: 0.4, pan: 0.32, attack: 0.012, release: 0.11, vibrato: 0, send: 0.26, decay: 0.2 },
  horns: { spec: 'horn', gain: 0.23, players: 4, detune: 6, spread: 0.3, pan: -0.25, attack: 0.05, release: 0.22, vibrato: 2, send: 0.5, blow: 0.14 },
  trumpets: { spec: 'brass', gain: 0.23, players: 3, detune: 5, spread: 0.2, pan: 0.18, attack: 0.028, release: 0.14, vibrato: 4, send: 0.38, blow: 0.08 },
  trombones: { spec: 'brass', gain: 0.17, players: 3, detune: 5, spread: 0.25, pan: 0.32, attack: 0.04, release: 0.18, vibrato: 2, send: 0.36, blow: 0.1 },
  tuba: { spec: 'tuba', gain: 0.22, players: 1, detune: 0, spread: 0, pan: 0.25, attack: 0.045, release: 0.18, vibrato: 0, send: 0.3, blow: 0.1 },
  choir: { spec: 'choir', gain: 0.22, players: 9, detune: 15, spread: 0.85, pan: 0, attack: 0.18, release: 0.45, vibrato: 16, send: 0.62 },
  flute: { spec: 'flute', gain: 0.27, players: 1, detune: 0, spread: 0, pan: -0.14, attack: 0.05, release: 0.14, vibrato: 14, send: 0.5, breath: 0.035 },
  oboe: { spec: 'oboe', gain: 0.25, players: 1, detune: 0, spread: 0, pan: 0.14, attack: 0.04, release: 0.12, vibrato: 10, send: 0.45 },
};

class Mixer {
  constructor(seconds, seed) {
    this.n = Math.round(seconds * SR);
    this.dry = [new Float32Array(this.n), new Float32Array(this.n)];
    this.wet = [new Float32Array(this.n), new Float32Array(this.n)];
    this.random = makeRandom(seed);
    this.tables = new Map();
  }

  // 折り返し雑音が出ないよう、可聴の上限までの倍音だけで 1 周期ぶんの波形を作る。
  table(spec, midi, bright) {
    const key = `${spec}/${midi}/${bright}`;
    if (this.tables.has(key)) return this.tables.get(key);
    const f = midiHz(midi);
    const count = Math.min(90, Math.floor(17000 / f));
    const out = new Float32Array(TABLE + 1);
    const phaseRandom = makeRandom(midi * 131 + spec.length);
    let power = 0;
    for (let k = 1; k <= count; ++k) {
      const amp = SPECTRA[spec](k, f * k, bright);
      if (amp < 1e-5) continue;
      power += amp * amp / 2;
      const phase = phaseRandom() * TAU;
      for (let i = 0; i <= TABLE; ++i) out[i] += amp * Math.sin(TAU * k * i / TABLE + phase);
    }
    const scale = 0.35 / Math.sqrt(power);
    for (let i = 0; i <= TABLE; ++i) out[i] *= scale;
    this.tables.set(key, out);
    return out;
  }

  // 1 音を鳴らす。start・dur は秒、vel は 0〜1。
  note(name, midi, start, dur, vel) {
    const p = INSTRUMENTS[name];
    if (!p) throw new Error('知らない楽器: ' + name);
    const soft = this.table(p.spec, midi, 0);
    const loud = this.table(p.spec, midi, 1);
    const f = midiHz(midi);
    const gate = p.decay ? Math.min(dur, p.decay) : dur;
    const total = Math.ceil((gate + p.release) * SR);
    const attack = Math.min(p.attack, gate * 0.5);
    const base = p.gain * Math.pow(vel, 1.35) / Math.sqrt(p.players);
    const env = new Float32Array(total);
    const mix = new Float32Array(total);
    for (let i = 0; i < total; ++i) {
      const t = i / SR;
      let e = t < attack ? Math.sin(t / attack * Math.PI / 2) : 1;
      if (p.decay) e *= Math.exp(-Math.max(0, t - attack) / (p.decay * 0.7));
      else if (dur > 0.7) e *= 0.86 + 0.14 * Math.sin(Math.min(1, t / dur) * Math.PI); // 長い音はゆるくふくらむ
      if (t > gate) e *= Math.pow(Math.max(0, 1 - (t - gate) / p.release), 2);
      env[i] = e * base;
      let b = vel;
      if (p.blow) b *= 0.55 + 0.45 * Math.min(1, t / p.blow); // 管は吹き込むほど明るくなる
      mix[i] = Math.min(1, b * e);
    }
    for (let v = 0; v < p.players; ++v) {
      const r = this.random;
      const side = p.players > 1 ? (v / (p.players - 1)) * 2 - 1 : 0;
      const pan = Math.max(-0.95, Math.min(0.95, p.pan + side * p.spread));
      const gl = Math.cos((pan + 1) * Math.PI / 4), gr = Math.sin((pan + 1) * Math.PI / 4);
      const cents = (r() * 2 - 1) * p.detune;
      const step = f * Math.pow(2, cents / 1200) * TABLE / SR;
      const late = p.players > 1 ? r() * (p.decay ? 0.008 : 0.022) : 0;
      const vibRate = (4.9 + r() * 1.1) * TAU / SR, vibPhase = r() * TAU;
      const vib = p.vibrato * Math.LN2 / 1200;
      let phase = r() * TABLE;
      let at = Math.round((start + late) * SR) % this.n;
      if (at < 0) at += this.n;
      for (let i = 0; i < total; ++i) {
        const depth = vib * Math.min(1, i / (0.35 * SR));
        phase += step * (1 + depth * Math.sin(vibRate * i + vibPhase));
        while (phase >= TABLE) phase -= TABLE;
        const j = phase | 0, q = phase - j;
        const a = soft[j] + (soft[j + 1] - soft[j]) * q;
        const c = loud[j] + (loud[j + 1] - loud[j]) * q;
        let s = (a + (c - a) * mix[i]) * env[i];
        if (p.breath) s += (r() * 2 - 1) * p.breath * env[i];
        this.add(at, s * gl, s * gr, p.send);
        if (++at === this.n) at = 0;
      }
    }
  }

  add(at, l, r, send) {
    this.dry[0][at] += l; this.dry[1][at] += r;
    this.wet[0][at] += l * send; this.wet[1][at] += r * send;
  }

  // 減っていく正弦の束（ティンパニ・ハープ・鐘など）。modes は [周波数, 強さ, 減衰の秒]。
  struck(modes, start, seconds, gain, pan, send, bend = 0) {
    const gl = Math.cos((pan + 1) * Math.PI / 4) * gain, gr = Math.sin((pan + 1) * Math.PI / 4) * gain;
    const total = Math.ceil(seconds * SR);
    const buf = new Float32Array(total);
    for (const [f, amp, decay] of modes) {
      if (f > 18000) continue;
      const fall = Math.exp(-1 / (decay * SR));
      let e = amp, phase = 0;
      for (let i = 0; i < total; ++i) {
        phase += TAU * f * (1 + bend * Math.exp(-i / (0.035 * SR))) / SR;
        buf[i] += Math.sin(phase) * e;
        e *= fall;
      }
    }
    let at = Math.round(start * SR) % this.n;
    if (at < 0) at += this.n;
    for (let i = 0; i < total; ++i) {
      const edge = Math.min(1, i / 60) * Math.min(1, (total - i) / 2400);
      this.add(at, buf[i] * edge * gl, buf[i] * edge * gr, send);
      if (++at === this.n) at = 0;
    }
  }

  // 帯域を絞った雑音（太鼓の皮・小太鼓・シンバル）。shape(t) が大きさの形。
  noise(start, seconds, lowHz, highHz, gain, pan, send, shape) {
    const gl = Math.cos((pan + 1) * Math.PI / 4) * gain, gr = Math.sin((pan + 1) * Math.PI / 4) * gain;
    const total = Math.ceil(seconds * SR);
    const a = 1 - Math.exp(-TAU * highHz / SR), b = 1 - Math.exp(-TAU * lowHz / SR);
    const state = [0, 0, 0, 0, 0, 0];
    let at = Math.round(start * SR) % this.n;
    if (at < 0) at += this.n;
    for (let i = 0; i < total; ++i) {
      const e = shape(i / SR);
      const out = [0, 0];
      for (let c = 0; c < 2; ++c) {
        const w = this.random() * 2 - 1;
        state[c] += a * (w - state[c]);
        state[c + 2] += a * (state[c] - state[c + 2]);
        state[c + 4] += b * (state[c + 2] - state[c + 4]);
        out[c] = (state[c + 2] - state[c + 4]) * e;
      }
      this.add(at, out[0] * gl, out[1] * gr, send);
      if (++at === this.n) at = 0;
    }
  }

  timpani(midi, start, vel) {
    const f = midiHz(midi);
    this.struck([[f, 1, 0.75], [f * 1.5, 0.55, 0.5], [f * 1.98, 0.32, 0.35], [f * 2.44, 0.2, 0.25], [f * 0.5, 0.25, 0.2]], start, 2.2, 0.17 * vel, 0.12, 0.4, 0.05);
    this.noise(start, 0.06, 150, 1400, 0.4 * vel, 0.12, 0.3, t => Math.exp(-t / 0.012));
  }
  drum(start, vel) { // 大太鼓
    this.struck([[46, 1, 0.5], [73, 0.5, 0.28], [111, 0.25, 0.16]], start, 1.6, 0.2 * vel, 0, 0.38, 0.7);
    this.noise(start, 0.12, 60, 900, 0.65 * vel, 0, 0.35, t => Math.exp(-t / 0.025));
  }
  snare(start, vel) {
    this.struck([[186, 0.5, 0.07], [331, 0.3, 0.05]], start, 0.3, 0.24 * vel, -0.1, 0.3);
    this.noise(start, 0.24, 900, 9000, 0.6 * vel, -0.1, 0.32, t => Math.exp(-t / 0.055));
  }
  crash(start, vel) {
    this.noise(start, 3.6, 2600, 11000, 0.6 * vel, 0.05, 0.4, t => Math.min(1, t / 0.012) * (0.45 * Math.exp(-t / 0.25) + 0.4 * Math.exp(-t / 1.1)));
  }
  swell(start, seconds, vel) { // シンバルの盛り上げ
    this.noise(start, seconds + 0.5, 2200, 12000, 0.5 * vel, 0, 0.45, t => t < seconds ? Math.pow(t / seconds, 2.6) : Math.exp(-(t - seconds) / 0.12));
  }
  harp(midi, start, vel) {
    const f = midiHz(midi), modes = [];
    for (let k = 1; k <= 12; ++k) modes.push([f * k * (1 + 0.00012 * k * k), Math.pow(k, -1.5) * Math.abs(Math.sin(Math.PI * k * 0.28)) * 1.3, Math.min(1.6, 260 / f + 0.25) / (1 + 0.45 * (k - 1))]);
    this.struck(modes, start, 2.4, 0.065 * vel, (midi - 66) / 60 - 0.2, 0.46);
  }
  bell(midi, start, vel) { // 鉄琴・遠い鐘
    const f = midiHz(midi);
    this.struck([[f, 1, 1.1], [f * 2.76, 0.35, 0.5], [f * 5.4, 0.15, 0.2]], start, 3, 0.1 * vel, 0.3, 0.6);
  }

  // 大きな広間の響き。輪にするため 2 周まわし、2 周目だけを取る。
  reverb(seconds) {
    const sizes = [1931, 2213, 2521, 2843, 3181, 3527, 3907, 4339];
    const lines = sizes.map(s => new Float32Array(s));
    const pos = sizes.map(() => 0), damp = sizes.map(() => 0);
    const gains = sizes.map(s => Math.pow(10, -3 * s / SR / seconds));
    const delay = Math.round(0.024 * SR);
    const out = [new Float32Array(this.n), new Float32Array(this.n)];
    // 入り口で音をにじませ、響きの粒立ちを消す。
    const diffusers = [[347, 113, 509, 241], [373, 127, 487, 263]].map(set => set.map(s => ({ buf: new Float32Array(s), at: 0 })));
    const tap = new Float32Array(8);
    for (let pass = 0; pass < 2; ++pass) {
      for (let i = 0; i < this.n; ++i) {
        const src = i >= delay ? i - delay : i - delay + this.n;
        const input = [this.wet[0][src], this.wet[1][src]];
        for (let c = 0; c < 2; ++c) {
          for (const d of diffusers[c]) {
            const old = d.buf[d.at];
            const v = input[c] - 0.62 * old;
            d.buf[d.at] = v;
            input[c] = old + 0.62 * v;
            if (++d.at === d.buf.length) d.at = 0;
          }
        }
        let sum = 0;
        for (let k = 0; k < 8; ++k) {
          damp[k] += 0.52 * (lines[k][pos[k]] - damp[k]);
          tap[k] = damp[k] * gains[k];
          sum += tap[k];
        }
        sum *= 0.25;
        for (let k = 0; k < 8; ++k) {
          lines[k][pos[k]] = tap[k] - sum + input[k & 1] * 0.5;
          if (++pos[k] === sizes[k]) pos[k] = 0;
        }
        if (pass === 1) {
          out[0][i] = (tap[0] - tap[2] + tap[4] - tap[6]) * 0.9;
          out[1][i] = (tap[1] - tap[3] + tap[5] - tap[7]) * 0.9;
        }
      }
    }
    return out;
  }

  // 仕上げ。低すぎる成分を除き、平均の大きさをそろえ、山だけをなめらかに抑える。
  master({ hall = 2.6, wet = 1, rmsDb = -18, ceilingDb = -1.2 } = {}) {
    const room = this.reverb(hall);
    const out = [0, 1].map(c => {
      const x = new Float32Array(this.n);
      const k = Math.exp(-TAU * 28 / SR);
      let last = 0, y = 0;
      for (let pass = 0; pass < 2; ++pass) {
        for (let i = 0; i < this.n; ++i) {
          const v = this.dry[c][i] + room[c][i] * wet;
          y = k * (y + v - last);
          last = v;
          if (pass === 1) x[i] = y;
        }
      }
      return x;
    });
    // 高い所を少し持ち上げ、弦と金管の輪郭を出す（3kHz から上へ約 4dB）。
    const shelf = 1 - Math.exp(-TAU * 3000 / SR);
    for (const x of out) {
      let low = x[this.n - 1];
      for (let i = 0; i < this.n; ++i) {
        low += shelf * (x[i] - low);
        x[i] += (x[i] - low) * 0.6;
      }
    }
    let power = 0;
    for (let i = 0; i < this.n; ++i) power += out[0][i] * out[0][i] + out[1][i] * out[1][i];
    const gain = Math.pow(10, rmsDb / 20) / Math.sqrt(power / (2 * this.n));
    const ceiling = Math.pow(10, ceilingDb / 20);
    // 先読みつきの抑え。前後 5 ミリ秒で必要な下げ幅の最小を取り、ならしてから掛ける。
    const block = 240, blocks = Math.ceil(this.n / block);
    const need = new Float32Array(blocks).fill(1);
    for (let i = 0; i < this.n; ++i) {
      const top = Math.max(Math.abs(out[0][i]), Math.abs(out[1][i])) * gain;
      const b = (i / block) | 0;
      if (top > ceiling) need[b] = Math.min(need[b], ceiling / top);
    }
    const held = need.map((_, b) => Math.min(need[(b + blocks - 1) % blocks], need[b], need[(b + 1) % blocks]));
    let g = 1;
    const smooth = new Float32Array(blocks);
    for (let pass = 0; pass < 2; ++pass) for (let b = 0; b < blocks; ++b) {
      g = Math.min(held[b], g + (1 - g) * 0.03);
      smooth[b] = g;
    }
    let deepest = 1;
    for (let i = 0; i < this.n; ++i) {
      const b = (i / block) | 0, q = (i % block) / block;
      const here = smooth[b], next = smooth[(b + 1) % blocks];
      const amount = here + (next - here) * q;
      deepest = Math.min(deepest, amount);
      for (let c = 0; c < 2; ++c) out[c][i] = Math.max(-ceiling, Math.min(ceiling, out[c][i] * gain * amount));
    }
    return { channels: out, limitedDb: 20 * Math.log10(deepest) };
  }
}

function wavBytes(channels) {
  const n = channels[0].length;
  const buf = Buffer.alloc(44 + n * 4);
  buf.write('RIFF', 0); buf.writeUInt32LE(36 + n * 4, 4); buf.write('WAVEfmt ', 8);
  buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(2, 22);
  buf.writeUInt32LE(SR, 24); buf.writeUInt32LE(SR * 4, 28); buf.writeUInt16LE(4, 32); buf.writeUInt16LE(16, 34);
  buf.write('data', 36); buf.writeUInt32LE(n * 4, 40);
  const dither = makeRandom(77);
  for (let i = 0; i < n; ++i) for (let c = 0; c < 2; ++c) {
    const v = Math.round(channels[c][i] * 32767 + dither() - dither());
    buf.writeInt16LE(Math.max(-32768, Math.min(32767, v)), 44 + i * 4 + c * 2);
  }
  return buf;
}

module.exports = { SR, Mixer, INSTRUMENTS, wavBytes };
