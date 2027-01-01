// SPDX-License-Identifier: Apache-2.0
// The only file that knows which physics library is in use (Jolt, compiled to WebAssembly). Units are metres, seconds and kilograms; Y is up.
// Jolt objects live outside the JavaScript heap, so short-lived values reuse the scratch objects below instead of being created per call.
import load from '../vendor/jolt-physics.js';
import { DAMPING, TRAVEL } from '../chassis.js';

export const TICK = 1 / 60, GRAVITY = 9.81;
const STATIC = 0, DYNAMIC = 1, WALKER = 2, PERSON = 3, LIMB = 4, LAYERS = 5; // WALKER is the query of a moving character, PERSON the body others bump into
const RADIUS = 0.28, HEIGHTS = { stand: 1.75, crouch: 1.15, low: 0.6 };
let library = null;
/** Load the library once per page or process. */
export const loadPhysics = () => (library ||= load());

export class Physics {
  /** @param J the loaded library. @param solids static boxes: {x, y, z, hx, hy, hz, yaw?, tilt?} with the position at the centre. */
  constructor(J, solids = [], { maxBodies = 8192 } = {}) {
    this.J = J;
    const s = new J.JoltSettings(), pair = new J.ObjectLayerPairFilterTable(LAYERS);
    s.mMaxWorkerThreads = 0; s.mMaxBodies = maxBodies; s.mMaxBodyPairs = 16384; s.mMaxContactConstraints = 8192;
    for (const [a, b] of [[STATIC, DYNAMIC], [DYNAMIC, DYNAMIC], [WALKER, STATIC], [WALKER, DYNAMIC], [WALKER, PERSON], [LIMB, STATIC]]) pair.EnableCollision(a, b);
    const wide = new J.BroadPhaseLayerInterfaceTable(LAYERS, 2), still = new J.BroadPhaseLayer(0), moving = new J.BroadPhaseLayer(1);
    for (let i = 0; i < LAYERS; i++) wide.MapObjectToBroadPhaseLayer(i, i === STATIC ? still : moving);
    s.mObjectLayerPairFilter = pair; s.mBroadPhaseLayerInterface = wide; s.mObjectVsBroadPhaseLayerFilter = new J.ObjectVsBroadPhaseLayerFilterTable(wide, 2, pair, LAYERS);
    this.jolt = new J.JoltInterface(s); this.system = this.jolt.GetPhysicsSystem(); this.bodies = this.system.GetBodyInterface();
    J.destroy(s); J.destroy(still); J.destroy(moving);
    this.v = new J.Vec3(0, 0, 0); this.v2 = new J.Vec3(0, 0, 0); this.r = new J.RVec3(0, 0, 0); this.q = new J.Quat(0, 0, 0, 1); this.none = new J.Quat(0, 0, 0, 1); this.g = new J.Vec3(0, -GRAVITY, 0);
    const filter = layer => [new J.DefaultBroadPhaseLayerFilter(this.jolt.GetObjectVsBroadPhaseLayerFilter(), layer), new J.DefaultObjectLayerFilter(this.jolt.GetObjectLayerPairFilter(), layer)];
    this.anyBody = new J.BodyFilter(); this.anyShape = new J.ShapeFilter();
    this.walkerFilter = [...filter(WALKER), this.anyBody, this.anyShape]; this.staticFilter = [...filter(LIMB), this.anyBody, this.anyShape];
    this.stairs = new J.ExtendedUpdateSettings(); this.v.Set(0, 0.36, 0); this.stairs.mWalkStairsStepUp = this.v; this.v.Set(0, -0.45, 0); this.stairs.mStickToFloorStepDown = this.v;
    this.beam = new J.RRayCast(); this.beamSettings = new J.RayCastSettings(); this.beamHit = new J.CastRayClosestHitCollisionCollector();
    this.shapes = new Map(); this.statics = new Map(); this.vehicles = new Set(); this.capsules = new Set(); this.crates = new Set(); this.movers = new Set();
    for (const b of solids) this.addSolid(b);
    this.system.OptimizeBroadPhase();
  }

