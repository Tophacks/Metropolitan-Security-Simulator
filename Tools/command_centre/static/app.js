// SPDX-License-Identifier: Apache-2.0
// Strategic dashboard. All state lives in the simulation; this page draws it and sends the Director's decisions as commands.
import { institution } from './institution.js';
import { briefing, ministerPolicies } from './briefing.js';
import { words as told } from './encounter-words.js';
const $ = id => document.getElementById(id);
const h = (tag, props = {}, ...kids) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (k === 'style' || k === 'class') e.setAttribute(k, v);
    else if (k in e && typeof v !== 'string') e[k] = v;
    else e.setAttribute(k, v);
  }
  e.append(...kids.flat().filter(x => x !== null && x !== undefined && x !== false));
  return e;
};
const words = s => { const t = String(s).replaceAll('_', ' '); return t && t[0].toUpperCase() + t.slice(1); };
const money = v => { const a = Math.abs(v); return (v < 0 ? '−' : '') + '$' + (a >= 1e6 ? (a / 1e6).toFixed(a >= 1e8 ? 0 : 1) + 'M' : a >= 1e3 ? Math.round(a / 1e3) + 'k' : Math.round(a)); };
const pct = v => Math.round(v * 100) + '%';
const css = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
const get = async url => (await fetch(url)).json();

let notice;
function say(text) {
  $('notice').textContent = text; $('notice').hidden = false;
  clearTimeout(notice); notice = setTimeout(() => { $('notice').hidden = true; }, 4500);
}
async function post(url, body) {
  try {
    const response = await fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
    const r = await response.json();
    if (!response.ok && !r.error) r.error = 'The server rejected the request.';
    if (r.error) say('Not done: ' + r.error);
    return r;
  } catch {
    const error = 'The server did not confirm the request. Check the current city state before retrying.';
    say(error);
    return { error };
  }
}
async function order(type, fields, done) {
  const r = await post('/api/command', { type, ...fields });
  if (!r.error && done) say(done);
  await poll(true);
  return !r.error;
}

let map, S, previous, received = 0, interval = 500, tab = 'briefing', agency = null, selected = null;
const hms = t => [t / 3600 % 24, t / 60 % 60, t % 60].map(v => String(Math.floor(v)).padStart(2, '0')).join(':');
/** Scenes and searches that crews run themselves. They go on after the incident is over, and there is nothing to order here. */
function scenes() {
  const at = t => `${String(Math.floor(t / 3600 % 24)).padStart(2, '0')}:${String(Math.floor(t / 60 % 60)).padStart(2, '0')}`;
  const all = [...(S.scenes || []).filter(s => s.stage !== 'over').map(s => ({ ...s, title: `${words(s.kind)} scene, ${s.street}`, facts: [words(s.stage), s.closed ? 'road closed' : null, s.recorded ? `${s.recorded} findings recorded` : null, s.trapped_found ? `${s.freed} of ${s.trapped_found} trapped people freed` : null],
    lines: s.services.map(v => `${S.agencies[v.agency].short}: ${v.role}${v.leader ? `, led by ${v.leader}` : ''}`), last: s.notes.at(-1) })),
  ...(S.searches || []).filter(s => s.stage === 'active').map(s => ({ ...s, title: s.kind === 'child' ? 'Search for a missing child' : s.kind === 'hiker' ? 'Search for a lost hiker' : 'Search for a missing person', facts: [`${s.searched} of ${s.streets} streets searched`, `${s.crew_hours} crew hours`], lines: [], last: s.clues.at(-1) }))];
  if (!all.length) return [];
  return [h('h3', {}, 'Crews at work'), h('ul', { class: 'list' }, all.map(s => h('li', {},
    h('div', { class: 'line' }, h('button', { class: 'link', onclick: () => centre(s.x, s.y) }, s.title)),
    h('div', { class: 'muted' }, s.facts.filter(Boolean).join(', ')), ...s.lines.map(t => h('div', { class: 'muted' }, t)),
    s.last && h('div', { class: 'muted' }, `${at(s.last.t)} ${s.last.text}`),
    h('a', { href: `observer.html?follow=scene:${s.incident}`, target: '_blank' }, 'Watch on camera'))))];
}
const TABS = { briefing: 'Briefing', incidents: 'Incidents', agencies: 'Agencies', decisions: 'Decisions', recovery: 'Recovery', history: 'History' };

// --- header ---------------------------------------------------------------------------------------------------------------------------
const speedNames = [[0, 'Pause', 'Stop the clock'], [1, 'Real time', 'One second per second'], [60, '1×', 'One hour per minute'], [300, '5×', 'Five hours per minute'], [1200, '20×', 'One day in 72 seconds'], [6000, '100×', 'One day in 15 seconds']];
for (const [s, name, title] of speedNames) $('speeds').append(h('button', { title, 'data-speed': String(s), onclick: () => post('/api/speed', { speed: s }).then(() => poll(true)) }, name));
document.querySelectorAll('[data-skip]').forEach(b => b.onclick = async () => {
  b.disabled = true;
  await post('/api/skip', { hours: +b.dataset.skip });
  b.disabled = false; poll(true);
});

const PROFILES = [['realism', 'Realism', 'Armed encounters are rare, as in a real city'], ['action', 'Action', 'Several times as many armed encounters, and people hold out for longer'], ['high_intensity', 'High intensity', 'Conflicts most days, with groups that regroup and answer each other']];
const profile = h('select', { title: 'How often things come to a fight. Peaceful endings, arrests, care and inquiries stay the same.', 'aria-label': 'Encounter frequency', hidden: true, onchange: e => post('/api/profile', { profile: e.target.value }).then(() => poll(true)) }, PROFILES.map(([v, n, t]) => h('option', { value: v, title: t }, n)));
$('speeds').append(profile);

function header(speed) {
  profile.hidden = !S.profile; if (S.profile && document.activeElement !== profile) profile.value = S.profile;
  $('city').textContent = map.name;
  $('clock').textContent = `${S.clock}, ${S.weather}`;
  document.querySelectorAll('[data-speed]').forEach(b => b.setAttribute('aria-pressed', String(+b.dataset.speed === speed)));
  const duty = S.agencies.reduce((t, a) => t + a.on_duty, 0);
  const items = { 'Public confidence': pct(S.confidence), 'Open incidents': S.incidents.length, 'On duty': duty, 'Roads closed': S.roads.filter(r => r[2]).length, 'Recovery funds': money(S.recovery_funds) };
  $('headline').replaceChildren(...Object.entries(items).map(([k, v]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(v)))));
}

$('save').onclick = () => files(true);
$('load').onclick = () => files(false);
async function files(saving) {
  const names = await get('/api/saves');
  const box = h('input', { id: 'saveName', maxLength: 40, value: `${map.name.replace(/[^\w -]/g, '')} day ${Math.floor(S.now / 86400) + 1}` });
  const act = async name => { if (!(await post(saving ? '/api/save' : '/api/load', { name })).error) { $('dialog').close(); say(saving ? `Saved “${name}”.` : `Loaded “${name}”. The city is paused.`); if (!saving) await start(); } };
  const number = h('input', { id: 'newSeed', type: 'number', min: 1, max: 999999, value: 1 + Math.floor(Math.random() * 9999) });
  const mood = h('select', { id: 'newMood' }, [['0', 'Calm'], ['0.5', 'Tense'], ['1', 'Troubled']].map(([v, n]) => h('option', { value: v }, n)));
  const often = h('select', { id: 'newProfile' }, PROFILES.map(([v, n, t]) => h('option', { value: v, title: t }, n)));
  const begin = async () => { if (!(await post('/api/new', { seed: Math.round(+number.value), tension: +mood.value, profile: often.value })).error) { $('dialog').close(); say('A new city. It is paused.'); await start(); } };
  open(saving ? 'Save the city' : 'Load a city',
    saving && h('p', {}, h('label', { for: 'saveName' }, 'Name '), box, ' ', h('button', { class: 'main', onclick: () => act(box.value.trim()) }, 'Save')),
    !saving && h('p', {}, h('label', { for: 'newSeed' }, 'New city number '), number, ' ', h('label', { for: 'newMood' }, 'Mood '), mood, ' ', h('label', { for: 'newProfile' }, 'Encounters '), often, ' ', h('button', { class: 'main', onclick: begin }, 'Begin')),
    names.length ? h('ul', { class: 'list' }, names.map(n => h('li', { class: 'line' }, h('span', {}, n), h('button', { onclick: () => act(n) }, saving ? 'Replace' : 'Load')))) : h('p', { class: 'muted' }, 'No saved cities yet.'));
}
function open(title, ...content) {
  $('dialog').replaceChildren(h('div', { class: 'line' }, h('h2', {}, title), h('button', { onclick: () => $('dialog').close() }, 'Close')), ...content.filter(Boolean));
  if (!$('dialog').open) $('dialog').showModal();
}

const inst = institution({ h, get, order, open, words, money, pct, chart, say, state: () => S, map: () => map, close: () => $('dialog').close(), follow: id => { selected = { kind: 'unit', id, follow: true }; view.k = Math.max(view.k, 2.2); }, character: id => officer(id) });
// --- panels ---------------------------------------------------------------------------------------------------------------------------
const severity = v => v > 0.6 ? ['high', 'Severe'] : v > 0.3 ? ['mid', 'Serious'] : ['low', 'Minor'];
const key = a => h('span', { class: 'key', style: `background:${/^#[0-9a-f]{6}$/i.test(a.colour) ? a.colour : '#888'}` });
function goTab(k) {
  tab = k;
  if (k === 'agencies') agency = null;
  $('panel').scrollTop = 0;
  render();
}
const openAgency = id => { agency = id; tab = 'agencies'; $('panel').scrollTop = 0; render(); };

