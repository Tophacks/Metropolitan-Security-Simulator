// SPDX-License-Identifier: Apache-2.0
// The panel beside an engagement: who is there and what each of them does, what happened, and how it ended. When the server was started
// with --sandbox it also stages engagements and moves the clock, second by second, as fast as the picture needs them.
import { TICKS } from './engagement.js';

const SCENARIOS = ['Street', 'Open ground', 'Entrance', 'Indoors', 'Several groups', 'Talking first', 'Rival groups in the city'];
const STATE = { idle: 'standing', alert: 'alert', observe: 'watching', walk: 'walking', run: 'running', crouch: 'crouching', turn: 'turning', seek_shelter: 'going to shelter', hold: 'holding position', pursue: 'pursuing', engage: 'engaging', disengage: 'breaking contact', withdraw: 'withdrawing', reload: 'reloading', surrender: 'surrendered', apprehend: 'making an arrest', injured: 'injured', incapacitated: 'incapacitated', restrained: 'in custody', aid: 'giving first aid', communicate: 'talking', escort: 'leading somebody' };
const FORCE = { none: 'no force', verbal: 'verbal', physical: 'physical restraint', less_lethal: 'less-lethal', lethal: 'lethal', disengage: 'disengagement', medical: 'medical assistance' };
const TASK = { move: 'moving', hold: 'holding', observe: 'observing', search: 'searching', contain: 'containing', communicate: 'talking to them', respond: 'answering danger', pursue: 'pursuing', regroup: 'regrouping', withdraw: 'withdrawing', assist: 'helping the injured', resume_duties: 'back to ordinary duties' };
const ENDING = { surrender: 'They surrendered.', apprehension: 'They were arrested.', withdrawal: 'The opponents got away.', disengagement: 'The officers broke it off.', incapacitation: 'Nobody was left to fight.', negotiated: 'They gave up after being talked to.', lost_contact: 'Contact was lost.', none: 'It is over.' };
const el = (tag, more = {}, ...inside) => { const o = Object.assign(document.createElement(tag), more); o.append(...inside); return o; };
const clock = t => `${Math.floor(t / TICKS / 60)}:${String(Math.floor(t / TICKS) % 60).padStart(2, '0')}`;

