// SPDX-License-Identifier: Apache-2.0
// Command Mode: which teams go, which wait, and what they are to achieve. The people in the teams decide everything else for
// themselves. The panel shows what the simulation reports and sends orders; the simulation may refuse them and says why.
const many = (n, one, more = one + 's') => `${n} ${n === 1 ? one : more}`;
export const money = v => Math.round(v).toLocaleString('en');
export const TEAMS = { response: 'Response team', patrol: 'Patrol crew', medical: 'Medical team', rescue: 'Rescue team', technical: 'Technical team', negotiation: 'Negotiators' };
const KINDS = ['patrol', 'response', 'medical', 'rescue', 'technical', 'negotiation']; // as the simulation numbers them
export const WILL = { press: ['Press forward', 1], hold: ['Hold positions', 2], withdraw: ['Pull back', 3], free: ['Let them judge', 0] };
const STAGE = { planning: 'Choose who goes', staging: 'Teams gather at a distance', fight: 'The teams are engaged', secured: 'It is decided; the place is being secured', over: 'Over' };
const DOES = { station: 'at the station', patrolling: 'on patrol', returning: 'on the way back', responding: 'on the way', on_scene: 'there' };

/** Who is in command of the present operation, and what can be ordered now. */
export function commands(campaign) {
  const e = campaign?.engagement, mine = !!e && campaign.settings.control > 0 && !e.delegated;
  return { shown: !!e && campaign.settings.control > 0, mine, open: mine && e.reported && ['planning', 'staging', 'fight'].includes(e.stage) };
}
/** Free teams of each kind, the nearest first, and what one costs. */
export function supply(campaign) {
  return Object.keys(TEAMS).map(kind => {
    const free = campaign.ready.filter(t => t.kind === kind && !t.sent).sort((a, b) => (a.away ?? 0) - (b.away ?? 0));
    return { kind, number: KINDS.indexOf(kind), name: TEAMS[kind], free, cost: free[0]?.cost ?? 0, can: free.length > 0 && free[0].cost <= campaign.funds };
  });
}
/** Those who have been sent, with what each of them is doing. */
export const sent = campaign => campaign.ready.filter(t => t.sent).map(t => ({ ...t, name: t.callsign, what: TEAMS[t.kind], does: t.pulled ? 'called back' : t.reserve && t.status === 'on_scene' ? 'in reserve' : DOES[t.status] || t.status }));
/** The state of a team before it goes, in a few words. */
export function fitness(t) {
  const worn = [t.kit < 0.5 && 'short of supplies', t.fatigue > 0.6 && 'tired', t.condition < 0.5 && 'worn vehicle'].filter(Boolean);
  return worn.length ? worn.join(', ') : 'ready';
}

const element = (tag, text, more = {}) => Object.assign(document.createElement(tag), { textContent: text }, more);
export class Command {
  constructor(box, post) { this.box = box; this.post = post; this.key = ''; this.waits = false; this.said = ''; this.reserve = false; }
  async order(type, body) {
    if (this.waits) return;
    this.waits = true;
    const reply = await this.post('/api/command', { type, ...body }).catch(() => ({ error: 'the game does not answer' }));
    this.waits = false; this.said = reply.error ? `Not done: ${reply.error}.` : ''; this.key = '';
    this.after?.();
  }
  receive(campaign) {
    const c = commands(campaign), e = campaign?.engagement;
    this.box.hidden = !c.shown || e.stage === 'over';
    if (this.box.hidden) return;
    const list = sent(campaign), stock = supply(campaign);
    const key = JSON.stringify([c, e.stage, e.will, Math.round(campaign.funds), e.cost, list.map(t => [t.unit, t.does]), stock.map(s => [s.free.length, s.can]), e.sides.map(s => [s.able, s.down]), this.said, this.reserve]);
    if (key === this.key) return;
    this.key = key;
    const was = document.activeElement?.dataset?.key, open = this.box.querySelector('details')?.open, button = (text, name, onclick, more = {}) => { const b = element('button', text, { type: 'button', onclick, ...more }); b.dataset.key = name; return b; };
    const head = [element('h2', c.mine ? 'You command' : 'The commanders decide'), element('p', e.reported ? STAGE[e.stage] : 'The call is coming in', { className: 'soft' }), element('p', `Funds ${money(campaign.funds)}, this operation ${money(e.cost)}`, { className: 'sums' })];
    const body = [];
    if (e.fighting) body.push(element('p', e.sides.map(s => `${s.name[0].toUpperCase()}${s.name.slice(1)}: ${s.able} able${s.down ? `, ${s.down} down` : ''}`).join('. ') + '.'));
    if (c.open) {
      const will = element('div', '', { className: 'choices' }); will.setAttribute('role', 'group'); will.setAttribute('aria-label', 'What they are to do');
      for (const [k, [name, n]] of Object.entries(WILL)) { const b = button(name, 'will' + n, () => this.order('operations_order', { a: n })); b.setAttribute('aria-pressed', String(e.will === k)); will.append(b); }
      const send = element('div', '', { className: 'supply' });
      for (const s of stock) { const b = button(s.name, 'ask' + s.kind, () => this.order('operations_request', { a: s.number, b: this.reserve ? 1 : 0 }), { disabled: !s.can }); b.append(' ', element('small', s.free.length ? `${s.free.length} free, ${money(s.cost)}` : 'none free')); send.append(b); }
      const keep = element('label', ''), box = element('input', '', { type: 'checkbox', checked: this.reserve, onchange: ev => { this.reserve = ev.target.checked; } }); box.dataset.key = 'keep'; keep.append(box, ' Keep them in reserve');
      body.push(element('h3', 'Send the nearest'), send, keep, element('h3', 'What they are to do'), will);
    }
    const teams = document.createElement('ul');
    for (const t of list) {
      const li = document.createElement('li'); li.append(element('span', `${t.name}: ${t.what.toLowerCase()} of ${t.people}, ${t.does}`));
      if (c.open && t.reserve && !t.pulled) li.append(button('Use', 'use' + t.unit, () => this.order('operations_deploy', { a: t.unit, b: 3 })));
      if (c.open && !t.pulled) li.append(button('Call back', 'back' + t.unit, () => this.order('operations_deploy', { a: t.unit, b: 2 })));
      teams.append(li);
    }
    body.push(element('h3', list.length ? `${many(list.length, 'team')} sent` : 'Nobody has been sent yet'), teams);
    if (c.open) {
      const more = document.createElement('details'), all = document.createElement('ul'); more.open = !!open;
      for (const t of stock.flatMap(s => s.free.slice(0, 3))) { const li = document.createElement('li'); li.append(element('span', `${t.callsign}: ${TEAMS[t.kind].toLowerCase()} of ${t.people}, ${(t.away / 1000).toFixed(1)} km, ${fitness(t)}`), button('Send', 'send' + t.unit, () => this.order('operations_deploy', { a: t.unit, b: this.reserve ? 1 : 0 }), { disabled: t.cost > campaign.funds })); all.append(li); }
      more.append(element('summary', 'Choose particular teams'), all); body.push(more);
    }
    const hand = c.mine ? button('Leave it to the commanders', 'leave', () => this.order('operations_order', { a: 4 })) : button('Take command', 'take', () => this.order('operations_order', { a: 5 }));
    if (e.reported && ['planning', 'staging', 'fight'].includes(e.stage)) body.push(hand);
    this.box.replaceChildren(...head, ...(this.said ? [element('p', this.said, { className: 'bad' })] : []), ...body);
    if (was) this.box.querySelector(`[data-key="${was}"]`)?.focus();
  }
}