  shape(key, create) { if (!this.shapes.has(key)) { const s = create(); s.AddRef(); this.shapes.set(key, s); } return this.shapes.get(key); }
  /** Upright capsule whose origin is at the feet. */
  capsule(height, radius = RADIUS) {
    return this.shape(`c${height}:${radius}`, () => { const J = this.J, o = new J.Vec3(0, height / 2, 0), s = new J.RotatedTranslatedShapeSettings(o, this.none, new J.CapsuleShapeSettings(height / 2 - radius, radius)), made = s.Create().Get(); J.destroy(o); return made; });
  }
  body(shape, x, y, z, motion, layer, change) {
    const J = this.J; this.r.Set(x, y, z);
    const s = new J.BodyCreationSettings(shape, this.r, this.q, motion, layer); change?.(s);
    const b = this.bodies.CreateBody(s); J.destroy(s);
    this.bodies.AddBody(b.GetID(), motion === J.EMotionType_Static ? J.EActivation_DontActivate : J.EActivation_Activate);
    this.q.Set(0, 0, 0, 1); return b;
  }
  removeBody(b) { const id = b.GetID(); if (this.bodies.IsAdded(id)) this.bodies.RemoveBody(id); this.bodies.DestroyBody(id); }

  addSolid({ x, y, z, hx, hy, hz, yaw = 0, tilt = 0, id }) {
    // yaw about Y, then tilt about the box's own Z axis, which makes a ramp that climbs along its X axis.
    const a = Math.sin(yaw / 2), b = Math.cos(yaw / 2), c = Math.sin(tilt / 2), d = Math.cos(tilt / 2);
    this.q.Set(a * c, a * d, b * c, b * d); this.v.Set(hx, hy, hz);
    const body = this.body(new this.J.BoxShape(this.v, Math.min(0.02, hx, hy, hz)), x, y, z, this.J.EMotionType_Static, STATIC, s => { s.mFriction = 0.8; });
    if (id !== undefined) this.statics.set(id, body);
    return body;
  }
  /** Uneven ground: triangles facing up, as [x, y, z] rows and three numbers per triangle. */
  addGround(positions, index) {
    const J = this.J, points = new J.VertexList(), faces = new J.IndexedTriangleList(), skins = new J.PhysicsMaterialList(), p = new J.Float3(0, 0, 0), f = new J.IndexedTriangle(0, 0, 0, 0);
    points.reserve(positions.length / 3); faces.reserve(index.length / 3);
    for (let i = 0; i < positions.length; i += 3) { p.x = positions[i]; p.y = positions[i + 1]; p.z = positions[i + 2]; points.push_back(p); }
    for (let i = 0; i < index.length; i += 3) { for (let k = 0; k < 3; k++) f.set_mIdx(k, index[i + k]); faces.push_back(f); }
    const settings = new J.MeshShapeSettings(points, faces, skins), made = settings.Create();
    const body = made.IsValid() ? this.body(made.Get(), 0, 0, 0, J.EMotionType_Static, STATIC, s => { s.mFriction = 0.8; }) : null;
    for (const o of [settings, points, faces, skins, p, f]) J.destroy(o);
    return body;
  }
  removeSolid(id) { const b = this.statics.get(id); if (b) this.removeBody(b), this.statics.delete(id); }
  addCrate(x, y, z, half, mass) { this.v.Set(half, half, half); const c = new Crate(this, this.body(new this.J.BoxShape(this.v, 0.03), x, y, z, this.J.EMotionType_Dynamic, DYNAMIC, s => massOf(this.J, s, mass))); this.crates.add(c); return c; }
  addCapsule(x, y, z) { const c = new Capsule(this, x, y, z); this.capsules.add(c); return c; }
  addVehicle(spec, x, y, z, yaw) { const v = new Wheels(this, spec, x, y, z, yaw); this.vehicles.add(v); return v; }