export class EngagementPanel {
  /** `view` is the EngagementView; `api` has get and post; `clear` tells the observer that the clock was moved. */
  constructor(view, api, onClash = () => {}) {
    this.onClash = onClash;
    Object.assign(this, { view, api, sandbox: false, rate: 1, asking: false, drawn: 0, ends: new Map() });
    this.root = el('section', { id: 'engagement', hidden: true }); this.root.setAttribute('aria-label', 'Engagement');
    this.head = el('p', { id: 'eng-head' }); this.people = el('div', { id: 'eng-people' }); this.log = el('ol', { id: 'eng-log' }); this.end = el('div', { id: 'eng-end' });
    this.floor = el('select', { onchange: e => { view.floorWish = e.target.value === '' ? null : +e.target.value; } }, el('option', { value: '', textContent: 'automatic' }), ...[0, 1, 2, 3].map(n => el('option', { value: n, textContent: n ? 'floor ' + n : 'ground floor' })));
    const near = el('input', { type: 'checkbox', onchange: e => { view.near = e.target.checked; } }), rings = el('input', { type: 'checkbox', checked: true, onchange: e => { view.rings = e.target.checked; } });
    this.root.append(this.controls(), this.head, this.people, el('p', { id: 'eng-look' }, el('label', {}, 'Show ', this.floor), el('label', {}, rings, ' Mark sides'), el('label', {}, near, ' Whole walls')), this.end, this.log); document.body.append(this.root);
  }
  controls() {
    const number = (name, value, max) => this[name] = el('input', { type: 'number', min: name === 'bystanders' || name === 'seed' ? 0 : 1, max, value });
    this.scenario = el('select', { onchange: () => { const city = this.scenario.value === '6'; this.officersName.textContent = city ? 'First group ' : 'Officers '; this.opponentsName.textContent = city ? 'Second group ' : 'Opponents '; this.bystandersName.textContent = city ? 'Guns in ten ' : 'Bystanders '; this.rates.hidden = city; } }, ...SCENARIOS.map((s, i) => el('option', { value: i, textContent: s })));
    this.rates = el('div', {}); this.rates.setAttribute('role', 'group'); this.rates.setAttribute('aria-label', 'Speed of the picture');
    for (const [r, t] of [[0, 'Pause'], [0.25, '¼×'], [0.5, '½×'], [1, '1×'], [2, '2×'], [4, '4×']]) this.rates.append(el('button', { textContent: t, value: r, onclick: () => this.pace(r) }));
    this.form = el('form', { id: 'eng-form', hidden: true, onsubmit: e => { e.preventDefault(); this.stage(); } },
      el('label', {}, 'Scenario ', this.scenario), el('label', {}, this.officersName = el('span', { textContent: 'Officers ' }), number('officers', 6, 16)), el('label', {}, this.opponentsName = el('span', { textContent: 'Opponents ' }), number('opponents', 4, 16)), el('label', {}, this.bystandersName = el('span', { textContent: 'Bystanders ' }), number('bystanders', 3, 16)), el('label', {}, 'Seed ', number('seed', 1, 999999)),
      el('button', { textContent: 'Start' }), el('button', { type: 'button', textContent: 'Next seed', onclick: () => { this.seed.value = +this.seed.value + 1; this.stage(); } }), this.rates);
    this.pace(1);
    return this.form;
  }
  pace(r) { this.rate = r; for (const b of this.rates.children) b.setAttribute('aria-pressed', String(+b.value === r)); }
  async stage(wish = {}) {
    for (const [k, v] of Object.entries(wish)) this[k].value = v;
    this.asking = true;
    try {
      const d = await this.api.post('/api/engagement/stage', Object.fromEntries(['scenario', 'officers', 'opponents', 'bystanders', 'seed'].map(k => [k, Math.round(+this[k].value)])));
      if (!d || d.error) { this.head.textContent = d?.error || 'It could not be staged.'; return null; }
      if (d.clash) { this.current = undefined; this.view.clear(); this.onClash(); return d; }
      this.view.clear(); this.view.receive([d]); this.view.focus = d.id; this.current = d.id; this.over = false; this.ends.clear(); return d;
    } catch (e) { this.head.textContent = e.message; return null; } finally { this.asking = false; }
  }
  /** The clock moves when the picture has nearly caught up with what is known. */
  async drive() {
    if (!this.sandbox || this.asking || this.current === undefined || this.over || this.rate === 0 || this.view.waiting(this.current) > Math.max(1, this.rate * 0.8)) return;
    this.asking = true;
    try { const d = await this.api.post('/api/engagement/step', { id: this.current, seconds: 1 }); if (d && !d.error) { this.view.receive([d]); this.over = d.over; } } catch { /* asked again */ } finally { this.asking = false; }
  }
  /** In words what somebody does, holds and how they are. */
  row(a) {
    const p = a.p, name = p.name || `${{ officers: 'Officer', opponents: 'Opponent', bystanders: 'Bystander' }[p.side]} ${p.id + 1}`, bar = (v, k) => { const m = el('meter', { min: 0, max: 1, value: v, title: `${k} ${Math.round(v * 100)}%` }); m.setAttribute('aria-label', k); m.className = k; return m; };
    const hold = p.tool === 'firearm' ? `gun ${p.loaded}+${p.spare}` : p.tool === 'device' ? `device ${p.charges}` : '', o = el('button', { className: `${p.side}${p.gone ? ' gone' : ''}`, onclick: () => { this.view.chosen = this.view.chosen === p.id ? null : p.id; } },
      el('b', { textContent: name }), el('span', { textContent: p.gone ? 'has left' : `${STATE[p.state]}${p.covered ? ', sheltered' : ''}`, title: `${STATE[p.state]}; force: ${FORCE[p.force]}` }), el('i', { textContent: hold }), bar(p.health, 'health'), bar(p.stamina, 'stamina'), bar(p.stress, 'stress'));
    o.setAttribute('aria-pressed', String(this.view.chosen === p.id)); return o;
  }
  async finish(e) {
    if (this.ends.has(e.id)) return; this.ends.set(e.id, null);
    const d = await this.api.get('/api/engagement?id=' + e.id).catch(() => null); if (d) this.ends.set(e.id, d);
  }
  frame(show) {
    this.drive(); this.root.hidden = !show; this.form.hidden = !this.sandbox;
    if (!show || performance.now() - this.drawn < 250) return; this.drawn = performance.now();
    const e = this.view.all.get(this.view.focus);
    if (!e) { if (!this.asking) { this.head.textContent = this.sandbox ? 'Choose who meets where, and start.' : 'No engagement near here. This camera waits for the next one.'; this.people.replaceChildren(); this.log.replaceChildren(); this.end.replaceChildren(); } return; }
    const shown = e.view >= e.data.tick - 0.5 && e.data.over, groups = e.data.groups.filter(g => g.side === 'officers' && g.leader >= 0);
    this.head.textContent = `${clock(e.view)}  ${shown ? ENDING[e.data.ending] : groups.map(g => `${groups.length > 1 ? 'Team ' + (groups.indexOf(g) + 1) + ': ' : 'Officers are '}${TASK[g.task]}, ${g.formation === 'independent' ? 'each on their own' : g.formation}`).join('; ')}`;
    const held = document.activeElement?.closest?.('#eng-people') ? [...this.people.children].indexOf(document.activeElement) : -1, list = [...e.people.values()].sort((a, b) => ['officers', 'opponents', 'bystanders'].indexOf(a.p.side) - ['officers', 'opponents', 'bystanders'].indexOf(b.p.side) || a.p.id - b.p.id);
    this.people.replaceChildren(...list.map(a => this.row(a))); if (held >= 0) this.people.children[held]?.focus();
    const who = id => { const a = e.people.get(id); return a ? a.p.name || `${{ officers: 'Officer', opponents: 'Opponent', bystanders: 'Bystander' }[a.p.side]} ${id + 1}` : 'somebody'; };
    const TEXT = { call: c => `${who(c.who)} calls out`, order: c => `${who(c.who)}: ${TASK[c.note] || c.note}`, draw: c => `${who(c.who)} draws ${c.note === 'firearm' ? 'a firearm' : 'a device'}`, holster: c => `${who(c.who)} puts it away`, device: c => `${who(c.who)} uses a device on ${who(c.target)}${c.effect ? '' : ', without effect'}`, hit: c => `${who(c.target ?? c.who)} is hit`, fall: c => `${who(c.who)} goes down`, reload: c => `${who(c.who)} reloads`, give_up: c => `${who(c.who)} gives up`, grapple: c => `${who(c.who)} takes hold of ${who(c.target)}`, restrained: c => `${who(c.who)} arrests ${who(c.target)}`, aid: c => `${who(c.who)} helps ${who(c.target)}`, reinforced: () => 'More people arrive', formation: c => `The group forms ${c.note === 'independent' ? 'no order, each on their own' : 'a ' + c.note + (/(line|column|perimeter)/.test(c.note) ? '' : ' group')}`, leader: c => `${who(c.who)} takes the lead`, left: c => `${who(c.who)} leaves`, over: c => ENDING[c.note] };
    this.log.replaceChildren(...this.view.log.filter(c => c.e === e.id && TEXT[c.kind]).slice(-9).map(c => el('li', { textContent: `${clock(c.t)}  ${TEXT[c.kind](c)}` })));
    if (!shown) { this.end.replaceChildren(); return; }
    this.finish(e); const d = this.ends.get(e.id); if (!d?.records) return;
    const used = d.records.filter(r => ['physical', 'less_lethal', 'lethal'].includes(r.force));
    this.end.replaceChildren(el('h2', { textContent: 'For review' }), el('p', { textContent: `${clock(d.tick)} minutes, ${d.shots} shots, ${d.reinforced} arrived later, ${used.length} uses of force on record.` }), el('ul', {}, ...used.slice(-6).map(r => el('li', { textContent: `${clock(r.t)} ${who(r.who)}: ${FORCE[r.force]} on ${who(r.target)} at ${r.distance} m, took the danger for ${Math.round(r.believed * 100)}%, ${r.hits} of ${r.uses} reached them${r.outcome ? '. ' + r.outcome : ''}` }))));
  }
}
