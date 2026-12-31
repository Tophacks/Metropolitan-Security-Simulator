// SPDX-License-Identifier: Apache-2.0
// Shows what the simulation has issued to each officer, and what happens to them. This module decides nothing: health, equipment, contacts
// and outcomes arrive from the core, and only their picture and sound are made here.
import * as T from './vendor/three.min.js';
import { LONG, measure } from './grip.js';

/** Uniforms by the name the core uses. "patrol" is left to the vehicle, so that every service keeps its own dress. */
export const UNIFORM = { plain: 'investigative_agent', traffic: 'traffic_officer', response: 'response_officer', public_order: 'public_order_officer', canine: 'canine_officer', flight: 'flight_officer', marine: 'marine_officer', hazard: 'hazard_officer', rescue: 'rescue_officer', forensic: 'forensic_officer', medic: 'tactical_medic', technical: 'technical_officer' };
const HIDES = { body_armour: 'vest', specialist_armour: 'vest', protective_helmet: 'headwear' };
/** Too small to be made out from further away than a few car lengths. */
const SMALL = new Set(['radio', 'body_camera', 'restraints', 'flashlight', 'eye_protection', 'binoculars', 'irritant_spray', 'conducted_energy_device', 'baton', 'communication_headset', 'trauma_kit', 'helmet_optic']), CLOSE = 24;
const SHOWN = 45; // real seconds a contact stays visible on the people involved

