// 4 曲の譜。旋律・和音・構成は、すべてこのゲームのために新しく作曲したもの（原作の曲は使っていない）。
// 旋律は「音名:拍」を並べ、小節を | で区切る。r は休み。和音は 1 小節に 1 つ。
'use strict';

const STEP = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11 };
function pitch(text) {
  const m = /^([A-G])([#b]?)(-?\d)$/.exec(text);
  if (!m) throw new Error('音名が読めない: ' + text);
  return STEP[m[1]] + (m[2] === '#' ? 1 : m[2] === 'b' ? -1 : 0) + (Number(m[3]) + 1) * 12;
}
function melody(text, beatsPerBar) {
  const notes = [];
  text.split('|').forEach((bar, index) => {
    let at = 0;
    for (const token of bar.trim().split(/\s+/)) {
      const [name, length] = token.split(':');
      const beats = Number(length);
      if (name !== 'r') notes.push({ bar: index, at, beats, midi: pitch(name) });
      at += beats;
    }
    if (Math.abs(at - beatsPerBar) > 1e-9) throw new Error(`${index + 1} 小節目の拍が合わない（${at}）: ${bar}`);
  });
  return notes;
}
function chord(name) {
  const m = /^([A-G][#b]?)(m|sus|7)?(?:\/([A-G][#b]?))?$/.exec(name);
  if (!m) throw new Error('和音が読めない: ' + name);
  const root = pitch(m[1] + '0') % 12;
  const shape = { undefined: [0, 4, 7], m: [0, 3, 7], sus: [0, 5, 7], 7: [0, 4, 10] }[m[2]];
  return { bass: m[3] ? pitch(m[3] + '0') % 12 : root, root, tones: shape.map(s => (root + s) % 12) };
}
// 和音の音を、低い方から low 以上で count 個並べる。
function voicing(c, low, count) {
  const out = [];
  for (let m = low; out.length < count; ++m) if (c.tones.includes(m % 12)) out.push(m);
  return out;
}
const near = (pc, low) => { let m = low; while (m % 12 !== pc) ++m; return m; };

// 1 つの区切りを鳴らす。parts で、どの楽器が何をするかを決める。
function section(ctx, bar0, chords, tune, parts) {
  const { mix, beat, bpb } = ctx;
  const up = parts.up || 0;
  const level = parts.level;
  const time = (bar, b) => (bar0 + bar) * bpb * beat + b * beat;
  const list = chords.trim().split(/\s+/).map(chord);
  const human = () => (mix.random() - 0.5) * 0.008;

  for (const [name, shift = 0, gain = 1] of parts.tune || []) {
    for (const n of melody(tune, bpb)) {
      const accent = n.at === 0 ? 1.05 : 1;
      mix.note(name, n.midi + up + shift, time(n.bar, n.at) + human(), n.beats * beat * 0.97, Math.min(1, level * gain * accent));
    }
  }
  list.forEach((raw, bar) => {
    const c = { bass: (raw.bass + up) % 12, root: (raw.root + up) % 12, tones: raw.tones.map(t => (t + up) % 12) };
    const lift = parts.rise ? 0.7 + 0.3 * (bar + 1) / list.length : 1; // 終わりに向けて盛り上げる
    const v = level * lift;
    const whole = bpb * beat;
    const t0 = time(bar, 0);
    if (parts.pad) {
      const [a, b2, c2] = voicing(c, 55, 3);
      mix.note('violas', a, t0, whole, v * 0.62 * parts.pad);
      mix.note('violins2', b2, t0, whole, v * 0.62 * parts.pad);
      mix.note('violins2', c2, t0, whole, v * 0.55 * parts.pad);
    }
    if (parts.high) voicing(c, 74, 2).forEach(m => mix.note('violins', m, t0, whole, v * 0.5 * parts.high));
    if (parts.bass) {
      mix.note('basses', near(c.bass, 28), t0, whole * 0.98, v * 0.85 * parts.bass);
      mix.note('celli', near(c.bass, 40), t0, whole * 0.98, v * 0.8 * parts.bass);
    }
    if (parts.choir) voicing(c, 53, 4).forEach((m, i) => mix.note('choir', m + (i > 1 ? 12 : 0), t0, whole, v * 0.72 * parts.choir));
    if (parts.brass) {
      const hits = parts.brassHits || [[0, bpb]];
      for (const [at, len] of hits) {
        voicing(c, 48, 3).forEach(m => mix.note('trombones', m, t0 + at * beat, len * beat * 0.92, v * 0.8 * parts.brass));
        mix.note('tuba', near(c.bass, 29), t0 + at * beat, len * beat * 0.92, v * 0.85 * parts.brass);
      }
    }
    if (parts.hornPad) voicing(c, 53, 3).forEach(m => mix.note('horns', m, t0, whole, v * 0.55 * parts.hornPad));
    if (parts.run) { // 弦の刻み。pattern は [拍, 和音の何番目か（-1 は低音）]
      for (const [at, degree, accent = 0.75] of parts.pattern) {
        const vel = v * accent * parts.run;
        if (degree < 0) mix.note('spiccatoLow', near(c.bass, 36) + (degree === -2 ? 12 : 0), t0 + at * beat + human(), 0.3, vel);
        else mix.note('spiccato', voicing(c, parts.runLow || 62, 5)[degree], t0 + at * beat + human(), 0.25, vel * 0.9);
      }
    }
    if (parts.harp) {
      const tones = voicing(c, 48, 8);
      const count = bpb * 2;
      for (let i = 0; i < count; ++i) mix.harp(tones[i < 6 ? i : 10 - i], t0 + i * beat / 2 + human(), v * (i ? 0.75 : 1) * parts.harp);
    }
    if (parts.bells) mix.bell(near(c.root, 79), t0, v * parts.bells);
    for (const [at, kind, vel] of parts.drums || []) {
      const t = t0 + at * beat;
      if (kind === 't') mix.timpani(near(c.bass, 38), t, v * vel);
      else if (kind === 'd') mix.drum(t, v * vel);
      else if (kind === 's') mix.snare(t, v * vel);
    }
  });
  if (parts.crash) mix.crash(time(0, 0), parts.crash);
  if (parts.fill) { // 次の区切りへ渡す太鼓の連打と、シンバルの盛り上げ
    const end = time(list.length, 0), span = 2 * beat, count = 12;
    const root = near((list[list.length - 1].bass + up) % 12, 38);
    for (let i = 0; i < count; ++i) mix.timpani(root, end - span + span * i / count, parts.fill * (0.25 + 0.6 * i / count));
    mix.swell(end - span * 1.5, span * 1.5, parts.fill);
  }
  return bar0 + list.length;
}

const gallop = [[0, -1, 1], [0.5, 1], [0.75, 2], [1, 3, 0.85], [1.5, 1], [1.75, 2], [2, -2, 0.95], [2.5, 1], [2.75, 2], [3, 4, 0.85], [3.5, 3], [3.75, 2]];
const eighths = [0, 1, 2, 3, 4, 5, 6, 7].map(i => [i / 2, [-1, 1, 2, 3, -2, 3, 2, 1][i], i % 4 ? 0.7 : 0.95]);
const drive = Array.from({ length: 16 }, (_, i) => [i / 4, [-1, 1, 1, -1, 1, 1, -1, 1, -2, 2, 2, -2, 2, 2, -1, 3][i], [0, 3, 6, 8, 11, 14].includes(i) ? 1 : 0.58]);
const driveLow = drive.filter(([, degree]) => degree < 0);

const SONGS = {
  // 題名。静かな誓いから、合唱と金管の総奏へ。ニ短調、最後の山は全音上のホ短調。
  title: {
    name: 'BGM_Title_Oath', seed: 1101, bpm: 88, bpb: 4, bars: 48, rmsDb: -18.5, hall: 3.0,
    write(c) {
      // 覚えやすさのため、同じ形の節（跳び上がって、揺れて、降りる）を、高さを上げながら 3 回くり返す。
      const A = 'D4:1 A4:1.5 G4:.25 A4:.25 F4:1 | D4:3 r:1 | D4:1 Bb4:1.5 A4:.25 Bb4:.25 G4:1 | E4:3 r:1 | F4:1 C5:1.5 Bb4:.25 C5:.25 A4:1 | Bb4:1 D5:1 C5:1 Bb4:1 | A4:1.5 G4:.5 F4:1 E4:1 | D4:4';
      const B = 'F5:1 D5:1.5 C5:.25 D5:.25 Bb4:1 | C5:2 E5:2 | F5:1 C5:1.5 Bb4:.25 C5:.25 A4:1 | D5:2 F5:2 | F5:1 D5:1.5 C5:.25 D5:.25 Bb4:1 | C5:1 E5:1 G5:2 | A5:1.5 G5:.5 F5:1 D5:1 | E5:2 C#5:2';
      const cA = 'Dm Bb Gm C F Bb A Dm', cB = 'Bb C F Dm Bb C Dm A';
      const march = [[0, 't', 0.9], [0, 'd', 0.8], [2, 't', 0.6], [3, 's', 0.45], [3.5, 's', 0.55]];
      let b = section(c, 0, 'Dm Dm Bb A', 'r:4 | D4:1 A4:1.5 G4:.25 A4:.25 F4:1 | r:4 | E4:1 A4:3', { level: 0.5, tune: [['horns', 0, 0.9]], bass: 0.8, choir: 0.5, drums: [[0, 't', 0.5]], bells: 0.6 });
      b = section(c, b, cA, A, { level: 0.6, tune: [['horns', 0, 1]], pad: 0.8, bass: 0.7, harp: 0.7 });
      b = section(c, b, cB, B, { level: 0.68, rise: true, tune: [['violins', 0, 1], ['celli', -12, 0.8]], pad: 1, bass: 0.9, harp: 0.8, hornPad: 0.7, fill: 0.55 });
      b = section(c, b, 'Bb C Dm B', 'Bb4:1 D5:1 F5:2 | C5:1 E5:1 G5:2 | D5:1 F5:1 A5:2 | B4:1 D#5:1 F#5:1 B5:1', { level: 0.82, rise: true, tune: [['trumpets', 0, 0.9], ['horns', -12, 1]], run: 0.8, pattern: eighths, bass: 1, brass: 0.8, drums: march, crash: 0.6, fill: 0.9 });
      b = section(c, b, cA, A, { up: 2, level: 0.95, tune: [['trumpets', 0, 0.85], ['horns', 0, 1], ['violins', 12, 0.95], ['violins2', 0, 0.9]], choir: 1, brass: 0.8, bass: 1, run: 0.7, pattern: eighths, drums: march, crash: 0.9, fill: 0.7 });
      b = section(c, b, cB, B, { up: 2, level: 1, tune: [['violins', 0, 1], ['violins2', 12, 0.8], ['trumpets', 0, 0.9], ['horns', -12, 1]], choir: 1, brass: 0.9, bass: 1, run: 0.75, pattern: eighths, drums: march, crash: 1 });
      section(c, b, 'Em C Am D Gm Gm Asus A', 'E4:1 B4:1.5 A4:.25 B4:.25 G4:1 | E4:4 | E4:1 C5:1.5 B4:.25 C5:.25 A4:1 | F#4:4 | D4:1 Bb4:1.5 A4:.25 Bb4:.25 G4:1 | D4:2 G4:2 | A4:4 | r:4', { level: 0.5, tune: [['oboe', 0, 0.9], ['violins', 0, 0.6]], pad: 0.8, bass: 0.7, harp: 0.7, choir: 0.4 });
    },
  },

  // 地上。馬が駆けるような弦の刻みに、ホルンの旋律。ト長調。
  field: {
    name: 'BGM_Field_FarPlains', seed: 2203, bpm: 116, bpb: 4, bars: 52, rmsDb: -20, hall: 2.4,
    write(c) {
      const A = 'G4:1 D5:1.5 C5:.25 B4:.25 D5:1 | C5:1.5 B4:.5 A4:1 F4:1 | G4:1 C5:1 E5:1.5 D5:.5 | D5:3 r:1 | E5:1 B4:1 G4:1 B4:1 | C5:1.5 D5:.5 E5:1 G5:1 | E5:1 D5:.5 C5:.5 A4:1 C5:1 | D5:2 A4:1 D5:1';
      const B = 'Bb4:1.5 Eb5:.5 G5:2 | F5:1.5 Eb5:.5 D5:2 | C5:1 F5:1 A5:1.5 G5:.5 | G5:3 E5:1 | Eb5:1 F5:.5 G5:.5 Bb5:1 G5:1 | A5:1.5 G5:.5 F5:1 C5:1 | D5:1 G5:1 B5:2 | A5:2 F#5:1 D5:1';
      const C = 'B4:2 G4:1 A4:.5 B4:.5 | A4:3 F#4:1 | B4:1 D5:1 G5:1.5 F#5:.5 | E5:3 D5:1 | C5:1.5 D5:.5 E5:1 A4:1 | G5:1.5 F#5:.5 E5:2 | E5:1 D5:1 C5:1 G4:1 | A4:2 D5:2';
      const cA = 'G F C G Em C Am D', cB = 'Eb Bb F C Eb F G D', cC = 'Em D/F# G C Am Em C D';
      const ride = [[0, 'd', 0.6], [0, 't', 0.6], [1.5, 's', 0.28], [1.75, 's', 0.28], [2, 't', 0.45], [3, 's', 0.42], [3.5, 's', 0.3], [3.75, 's', 0.34]];
      let b = section(c, 0, 'G F C D', '', { level: 0.66, rise: true, run: 1, pattern: gallop, bass: 0.7, pad: 0.5, drums: [[0, 't', 0.6]], fill: 0.5 });
      b = section(c, b, cA, A, { level: 0.72, tune: [['horns', 0, 1]], run: 0.85, pattern: gallop, bass: 0.8, pad: 0.7, drums: ride });
      b = section(c, b, cA, A, { level: 0.86, tune: [['violins', 12, 0.9], ['violins2', 0, 1], ['horns', 0, 0.85]], run: 0.8, pattern: gallop, bass: 0.9, brass: 0.55, drums: ride, crash: 0.5, fill: 0.7 });
      b = section(c, b, cB, B, { level: 0.95, tune: [['trumpets', 0, 0.85], ['horns', -12, 1], ['violins', 0, 0.9]], run: 0.75, pattern: gallop, bass: 1, brass: 0.75, choir: 0.7, drums: ride, crash: 0.85 });
      b = section(c, b, cC, C, { level: 0.6, tune: [['flute', 12, 0.9], ['oboe', 0, 0.95]], harp: 1, pad: 0.8, bass: 0.65 });
      b = section(c, b, cA, A, { level: 0.8, rise: true, tune: [['celli', -12, 1], ['horns', 0, 0.9], ['violins2', 0, 0.7]], run: 0.85, pattern: gallop, bass: 0.85, hornPad: 0.5, drums: ride, fill: 0.85 });
      section(c, b, cB, B, { level: 1, tune: [['trumpets', 0, 0.85], ['horns', -12, 1], ['violins', 12, 0.8], ['violins2', 0, 0.9]], run: 0.75, pattern: gallop, bass: 1, brass: 0.85, choir: 0.95, drums: ride, crash: 1 });
    },
  },

  // 町。朝の広場の円舞。笛とハープで始まり、弦がいっぱいに歌う。ヘ長調。
  town: {
    name: 'BGM_Town_MorningSquare', seed: 3307, bpm: 108, bpb: 3, bars: 68, rmsDb: -21, hall: 2.4,
    write(c) {
      const A = 'C5:1 F5:1.5 E5:.5 | E5:2 C5:1 | D5:1 F5:1 Bb4:1 | G4:2 C5:1 | A4:1 C5:1 F5:1 | A5:2 F5:1 | G5:1.5 F5:.5 D5:1 | E5:3 | C5:1 F5:1.5 G5:.5 | A5:2 E5:1 | F5:1 D5:1 A4:1 | Bb4:1 D5:1 F5:1 | A5:1.5 G5:.5 F5:1 | G5:1 E5:1 C5:1 | F5:3 | F5:2 r:1';
      const B = 'D5:2 Bb4:1 | E5:2 C5:1 | C5:1 E5:1 A5:1 | F5:3 | Bb4:1 D5:1 G5:1 | E5:2 D5:1 | C5:3 | A4:1 Bb4:1 C5:1 | D5:2 F5:1 | G5:2 E5:1 | A5:1.5 G5:.5 E5:1 | F5:2 D5:1 | B4:1 D5:1 G5:1 | F5:2 D5:1 | E5:3 | C5:1 D5:1 E5:1';
      const cA = 'F Am Bb C F Dm Gm C F A Dm Bb F/C C F F', cB = 'Bb C Am Dm Gm C F F Bb C A Dm G G C C';
      const waltz = [[0, -1, 0.9], [1, 1, 0.55], [1, 2, 0.55], [2, 1, 0.5], [2, 2, 0.5]];
      let b = section(c, 0, 'F Bb F C', '', { level: 0.55, harp: 1, pad: 0.6, bells: 0.8 });
      b = section(c, b, cA, A, { level: 0.6, tune: [['flute', 0, 1]], harp: 0.9, pad: 0.6, bass: 0.5 });
      b = section(c, b, cA, A, { level: 0.72, tune: [['violins', 0, 1], ['oboe', 0, 0.6]], harp: 0.7, run: 0.7, pattern: waltz, bass: 0.7, hornPad: 0.5 });
      b = section(c, b, cB, B, { level: 0.76, rise: true, tune: [['horns', -12, 1], ['celli', -12, 0.8], ['flute', 0, 0.8]], harp: 0.8, pad: 0.8, bass: 0.8, fill: 0.45 });
      section(c, b, cA, A, { level: 0.88, tune: [['violins', 12, 0.75], ['violins2', 0, 1], ['horns', -12, 0.8]], choir: 0.6, harp: 0.7, run: 0.7, pattern: waltz, bass: 0.85, brass: 0.35, bells: 0.8, drums: [[0, 't', 0.45]], crash: 0.4 });
    },
  },

  // 戦闘。3・3・2 の刻みと金管、合唱の叫び。ホ短調。
  battle: {
    name: 'BGM_Battle_ClashOfSteel', seed: 4409, bpm: 152, bpb: 4, bars: 60, rmsDb: -17.5, hall: 1.9,
    write(c) {
      const A = 'E5:1.5 F#5:.5 G5:1 E5:1 | B5:3 A5:.5 G5:.5 | A5:1.5 G5:.5 E5:1 C5:1 | F#5:2 D5:1 F#5:1 | G5:1.5 F#5:.5 E5:1 B4:1 | D5:1 G5:1 B5:2 | C6:1.5 B5:.5 A5:1 E5:1 | B5:2 D#5:1 F#5:1';
      const B = 'G5:3 E5:1 | A5:3 F#5:1 | B5:2 F#5:1 D5:1 | G5:1.5 F#5:.5 E5:2 | C5:1 E5:1 G5:1 C6:1 | D6:2 A5:1 F#5:1 | G#5:2 B5:2 | D#6:2 B5:2';
      const cA = 'Em Em C D Em G Am B', cB = 'C D Bm Em C D E B';
      const war = [[0, 'd', 0.95], [0, 't', 0.7], [0.75, 'd', 0.5], [1, 's', 0.5], [1.5, 'd', 0.7], [2, 't', 0.6], [2.5, 's', 0.3], [2.75, 'd', 0.55], [3, 's', 0.6], [3.5, 'd', 0.7], [3.75, 's', 0.35]];
      const stabs = [[0, 0.7], [1.5, 0.7], [3, 0.9]];
      let b = section(c, 0, 'Em Em F B', '', { level: 0.95, run: 1, pattern: drive, brass: 0.95, brassHits: stabs, choir: 0.7, drums: war, crash: 1, fill: 0.7 });
      b = section(c, b, cA, A, { level: 0.88, tune: [['horns', -12, 1], ['trumpets', -12, 0.8]], run: 1, pattern: drive, bass: 0.8, drums: war });
      b = section(c, b, cA, A, { level: 0.95, tune: [['trumpets', 0, 0.8], ['horns', -12, 1], ['violins', 0, 0.9]], run: 0.9, pattern: drive, bass: 0.9, brass: 0.75, brassHits: stabs, drums: war, crash: 0.8, fill: 0.7 });
      b = section(c, b, cB, B, { level: 1, tune: [['violins', 0, 1], ['violins2', -12, 1], ['horns', -12, 0.9]], choir: 1, run: 0.8, pattern: drive, bass: 1, brass: 0.75, drums: war, crash: 1 });
      b = section(c, b, 'Em F Em F Am Bb B B', 'E4:.5 r:1 E4:.5 r:1 B4:1 | C5:.5 r:1 A4:.5 r:1 F4:1 | E4:.5 r:1 E4:.5 r:1 B4:1 | C5:.5 r:1 A4:.5 r:1 F4:1 | A4:.5 r:1 A4:.5 r:1 E5:1 | F5:.5 r:1 D5:.5 r:1 Bb4:1 | B4:1 D#5:1 F#5:1 A5:1 | B5:4', { level: 0.9, rise: true, tune: [['choir', 0, 1], ['choir', -12, 1], ['trombones', -12, 0.9]], run: 0.9, pattern: driveLow, drums: war, fill: 1 });
      b = section(c, b, cA, A, { level: 1, tune: [['trumpets', 0, 0.85], ['horns', -12, 1], ['violins', 12, 0.7], ['violins2', 0, 0.9]], choir: 0.8, run: 0.8, pattern: drive, bass: 1, brass: 0.85, brassHits: stabs, drums: war, crash: 1 });
      b = section(c, b, cB, B, { level: 1, tune: [['trumpets', 0, 0.8], ['violins', 0, 1], ['violins2', -12, 1], ['horns', -12, 1]], choir: 1, run: 0.8, pattern: drive, bass: 1, brass: 0.9, drums: war, crash: 1 });
      section(c, b, 'Em F Em F C D B B', 'B4:4 | C5:4 | B4:4 | A4:4 | G4:2 E4:2 | A4:2 F#4:2 | B4:4 | D#5:2 F#5:2', { level: 0.86, tune: [['horns', 0, 1], ['celli', -12, 1]], run: 1, pattern: drive, brass: 0.7, brassHits: stabs, drums: war, fill: 0.8 });
    },
  },
};

module.exports = { SONGS, melody };