  /** A box that is moved from outside and pushes others without being pushed. Its position is on the ground. */
  addMover(at) { this.v.Set(at.length / 2, at.height / 2 - 0.1, at.width / 2); this.q.Set(0, Math.sin(at.yaw / 2), 0, Math.cos(at.yaw / 2)); const m = new Mover(this, this.body(new this.J.BoxShape(this.v, 0.05), at.x, at.y + at.height / 2 + 0.1, at.z, this.J.EMotionType_Kinematic, DYNAMIC)); this.movers.add(m); return m; }

  /** Distance along a ray to static geometry, or Infinity. Direction must have unit length. The surface normal is left in `this.normal`. */
  ray(x, y, z, dx, dy, dz, reach) {
    this.r.Set(x, y, z); this.v.Set(dx * reach, dy * reach, dz * reach); this.beam.mOrigin = this.r; this.beam.mDirection = this.v; this.beamHit.Reset();
    this.system.GetNarrowPhaseQuery().CastRay(this.beam, this.beamSettings, this.beamHit, ...this.staticFilter);
    return this.beamHit.HadHit() ? this.beamHit.mHit.mFraction * reach : Infinity;
  }
  /** Height of the ground below a point, or `fallback` when there is none within reach. */
  ground(x, y, z, reach, fallback) { const d = this.ray(x, y, z, 0, -1, 0, reach); return d === Infinity ? fallback : y - d; }

  step() { this.jolt.Step(TICK, 1); }
  /** Bytes in use by the library, across every world in this process. */
  static memory(J) { return { reserved: J.HEAPU8.length }; }

  free() {
    const J = this.J;
    for (const c of [...this.capsules]) c.free();
    for (const v of [...this.vehicles]) v.free();
    for (const s of this.shapes.values()) s.Release();
    for (const o of [this.v, this.v2, this.r, this.q, this.none, this.g, this.stairs, this.beam, this.beamSettings, this.beamHit, ...this.walkerFilter, ...this.staticFilter.slice(0, 2)]) J.destroy(o);
    J.destroy(this.jolt);
  }
}
function massOf(J, s, mass) { s.mOverrideMassProperties = J.EOverrideMassProperties_CalculateInertia; s.mMassPropertiesOverride.mMass = mass; }

