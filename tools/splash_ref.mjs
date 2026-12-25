// SPDX-License-Identifier: MPL-2.0
// The pluck splash's reference (tests/host/splash_test.c): tools/splash_lab.html's model, run with the owner's preset
// for a few seeds, each string's resting heights and its heights at some moments of the motion, as a C header.
//   node tools/splash_ref.mjs > tests/fixtures/splash_ref.h
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const html = readFileSync(new URL('splash_lab.html', import.meta.url), 'utf8');
const js = html.slice(html.indexOf('<script>') + 8, html.indexOf('// ---- the page'));
const ctx = { localStorage: { getItem: () => null, setItem: () => {} }, Math, Float32Array, JSON };
vm.createContext(ctx);
vm.runInContext(js + '\nthis.run = (seed, times) => { P = { ...PRESETS["Owner (2026-11-20)"], seed }; build();' +
  ' const d = new Float32Array(P.width + 1);' +
  ' return model.strings.map(s => ({ rest: Array.from(s.rest), at: times.map(t => { displace(s, t, d); return Array.from(d); }) })); };' +
  'this.runName = (times) => { P = { ...PRESETS["Owner (2026-11-20)"], ...NAMEDEF, nmode: "pluck" };' +
  ' return times.map(t => { const o = []; for (let x = 1; x <= 109; x++) { const c = nameColor(x, 12, t);' +
  ' o.push([Math.round(c[0]), Math.round(c[1]), Math.round(c[2])]); } return o; }); };', ctx);

const TIMES = [330, 360, 600];
const SEEDS = [0, 18918, 0xFFFFFFFF];
const f = v => { const s = (Math.round(v * 1000) / 1000).toString(); return (s.includes('.') ? s : s + '.0') + 'f'; };
let h = '/* tools/splash_ref.mjs: tools/splash_lab.html\'s model, the owner\'s preset. Generated; do not edit. */\n';
h += `#define SPR_NSEEDS ${SEEDS.length}\n#define SPR_NTIMES ${TIMES.length}\n`;
h += `static const uint32_t SPR_SEED[] = {${SEEDS.map(s => s + 'u').join(', ')}};\n`;
h += `static const uint32_t SPR_TIME[] = {${TIMES.join(', ')}};\n`;
h += '/* [seed][string][0: the rest, 1..: SPR_TIME][column] */\n';
h += `static const float SPR[${SEEDS.length}][10][${TIMES.length + 1}][133] = {\n`;
for (const seed of SEEDS) {
  h += ' {\n';
  for (const s of ctx.run(seed, TIMES)) h += '  {' + [s.rest, ...s.at].map(a => '{' + a.map(f).join(',') + '}').join(',\n   ') + '},\n';
  h += ' },\n';
}
process.stdout.write(h + '};\n');

// the name's gradient (app/splash.c spn_ramp): the lab's nameColor at the owner's numbers, the flash's frames
const NAME_T = [0, 75, 150, 200, 340, 700, 1100, 1400];
let n = `\n#define SPR_NNAME ${NAME_T.length}\n#define SPR_NW 109\n`;
n += `static const uint32_t SPR_NAME_T[SPR_NNAME] = {${NAME_T.map(t => t + 'u').join(', ')}};\n`;
n += '/* [the time][the ink box\'s column][r, g, b]: 8-bit, as spn_ramp gives them */\n';
n += `static const uint8_t SPR_NAME[SPR_NNAME][SPR_NW][3] = {\n`;
for (const rgb of ctx.runName(NAME_T)) {
  n += ' {';
  n += rgb.map(c => `{${c.join(',')}}`).join(',');
  n += '},\n';
}
process.stdout.write(n + '};\n');
