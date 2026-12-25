// SPDX-License-Identifier: Apache-2.0
// Cost of the authoritative physical world without a viewer, at different numbers of active autonomous characters in the training yard.
//     node Benchmarks/physical/run.mjs [--name machine] [--counts 10,50,100,200,400] [--ticks 900]
// Each count runs in a process of its own, one after another, so that memory is not shared. With --name the result is saved.
import { spawnSync } from 'node:child_process';
import { writeFileSync } from 'node:fs';
import { cpus } from 'node:os';
import { fileURLToPath } from 'node:url';

const arg = (k, d) => { const i = process.argv.indexOf('--' + k); return i < 0 ? d : process.argv[i + 1]; }, ticks = +arg('ticks', 900), one = arg('one'), r = (x, n = 3) => +x.toFixed(n);
if (one) {
  const at = '../../Tools/command_centre/static/physical/', { loadPhysics } = await import(at + 'physics.js'), { World } = await import(at + 'world.js'), { yard } = await import(at + 'scenes.js');
  const J = await loadPhysics(); global.gc(); const empty = process.memoryUsage(), w = new World(J, yard({ people: +one, player: false }), 7), ms = [], frames = [];
  for (let k = 0; k < 120; k++) w.tick(); // let the engine compile and the people start moving
  for (let k = 0; k < ticks; k++) { let t = performance.now(); w.tick(); ms.push(performance.now() - t); t = performance.now(); w.frame(); frames.push(performance.now() - t); }
  const mean = l => l.reduce((a, b) => a + b, 0) / l.length, sorted = ms.toSorted((a, b) => a - b); global.gc(); const full = process.memoryUsage();
  console.log(JSON.stringify({ people: +one, tick_ms: r(mean(ms)), tick_ms_p95: r(sorted[Math.floor(ms.length * 0.95)]), tick_ms_max: r(sorted.at(-1)), frame_copy_ms: r(mean(frames)), ticks_per_second: Math.round(1000 / mean(ms)), times_real_time: r(1000 / mean(ms) / 60, 1), js_heap_growth_mib: r((full.heapUsed - empty.heapUsed) / 2 ** 20, 1), rss_mib: r(full.rss / 2 ** 20, 0), wasm_heap_mib: J.HEAPU8.length / 2 ** 20, hash: w.hash() }));
  process.exit(0);
}
const rows = arg('counts', '10,50,100,200,400').split(',').map(n => { const p = spawnSync(process.execPath, ['--expose-gc', '--no-warnings', fileURLToPath(import.meta.url), '--one', n, '--ticks', String(ticks)], { encoding: 'utf8' }); if (p.status) throw new Error(p.stderr); return JSON.parse(p.stdout); });
console.table(rows); const name = arg('name');
if (name) writeFileSync(new URL(`../results/physical-world-${name}.json`, import.meta.url), JSON.stringify({ machine: `${cpus()[0].model.trim()}, ${cpus().length} threads`, node: process.version, command: `node Benchmarks/physical/run.mjs --name ${name}`, scene: 'training yard, seed 7', ticks, rows }, null, 1) + '\n');