/** A person's collision body. It is moved by velocity and answers with where it ended up; it never rolls or tips. */
class Capsule {
  constructor(p, x, y, z) {
    const J = p.J, s = new J.CharacterVirtualSettings();
    this.p = p; this.height = 'stand';
    s.mShape = p.capsule(HEIGHTS.stand); s.mInnerBodyShape = p.capsule(HEIGHTS.stand); s.mInnerBodyLayer = PERSON; s.mMass = 75; s.mMaxStrength = 260; s.mMaxSlopeAngle = 0.87; s.mCharacterPadding = 0.02;
    // Contacts higher than the lower hemisphere cannot carry a person: walls and shoulders are not ground.
    p.v.Set(0, 1, 0); const plane = new J.Plane(p.v, -RADIUS); s.mSupportingVolume = plane; J.destroy(plane);
    p.r.Set(x, y, z); this.c = new J.CharacterVirtual(s, p.r, p.none, p.system); this.c.AddRef(); J.destroy(s);
    this.active = true; this.x = x; this.y = y; this.z = z; this.vx = this.vy = this.vz = 0; this.grounded = false;
  }
  /** Move for one tick, sliding along walls and climbing steps. Velocity is relative to whatever carries the character. */
  move(vx, vy, vz) {
    const { p, c } = this, ground = c.GetGroundState() === p.J.EGroundState_OnGround;
    let gx = 0, gz = 0;
    if (ground) { c.UpdateGroundVelocity(); const g = c.GetGroundVelocity(); gx = g.GetX(); gz = g.GetZ(); }
    p.v.Set(vx + gx, vy, vz + gz); c.SetLinearVelocity(p.v);
    c.ExtendedUpdate(TICK, p.g, p.stairs, ...p.walkerFilter, p.jolt.GetTempAllocator());
    const ox = this.x, oy = this.y, oz = this.z; this.read();
    this.vx = (this.x - ox) / TICK - gx; this.vy = (this.y - oy) / TICK; this.vz = (this.z - oz) / TICK - gz;
    this.grounded = c.GetGroundState() === p.J.EGroundState_OnGround;
  }
  read() { const t = this.c.GetPosition(); this.x = t.GetX(); this.y = t.GetY(); this.z = t.GetZ(); }
  /** Change height. Growing fails, and changes nothing, when something is overhead. */
  setHeight(name) {
    if (name === this.height) return true;
    const { p, c } = this, shape = p.capsule(HEIGHTS[name]);
    if (!c.SetShape(shape, HEIGHTS[name] < HEIGHTS[this.height] ? 1e6 : 0.03, ...p.walkerFilter, p.jolt.GetTempAllocator())) return false;
    c.SetInnerBodyShape(shape); this.height = name; return true;
  }
  place(x, y, z) { const { p, c } = this; p.r.Set(x, y, z); c.SetPosition(p.r); p.v.Set(0, 0, 0); c.SetLinearVelocity(p.v); this.x = x; this.y = y; this.z = z; this.vx = this.vy = this.vz = 0; }
  /** Would a standing person fit here? The character stays where it is. */
  fits(x, y, z) {
    const { p, c } = this, ox = this.x, oy = this.y, oz = this.z, was = this.height;
    p.r.Set(x, y, z); c.SetPosition(p.r);
    const low = p.capsule(HEIGHTS.low), tall = p.capsule(HEIGHTS.stand), a = p.jolt.GetTempAllocator();
    c.SetShape(low, 1e6, ...p.walkerFilter, a);
    const ok = c.SetShape(tall, 0.03, ...p.walkerFilter, a);
    c.SetShape(p.capsule(HEIGHTS[was]), 1e6, ...p.walkerFilter, a);
    p.r.Set(ox, oy, oz); c.SetPosition(p.r); return ok;
  }
  /** Seated people have no body of their own: the seat or vehicle represents them. */
  setActive(on) {
    if (on === this.active) return; this.active = on;
    const { p } = this, id = this.c.GetInnerBodyID();
    if (on) p.bodies.AddBody(id, p.J.EActivation_DontActivate); else p.bodies.RemoveBody(id);
  }
  free() { this.setActive(true); this.c.Release(); this.p.capsules.delete(this); }
}

class Rigid {
  constructor(p, b) { this.p = p; this.b = b; this.id = b.GetID(); this.x = this.y = this.z = this.vx = this.vy = this.vz = 0; this.qx = this.qy = this.qz = 0; this.qw = 1; this.read(); }
  read() {
    const t = this.b.GetPosition(); this.x = t.GetX(); this.y = t.GetY(); this.z = t.GetZ();
    const q = this.b.GetRotation(); this.qx = q.GetX(); this.qy = q.GetY(); this.qz = q.GetZ(); this.qw = q.GetW();
    const v = this.b.GetLinearVelocity(); this.vx = v.GetX(); this.vy = v.GetY(); this.vz = v.GetZ();
  }
  wake() { this.p.bodies.ActivateBody(this.id); }
  push(x, y, z) { this.p.v.Set(x, y, z); this.p.bodies.AddImpulse(this.id, this.p.v); }
}
class Crate extends Rigid { free() { this.p.removeBody(this.b); this.p.crates.delete(this); } }

class Mover extends Rigid {
  move(at, jump) { const { p } = this; p.r.Set(at.x, at.y + at.height / 2 + 0.1, at.z); p.q.Set(0, Math.sin(at.yaw / 2), 0, Math.cos(at.yaw / 2)); if (jump) p.bodies.SetPositionAndRotation(this.id, p.r, p.q, p.J.EActivation_Activate); else p.bodies.MoveKinematic(this.id, p.r, p.q, TICK); p.q.Set(0, 0, 0, 1); }
  free() { this.p.removeBody(this.b); this.p.movers.delete(this); }
}

