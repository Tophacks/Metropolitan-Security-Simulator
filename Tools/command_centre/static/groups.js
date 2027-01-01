// SPDX-License-Identifier: Apache-2.0
// Groups of vehicles that a player commands directly, in Operations Mode only. The simulation keeps the groups, decides who can go, sends
// somebody else for those who cannot, and says why not; this shows what it says.
export const ORDERS = { respond: 1, patrol: 2, recall: 3, stage: 4 };
const words = s => String(s || '').replaceAll('_', ' ');

/** The vehicles among what is chosen on the screen: the vehicle itself, or that of the crew of a chosen officer. */
export function vehiclesOf(items, units) {
  const out = new Set(); for (const i of items) { const u = i.unit >= 0 ? units.find(u => u.id === i.unit) : null; if (u) out.add(u.vehicle_id); } return [...out];
}
/** What one member is doing, in a few words. */
export function doing(v, units, order) {
  const u = v.unit >= 0 && units.find(u => u.id === v.unit); if (v.cannot && !v.later) return v.cannot; if (!u) return 'nobody is on duty with it';
  const does = { station: 'at the station', patrolling: u.task === 'watch' ? 'watching from above' : order === 'stage' ? 'standing by, or on the way there' : 'on patrol', returning: 'on the way back', responding: 'on the way to an incident', on_scene: 'working at a scene', transporting: 'taking somebody along' }[u.status] || words(u.status);
  return v.later ? `${does}; comes when that is done` : does;
}
/** Groups with somebody in them, as the panel lists them. */
export const formed = tasking => (tasking?.groups || []).map((g, n) => ({ ...g, n })).filter(g => g.vehicles.length);

const element = (tag, text = '', more = {}) => Object.assign(document.createElement(tag), { textContent: text }, more);
export class Groups {
  constructor(box, post, chosen) { this.box = box; this.post = post; this.chosen = chosen; this.key = ''; this.said = ''; this.open = 0; }
  async order(type, body) {
    const r = await this.post('/api/command', { type, ...body }).catch(() => ({ error: 'the game does not answer' }));
    this.said = r.error ? `Not done: ${r.error}.` : ''; this.key = ''; this.after?.(); return !r.error;
  }
  async add(n, vehicles) { for (const v of vehicles) if (!await this.order('group_member', { a: n, b: v })) return; this.open = n; }
  receive(S) {
    const list = formed(S.tasking), picked = S.campaign && S.tasking ? vehiclesOf(this.chosen(), S.units) : []; this.box.hidden = !list.length && !picked.length; if (this.box.hidden) return;
    const key = JSON.stringify([list, picked, list.map(g => g.vehicles.map(v => doing(v, S.units, g.order))), S.incidents.map(i => [i.id, i.label]), this.said]); if (key === this.key || this.box.contains(document.activeElement) && document.activeElement.tagName === 'SELECT') return; this.key = key;
    const button = (text, f, title = '') => element('button', text, { type: 'button', title, onclick: e => { e.target.blur(); f(); } }), body = [element('h2', 'Groups')];
    if (picked.length) {
      const row = element('div', '', { className: 'does' }); for (let n = 0; n < 4; n++) row.append(button(`To group ${n + 1}`, () => this.add(n, picked)));
      body.push(element('p', `${picked.length === 1 ? 'The chosen vehicle' : `${picked.length} chosen vehicles`}:`, { className: 'soft' }), row);
    }
    for (const g of list) {
      const ul = element('ul'); for (const v of g.vehicles) { const li = element('li'); li.append(element('span', `${v.callsign}, ${words(v.kind)}: ${doing(v, S.units, g.order)}`), button('Remove', () => this.order('group_member', { a: g.n, b: v.id, c: 1 }))); ul.append(li); }
      const where = element('select'); where.setAttribute('aria-label', `Incident for group ${g.n + 1}`); where.append(element('option', 'Send to…', { value: '' }), ...S.incidents.map(i => element('option', i.label, { value: i.id }))); where.onchange = () => { const c = +where.value; where.blur(); if (where.value !== '') this.order('group_task', { a: g.n, b: ORDERS.respond, c }); };
      const near = element('select'); near.setAttribute('aria-label', `Incident for group ${g.n + 1} to wait near`); near.append(element('option', 'Wait near…', { value: '' }), ...S.incidents.map(i => element('option', i.label, { value: i.id }))); near.onchange = () => { const c = +near.value, chosen = near.value !== ''; near.blur(); if (chosen) this.order('group_task', { a: g.n, b: ORDERS.stage, c }); };
      const area = element('select'); area.setAttribute('aria-label', `District for group ${g.n + 1}`); area.append(element('option', 'Patrol in…', { value: '' }), ...S.districts.map(d => element('option', d.name, { value: d.id }))); area.onchange = () => { const c = +area.value; area.blur(); if (area.value !== '') this.order('group_task', { a: g.n, b: ORDERS.patrol, c }); };
      const does = element('div', '', { className: 'does' }); does.append(where, near, area, button('Call back', () => this.order('group_task', { a: g.n, b: ORDERS.recall })), button('Dissolve', () => this.order('group_member', { a: g.n })));
      body.push(element('h3', `Group ${g.n + 1}${g.order !== 'none' ? `: ${({ respond: 'sent to an incident', patrol: 'on patrol', recall: 'called back', stage: 'waiting near an incident' })[g.order]}` : ''}`), ul, does);
    }
    if (this.said) body.push(element('p', this.said, { className: 'bad' })); this.box.replaceChildren(...body);
  }
}
