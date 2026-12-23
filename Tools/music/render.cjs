// 曲を波形（WAV）へ書き出し、音割れ・つなぎ目・無音・左右の偏りを調べる。
// 使い方： node Tools/music/render.cjs <出力フォルダ> [title field town battle …]
// 曲ごとに別の処理で同時に進める。検査に落ちた曲があれば終了コード 1。
'use strict';
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const { SR, Mixer, wavBytes } = require('./synth.cjs');
const { SONGS } = require('./songs.cjs');

function check(channels) {
  const n = channels[0].length;
  const db = x => 20 * Math.log10(Math.max(x, 1e-9));
  let top = 0, clipped = 0, jumpMax = 0;
  const power = [0, 0];
  const windows = [];
  let part = 0;
  for (let i = 0; i < n; ++i) {
    for (let c = 0; c < 2; ++c) {
      const v = channels[c][i];
      top = Math.max(top, Math.abs(v));
      if (Math.abs(v) >= 0.9999) ++clipped;
      power[c] += v * v;
      part += v * v;
      if (i) jumpMax = Math.max(jumpMax, Math.abs(v - channels[c][i - 1]));
    }
    if ((i + 1) % SR === 0) { windows.push(db(Math.sqrt(part / (2 * SR)))); part = 0; }
  }
  // つなぎ目の段差は、すぐ前後（各 20 ミリ秒）の中の段差と比べる。繰り返しで「プツッ」と鳴らないことの確かめ。
  const seam = Math.max(...channels.map(x => Math.abs(x[0] - x[n - 1])));
  let nearby = 0;
  for (const x of channels) for (let i = 1; i < SR * 0.02; ++i) nearby = Math.max(nearby, Math.abs(x[i] - x[i - 1]), Math.abs(x[n - i] - x[n - i - 1]));
  const result = {
    seconds: +(n / SR).toFixed(2), peakDb: +db(top).toFixed(2), rmsDb: +db(Math.sqrt((power[0] + power[1]) / (2 * n))).toFixed(2),
    clipped, seam: +seam.toFixed(4), stepNearSeam: +nearby.toFixed(4), largestStep: +jumpMax.toFixed(4),
    quietestSecondDb: +Math.min(...windows).toFixed(1), loudestSecondDb: +Math.max(...windows).toFixed(1),
    balanceDb: +(10 * Math.log10(power[0] / power[1])).toFixed(2),
  };
  const problems = [];
  if (!Number.isFinite(top) || !Number.isFinite(power[0] + power[1])) problems.push('数でない値がある');
  if (clipped) problems.push('音割れ');
  if (seam > nearby * 1.2) problems.push('つなぎ目の段差が、前後の音より大きい');
  if (result.quietestSecondDb < -50) problems.push('無音の所がある');
  if (Math.abs(result.balanceDb) > 3) problems.push('左右の偏り');
  return { ...result, problems };
}

function renderOne(key, outDir) {
  const song = SONGS[key];
  const beat = 60 / song.bpm;
  const mix = new Mixer(song.bars * song.bpb * beat, song.seed);
  song.write({ mix, beat, bpb: song.bpb });
  const { channels, limitedDb } = mix.master({ hall: song.hall, rmsDb: song.rmsDb });
  fs.writeFileSync(path.join(outDir, song.name + '.wav'), wavBytes(channels));
  const report = { song: song.name, ...check(channels), limitedDb: +limitedDb.toFixed(1) };
  fs.writeFileSync(path.join(outDir, song.name + '.json'), JSON.stringify(report, null, 1));
  console.log(JSON.stringify(report));
  return report.problems.length ? 1 : 0;
}

const [outDir, ...rest] = process.argv.slice(2);
if (!outDir) { console.error('出力フォルダを指定してください'); process.exit(2); }
fs.mkdirSync(outDir, { recursive: true });
if (rest[0] === '--one') process.exit(renderOne(rest[1], outDir));
const keys = rest.length ? rest : Object.keys(SONGS);
let failed = 0, left = keys.length;
for (const key of keys) {
  if (!SONGS[key]) { console.error('知らない曲: ' + key); process.exit(2); }
  spawn(process.execPath, [__filename, outDir, '--one', key], { stdio: 'inherit' }).on('exit', code => {
    if (code) ++failed;
    if (--left === 0) process.exit(failed ? 1 : 0);
  });
}
