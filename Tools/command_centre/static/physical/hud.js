// SPDX-License-Identifier: Apache-2.0
// The player's display: state of the body, the interaction on offer, and what just happened.
import { KEYS } from './player.js';

const SAY = { down: e => (e.out ? 'You are down. Help or a second wind will come.' : 'Knocked down'), treated: () => 'First aid received', second_wind: () => 'Second wind', recovered: () => 'Fully recovered', blocked: () => 'No room to get out', returned: () => 'Back on solid ground' };
const el = (tag, cls, text = '') => Object.assign(document.createElement(tag), { className: cls, textContent: text });
export class Hud {
  constructor(parent = document.body) {
    this.root = el('section', 'hud'); this.root.setAttribute('aria-label', 'Player'); this.bars = {};
    for (const [k, name] of [['hp', 'Health'], ['stamina', 'Stamina']]) { const row = el('div', 'bar ' + k), fill = el('i', ''); row.append(el('span', '', name), el('b', '')); row.lastChild.append(fill); this.root.append(row); this.bars[k] = fill; }
    this.state = el('p', 'state'); this.root.append(this.state); this.prompt = el('p', 'prompt'); this.note = el('p', 'note'); this.note.setAttribute('aria-live', 'polite'); const help = document.createElement('details'); help.className = 'keys'; help.append(el('summary', '', 'Controls')); const list = document.createElement('dl'); for (const [k, v] of KEYS) list.append(el('dt', '', k), el('dd', '', v)); help.append(list);
    this.all = [this.root, this.prompt, this.note, help]; parent.append(...this.all); this.show(false);
  }
  show(on) { for (const e of this.all) e.hidden = !on; }
  update(p, frame) {
    if (!p) return; this.bars.hp.style.width = p.hp + '%'; this.bars.stamina.style.width = p.stamina + '%'; this.bars.hp.dataset.condition = p.condition;
    const v = frame.vehicles.find(v => v.driver === p.id), text = v ? `${Math.round(Math.abs(v.speed) * 3.6)} km/h` : p.limp > 0.15 && p.hp > 0 ? `${p.condition}, limping` : p.condition; if (this.state.textContent !== text) this.state.textContent = text;
    const o = frame.offers[0], ask = o ? `E  ${o.label}` : ''; if (this.prompt.textContent !== ask) this.prompt.textContent = ask;
  }
  /** Events must be read from every frame, not only the drawn ones. */
  hear(events, id) { for (const e of events) if ((e.id === id && SAY[e.type]) || (e.type === 'treated' && e.by === id)) { this.note.textContent = e.type === 'treated' && e.by === id ? 'First aid given' : SAY[e.type](e); clearTimeout(this.timer); this.timer = setTimeout(() => { this.note.textContent = ''; }, 3500); } }
  say(text) { this.note.textContent = text; clearTimeout(this.timer); this.timer = setTimeout(() => { this.note.textContent = ''; }, 6000); }
  free() { for (const e of this.all) e.remove(); }
}