/** Four-wheeled vehicle on sprung wheels. Its origin is on the ground between the axles, facing +X, like the models. */
class Wheels extends Rigid {
  constructor(p, spec, x, y, z, yaw) {
    const J = p.J, half = (spec.height - spec.clear) / 2, centre = spec.clear + half;
    p.v.Set(spec.length / 2 - 0.05, half, spec.width / 2 - 0.05); const box = new J.BoxShapeSettings(p.v, 0.05); p.v.Set(0, centre, 0);
    const placed = new J.RotatedTranslatedShapeSettings(p.v, p.none, box), shape = placed.Create().Get(); p.v.Set(0, -half * 0.75, 0);
    p.q.Set(0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2));
    super(p, p.body(new J.OffsetCenterOfMassShape(shape, p.v), x, y, z, J.EMotionType_Dynamic, DYNAMIC, s => { massOf(J, s, spec.mass); s.mFriction = 0.4; s.mAngularDamping = 0.25; }));
    const vs = new J.VehicleConstraintSettings(); p.v.Set(1, 0, 0); vs.mForward = p.v; vs.mMaxPitchRollAngle = 1.05; vs.mWheels.clear();
    spec.wheels.forEach(([wx, wz], i) => {
      const w = new J.WheelSettingsWV(), front = i < 2;
      p.v.Set(wx, spec.radius + 0.3, wz); w.mPosition = p.v; p.v.Set(1, 0, 0); w.mWheelForward = p.v;
      w.mSuspensionMinLength = 0.24 - TRAVEL; w.mSuspensionMaxLength = 0.24 + TRAVEL; w.mSuspensionSpring.mFrequency = 1.7; w.mSuspensionSpring.mDamping = DAMPING; w.mRadius = spec.radius; w.mWidth = 0.22;
      w.mMaxSteerAngle = front ? 0.56 : 0; w.mMaxHandBrakeTorque = front ? 0 : 5000; w.mMaxBrakeTorque = 2200; vs.mWheels.push_back(w);
    });
    const cs = new J.WheeledVehicleControllerSettings(); cs.mEngine.mMaxTorque = spec.torque; cs.mTransmission.mClutchStrength = 10; vs.mController = cs; cs.mDifferentials.clear();
    const d = new J.VehicleDifferentialSettings(); d.mLeftWheel = 0; d.mRightWheel = 1; cs.mDifferentials.push_back(d); J.destroy(d);
    this.c = new J.VehicleConstraint(this.b, vs); this.c.AddRef(); this.tester = new J.VehicleCollisionTesterRay(DYNAMIC); this.tester.AddRef(); this.c.SetVehicleCollisionTester(this.tester);
    p.system.AddConstraint(this.c); this.listener = new J.VehicleConstraintStepListener(this.c); p.system.AddStepListener(this.listener);
    this.controller = J.castObject(this.c.GetController(), J.WheeledVehicleController); this.spin = [0, 0, 0, 0]; this.drop = [0, 0, 0, 0]; this.steer = 0; this.contact = 0; this.read();
  }
  drive(throttle, right, brake, hand) { if (throttle || right) this.wake(); this.controller.SetDriverInput(throttle, right, brake, hand); }
  read() {
    super.read(); if (!this.c) return;
    this.contact = 0;
    for (let i = 0; i < 4; i++) { const w = this.c.GetWheel(i); this.spin[i] = w.GetRotationAngle(); this.drop[i] = w.GetSuspensionLength(); if (i === 0) this.steer = w.GetSteerAngle(); this.contact += +w.HasContact(); }
  }
  /** Set the vehicle back on its wheels. */
  right(yaw) { const { p } = this; p.r.Set(this.x, this.y + 0.6, this.z); p.q.Set(0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)); p.v.Set(0, 0, 0); p.bodies.SetPositionRotationAndVelocity(this.id, p.r, p.q, p.v, p.v); p.q.Set(0, 0, 0, 1); this.wake(); }
  free() { const { p } = this; p.system.RemoveStepListener(this.listener); p.system.RemoveConstraint(this.c); this.c.Release(); this.tester.Release(); p.J.destroy(this.listener); p.removeBody(this.b); p.vehicles.delete(this); }
}
export { HEIGHTS, RADIUS, LIMB, DYNAMIC };