export function equipment({ scene, camera, model, get, figure, state, detail, speed, ground = () => 0.1 }) {
  // --- crews ------------------------------------------------------------------------------------------------------------------------------
  const crews = new Map(), waiting = new Set(), recent = new Map(); // unit -> { at, officers }; person -> { until, encounter, unit }
  function crew(unit) {
    const c = crews.get(unit), now = performance.now();
    if ((!c || now - c.at > 4000) && !waiting.has(unit)) {
      waiting.add(unit);
      get('/api/detail?kind=crew&id=' + unit).then(d => {
        const officers = d.officers || [];
        // Somebody hurt a moment ago has left the roster but is still at the scene, being looked after.
        for (const o of c?.officers || []) if (recent.get(o.id)?.until > now && !officers.some(x => x.id === o.id)) officers.push({ ...o, health: Math.min(o.health, 1 - recent.get(o.id).encounter.harm) });
        crews.set(unit, { at: performance.now(), officers });
      }).catch(() => {}).finally(() => waiting.delete(unit));
    }
    return c ? c.officers : [];
  }
  const down = (o, now) => recent.get(o.id)?.until > now && recent.get(o.id).encounter.harm > 0.3;
  /** Which movement fits what this officer carries and what has happened to the crew. */
  function stance(o, officers, position) {
    const now = performance.now();
    if (down(o, now)) return 'hurt';
    const patient = officers.find(p => p !== o && down(p, now));
    if (patient && officers.find(p => p !== patient) === o) return 'treat';
    const held = o.equipment.filter(e => e.state === 'carried').map(e => e.category);
    if (held.includes('protective_shield')) return 'shield';
    if (held.some(c => LONG.has(c))) return [...recent.values()].some(r => r.until > now && officers.some(p => p.unit === r.unit)) ? 'aim' : 'ready';
    if (held.includes('conducted_energy_device')) return 'present';
    if (held.includes('medical_kit')) return position ? 'idle' : 'treat';
    return position ? 'radio' : 'idle';
  }

  // --- wearing and holding ----------------------------------------------------------------------------------------------------------------
  /** Attach an officer's items to the figure's sockets. Called every frame; work is done only when something has changed. */
  function dress(figure, officer, id) {
    // The fire helmet already belongs to that uniform.
    const list = officer.equipment.filter(e => e.asset && e.socket !== 'ground' && !(id === 'firefighter' && e.category === 'protective_helmet')), key = list.map(e => e.asset + e.socket).join();
    if (figure.kit === key) return;
    figure.kit = key;
    const worn = figure.worn ||= new Map(), hidden = new Set(list.map(e => HIDES[e.category]));
    figure.object.traverse(o => { if (o.name === 'vest' || o.name === 'headwear') o.visible = !hidden.has(o.name); });
    figure.hidden = hidden; if (figure.near) figure.near.shown = null; // the detailed model hides the same clothes
    for (const [k, o] of worn) if (!list.some(e => e.asset + e.socket === k)) { o.removeFromParent(); worn.delete(k); }
    for (const e of list) {
      const k = e.asset + e.socket;
      if (worn.has(k)) continue;
      const holder = new T.Group(); holder.userData = { category: e.category, socket: e.socket }; worn.set(k, holder);
      figure.object.getObjectByName('SOCKET_' + e.socket)?.add(holder);
      const small = SMALL.has(e.category), put = (m, far) => { m.traverse(o => { if (o.isMesh) o.castShadow = !small; }); m.visible = far === !!figure.far; m.userData.far = far; holder.add(m); };
      model(e.asset, detail()).then(g => { const m = g.scene.clone(); if (LONG.has(e.category)) measure(holder, m); put(m, false); }).catch(() => worn.delete(k));
      if (!small) model(e.asset, 2).then(g => put(g.scene.clone(), true)).catch(() => {});
    }
  }

  /** The coarse shape of what somebody carries from further away, and nothing of the small things. */
  function fit(figure, distance) {
    const far = distance > CLOSE * (figure.far ? 0.9 : 1.1);
    if (far === !!figure.far) return;
    figure.far = far;
    for (const h of figure.worn?.values() || []) for (const m of h.children) m.visible = m.userData.far === far;
  }

  // --- contacts ---------------------------------------------------------------------------------------------------------------------------
  let seen = null;
  const effects = [], caption = document.createElement('div');
  caption.id = 'caption'; caption.setAttribute('aria-live', 'polite'); document.body.append(caption);
  function watch() {
    const S = state(), list = S.establishment?.encounters || [];
    const last = list.length ? list.at(-1).seq : -1;
    if (seen === null || last < seen) { seen = last; return; }
    for (const e of list) if (e.seq > seen) {
      seen = e.seq;
      recent.set(e.person, { until: performance.now() + SHOWN * 1000, encounter: e, unit: e.unit });
      // While the clock runs fast, contacts would flicker past; only what has just happened is staged.
      if (S.now - e.t < 60 + speed() * 4 && Math.hypot(e.x - camera.position.x, e.y - camera.position.z) < 320 && !(S.public_safety && e.tool !== 'none')) show(e); // encounter.js plays those from their recorded moments
    }
  }
  const TINT = { conducted_energy_device: 0x9fd0ff, irritant_spray: 0xd9c9a0, service_pistol: 0xffd9a0 };
  function show(e) {
    const who = figure(e.person)?.object.position, at = new T.Vector3(who?.x ?? e.x, (who ? who.y : ground(e.x, e.y)) + 1.25, who?.z ?? e.y), colour = TINT[e.tool] || (/(rifle|carbine|shotgun)/.test(e.tool) ? 0xffd9a0 : 0xe8e8e8);
    const add = (geo, opacity, grow, life, rise = 0) => { const m = new T.Mesh(geo, new T.MeshBasicMaterial({ color: colour, transparent: true, opacity, depthWrite: false, side: T.DoubleSide })); m.position.copy(at); scene.add(m); effects.push({ m, opacity, grow, life, rise, t: 0 }); };
    if (e.tool === 'irritant_spray') for (let i = 0; i < 4; i++) { add(new T.SphereGeometry(0.30, 10, 8), 0.22, 2.2 + i, 2.6, 0.15); effects.at(-1).m.position.x += 0.4 * i; }
    else add(new T.SphereGeometry(0.10, 10, 8), 0.9, 7, 0.22);
    if (e.absorbed > 0.02) add(new T.RingGeometry(0.28, 0.34, 28), 0.8, 2.6, 0.5); // protection took part of it
    caption.textContent = e.text; caption.className = 'on';
    clearTimeout(caption.timer); caption.timer = setTimeout(() => { caption.className = ''; }, 7000);
    sound(e.tool, at, e.absorbed > 0.02, e.treated);
  }
  function frame(dt) {
    for (let i = effects.length - 1; i >= 0; i--) {
      const f = effects[i]; f.t += dt; const u = f.t / f.life;
      if (u >= 1) { scene.remove(f.m); f.m.geometry.dispose(); f.m.material.dispose(); effects.splice(i, 1); continue; }
      f.m.scale.setScalar(1 + f.grow * u); f.m.material.opacity = f.opacity * (1 - u); f.m.position.y += f.rise * dt; f.m.lookAt(camera.position);
    }
  }

  // --- sound: made from noise and tones here, no recordings ---------------------------------------------------------------------------------
  let audio = null;
  function toggleSound() { if (audio) { audio.close(); audio = null; } else audio = new AudioContext(); return !!audio; }
  function sound(tool, at, protectedHit, treated) {
    if (!audio) return;
    const d = camera.position.distanceTo(at), side = new T.Vector3(1, 0, 0).applyQuaternion(camera.quaternion).dot(at.clone().sub(camera.position).normalize());
    const out = audio.createGain(), pan = audio.createStereoPanner(); out.gain.value = Math.min(0.5, 6 / (6 + d)); pan.pan.value = side * 0.8; out.connect(pan).connect(audio.destination);
    const noise = (start, length, frequency, q, level) => {
      const b = audio.createBuffer(1, Math.ceil(audio.sampleRate * length), audio.sampleRate), x = b.getChannelData(0);
      for (let i = 0; i < x.length; i++) x[i] = (Math.random() * 2 - 1) * (1 - i / x.length) ** 2;
      const n = audio.createBufferSource(), f = audio.createBiquadFilter(), v = audio.createGain(); n.buffer = b; f.type = 'bandpass'; f.frequency.value = frequency; f.Q.value = q; v.gain.value = level; n.connect(f).connect(v).connect(out); n.start(audio.currentTime + start);
    };
    const tone = (start, length, frequency, level) => { const o = audio.createOscillator(), v = audio.createGain(), t = audio.currentTime + start; o.frequency.value = frequency; v.gain.setValueAtTime(level, t); v.gain.exponentialRampToValueAtTime(0.001, t + length); o.connect(v).connect(out); o.start(t); o.stop(t + length); };
    if (tool === 'holster') return noise(0, 0.07, 1500, 1.2, 0.25);
    if (tool === 'reload') { noise(0, 0.05, 2300, 3, 0.35); noise(0.9, 0.05, 1900, 3, 0.35); noise(1.4, 0.06, 2700, 4, 0.4); return; }
    if (tool === 'conducted_energy_device') for (let i = 0; i < 12; i++) noise(i * 0.05, 0.03, 2600, 3, 0.7);
    else if (tool === 'irritant_spray') noise(0, 0.9, 5200, 0.8, 0.5);
    else if (/(pistol|rifle|carbine|shotgun)/.test(tool)) { noise(0, 0.28, 420, 0.5, 1.6); noise(0, 0.05, 1800, 0.7, 1.0); }
    else { noise(0, 0.12, 180, 1, 1.4); tone(0, 0.12, 90, 0.7); }
    if (protectedHit) tone(0.03, 0.16, 240, 0.4);
    if (treated) { tone(0.9, 0.12, 880, 0.12); tone(1.1, 0.12, 1175, 0.12); } // radio chirp: help is on the way
  }
  return { sound: (tool, at) => sound(tool, at, false, false), crew, stance, dress, fit, watch, frame, toggleSound, audio: () => audio, show, known: id => { for (const c of crews.values()) for (const o of c.officers) if (o.id === id) return o; return null; } };
}
