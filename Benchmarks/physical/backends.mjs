// SPDX-License-Identifier: Apache-2.0
// Compare browser physics libraries on the two jobs this project gives them: walking capsules and falling ragdolls.
//     cd Benchmarks/physical && npm install && node backends.mjs --name my-machine
// Every case runs alone in a fresh process, so that memory and compiled code are not shared.
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { cpus } from 'node:os';
import { gzipSync } from 'node:zlib';
import { fileURLToPath } from 'node:url';

const HERE = fileURLToPath(new URL('.', import.meta.url)), DT = 1 / 60, WARM = 30, STEPS = 120;
const FILES = { 'rapier': '@dimforge/rapier3d-compat/dist/rapier.mjs', 'rapier-deterministic': '@dimforge/rapier3d-deterministic-compat/dist/rapier.mjs', 'jolt': 'jolt-physics/dist/jolt-physics.wasm-compat.js', 'cannon-es': 'cannon-es/dist/cannon-es.js' };
const CASES = [['walkers', 50], ['walkers', 200], ['ragdolls', 10], ['ragdolls', 40]];
// One ragdoll: [name, parent, half length, radius, x, y] standing upright. The joint sits at the end nearer the parent.
const PARTS = [['pelvis', -1, 0.08, 0.12, 0, 1.0], ['chest', 0, 0.12, 0.13, 0, 1.35], ['head', 1, 0.04, 0.1, 0, 1.68], ['ual', 1, 0.11, 0.05, -0.22, 1.35], ['uar', 1, 0.11, 0.05, 0.22, 1.35], ['lal', 3, 0.11, 0.045, -0.22, 1.05], ['lar', 4, 0.11, 0.045, 0.22, 1.05], ['thl', 0, 0.16, 0.07, -0.1, 0.7], ['thr', 0, 0.16, 0.07, 0.1, 0.7], ['cal', 7, 0.16, 0.055, -0.1, 0.28], ['car', 8, 0.16, 0.055, 0.1, 0.28]];
const HINGE = new Set(['lal', 'lar', 'cal', 'car']);
const joint = i => { const [, , h, r, x, y] = PARTS[i]; return [x, i < 3 ? y - h - r : y + h + r * 0.6]; };
/** 20 x 20 blocks with kerbs between them: a small district. */
function* blocks() { for (let i = 0; i < 20; i++) for (let j = 0; j < 20; j++) yield [i * 12, 3, j * 12, 3, 3, 3]; for (let i = 0; i < 20; i++) yield [i * 12 + 6, 0.075, 114, 1, 0.075, 120]; }
const spot = k => [6 + 12 * (k % 18), 6 + 12 * (Math.floor(k / 18) % 18) + 0.9 * Math.floor(k / 324)];
const heading = (k, s) => k * 2.399 + Math.floor(s / 45) * 1.1;

