// SPDX-License-Identifier: Apache-2.0
// Operations Mode in the 3D view: which operation goes on, where the camera should be, what it came to and what it cost.
// It shows what the simulation reports (`campaign` in the state) and decides nothing but the picture.
const NEAR = 110; // metres around the place of an operation in which an encounter belongs to it
const STAGE = { approach: 'Crews are on their way', there: 'Crews are there', danger: 'Dangerous encounter', aftermath: 'It is over; the scene is being cleared', over: 'Over' };
export const KIND = { armed_person: 'Armed person in the street', groups: 'Two groups meet', planned_arrest: 'Planned arrest at a home', stronghold: 'A group holds a street', raid: 'A building is taken', three_sided: 'Two groups shoot at each other' };
const many = (n, one, more = one + 's') => `${n} ${n === 1 ? one : more}`;
const known = n => Number.isFinite(n) && n >= 0;
const time = s => s < 90 ? many(s, 'second') : many(Math.round(s / 60), 'minute');

/** What an operation came to, one fact to a line, without those that did not occur. */
export function results(o) {
  return [
    [o.crews, o.specialists, o.services].every(known) ? (o.crews || o.specialists ? `${many(o.crews, 'crew')} and ${many(o.specialists, 'specialist team')} of ${many(o.services, 'service')} were there` : 'No crews arrived') : 'Crew attendance not recorded',
    known(o.danger) ? (o.danger ? `${time(o.danger)} of danger` : 'No dangerous encounter') : 'Duration of danger not recorded',
    known(o.shots) ? (o.shots ? `${many(o.shots, 'shot')}, ${known(o.hits) ? many(o.hits, 'hit') : 'hits not recorded'}` : 'No shot was fired') : 'Shot count not recorded',
    known(o.detained) ? (o.detained ? `${many(o.detained, 'person', 'people')} detained${o.surrendered ? `, ${o.surrendered} of them without force` : ''}` : 'Nobody was detained') : 'Detentions not recorded',
    o.officers_hurt && `${many(o.officers_hurt, 'officer')} hurt`,
    o.others_hurt && `${many(o.others_hurt, 'other person', 'other people')} hurt`,
    o.treated && `${many(o.treated, 'person', 'people')} treated by ambulance crews`,
    o.sheltered && `${many(o.sheltered, 'person', 'people')} pulled out of the line of fire`,
    o.dressed && `${many(o.dressed, 'light wound')} seen to on the spot`,
    o.regrouped && `${many(o.regrouped, 'team')} joined another after losses`,
    (o.vehicles_dented || o.vehicles_out || o.vehicles_lost) && `Vehicles: ${[o.vehicles_dented && `${o.vehicles_dented} dented and still in service`, o.vehicles_out && `${o.vehicles_out} out of service`, o.vehicles_lost && `${o.vehicles_lost} written off`].filter(Boolean).join(', ')}`,
    o.cost && `Cost ${Math.round(o.cost).toLocaleString('en')}`,
    o.deaths && `${many(o.deaths, 'death')}`,
  ].filter(Boolean);
}
/** What people, vehicles and groups carry into the next operation. */
export function condition(c) {
  const services = (c?.services || []).filter(s => s.fit + s.hurt + s.lost > 0).map(s => ({ name: s.name, text: [many(s.fit, 'person', 'people') + ' fit', s.hurt && `${s.hurt} recovering`, s.lost && `${s.lost} lost`, `${many(s.vehicles, 'vehicle')} ready`, s.in_repair && `${s.in_repair} in repair`, s.teams && many(s.teams, 'specialist team')].filter(Boolean).join(', '), worn: s.hurt + s.lost + s.in_repair }));
  const groups = (c?.groups || []).map((g, i) => ({ name: g.name || `Group ${i + 1}`, text: `${g.at_large} of ${g.members} at large, ${many(g.arms, 'weapon')}, ${g.clashes ? many(g.clashes, 'fight') + ' so far' : 'no fight yet'}${g.hurt ? `, ${g.hurt} hurt` : ''}${g.dead ? `, ${g.dead} dead` : ''}` }));
  return { services, groups };
}

export class Operations {
  constructor() { this.now = null; this.shown = null; this.reported = null; }
  /** The state has come in: the present operation, and the one that has just ended, once. */
  receive(campaign) {
    this.campaign = campaign;
    const all = campaign?.operations || [], last = all.at(-1) || null;
    if (!last) this.shown = this.reported = null;
    const began = last && last.stage !== 'over' && last.id !== this.shown;
    this.now = last && last.stage !== 'over' ? last : null;
    if (began) this.shown = last.id;
    const ended = last && last.stage === 'over' && this.reported !== last.id ? last : null;
    if (ended) this.reported = ended.id;
    return { began: began ? last : null, ended };
  }
  /** Encounters of the present operation; before it and after it nothing else distracts the camera. */
  own(encounters) {
    const o = this.now;
    if (!o) return [];
    return (encounters || []).filter(e => (o.building >= 0 && e.building === o.building) || Math.hypot(e.x - o.x, e.y - o.y) < NEAR);
  }
  stage() { const o = this.now; return o ? (STAGE[o.stage === 'approach' && o.crews ? 'there' : o.stage] || 'Operation in progress') : ''; }
}