// Do not score the minister on a single number or represent correlation as a
// proven effect of an order. Trust, welfare, safety and stewardship matter together.
function weeklyReview(w) {
  const delta = (v, percent = false) => {
    if (v === null) return '—';
    const n = percent ? Math.round(v * 1000) / 10 : Math.round(v);
    return (n > 0 ? '+' : '') + String(n) + (percent ? ' pp' : '');
  };
  const stat = (label, value, change = null) => h('div', {}, h('dt', {}, label), h('dd', {}, value), change !== null && h('small', {}, change));
  if (!w.recorded) return [h('h3', {}, 'First daily review'), h('p', { class: 'muted' }, 'Advance one full day to receive the first results. No performance is claimed before the simulation has run.')];
  return [
    h('h3', {}, 'Review of completed days'),
    h('p', { class: 'muted' }, `Days ${w.from}–${w.to} · ${w.recorded} of ${w.expected} daily records available. Changes compare the first and last available daily snapshots.`),
    h('dl', { class: 'brief-metrics' },
      stat('Public confidence', pct(w.confidence), delta(w.confidenceChange, true)),
      stat('Staff morale', pct(w.morale), delta(w.moraleChange, true)),
      stat('New incidents', w.incidents === null ? 'Not available' : String(w.incidents)),
      stat('Latest daily response', w.latestResponse === null ? 'Not recorded' : w.latestResponse.toFixed(1) + ' min'),
      stat('Open damage records', String(w.damage), delta(w.damageChange))),
    !w.complete && h('p', { class: 'muted' }, 'Older history is sampled. Incident totals are withheld rather than estimated.'),
    h('p', { class: 'muted' }, 'Changes are observed outcomes, not proof of any individual policy’s effect.'),
    h('button', { onclick: () => goTab('history') }, 'Full history'),
  ];
}
/** Crime, justice, care, gatherings and intelligence, as the agencies report them. */
// What the Acts say, how the services use them, and what was found to be contrary to them.
function law(l) {
  if (!l) return [];
  const day = t => `Day ${Math.floor(t / 86400) + 1}`, short = a => a < 0 ? 'the government' : S.agencies[a].short;
  const state = { asked: 'Waiting', granted: 'Agreed', refused: 'Declined', ended: 'Ended' };
  return [
    h('h3', {}, 'Law and cooperation'),
    l.emergency && h('p', { class: 'sev high' }, `State of emergency until ${day(l.emergency_until)} at the latest. Services may help each other without a request.`),
    ...l.emergencies.filter(e => e.review).slice(-2).map(e => h('p', { class: 'muted' }, `The declaration of ${day(e.since)} by ${e.by} was ${e.review}, according to the ${S.oversight.name}.`)),
    h('p', { class: 'muted' }, 'Requests between services. They decide these themselves.'),
    l.requests.length ? h('ul', { class: 'list' }, l.requests.slice(0, 8).map(r => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${words(r.kind)}: ${short(r.from)} to ${short(r.to)}`), h('b', {}, state[r.state])),
      h('div', { class: 'muted' }, `${day(r.at)}, ${r.section}. ${words(r.reason)}.${r.crews ? ` ${r.crews} ${r.crews === 1 ? 'crew' : 'crews'} sent.` : ''}`)))) : h('p', {}, 'None yet.'),
    l.breaches.length > 0 && h('h3', {}, 'Found contrary to the law'),
    l.breaches.length > 0 && h('ul', { class: 'list' }, l.breaches.slice(0, 6).map(b => h('li', {},
      h('div', {}, `The ${short(b.agency)} ${b.text}.`), h('div', { class: 'muted' }, `${b.section}. ${day(b.at)}, found on ${day(b.found).toLowerCase()}.`)))),
    ...map.legislation.map(act => h('details', { 'data-key': 'act:' + act.title }, h('summary', {}, `${act.title} (version ${act.version})`),
      h('ul', { class: 'list' }, act.sections.map(s => h('li', {}, h('b', {}, `${s.id} ${s.title}`), h('div', { class: 'muted' }, s.text + (s.value ? ` In force: ${s.value < 1 ? pct(s.value) : s.value}.` : ''))))))),
  ];
}

function safety(p) {
  if (!p) return [];
  const item = (label, value) => h('div', { class: 'line' }, h('span', {}, label), h('b', {}, String(value)));
  const sure = v => v < 0.35 ? 'low confidence' : v < 0.65 ? 'moderate confidence' : 'high confidence';
  const many = (n, one, more) => n === 1 ? `1 ${one}` : `${n} ${more}`;
  const after = e => [e.inside ? 'Inside a building.' : '', e.rounds ? `${many(e.rounds, 'round', 'rounds')} fired.` : '', e.people_hurt ? `${many(e.people_hurt, 'person', 'people')} hurt.` : '', e.officers_hurt ? `${many(e.officers_hurt, 'officer', 'officers')} hurt.` : '',
    ...e.inquiries.map(q => `Inquiry (${words(q.about).toLowerCase()}): ${q.finding === 'open' ? 'under way' : words(q.finding).toLowerCase()}.`)].filter(Boolean).join(' ');
  return [
    h('h3', {}, 'Crime and justice'),
    h('div', { class: 'brief-section' },
      h('p', { class: 'muted' }, 'Totals since your term began. Offences that nobody reported are not included.'),
      item('Offences reported', p.reported), item('Case files opened', p.files), item('Still under investigation', p.files_open + p.authorised),
      item('Charged', p.charged), item('Closed unsolved', p.unsolved),
      item('Arrests', p.arrests), item('Suspects who got away', p.escaped), item('Held and later cleared', p.cleared),
      item('In custody now', p.held + p.remanded), item('Force used', p.force_used)),
    h('h3', {}, 'Threats and serious crime'),
    h('p', { class: 'muted' }, 'As the services describe it. What looks like a failure may be sabotage that nobody recognised.'),
    ...p.disruptions.map(d => h('p', {}, h('b', {}, `${S.agencies[d.agency].short}: `), `computers out of order for ${d.hours < 1 ? 'less than an hour' : d.hours + ' h'}. The control room works by telephone.`)),
    p.threats.length ? h('ul', { class: 'list' }, p.threats.slice(0, 8).map(t => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${words(t.kind)}, ${map.districts[t.district].name}`), h('b', {}, words(t.state))),
      h('div', { class: 'muted' }, `Day ${Math.floor(t.at / 86400) + 1}. ${S.agencies[t.agency].short}${t.partner === undefined ? '' : ' with the ' + S.agencies[t.partner].short}`)))) : h('p', {}, 'Nothing known.'),
    h('div', { class: 'brief-section' }, item('Homicides', p.homicides), item('Assessments that contradicted each other', p.contradictions)),
    h('h3', {}, 'Planned arrests'),
    h('p', { class: 'muted' }, 'A magistrate authorises them and a commander of the service answers for them.'),
    p.operations.length ? h('ul', { class: 'list' }, p.operations.slice(0, 6).map(o => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${S.agencies[o.agency].short}${o.district < 0 ? '' : ', ' + map.districts[o.district].name}`), h('b', {}, words(o.stage === 'over' ? o.result : o.stage))),
      h('div', { class: 'muted' }, `Case ${o.file}. Evidence ${pct(o.evidence)}, expected risk ${o.risk < 0.25 ? 'low' : o.risk < 0.5 ? 'moderate' : 'high'}.${o.commander ? ` Commander: ${o.commander}.` : ''}`),
      h('details', { 'data-key': 'operation:' + o.id }, h('summary', {}, 'Course of events'), h('ul', {}, o.notes.map(n => h('li', {}, `Day ${Math.floor(n.at / 86400) + 1}, ${String(Math.floor(n.at / 3600) % 24).padStart(2, '0')}:${String(Math.floor(n.at / 60) % 60).padStart(2, '0')}: ${n.text}`))))))) : h('p', {}, 'None yet.'),
    h('h3', {}, 'Threats faced by officers'),
    h('div', { class: 'brief-section' },
      item('Possible threats assessed', p.standoffs), item('People who gave up', p.gave_up), item('Turned out to be unarmed', p.mistaken_threats),
      item('Defensive force', p.defensive_force), item('Attacks on crews from a distance', p.distant_attacks), item('Led by one officer on the spot', p.coordinated), item('Crews withdrew', p.withdrawals)),
    ...(p.encounters.length ? [h('ul', { class: 'list' }, p.encounters.slice(0, 6).map(e => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${S.agencies[e.agency].short}, ${map.districts[e.district].name}`), h('b', {}, e.outcome ? words(e.outcome) : 'Going on now')),
      h('div', { class: 'muted' }, `Day ${Math.floor(e.at / 86400) + 1}, ${hms(e.at)}. ${{ none: 'No response team asked for.', refused: 'The duty officer refused a response team.', on_the_way: 'Response team sent.', arrived: 'A response team was there.', went_forward: 'A response team went forward.' }[e.team]} ${after(e)}`),
      h('a', { href: `observer.html?follow=${e.outcome ? 'replay' : 'encounter'}:${e.id}`, target: '_blank' }, e.outcome ? 'See it again' : 'Watch'),
      h('details', { 'data-key': 'encounter:' + e.id }, h('summary', {}, 'Course of events'), h('ul', {}, e.moments.map(m => h('li', {}, `${hms(m.t)}  ${told(m)}`)))))))] : []),
    ...(p.specialists?.length ? [h('h3', {}, 'Specialist teams'), h('ul', { class: 'list' }, p.specialists.map(c => h('li', {},
      h('div', { class: 'line' }, h('b', {}, words(c.kind)), h('span', {}, c.unit || '')),
      h('div', { class: 'muted' }, `Asked for on day ${Math.floor(c.asked / 86400) + 1}, ${hms(c.asked)}${c.agency >= 0 ? `, ${S.agencies[c.agency].short}` : ''}${c.minutes >= 0 ? `, there after ${c.minutes} min` : ''}. ${words(c.outcome || c.stage)}.`))))] : []),
    ...(p.clashes.length ? [h('h3', {}, 'Fights between groups'), h('ul', { class: 'list' }, p.clashes.map(c => h('li', {},
      h('div', { class: 'line' }, h('span', {}, map.districts[c.district].name), h('b', {}, c.outcome ? words(c.outcome) : 'Going on now')),
      h('div', { class: 'muted' }, `Day ${Math.floor(c.at / 86400) + 1}, ${hms(c.at)}. ${c.people} people, ${c.hurt} hurt${c.shots ? ', shots were fired' : ''}.`),
      h('a', { href: `observer.html?follow=${c.outcome ? 'replay' : 'encounter'}:${c.id}`, target: '_blank' }, c.outcome ? 'See it again' : 'Watch'))))] : []),
    ...(p.firearm_uses.length ? [h('h3', {}, 'Firearm use by the police'), h('p', { class: 'muted' }, `${p.shots_by_police} rounds fired since taking office. Every use is reviewed.`),
      h('ul', { class: 'list' }, p.firearm_uses.slice(0, 6).map(u => h('li', {},
        h('div', { class: 'line' }, h('span', {}, `${u.officer}, ${S.agencies[u.agency].short}`), h('b', {}, { open: 'Under review', pending: 'Review pending' }[u.review] || words(u.review))),
        h('div', { class: 'muted' }, `Day ${Math.floor(u.at / 86400) + 1}, ${hms(u.at)}. ${u.fired} fired, ${u.hits} hit${u.bystander ? ', a passer-by was hit' : ''}.`))))] : []),
    ...(p.decisions.length ? [h('ul', { class: 'list' }, p.decisions.slice(0, 5).map(d => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${d.officer}, ${S.agencies[d.agency].short}`), h('b', {}, words(d.response))),
      h('div', { class: 'muted' }, `Day ${Math.floor(d.at / 86400) + 1}. ${d.outcome ? d.outcome[0].toUpperCase() + d.outcome.slice(1) + '.' : 'Still going on.'} ${d.finding ? 'Review: ' + d.finding + '.' : 'Review pending.'}`))))] : []),
    h('div', { class: 'brief-section' }, item('Left buildings on fire', p.evacuated), item('Overcome by smoke', p.overcome_by_smoke)),
    h('h3', {}, 'Accountability'),
    h('div', { class: 'brief-section' },
      h('p', { class: 'muted' }, 'Findings rest on what people say happened. They can be mistaken.'),
      item('Complaints by residents', p.complaints), item('Inquiries closed', p.inquiries_closed), item('Upheld', p.inquiries_upheld), item('Of these, negligence or misconduct', p.inquiries_grave),
      item('Accounts conflict, not settled', p.inquiries_unresolved), item('Internal findings overturned', p.inquiries_overturned), item('Leadership reviews', p.leadership_reviews),
      item('Government confidence', Math.round(100 * p.government_confidence) + '%')),
    p.inquiries.length ? h('ul', { class: 'list' }, p.inquiries.slice(0, 8).map(q => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `${words(q.about)}: ${q.officer}, ${S.agencies[q.agency].short}`), h('b', {}, q.open ? 'Under inquiry' : words(q.finding))),
      h('div', { class: 'muted' }, `Day ${Math.floor(q.opened / 86400) + 1}, ${map.districts[q.district].name}. ${q.independent ? 'Independent commission' : 'Internal inquiry'}${q.reopened ? ', reopened' : ''}. ${q.accounts_against} critical and ${q.accounts_support} supporting accounts, ${q.recording ? 'recording available' : 'no recording'}.${q.sanction && q.sanction !== 'none' ? ' Outcome: ' + words(q.sanction).toLowerCase() + '.' : ''}`)))) : h('p', {}, 'No inquiries yet.'),
    h('h3', {}, 'Injured and ill'),
    h('div', { class: 'brief-section' }, item('Waiting for help now', p.waiting_for_care), item('Being treated or driven', p.in_care), item('Admitted to hospital', p.admitted), item('Residents who died', p.deaths), item('Residents who moved away after violence', p.moved_away)),
    h('h3', {}, 'Assemblies'),
    h('p', { class: 'muted' }, 'A peaceful assembly is lawful. Officers may act only against what a person does.'),
    p.assemblies.length ? h('ul', { class: 'list' }, p.assemblies.map(a => h('li', {},
      h('div', { class: 'line' }, h('button', { class: 'link', onclick: () => { const i = S.incidents.find(x => x.id === a.incident); if (i) { selected = { kind: 'incident', id: i.id }; centre(i.x, i.y); } } }, `For ${a.cause}`), h('span', { class: 'sev ' + (a.disorder ? 'high' : 'low') }, a.disorder ? 'Disorder' : 'Peaceful')),
      h('div', { class: 'muted' }, `${map.districts[a.district].name}, ${words(a.phase).toLowerCase()}, about ${a.people} people`)))) : h('p', {}, 'None at the moment.'),
    h('h3', {}, 'Intelligence assessments'),
    h('p', { class: 'muted' }, 'What agencies believe about organised groups. An assessment can be wrong.'),
    p.assessments.length ? h('ul', { class: 'list' }, p.assessments.map(a => h('li', {},
      h('div', { class: 'line' }, h('span', {}, `Organised group in ${map.districts[a.district].name}`), h('b', {}, sure(a.confidence))),
      h('div', { class: 'muted' }, `${S.agencies[a.agency].short}, day ${Math.floor(a.at / 86400) + 1}, perhaps ${a.members} people${a.external ? ', possibly working for an outside power' : ''}`)))) : h('p', {}, 'No assessments yet.'),
  ];
}
const panels = {
  briefing() {
    const b = briefing(S), pending = b.requests + b.conduct + b.refusedAdvice + b.concerns;
    const item = (label, value) => h('div', { class: 'line' }, h('span', {}, label), h('b', {}, String(value)));
    return [
      h('h2', { class: 'brief-title' }, 'Security minister’s briefing'),
      h('p', {}, 'Your duty is public safety, trust and accountable institutions. Choose leaders, set direction and resources, and review results. Chiefs and officers control operations.'),
      h('div', { class: 'brief-metrics' },
        item('Districts', map.districts.length),
        item('Agencies', S.agencies.length),
        item('Residents', Object.entries(S.civilians).reduce((n, [k, x]) => k === 'deceased' ? n : n + x, 0))),
      h('p', { class: 'muted brief-start' }, 'Start by reviewing the agencies and their chiefs. Use Skip a day at the top to advance time, then return here to review outcomes.'),
      h('h3', {}, 'Decisions requiring attention'),
      h('div', { class: 'brief-section' },
        item('Agency requests', b.requests), item('Conduct findings awaiting publication', b.conduct),
        item('Refused oversight advice', b.refusedAdvice), item('Chiefs’ concerns', b.concerns),
        item('Vacant or acting chiefs', b.vacancies.length), item('Agencies with negative general balances', b.negativeBalances.length),
        h('div', { class: 'actions' },
          h('button', { class: pending ? 'main' : '', onclick: () => goTab('decisions') }, 'Review decisions'),
          h('button', { onclick: () => goTab('agencies') }, 'Review agencies'))),
      map.districts.length > 1 && h('h3', {}, 'District situation'),
      map.districts.length > 1 && h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'District'), h('th', { class: 'r' }, 'Confidence'), h('th', { class: 'r' }, 'Open incidents'))),
        h('tbody', {}, [...S.districts].sort((a, b) => a.confidence - b.confidence || a.id - b.id).map(d => {
          const location = map.districts[d.id];
          return h('tr', {}, h('td', {}, h('button', { class: 'link', onclick: () => { selected = null; centre(location.x + location.w / 2, location.y + location.h / 2, 0.6); } }, location.name)),
            h('td', { class: 'r' }, pct(d.confidence)), h('td', { class: 'r' }, String(S.incidents.filter(i => i.district === d.id).length)));
        }))),
      S.regional_brief && h('h3', {}, 'Vice-minister’s regional report'),
      S.regional_brief && h('div', { class: 'brief-section' },
        h('p', { class: 'muted' }, `Agency assessments received by day ${Math.floor(S.regional_brief.at / 86400) + 1}, hour ${Math.floor(S.regional_brief.at / 3600) % 24}. Reports may be incomplete.`),
        item('Reported incidents (recent or active)', S.regional_brief.reported),
        item('Significant assessments', S.regional_brief.serious),
        item('Unconfirmed assessments', S.regional_brief.uncertain),
        item('Open property and financial inquiries', S.regional_brief.inquiries),
        item('Supported linked findings', S.regional_brief.linked_findings)),
      ...safety(S.public_safety),
      ...inst.boards(),
      h('h3', {}, 'Your agencies'),
      h('ul', { class: 'list brief-agencies' }, S.agencies.map(a => h('li', {},
        h('div', { class: 'line' }, h('button', { class: 'link', onclick: () => openAgency(a.id) }, a.name), h('span', { class: a.balance < 0 ? 'sev high num' : 'num' }, money(a.balance))),
        h('p', { class: 'muted' }, `${a.positions[0]?.holder?.name || 'Vacant chief'}${a.positions[0]?.acting ? ' (acting)' : ''} · Standing ${pct(a.reputation)} · ${a.on_duty} on duty`),
        h('p', { class: 'muted' }, `${a.resolved} resolved, ${a.expired} expired since start · ${a.injured} injured staff`)))),
      ...weeklyReview(b.week),
      h('h3', {}, 'Your first week'),
      h('ol', { class: 'brief-guide' },
        h('li', {}, 'Review the chiefs and their records; interview candidates if you choose to make a change.'),
        h('li', {}, 'Distribute the security budget and set strategic policing policy. Chiefs manage their own staffing and purchases.'),
        h('li', {}, 'Review incident reports and independent oversight. Officers assess and respond on the ground within the law.'),
        h('li', {}, 'Advance time one day at a time, review outcomes, and save at the end of the week.')),
      h('div', { class: 'actions' }, h('button', { onclick: () => goTab('incidents') }, 'Review incidents'), h('button', { onclick: () => goTab('recovery') }, 'Review recovery'),
        h('button', { onclick: () => files(true) }, 'Save city')),
    ];
  },
  incidents() {
    const list = [...S.incidents].sort((a, b) => b.severity - a.severity || a.id - b.id);
    if (!list.length && !scenes().length) return [h('p', { class: 'muted' }, 'Nothing is reported at the moment. Agencies continue their routine work.')];
    return [...scenes(), h('ul', { class: 'list' }, list.map(i => {
      const [c, label] = severity(i.severity);
      return h('li', {},
        h('div', { class: 'line' }, h('button', { class: 'link', onclick: () => { selected = { kind: 'incident', id: i.id }; centre(i.x, i.y); } }, i.type), h('span', { class: 'sev ' + c }, label)),
        h('div', { class: 'muted' }, `${map.districts[i.district].name}, ${S.agencies[i.lead].short} leads, ${i.units} ${i.units === 1 ? 'unit' : 'units'}, ${i.minutes} min`),
        h('div', { class: 'muted' }, [words(i.status), i.certainty < 1 ? 'details unconfirmed' : null, i.disputed ? 'jurisdiction disputed' : null, i.lawful ? 'lawful, to be protected' : null].filter(Boolean).join(', ')),
        h('a', { href: `observer.html?follow=incident:${i.id}`, target: '_blank' }, 'Watch on camera'),
        i.assessment_sources !== undefined && h('button', { class: 'link', onclick: () => incidentBrief(i.id) }, `Agency assessments (${i.assessment_sources})`));
    }))];
  },

  agencies() {
    if (agency === null) return [
      h('p', { class: 'muted' }, 'You set direction and choose leaders. Agencies run their own operations.'),
      h('ul', { class: 'list' }, S.agencies.map(a => h('li', {},
        h('div', { class: 'line' }, h('span', {}, key(a), h('button', { class: 'link', onclick: () => openAgency(a.id) }, a.name)), h('span', { class: 'num' }, `${a.on_duty} on duty`)),
        h('div', { class: 'muted' }, `Led by ${a.positions[0].holder ? a.positions[0].holder.name : 'nobody'}. Standing ${pct(a.reputation)}, ${a.strength} of ${a.authorised} staff.`)))),
      S.followed.length > 0 && h('h3', {}, 'Officers you follow'),
      S.followed.length > 0 && h('ul', { class: 'list' }, S.followed.map(o => h('li', { class: 'line' }, h('button', { class: 'link', onclick: () => officer(o.id) }, o.name), h('span', { class: 'muted' }, `${S.agencies[o.agency].short}, ${doing(o)}`)))),
    ];
    const a = S.agencies[agency], policies = ministerPolicies(a.minister_managed ? "municipal" : a.tier, map.policies);
    return [
      h('button', { onclick: () => { agency = null; render(); } }, 'All agencies'),
      h('h2', { style: 'margin-top:12px' }, key(a), a.name),
      h('dl', { class: 'facts' }, ...Object.entries({ 'Staff': `${a.strength} of ${a.authorised}`, 'On duty': a.on_duty, 'Balance': money(a.balance), 'Standing': pct(a.reputation) })
        .map(([k, v]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(v))))),
      ...inst.leadership(a),
      h('h3', {}, 'Budget'),
      slider('Share of the envelope', a.share, x => order('set_budget_share', { a: a.id, x })),
      h('p', { class: 'muted' }, `The yearly security envelope is ${money(S.security_envelope)}. Chiefs decide staffing, procurement, deployment and internal spending.`),
      policies.length > 0 && h('h3', {}, 'Strategic policing policy'),
      policies.length > 0 && h('p', { class: 'muted' }, 'Set broad direction, not operational orders. The black tick shows current practice.'),
      ...policies.map(({ name, index }) => slider(words(name), a.directive[index], x => order('set_policy', { a: a.id, b: index, x }), a.effective[index])),
      !policies.length && h('p', { class: 'muted' }, 'Operational direction belongs to the agency. Review its leadership, resources and results.'),
      h('h3', {}, 'Agency information'),
      h('div', { class: 'actions' }, h('button', { onclick: () => inst.file(a.id) }, 'Agency file'), h('button', { onclick: () => goHeadquarters(a.id) }, 'Show headquarters'), h('button', { onclick: () => record(a) }, 'Mandate, fleet and record'), S.individual_officers && h('button', { onclick: () => roster(a) }, 'Officers')),
      h('p', { class: 'muted' }, a.on_duty ? a.duties.map((n, k) => [n, map.duties[k]]).filter(x => x[0]).sort((x, y) => y[0] - x[0]).map(([n, d]) => `${n} ${words(d).toLowerCase()}`).join(', ') + '.' : 'Nobody on duty.'),
    ];
  },

  decisions() {
    const reviews = S.investigations.filter(v => v.accountability && !v.open && !v.reviewed);
    const running = S.investigations.filter(v => v.open).reverse();
    return [
      h('h2', {}, 'Requests from agencies'),
      S.requests.length ? h('ul', { class: 'list' }, S.requests.map(r => h('li', {},
        h('div', {}, h('b', {}, S.agencies[r.agency].short), ' asks for ', r.text, r.amount ? ` (${money(r.amount)})` : '', '.'),
        h('div', { class: 'muted' }, r.kind === 'emergency' ? 'The vice-minister decides within two hours if you do not.' : `Lapses in ${r.days_left} days`),
        h('div', { class: 'actions' }, h('button', { class: 'main', onclick: () => order('decide_request', { a: r.id, b: 1 }, 'Approved.') }, 'Approve'), h('button', { onclick: () => order('decide_request', { a: r.id, b: 0 }, 'Declined.') }, 'Decline'))))) : h('p', { class: 'muted' }, 'No request is waiting.'),
      ...inst.concerns(),
      ...law(S.law),
      h('h3', {}, 'Conduct findings to review'),
      reviews.length ? h('ul', { class: 'list' }, reviews.map(v => h('li', {}, h('b', {}, v.title), h('div', { class: 'muted' }, v.finding || investigates(v)), h('div', { class: 'actions' }, h('button', { class: 'main', onclick: () => order('review_investigation', { a: v.id }, 'Finding published.') }, 'Review and publish'))))) : h('p', { class: 'muted' }, 'No finding is waiting.'),
      h('h3', {}, S.oversight.name),
      h('p', { class: 'muted' }, `Independent of every agency. You decide its funding, not its findings. ${S.oversight.audits} audits, ${S.oversight.cases} cases, ${S.oversight.findings} substantiated.`),
      slider('Funding', S.oversight.funding, x => order('set_oversight_funding', { x })),
      h('ul', { class: 'list' }, [...S.oversight.recommendations].reverse().map(r => h('li', {},
        h('div', {}, h('b', {}, S.agencies[r.agency].short), `: raise ${words(r.policy).toLowerCase()} to ${pct(r.level)}, because ${r.why}.`),
        r.status === 'rejected'
          ? [h('div', { class: 'muted' }, 'The agency refuses. You may overrule it.'), h('div', { class: 'actions' }, h('button', { class: 'main', onclick: () => order('answer_recommendation', { a: r.id, b: 1 }, 'Ordered.') }, 'Order it'), h('button', { onclick: () => order('answer_recommendation', { a: r.id, b: 0 }, 'The agency is upheld.') }, 'Uphold the agency'))]
          : h('div', { class: 'muted' }, { open: 'Waiting for the agency', accepted: 'Accepted', ordered: 'Ordered by you', dropped: 'Not followed' }[r.status])))),
      (S.protocols.length > 0 || S.joint_operations.length > 0) && h('h3', {}, 'Agreements between agencies'),
      h('ul', { class: 'list' }, S.joint_operations.map(j => h('li', {}, `${S.agencies[j.a].short} and ${S.agencies[j.b].short}: joint operation`, h('div', { class: 'muted' }, `${j.days_left} days left`))),
        S.protocols.map(p => h('li', {}, `${p.type}: ${S.agencies[p.lead].short} leads, ${S.agencies[p.other].short} assists`, h('div', { class: 'muted' }, `used ${p.used} times, ${p.days_left} days left`)))),
      h('h3', {}, 'Open investigations'),
      running.length ? h('ul', { class: 'list' }, running.map(v => h('li', {}, h('div', { class: 'line' }, h('span', {}, v.title), h('span', { class: 'num' }, pct(v.progress))), h('div', { class: 'muted' }, [investigates(v), v.lead].filter(Boolean).join(', ')), h('div', { class: 'bar' }, h('i', { style: `width:${v.progress * 100}%` }))))) : h('p', { class: 'muted' }, 'No investigation is open.'),
    ];
  },

  recovery() {
    const list = [...S.damages].sort((a, b) => b.priority - a.priority || b.severity - a.severity);
    return [
      h('dl', { class: 'facts' }, ...Object.entries({ 'Funds now': money(S.recovery_funds), 'Spent so far': money(S.recovery_spent), 'Yearly budget': money(S.recovery_annual), 'Materials': S.materials }).map(([k, v]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(v))))),
      h('p', { class: 'muted' }, 'Recovery is managed by the responsible services and contractors.'),
      h('h3', {}, `Damage being repaired (${list.length})`),
      list.length ? h('ul', { class: 'list' }, list.slice(0, 60).map(d => h('li', {},
        h('div', { class: 'line' }, h('button', { class: 'link', onclick: () => { selected = { kind: 'damage', id: d.id }; centre(d.x, d.y); } }, d.label), h('span', { class: 'num' }, money(d.cost))),
        h('div', { class: 'muted' }, [words(map.stages[d.stage]), d.progress > 0 && d.stage < 6 ? pct(d.progress) + ' built' : null, d.contractor || null, d.closes_road ? 'road closed' : null, d.cordon ? d.cordon + ' closed below' : null, `day ${d.days}`].filter(Boolean).join(', ')),
        h('div', { class: 'muted' }, [`${words(d.cause)} damage to ${d.parts} ${d.parts === 1 ? 'part' : 'parts'}`, d.setbacks ? `damaged again during repair ${d.setbacks === 1 ? 'once' : d.setbacks + ' times'}` : null].filter(Boolean).join(', ')),
        d.stall ? h('div', { class: 'stalled' }, { funds: 'Waiting for money', materials: 'Waiting for materials', crews: 'Waiting for a free crew' }[d.stall] + (d.stage < 5 && d.progress > 0 ? '. The contractor has left the site unfinished.' : '')) : null,
        h('div', { class: 'stages', role: 'img', 'aria-label': `Stage ${d.stage + 1} of 8` }, map.stages.map((_, k) => h('i', { class: k <= d.stage ? 'done' : '' })))))) : h('p', { class: 'muted' }, 'Everything is in service.'),
    ];
  },

  history() {
    const H = S.history;
    if (H.length < 2) return [h('p', { class: 'muted' }, 'Daily figures appear after two full days.')];
    const charts = [['Public confidence', 1, v => pct(v), [0, 1]], ['Average response', 2, v => v.toFixed(1) + ' min'], ['Incidents per day', 3, v => String(Math.round(v))], ['Open damage records', 4, v => String(Math.round(v))], ['Roads closed', 6, v => String(Math.round(v))], ['Staff morale', 7, v => pct(v), [0, 1]]];
    return [...charts.map(c => chart(H, ...c)), h('details', { 'data-key': 'table' }, h('summary', {}, 'Show as a table'), h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Day'), charts.map(c => h('th', { class: 'r' }, c[0])))), h('tbody', {}, [...H].reverse().slice(0, 60).map(r => h('tr', {}, h('td', {}, String(r[0] + 1)), charts.map(c => h('td', { class: 'r' }, c[2](r[c[1]]))))))))];
  },
};

const investigates = v => v.agency < 0 ? S.oversight.name : S.agencies[v.agency].short;
function slider(label, value, commit, now) {
  const out = h('output', {}, pct(value));
  const input = h('input', { type: 'range', min: 0, max: 100, value: String(Math.round(value * 100)), 'aria-label': label, oninput: e => { out.textContent = e.target.value + '%'; }, onchange: e => commit(+e.target.value / 100) });
  return h('div', { class: 'slider' }, h('span', {}, label), h('span', { class: 'track' }, input, now === undefined ? null : h('i', { class: 'now', title: `In practice ${pct(now)}`, style: `left:calc(8px + (100% - 16px) * ${now})` })), out);
}

const NS = 'http://www.w3.org/2000/svg';
const svg = (tag, attrs) => { const e = document.createElementNS(NS, tag); for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v); return e; };
function chart(H, title, col, format, range) {
  const W = 400, T = 8, B = 80, L = 44;
  const vals = H.map(r => r[col]);
  const top = range ? range[1] : Math.max(1, ...vals) * 1.1, low = range ? range[0] : 0;
  const x = i => L + (W - L - 4) * i / (H.length - 1), y = v => B - (B - T) * (v - low) / (top - low);
  const g = svg('svg', { viewBox: `0 0 ${W} 96`, role: 'img', 'aria-label': `${title}, latest ${format(vals.at(-1))}` });
  for (const v of [low, top]) { g.append(svg('line', { class: 'grid', x1: L, x2: W, y1: y(v), y2: y(v) })); const t = svg('text', { x: L - 6, y: y(v) + 4, 'text-anchor': 'end' }); t.textContent = format(v); g.append(t); }
  for (const [i, a] of [[0, 'start'], [H.length - 1, 'end']]) { const t = svg('text', { x: x(i), y: 94, 'text-anchor': a }); t.textContent = 'Day ' + (H[i][0] + 1); g.append(t); }
  g.append(svg('path', { class: 'mark', d: vals.map((v, i) => (i ? 'L' : 'M') + x(i).toFixed(1) + ' ' + y(v).toFixed(1)).join('') }));
  const cross = svg('line', { class: 'cross', y1: T, y2: B, visibility: 'hidden' }), dot = svg('circle', { r: 4, fill: css('--series'), stroke: css('--surface'), 'stroke-width': 2, visibility: 'hidden' });
  g.append(cross, dot);
  const latest = h('span', { class: 'num' }, format(vals.at(-1)));
  const show = i => { cross.setAttribute('x1', x(i)); cross.setAttribute('x2', x(i)); dot.setAttribute('cx', x(i)); dot.setAttribute('cy', y(vals[i])); cross.setAttribute('visibility', 'visible'); dot.setAttribute('visibility', 'visible'); latest.textContent = `${format(vals[i])} on day ${H[i][0] + 1}`; };
  const hide = () => { cross.setAttribute('visibility', 'hidden'); dot.setAttribute('visibility', 'hidden'); latest.textContent = format(vals.at(-1)); };
  g.addEventListener('pointermove', e => { const b = g.getBoundingClientRect(); show(Math.max(0, Math.min(H.length - 1, Math.round(((e.clientX - b.left) / b.width * W - L) / (W - L - 4) * (H.length - 1))))); });
  g.addEventListener('pointerleave', hide);
  return h('div', { class: 'chart' }, h('div', { class: 'line' }, h('h3', {}, title), latest), g);
}

// Officers act on their own; this only shows what their files and colleagues know.
const RANKS = ['Officer', 'Senior officer', 'Supervisor', 'Commander'];
const BY = { thanked: 'Thanked by', rebuffed: 'Rebuffed by', supported_by: 'Supported by', let_down_by: 'Let down by' };
const recalls = m => BY[m.kind] ? `${BY[m.kind]} ${m.who || 'colleagues'}` : words(m.kind) + (m.who ? `, with ${m.who}` : '');
const doing = o => o.leads ? 'leading the agency' : words(o.status !== 'active' ? o.status : o.mode === 'off_duty' ? 'off_duty' : o.activity).toLowerCase();
async function incidentBrief(id) {
  const d = await get('/api/detail?kind=incident_brief&id=' + id);
  if (!d.reports) return say('This incident has not been reported.');
  open('Institutional assessments', h('p', { class: 'muted' }, 'Information received from responding agencies, not ground truth. An assessment may be corrected as evidence arrives.'),
    h('ul', { class: 'list' }, d.reports.map(r => h('li', {},
      h('div', { class: 'line' }, h('b', {}, S.agencies[r.agency].short), h('span', { class: 'muted' }, r.observed ? 'On-scene assessment' : 'Relayed report')),
      h('p', {}, `${r.type} · ${severity(r.severity)[1]} · ${pct(r.certainty)} confidence`),
      r.initial_type !== r.type && h('p', { class: 'muted' }, `Initially reported as ${r.initial_type} (${pct(r.initial_certainty)} confidence).`),
      h('p', { class: 'muted' }, `Updated day ${Math.floor(r.updated / 86400) + 1}, hour ${Math.floor(r.updated / 3600) % 24}`)))));
}
async function roster(a) {
  const { officers } = await get('/api/detail?kind=roster&id=' + a.id);
  officers.sort((x, y) => (y.mode !== 'off_duty') - (x.mode !== 'off_duty') || y.leads - x.leads || y.rank - x.rank || x.id - y.id);
  open(`Officers, ${a.short}`, h('div', { style: 'overflow-x:auto' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Name'), h('th', {}, 'Now'), ['Years', 'Stress', 'Fatigue', 'Morale'].map(t => h('th', { class: 'r' }, t)))),
    h('tbody', {}, officers.map(o => h('tr', {}, h('td', {}, h('button', { class: 'link', onclick: () => officer(o.id) }, o.name), h('div', { class: 'muted' }, (RANKS[o.rank] || 'Officer') + (o.focus ? ', followed' : ''))), h('td', {}, words(doing(o))),
      h('td', { class: 'r' }, String(o.experience)), ['stress', 'fatigue', 'morale'].map(k => h('td', { class: 'r' }, pct(o[k])))))))));
}
async function officer(id) {
  const d = await get('/api/detail?kind=officer&id=' + id);
  if (d.error) return say('That officer is not on file.');
  const o = d.officer, facts = v => h('dl', { class: 'facts' }, ...Object.entries(v).map(([k, x]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(x)))));
  const share = v => facts(Object.fromEntries(Object.entries(v).map(([k, x]) => [words(k), pct(x)])));
  const c = d.last_choice, s = d.scene;
  open(o.name,
    h('p', { class: 'muted' }, `${RANKS[o.rank] || 'Officer'}, ${S.agencies[o.agency].name}. Reports to ${d.supervisor || 'the leadership'}. Now: ${doing(o)}.`),
    !o.leads && h('div', { class: 'actions' }, h('button', { class: 'main', onclick: async () => { if (await order('focus_officer', { a: id, b: o.focus ? 0 : 1 }, o.focus ? 'No longer followed.' : 'Followed as an important character.')) officer(id); } }, o.focus ? 'Stop following' : 'Follow as an important character')),
    h('div', { class: 'actions' }, h('button', { onclick: () => inst.officer(id, () => officer(id)) }, 'Service record and equipment')),
    facts({ Age: d.age, Experience: o.experience + ' years', Stress: pct(o.stress), Fatigue: pct(o.fatigue), Morale: pct(o.morale), Health: pct(o.health), 'Incidents handled': d.scenes, 'Talks with residents': d.contacts, 'Reports filed': d.reports_filed, 'Reports due': d.reports_due, 'Career aim': words(d.goal), 'Plans to retire at': d.retire_age }),
    s && h('h3', {}, 'At the scene'), s && h('p', {}, `Reads it as ${severity(s.believed_severity)[1].toLowerCase()}, give or take ${pct(s.doubt)}. Approach: ${words(s.approach).toLowerCase()}.${s.assistance_requests ? ' Has asked for assistance.' : ''}`),
    c && h('h3', {}, 'Last choice'), c && h('p', {}, words(c.chosen) + (c.runner_up ? `, rather than ${words(c.runner_up).toLowerCase()}` : '') + '.' + (d.plan.length ? ` Next: ${d.plan.map(x => words(x).toLowerCase()).join(', then ')}.` : '')),
    h('h3', {}, 'Personality'), share(d.traits), h('h3', {}, 'Abilities'), share(d.craft), h('h3', {}, 'Familiar with'), share(d.practice),
    d.relationships.length > 0 && h('h3', {}, 'Colleagues'), d.relationships.length > 0 && h('ul', { class: 'list' }, [...d.relationships].sort((x, y) => y.trust - x.trust).map(r => h('li', { class: 'line' }, h('button', { class: 'link', onclick: () => officer(r.id) }, r.name), h('span', { class: 'muted' }, (r.trust > 0.3 ? 'Trusts' : r.trust < -0.1 ? 'Distrusts' : 'Knows') + (r.supervisor ? ', supervisor' : ''))))),
    d.memories.length > 0 && h('h3', {}, 'Remembers'), d.memories.length > 0 && h('ul', { class: 'list' }, d.memories.slice(-8).reverse().map(m => h('li', { class: 'line' }, h('span', {}, recalls(m), m.where ? h('span', { class: 'muted' }, `, ${m.where}`) : null), h('span', { class: 'muted' }, m.clock)))),
    d.conduct.length > 0 && h('h3', {}, 'Conduct file'), d.conduct.length > 0 && h('ul', { class: 'list' }, [...d.conduct].reverse().map(x => h('li', { class: 'line' }, h('span', {}, `${words(x.kind)}: ${x.result}${x.self_reported ? ', reported by the officer' : ''}`), h('span', { class: 'muted' }, x.clock)))));
}
/** The helicopters of one service, or what the minister can do about having none. */
function airService(a) {
  const mine = S.aviation?.fleet.filter(f => f.agency === a.id) || [], can = a.helicopter;
  if (!mine.length && !can) return [];
  const says = h('p', { class: 'muted' });
  return [h('h3', {}, 'Air service'), ...mine.map(f => h('p', {}, `${f.callsign}, ${words(f.kind).toLowerCase()}: ${f.phase === 'parked' ? f.crewed ? 'ready on its pad or at a scene' : 'no crew on duty' : `${words(f.phase).toLowerCase()}, ${words(f.task).toLowerCase()}, ${f.height} m up at ${Math.round(f.speed * 3.6)} km/h`}. Fuel ${pct(f.fuel)}, condition ${pct(f.condition)}, ${f.hours} hours flown.`)),
    !mine.length && h('p', {}, 'This service has no helicopter. One is paid for from its own budget, with a base and a division to fly it, and arrives after three months.'),
    !mine.length && h('button', { onclick: async () => { const r = await post('/api/command', { type: 'establish_air_service', a: a.id }); says.textContent = r.error ? `Not done: ${r.error}.` : 'The helicopter is on order.'; } }, 'Order a helicopter'), says].filter(Boolean);
}
async function record(a) {
  const d = await get('/api/detail?kind=agency&id=' + a.id);
  const list = (title, v) => v.length ? [h('h3', {}, title), h('ul', { class: 'list' }, v.map(x => h('li', {}, x)))] : [];
  const table = rows => h('dl', { class: 'facts' }, rows.map(([k, v]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(v)))));
  const worked = d.minutes.reduce((t, m) => t + m, 0) || 1;
  open(d.name, h('h3', {}, 'Current operational report'), table(Object.entries({
    'Service': words(a.tier), 'In training': a.training, 'On probation': a.on_probation, 'On leave': a.on_leave,
    'Injured': a.injured, 'Morale': pct(a.morale), 'Leadership': pct(a.command), 'Vehicles ready': a.vehicles_ready,
    'In repair or service': a.vehicles_out + a.servicing, 'Reports overdue': a.backlog, 'Response': a.response_min ? a.response_min + ' min' : 'none yet',
  })), ...list('Authority', d.authority), ...list('Limits', d.limits),
    h('h3', {}, 'Staffing by department'), table(a.members.map((n, k) => [words(map.branches[k]), n])),
    h('h3', {}, 'Leadership by branch'), table(d.command.map((v, k) => [words(map.branches[k]), pct(v)])),
    h('h3', {}, 'How working time is spent'), table(d.minutes.map((m, k) => [words(map.duties[k]), pct(m / worked)])),
    h('h3', {}, 'Operations and careers so far'), table(Object.entries(d.operations).map(([k, v]) => [words(k), v])),
    h('h3', {}, 'Spending so far'), table(['payroll', 'fleet', 'training', 'recruitment_drives', 'community_outreach', 'joint_operations', 'legacy_training_ledger', 'welfare', 'equipment', 'overhead', 'oversight', 'reform'].filter(k => k !== 'legacy_training_ledger' || d[k] > 0).filter(k => Number.isFinite(d[k])).map(k => [words(k), money(d[k])])),
    h('p', { class: 'muted' }, `Academy ${d.academy_days} days, probation ${d.probation_days} days, retirement at ${d.retirement_age}.`),
    ...airService(a),
    h('h3', {}, 'Vehicles'),
    h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Callsign'), h('th', {}, 'Type'), h('th', {}, 'Status'), h('th', { class: 'r' }, 'Condition'), h('th', { class: 'r' }, 'km'))), h('tbody', {}, d.vehicles.map(v => h('tr', {}, h('td', {}, v.callsign), h('td', {}, words(v.kind)), h('td', {}, words(v.status)), h('td', { class: 'r' }, pct(v.condition)), h('td', { class: 'r' }, String(v.km)))))),
    ...list('Record', [...d.history].reverse()));
}

function render() {
  const waiting = S.requests.length + S.investigations.filter(v => v.accountability && !v.open && !v.reviewed).length + S.oversight.recommendations.filter(r => r.status === 'rejected').length + S.establishment.concerns.filter(c => c.open).length;
  const counts = { incidents: S.incidents.length, decisions: waiting, recovery: S.damages.length };
  $('tabs').replaceChildren(...Object.entries(TABS).map(([k, label]) => h('button', { role: 'tab', 'aria-selected': String(k === tab), onclick: () => goTab(k) }, label, counts[k] ? h('b', {}, String(counts[k])) : null)));
  $('panel').replaceChildren(...panels[tab]().flat().filter(Boolean));
}
function feed() {
  const topic = $('feedTopic').value, atTop = $('feed').scrollTop < 8;
  if (!atTop) return;
  $('feed').replaceChildren(...S.log.filter(e => !topic || e.category === topic).slice(-60).reverse().map(e => h('li', { class: 'l' + e.level }, h('time', {}, e.clock), h('span', {}, e.text[0].toUpperCase() + e.text.slice(1)))));
}

// --- map ------------------------------------------------------------------------------------------------------------------------------
const canvas = $('map'), g = canvas.getContext('2d');
const view = { x: 0, y: 0, k: 1 };
const RAMP = ['#cce3fd', '#9dc8f7', '#6aabf1', '#338ced', '#2370cd', '#1757ac', '#0e3d7e'];
const ramp = v => RAMP[Math.max(0, Math.min(RAMP.length - 1, Math.floor(v * RAMP.length)))];
const FACILITIES = new Set(['police_station', 'police_headquarters', 'fire_station', 'hospital', 'operations_centre', 'government_building', 'intelligence_headquarters', 'marine_facility', 'airport_terminal', 'railway_station', 'prison', 'maintenance_depot']);
const WIDTH = { street: 9, arterial: 15, highway: 24, bridge: 16, tunnel: 14, water: 5 };

function bounds() {
  const xs = [], ys = [];
  for (const d of map.districts) xs.push(d.x, d.x + d.w), ys.push(d.y, d.y + d.h);
  for (const e of map.edges) xs.push(e.x1, e.x2), ys.push(e.y1, e.y2);
  return [Math.min(...xs) - 30, Math.min(...ys) - 30, Math.max(...xs) + 30, Math.max(...ys) + 30];
}
function fit() {
  const [a, b, c, d] = bounds(), w = canvas.clientWidth, hh = canvas.clientHeight;
  view.k = Math.min(w / (c - a), (hh - 60) / (d - b));
  view.x = (a + c) / 2 - (w / view.k - (c - a)) / 2 + 8 / view.k; // keep free space on the left, where the legend is
  view.y = (b + d) / 2 - 24 / view.k;
}
function centre(x, y, k) { view.x = x; view.y = y; view.k = Math.max(view.k, k || 1.6); }
function goHeadquarters(id) {
  const b = map.buildings.filter(b => b.agency === id).sort((p, q) => /headquarters/.test(q.kind) - /headquarters/.test(p.kind))[0];
  if (b) { selected = { kind: 'building', id: b.id }; centre(b.x, b.y, 2.4); } else say('This agency has no building of its own in the city.');
}
const toScreen = (x, y) => [(x - view.x) * view.k + canvas.clientWidth / 2, (y - view.y) * view.k + canvas.clientHeight / 2];
const toWorld = (x, y) => [(x - canvas.clientWidth / 2) / view.k + view.x, (y - canvas.clientHeight / 2) / view.k + view.y];

// Positions are blended between the last two states so that movement looks continuous.
let lastPos = new Map(), nextPos = new Map();
function remember() {
  lastPos = nextPos; nextPos = new Map();
  for (const a of S.agents) nextPos.set(a[0] + ':' + a[3], [a[1], a[2]]);
  for (const u of S.units) nextPos.set('u' + u.id, [u.x, u.y]);
}
function where(k, x, y) {
  const p = lastPos.get(k), t = Math.min(1, (performance.now() - received) / interval);
  return p && Math.hypot(p[0] - x, p[1] - y) < 600 ? [p[0] + (x - p[0]) * t, p[1] + (y - p[1]) * t] : [x, y];
}

// Outlines are worked out once: an imported city has bends in its roads and buildings that stand askew.
const outlines = new WeakMap();
function outline(o, make) { if (!outlines.has(o)) outlines.set(o, make(new Path2D())); return outlines.get(o); }
const course = e => outline(e, p => { p.moveTo(e.x1, e.y1); for (let i = 0; i < (e.course || []).length; i += 7) p.lineTo(e.course[i], e.course[i + 1]); p.lineTo(e.x2, e.y2); return p; });
const walls = b => outline(b, p => { const c = Math.cos(b.h || 0) / 2, s = Math.sin(b.h || 0) / 2; [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(([u, v], i) => p[i ? 'lineTo' : 'moveTo'](b.x + u * b.w * c - v * b.d * s, b.y + u * b.w * s + v * b.d * c)); p.closePath(); return p; });
/** Roads stay visible when a whole region is on the screen. */
const LEAST = { street: 0.7, arterial: 1.8, highway: 2.6, bridge: 1.8, tunnel: 1.5, water: 1 };

let hits = [];
function draw() {
  requestAnimationFrame(draw);
  if (!map || !S) return;
  const dpr = devicePixelRatio || 1, w = canvas.clientWidth, hh = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(hh * dpr)) { canvas.width = Math.round(w * dpr); canvas.height = Math.round(hh * dpr); }
  if (selected && selected.follow) { const u = S.units.find(u => u.id === selected.id); if (u) [view.x, view.y] = where('u' + u.id, u.x, u.y); else { selected = null; say('That unit has gone off duty.'); } }
  $('follow').hidden = !(selected && selected.follow);
  const c = C, k = view.k, overlay = $('overlay').value, filter = +$('agencyFilter').value;
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = c.ground; g.fillRect(0, 0, w, hh);
  g.setTransform(dpr * k, 0, 0, dpr * k, dpr * (w / 2 - view.x * k), dpr * (hh / 2 - view.y * k));
  hits = [];
  for (const d of map.districts) {
    g.fillStyle = c.block;
    if (overlay === 'confidence') g.fillStyle = ramp(S.districts[d.id].confidence);
    if (overlay === 'jurisdiction' && filter >= 0) { const l = map.jurisdiction[filter].districts[d.id]; g.fillStyle = l === 2 ? RAMP[3] : l === 1 ? RAMP[0] : c.block; }
    g.fillRect(d.x, d.y, d.w, d.h);
  }
  g.lineCap = 'round';
  for (const pass of [0, 1]) map.edges.forEach((e, i) => {
    const r = S.roads[i], water = e.kind === 'water';
    g.lineWidth = Math.max(WIDTH[e.kind], LEAST[e.kind] / k) + (pass ? 0 : Math.min(2, 1 / k));
    if (!pass) g.strokeStyle = water ? 'transparent' : c.edge;
    else if (water) g.strokeStyle = c.water;
    else g.strokeStyle = overlay === 'load' ? ramp(r[0] / 150) : overlay === 'condition' ? ramp(1 - r[1] / 100) : c.road;
    const obstructed = overlay === 'load' && pass && (S.road_obstructions?.[i]?.some(n => n > 0));
    if (obstructed && !r[2]) g.strokeStyle = c.warnFill;
    g.setLineDash(obstructed ? [10, 5] : e.kind === 'tunnel' && pass ? [14, 8] : []);
    g.stroke(course(e));
    if (pass && overlay === 'load' && !water) {
      const [x, y] = toScreen((e.x1 + e.x2) / 2, (e.y1 + e.y2) / 2);
      hits.push([x, y, 9, () => ({ title: 'Road clearance', detail: 'Click to inspect physical vehicle obstructions.' }),
        async () => {
          try {
            const d = await get('/api/detail?kind=road_clearance&id=' + i);
            if (d.error || !d.directions) return say('Road clearance unavailable.');
            const lanes = d.directions.map((p, n) => {
              const name = n ? 'Reverse' : 'Forward';
              if (!p.valid) return name + ': unavailable';
              return name + ': ' + (p.contacts.length ? p.contacts.length + ' contact(s), first at ' + p.contacts[0].distance + ' m' : 'clear');
            });
            say('Sedan footprint • ' + lanes.join(' • ') + ' (' + d.backend + ')');
          } catch { say('Road clearance unavailable.'); }
        }]);
    }
  });
  g.setLineDash([]);
  const damaged = new Map(S.damaged_buildings);
  const reach = Math.hypot(w, hh) / 2 / k + 60;
  for (const b of map.buildings) {
    if (Math.abs(b.x - view.x) > reach || Math.abs(b.y - view.y) > reach) continue;
    const own = FACILITIES.has(b.kind);
    g.fillStyle = own ? c.facility : c.building;
    if (b.agency >= 0 && (filter < 0 || filter === b.agency)) g.fillStyle = S.agencies[b.agency].colour;
    g.fill(walls(b));
    if (own && Math.max(b.w, b.d) * k < 7) g.fillRect(b.x - 3.5 / k, b.y - 3.5 / k, 7 / k, 7 / k);
    if (damaged.has(b.id)) { g.strokeStyle = c.critical; g.lineWidth = 3 / k; g.stroke(walls(b)); }
    if (selected && selected.kind === 'building' && selected.id === b.id) { g.strokeStyle = c.ink; g.lineWidth = 2.5 / k; g.stroke(walls(b)); }
  }
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  map.edges.forEach((e, i) => { if (S.roads[i][2]) { const [x, y] = toScreen((e.x1 + e.x2) / 2, (e.y1 + e.y2) / 2); g.lineWidth = 3; g.strokeStyle = c.critical; g.beginPath(); g.moveTo(x - 6, y - 6); g.lineTo(x + 6, y + 6); g.moveTo(x + 6, y - 6); g.lineTo(x - 6, y + 6); g.stroke(); } });
  g.font = `600 13px ${c.font}`; g.textAlign = 'left';
  if (map.districts.length > 1) for (const d of map.districts) { const [x, y] = toScreen(d.x, d.y); label(d.name, x + 4, y - 7, c.ink); }

  if (overlay === 'activity' || k > 1.5) for (const a of S.agents) {
    if (a[0] === 1) continue;
    const [x, y] = toScreen(...where(a[0] + ':' + a[3], a[1], a[2]));
    if (x < -9 || y < -9 || x > w + 9 || y > hh + 9) continue;
    g.fillStyle = a[0] === 0 ? c.soft : c.ink;
    const s = a[0] === 0 ? (a[5] === 0 ? 1.7 : 2.6) : 3.6;
    if (a[0] === 0) { g.beginPath(); g.arc(x, y, s, 0, 7); g.fill(); } else g.fillRect(x - s, y - s, 2 * s, 2 * s);
    hits.push([x, y, 7, () => ({ title: ['Civilian', '', 'Bus', 'Delivery vehicle', 'Repair crew', 'Vessel'][a[0]] + (a[0] === 0 ? ['on foot', 'driving', 'on public transport'].map(s => ', ' + s)[a[5]] : '') }), null]);
  }
  for (const d of S.damages) {
    const [x, y] = toScreen(d.x, d.y), sel = selected && selected.kind === 'damage' && selected.id === d.id;
    g.beginPath(); g.moveTo(x, y - 7); g.lineTo(x + 7, y); g.lineTo(x, y + 7); g.lineTo(x - 7, y); g.closePath();
    g.fillStyle = c.warnFill; g.fill(); g.lineWidth = sel ? 3 : 1.5; g.strokeStyle = sel ? c.ink : c.surface; g.stroke();
    hits.push([x, y, 11, () => ({ title: d.label, detail: words(map.stages[d.stage]) + (d.stage === 5 ? ', ' + pct(d.progress) : '') }), () => { selected = { kind: 'damage', id: d.id }; tab = 'recovery'; render(); }]);
  }
  for (const u of S.units) {
    if (filter >= 0 && u.agency !== filter) continue;
    const [x, y] = toScreen(...where('u' + u.id, u.x, u.y)), a = S.agencies[u.agency], sel = selected && selected.kind === 'unit' && selected.id === u.id;
    if (u.status === 'station' && k < 1.2) continue;
    const r = u.status === 'responding' ? 7 : 5.5;
    g.beginPath(); g.roundRect(x - r, y - r, 2 * r, 2 * r, 2.5); g.fillStyle = a.colour; g.fill();
    g.lineWidth = 2; g.strokeStyle = sel || u.status === 'responding' ? c.ink : c.surface; g.stroke();
    if (sel || k > 2.6) { g.font = `600 12px ${c.font}`; label(u.callsign, x + r + 4, y + 4, c.ink); }
    hits.push([x, y, 12, () => ({ title: u.callsign, detail: `${words(u.vehicle)}, ${words(u.status).toLowerCase()}. Click to follow.` }), () => { selected = { kind: 'unit', id: u.id, follow: true }; view.k = Math.max(view.k, 2.2); }]);
  }
  for (const i of S.incidents) {
    if (filter >= 0 && i.lead !== filter) continue;
    const [x, y] = toScreen(i.x, i.y), r = 9 + 7 * i.severity, sel = selected && selected.kind === 'incident' && selected.id === i.id;
    g.beginPath(); g.moveTo(x, y - r); g.lineTo(x + r, y + r * 0.75); g.lineTo(x - r, y + r * 0.75); g.closePath();
    g.fillStyle = i.lawful ? c.series : c.critical; g.fill(); g.lineWidth = sel ? 3.5 : 2; g.strokeStyle = sel ? c.ink : c.surface; g.stroke();
    hits.push([x, y, 15, () => ({ title: i.type, detail: `${severity(i.severity)[1]}, ${words(i.status).toLowerCase()}, ${S.agencies[i.lead].short}` }), () => { selected = { kind: 'incident', id: i.id }; tab = 'incidents'; render(); }]);
  }
}
function label(text, x, y, colour) { g.lineWidth = 3.5; g.strokeStyle = C.surface; g.lineJoin = 'round'; g.strokeText(text, x, y); g.fillStyle = colour; g.fillText(text, x, y); }

let C;
function colours() { C = { ground: css('--ground'), block: css('--block'), building: css('--building'), facility: css('--facility'), road: css('--road'), edge: css('--road-edge'), water: css('--water'), ink: css('--ink'), soft: css('--soft'), surface: css('--surface'), critical: css('--critical'), series: css('--series'), warnFill: '#f2a600', font: css('--font') }; }
matchMedia('(prefers-color-scheme: dark)').addEventListener('change', colours);

function legend() {
  const o = $('overlay').value, f = +$('agencyFilter').value, row = (style, t) => h('div', { class: 'row' }, h('i', { style }), t);
  const scale = (title, a, b) => [h('b', {}, title), h('div', { class: 'ramp', style: `background:linear-gradient(90deg,${RAMP.join(',')})` }), h('div', { class: 'ends' }, h('span', {}, a), h('span', {}, b))];
  $('legend').replaceChildren(...(o === 'load' ? [...scale('Traffic load', 'Free', 'Over capacity'), row(`background:${C.warnFill}`, 'Stopped vehicle obstruction')] : o === 'condition' ? scale('Road wear', 'Sound', 'Failed') : o === 'confidence' ? scale('Public confidence', '0%', '100%')
    : o === 'jurisdiction' ? (f < 0 ? [h('span', {}, 'Choose an agency to see its mandate.')] : [h('b', {}, S.agencies[f].name), row(`background:${RAMP[3]}`, 'Primary mandate'), row(`background:${RAMP[0]}`, 'Supporting, or some roads only'), h('div', { class: 'muted' }, 'Covers ' + map.jurisdiction[f].incidents.map(k => (map.incident_types.find(t => t.key === k) || { label: k }).label.toLowerCase()).join(', ') + '.')])
      : [row(`background:${C.critical};clip-path:polygon(50% 0,100% 100%,0 100%)`, 'Incident'), row(`background:${C.series};clip-path:polygon(50% 0,100% 100%,0 100%)`, 'Lawful assembly'), row(`background:${C.warnFill};clip-path:polygon(50% 0,100% 50%,50% 100%,0 50%)`, 'Damage under repair'), row(`border:2px solid ${C.ink}`, 'Agency unit; dark edge when responding')]));
}
$('overlay').onchange = legend; $('agencyFilter').onchange = legend; $('fit').onclick = () => { selected = null; fit(); };
$('follow').onclick = () => { selected = null; };
$('feedTopic').onchange = () => { $('feed').scrollTop = 0; feed(); };

let drag = null;
const nearest = e => { const b = canvas.getBoundingClientRect(), x = e.clientX - b.left, y = e.clientY - b.top; let best = null, d = 1e9; for (const q of hits) { const r = Math.hypot(q[0] - x, q[1] - y); if (r < q[2] && r <= d) best = q, d = r; } return [best, x, y]; };
canvas.addEventListener('pointerdown', e => { drag = [e.clientX, e.clientY, view.x, view.y, false]; canvas.setPointerCapture(e.pointerId); });
canvas.addEventListener('pointermove', e => {
  if (drag) { const dx = e.clientX - drag[0], dy = e.clientY - drag[1]; if (Math.hypot(dx, dy) > 4) { drag[4] = true; if (selected) selected.follow = false; } if (drag[4]) { view.x = drag[2] - dx / view.k; view.y = drag[3] - dy / view.k; } }
  const [q, x, y] = nearest(e), [wx, wy] = toWorld(x, y);
  let info = q && q[3]();
  if (!info && map) { const b = map.buildings.find(b => Math.abs(b.x - wx) < b.w / 2 && Math.abs(b.y - wy) < b.d / 2); if (b) info = { title: b.name, detail: `${words(b.kind)}, ${b.floors} ${b.floors === 1 ? 'floor' : 'floors'}` }; }
  $('tip').hidden = !info || (drag && drag[4]);
  if (info) { $('tip').replaceChildren(info.title, info.detail ? h('small', {}, info.detail) : ''); $('tip').style.left = Math.min(x + 14, canvas.clientWidth - 230) + 'px'; $('tip').style.top = y + 14 + 'px'; }
});
canvas.addEventListener('pointerup', e => { if (drag && !drag[4]) { const [q] = nearest(e); if (q && q[4]) q[4](); } drag = null; });
canvas.addEventListener('pointerleave', () => { $('tip').hidden = true; });
canvas.addEventListener('wheel', e => { e.preventDefault(); const b = canvas.getBoundingClientRect(), p = [e.clientX - b.left, e.clientY - b.top], [x, y] = toWorld(...p); view.k = Math.max(0.05, Math.min(9, view.k * Math.exp(-e.deltaY * 0.0014))); const [u, v] = toWorld(...p); view.x += x - u; view.y += y - v; }, { passive: false });
canvas.addEventListener('keydown', e => { const s = 60 / view.k, m = { ArrowLeft: [-s, 0], ArrowRight: [s, 0], ArrowUp: [0, -s], ArrowDown: [0, s] }[e.key]; if (m) { view.x += m[0]; view.y += m[1]; e.preventDefault(); } if (e.key === '+' || e.key === '=') view.k *= 1.25; if (e.key === '-') view.k /= 1.25; });
addEventListener('keydown', e => { if (e.key === ' ' && !/INPUT|SELECT|BUTTON|TEXTAREA|SUMMARY/.test(e.target.tagName)) { e.preventDefault(); post('/api/speed', { speed: lastSpeed ? 0 : 60 }).then(() => poll(true)); } });

// --- polling --------------------------------------------------------------------------------------------------------------------------
let busy = false, lastSpeed = 0, frame = 0;
// Redrawing a panel under the user's hand would drop a slider drag or a half-typed number.
const editing = () => $('panel').matches(':active') || (document.activeElement && $('panel').contains(document.activeElement) && /number|text/.test(document.activeElement.type || ''));
async function poll(force) {
  if (busy) { if (!force) return; while (busy) await new Promise(r => setTimeout(r, 20)); }
  busy = true;
  let answered = false;
  try {
    const r = await get('/api/state');
    if (!r.state) throw 0;
    answered = true;
    interval = received ? Math.min(1500, Math.max(200, performance.now() - received)) : 500;
    S = r.state; received = performance.now(); lastSpeed = r.speed; remember(); header(r.speed); feed();
    if ((force || frame++ % 3 === 0) && !editing()) { const top = $('panel').scrollTop, focus = document.activeElement && $('panel').contains(document.activeElement) ? [...$('panel').querySelectorAll('button,input,summary')].indexOf(document.activeElement) : -1, open = new Set([...$('panel').querySelectorAll('details[open]')].map(d => d.dataset.key)); render(); for (const d of $('panel').querySelectorAll('details')) if (open.has(d.dataset.key)) d.open = true; $('panel').scrollTop = top; if (focus >= 0) [...$('panel').querySelectorAll('button,input,summary')][focus]?.focus({ preventScroll: true }); }
  } catch (e) { if (answered) console.error(e); say(answered ? 'Part of this page could not be shown.' : 'The simulation server does not answer. Is it still running?'); } finally { busy = false; }
}
async function start() {
  map = await get('/api/map'); selected = null; agency = null; tab = 'briefing'; lastPos.clear(); nextPos.clear();
  await poll(true);
  const f = $('agencyFilter'); f.replaceChildren(h('option', { value: '-1' }, 'All'), ...S.agencies.map(a => h('option', { value: String(a.id) }, a.short)));
  const topics = ['incident', 'agency', 'leadership', 'recovery', 'accountability', 'population', 'economy', 'director', 'system'];
  $('feedTopic').replaceChildren(h('option', { value: '' }, 'All'), ...topics.map(t => h('option', { value: t }, words(t))));
  document.title = map.name + ' command centre';
  legend(); fit();
}
colours();
start().then(() => { setInterval(poll, 400); draw(); });