async function rapier(file) {
  const R = (await import(file)).default; const t0 = performance.now(); await R.init(); const init = performance.now() - t0;
  const w = new R.World({ x: 0, y: -9.81, z: 0 });
  w.createCollider(R.ColliderDesc.cuboid(400, 0.5, 400).setTranslation(100, -0.5, 100));
  for (const [x, y, z, a, b, c] of blocks()) w.createCollider(R.ColliderDesc.cuboid(a, b, c).setTranslation(x, y, z));
  const people = [], dolls = [];
  return {
    init, walkers(n) {
      const k = w.createCharacterController(0.02); k.enableAutostep(0.35, 0.2, false); k.enableSnapToGround(0.3);
      for (let i = 0; i < n; i++) { const [x, z] = spot(i), b = w.createRigidBody(R.RigidBodyDesc.kinematicPositionBased().setTranslation(x, 0.95, z)); people.push([k, b, w.createCollider(R.ColliderDesc.capsule(0.55, 0.3), b)]); }
    },
    ragdolls(n) {
      for (let d = 0; d < n; d++) {
        const [ox, oz] = spot(d), body = PARTS.map(([, , h, r, x, y], i) => { const b = w.createRigidBody(R.RigidBodyDesc.dynamic().setTranslation(ox + x, y + 1, oz).setLinvel(i % 3, 1, (d % 5) - 2)); w.createCollider(R.ColliderDesc.capsule(h, r).setDensity(900).setCollisionGroups(0x00020001), b); return b; });
        PARTS.forEach(([name, p, , , x, y], i) => {
          if (p < 0) return; const [jx, jy] = joint(i), a = { x: jx - PARTS[p][4], y: jy - PARTS[p][5], z: 0 }, c = { x: jx - x, y: jy - y, z: 0 };
          const j = w.createImpulseJoint(HINGE.has(name) ? R.JointData.revolute(a, c, { x: 1, y: 0, z: 0 }) : R.JointData.spherical(a, c), body[p], body[i], true); if (HINGE.has(name)) j.setLimits(-2.3, 0.05);
        });
        dolls.push(body);
      }
    },
    step(s) { for (let i = 0; i < people.length; i++) { const [k, b, c] = people[i], a = heading(i, s); k.computeColliderMovement(c, { x: Math.cos(a) * 1.4 * DT, y: -0.1, z: Math.sin(a) * 1.4 * DT }); const m = k.computedMovement(), p = b.translation(); b.setNextKinematicTranslation({ x: p.x + m.x, y: p.y + m.y, z: p.z + m.z }); } w.step(); },
    positions: () => [...people.map(p => p[1]), ...dolls.flat()].flatMap(b => { const t = b.translation(); return [t.x, t.y, t.z]; }),
  };
}
async function jolt(file) {
  const init0 = (await import(file)).default, t0 = performance.now(), J = await init0(), init = performance.now() - t0;
  const settings = new J.JoltSettings(); settings.mMaxWorkerThreads = 0;
  const pair = new J.ObjectLayerPairFilterTable(3); pair.EnableCollision(0, 1); pair.EnableCollision(1, 1); pair.EnableCollision(0, 2);
  const bp = new J.BroadPhaseLayerInterfaceTable(3, 2), L0 = new J.BroadPhaseLayer(0), L1 = new J.BroadPhaseLayer(1); bp.MapObjectToBroadPhaseLayer(0, L0); bp.MapObjectToBroadPhaseLayer(1, L1); bp.MapObjectToBroadPhaseLayer(2, L1);
  settings.mObjectLayerPairFilter = pair; settings.mBroadPhaseLayerInterface = bp; settings.mObjectVsBroadPhaseLayerFilter = new J.ObjectVsBroadPhaseLayerFilterTable(bp, 2, pair, 3);
  const jolt = new J.JoltInterface(settings), sys = jolt.GetPhysicsSystem(), bodies = sys.GetBodyInterface(), O = new J.Quat(0, 0, 0, 1);
  const fixed = (x, y, z, a, b, c) => bodies.CreateAndAddBody(new J.BodyCreationSettings(new J.BoxShape(new J.Vec3(a, b, c), 0.01), new J.RVec3(x, y, z), O, J.EMotionType_Static, 0), J.EActivation_DontActivate);
  fixed(100, -0.5, 100, 400, 0.5, 400); for (const b of blocks()) fixed(...b);
  sys.OptimizeBroadPhase();
  const people = [], dolls = [], up = new J.ExtendedUpdateSettings(), all = [new J.DefaultBroadPhaseLayerFilter(jolt.GetObjectVsBroadPhaseLayerFilter(), 1), new J.DefaultObjectLayerFilter(jolt.GetObjectLayerPairFilter(), 1), new J.BodyFilter(), new J.ShapeFilter()], g = new J.Vec3(0, -9.81, 0), v = new J.Vec3(0, 0, 0);
  const crowd = new J.CharacterVsCharacterCollisionSimple();
  return {
    init, walkers(n) { for (let i = 0; i < n; i++) { const [x, z] = spot(i), s = new J.CharacterVirtualSettings(); s.mShape = new J.CapsuleShape(0.55, 0.3); const c = new J.CharacterVirtual(s, new J.RVec3(x, 0.95, z), O, sys); c.SetCharacterVsCharacterCollision(crowd); crowd.Add(c); people.push(c); } },
    ragdolls(n) {
      for (let d = 0; d < n; d++) {
        const [ox, oz] = spot(d), body = PARTS.map(([, , h, r, x, y], i) => { const s = new J.BodyCreationSettings(new J.CapsuleShape(h, r), new J.RVec3(ox + x, y + 1, oz), O, J.EMotionType_Dynamic, 2); s.mLinearVelocity = new J.Vec3(i % 3, 1, (d % 5) - 2); const b = bodies.CreateBody(s); bodies.AddBody(b.GetID(), J.EActivation_Activate); return b; });
        PARTS.forEach(([name, p], i) => {
          if (p < 0) return; const [jx, jy] = joint(i), at = new J.RVec3(ox + jx, jy + 1, oz); let s;
          if (HINGE.has(name)) { s = new J.HingeConstraintSettings(); s.mPoint1 = s.mPoint2 = at; s.mHingeAxis1 = s.mHingeAxis2 = new J.Vec3(1, 0, 0); s.mNormalAxis1 = s.mNormalAxis2 = new J.Vec3(0, 1, 0); s.mLimitsMin = -2.3; s.mLimitsMax = 0.05; }
          else { s = new J.SwingTwistConstraintSettings(); s.mPosition1 = s.mPosition2 = at; s.mTwistAxis1 = s.mTwistAxis2 = new J.Vec3(0, 1, 0); s.mPlaneAxis1 = s.mPlaneAxis2 = new J.Vec3(1, 0, 0); s.mNormalHalfConeAngle = s.mPlaneHalfConeAngle = 0.8; s.mTwistMinAngle = -0.5; s.mTwistMaxAngle = 0.5; }
          sys.AddConstraint(s.Create(body[p], body[i]));
        });
        dolls.push(body);
      }
    },
    step(s) { for (let i = 0; i < people.length; i++) { const a = heading(i, s), c = people[i]; v.Set(Math.cos(a) * 1.4, c.GetGroundState() === J.EGroundState_OnGround ? 0 : c.GetLinearVelocity().GetY() - 9.81 * DT, Math.sin(a) * 1.4); c.SetLinearVelocity(v); c.ExtendedUpdate(DT, g, up, ...all, jolt.GetTempAllocator()); } jolt.Step(DT, 1); },
    positions: () => [...people, ...dolls.flat()].flatMap(b => { const t = b.GetPosition(); return [t.GetX(), t.GetY(), t.GetZ()]; }),
  };
}
async function cannon(file) {
  const C = await import(file), w = new C.World({ gravity: new C.Vec3(0, -9.81, 0), broadphase: undefined }); w.broadphase = new C.SAPBroadphase(w); w.allowSleep = true;
  w.addBody(new C.Body({ mass: 0, shape: new C.Box(new C.Vec3(400, 0.5, 400)), position: new C.Vec3(100, -0.5, 100) })); for (const [x, y, z, a, b, c] of blocks()) w.addBody(new C.Body({ mass: 0, shape: new C.Box(new C.Vec3(a, b, c)), position: new C.Vec3(x, y, z) }));
  const people = [], dolls = [], capsule = (b, h, r) => { b.addShape(new C.Sphere(r), new C.Vec3(0, h, 0)); b.addShape(new C.Sphere(r), new C.Vec3(0, -h, 0)); return b; };
  return {
    init: 0, walkers(n) { for (let i = 0; i < n; i++) { const [x, z] = spot(i), b = capsule(new C.Body({ mass: 75, fixedRotation: true, position: new C.Vec3(x, 0.95, z) }), 0.55, 0.3); b.updateMassProperties(); w.addBody(b); people.push(b); } }, // no character controller exists: a dynamic body stands in
    ragdolls(n) { for (let d = 0; d < n; d++) { const [ox, oz] = spot(d), body = PARTS.map(([, , h, r, x, y], i) => { const b = capsule(new C.Body({ mass: 7, position: new C.Vec3(ox + x, y + 1, oz), velocity: new C.Vec3(i % 3, 1, (d % 5) - 2), collisionFilterGroup: 2, collisionFilterMask: 1 }), h, r); w.addBody(b); return b; }); PARTS.forEach(([, p, , , x, y], i) => { if (p < 0) return; const [jx, jy] = joint(i); w.addConstraint(new C.ConeTwistConstraint(body[p], body[i], { pivotA: new C.Vec3(jx - PARTS[p][4], jy - PARTS[p][5], 0), pivotB: new C.Vec3(jx - x, jy - y, 0), axisA: C.Vec3.UNIT_Y, axisB: C.Vec3.UNIT_Y, angle: 0.8, twistAngle: 0.5 })); }); dolls.push(body); } },
    step(s) { people.forEach((b, i) => { const a = heading(i, s); b.velocity.x = Math.cos(a) * 1.4; b.velocity.z = Math.sin(a) * 1.4; b.wakeUp(); }); w.step(DT); },
    positions: () => [...people, ...dolls.flat()].flatMap(b => [b.position.x, b.position.y, b.position.z]),
  };
}

if (process.argv[2] === 'one') {
  const [, , , lib, kind, n] = process.argv, path = new URL('node_modules/' + FILES[lib], import.meta.url).href;
  globalThis.gc?.(); const before = process.memoryUsage();
  const b = await (lib.startsWith('rapier') ? rapier : lib === 'jolt' ? jolt : cannon)(path);
  b[kind](+n);
  for (let s = 0; s < WARM; s++) b.step(s);
  const t = []; for (let s = 0; s < STEPS; s++) { const a = performance.now(); b.step(WARM + s); t.push(performance.now() - a); }
  globalThis.gc?.(); const after = process.memoryUsage(), p = b.positions(); t.sort((x, y) => x - y);
  let hash = 2166136261; for (const x of new Uint8Array(new Float64Array(p).buffer)) hash = Math.imul(hash ^ x, 16777619) >>> 0;
  console.log(JSON.stringify({ lib, case: kind, count: +n, init_ms: +b.init.toFixed(1), step_ms_median: +t[STEPS >> 1].toFixed(3), step_ms_p95: +t[Math.floor(STEPS * 0.95)].toFixed(3), memory_mib: +((after.rss - before.rss) / 2 ** 20).toFixed(1), lowest_y: +Math.min(...p.filter((_, i) => i % 3 === 1)).toFixed(3), finite: p.every(Number.isFinite), hash }));
  process.exit(0);
}
const name = process.argv[process.argv.indexOf('--name') + 1], rows = [];
if (!process.argv.includes('--name') || !name) throw new Error('give the machine a name: --name my-machine');
for (const [kind, n] of CASES) for (const lib of Object.keys(FILES)) {
  const runs = [0, 1, 2].map(() => { const r = spawnSync(process.execPath, ['--expose-gc', HERE + 'backends.mjs', 'one', lib, kind, String(n)], { encoding: 'utf8', cwd: HERE }); if (r.status) throw new Error(lib + ' ' + kind + '\n' + r.stderr); return JSON.parse(r.stdout.trim().split('\n').at(-1)); });
  const best = runs.toSorted((a, b) => a.step_ms_median - b.step_ms_median)[1]; best.repeatable = new Set(runs.map(r => r.hash)).size === 1; delete best.hash; rows.push(best);
  console.log(`${lib.padEnd(21)} ${kind.padEnd(9)} ${String(n).padStart(4)}  median ${best.step_ms_median} ms  p95 ${best.step_ms_p95} ms  ${best.memory_mib} MiB  init ${best.init_ms} ms  repeatable ${best.repeatable}`);
}
const size = Object.fromEntries(Object.entries(FILES).map(([k, f]) => { const d = readFileSync(HERE + 'node_modules/' + f); return [k, { file_kib: Math.round(d.length / 1024), gzip_kib: Math.round(gzipSync(d).length / 1024) }]; }));
console.log(size);
writeFileSync(`${HERE}../results/physics-backends-${name}.json`, JSON.stringify({ cpu: cpus()[0].model, cores: cpus().length, node: process.version, threads_used: 1, repeats: 3, steps: STEPS, download: size, cases: rows }, null, 1) + '\n');
