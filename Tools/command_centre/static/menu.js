// SPDX-License-Identifier: Apache-2.0
// The main menu: which kind of game, and where to go on. The server keeps the saves of the two kinds apart.
import { settings } from './styles.js';
import { replaceSession } from './menu-session.js';
const GROUPS = ['Ashgrove Crew', 'Lantern Court', 'Redwater Company', 'Kestrel Line', 'Ninth Quay', 'Hollow Ring', 'Saltmarsh Union', 'Copper Street Lot', 'Winter Gate', 'Old Mill Circle'];
const $ = id => document.getElementById(id), GAME = { true: 'observer.html?operations=1', false: './' }, AUTOSAVE = 'Autosave';
const get = async path => (await fetch(path)).json();
const post = async (path, body) => {
  const response = await fetch(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  const result = await response.json();
  return response.ok ? result : { error: result?.error || 'the request failed' };
};
let currentMode = null, busy = false;
const controls = () => [...document.querySelectorAll('main button, main input, main select')];
const button = (text, onclick, main) => Object.assign(document.createElement('button'), { textContent: text, onclick, className: main ? 'main' : '', type: 'button' });
function say(text, bad = false) { $('status').textContent = text; $('status').classList.toggle('bad', bad); }
function confirmReplace(operations) {
  const dialog = $('replace-session');
  $('replace-message').textContent = operations
    ? 'Starting or loading another campaign replaces the one currently running. Save a separate checkpoint to keep your progress.'
    : 'Loading another city replaces the one currently running. Save a separate checkpoint to keep your progress.';
  dialog.returnValue = 'cancel';
  return new Promise(resolve => {
    dialog.addEventListener('close', () => resolve(dialog.returnValue), { once: true });
    dialog.showModal();
  });
}
async function go(what, operations, request) {
  if (busy) return;
  busy = true;
  const previous = $('status').textContent;
  const states = controls().map(control => [control, control.disabled]);
  states.forEach(([control]) => { control.disabled = true; });
  $('status').setAttribute('aria-busy', 'true');
  try {
    say(what);
    const reply = request ? await replaceSession({
      sameMode: currentMode === operations,
      choose: () => confirmReplace(operations),
      list: () => get('/api/saves?operations=' + Number(operations)),
      save: name => post('/api/save', { name }),
      open: request,
    }) : { ok: true };
    if (reply.cancelled) { say(previous); return; }
    if (reply.ok && !reply.error) { location.href = GAME[operations]; return; }
    say(`That did not work: ${reply.error || 'the request failed'}.${reply.checkpoint ? ' Your checkpoint: ' + reply.checkpoint + '.' : ''}`, true);
  } catch {
    say('The game does not answer. Check that its window is still open before trying again.', true);
  } finally {
    busy = false;
    states.forEach(([control, disabled]) => { control.disabled = disabled; });
    $('status').removeAttribute('aria-busy');
  }
}
const load = (name, operations) => go(`Opening ${name}`, operations, () => post('/api/load', { name, operations }));
function saves(box, names, operations) {
  box.replaceChildren(...names.map(n => { const li = document.createElement('li'); li.append(Object.assign(document.createElement('span'), { textContent: n }), Object.assign(button('Load', () => load(n, operations)), { ariaLabel: 'Load ' + n })); return li; }));
}
async function start() {
  const [mode, campaigns, cities] = await Promise.all([get('/api/mode'), get('/api/saves?operations=1'), get('/api/saves?operations=0')]);
  if (mode.error) { say('Only the training yard is open: the game was started without a city.'); return; }
  if (typeof mode.operations !== 'boolean' || !Array.isArray(campaigns) || !Array.isArray(cities)) throw new Error('Invalid menu state');
  currentMode = mode.operations;
  say(mode.operations ? 'A campaign is open.' : `${mode.name} is open.`);
  const form = $('campaign');
  form.seed.value = 1 + Math.floor(Math.random() * 9999);
  const sandbox = $('sandbox'), style = () => form.elements.style.value;
  form.faction.append(...GROUPS.map((name, i) => Object.assign(document.createElement('option'), { value: String(i), textContent: name })));
  form.querySelectorAll('[name=style]').forEach(r => { r.onchange = () => { sandbox.hidden = style() !== 'sandbox'; }; });
  form.onsubmit = e => {
    e.preventDefault();
    // Capture the form before go() disables it; FormData omits disabled fields.
    const body = { seed: Math.round(+form.seed.value), tension: 0.5, profile: form.profile.value, operations: true, settings: settings(style(), Object.fromEntries(new FormData(form))) };
    go('Building the city for the campaign', true, () => post('/api/new', body));
  };
  const goOn = mode.operations ? () => go('Opening the campaign', true) : campaigns.includes(AUTOSAVE) ? () => load(AUTOSAVE, true) : null;
  if (mode.possible) {
    if (goOn) $('operations').append(button('Continue campaign', goOn, true));
    $('operations').append(button('New campaign', () => { form.hidden = !form.hidden; if (!form.hidden) form.querySelector('[name=style]:checked').focus(); }, !goOn));
    if (campaigns.length) $('operations').append(button('Load campaign', () => { $('campaigns').hidden = !$('campaigns').hidden; }));
  } else $('operations').append(Object.assign(document.createElement('p'), { textContent: 'This city has no groups and no law. Start the game with Town12 to play operations.' }));
  saves($('campaigns'), campaigns, true); saves($('cities'), cities, false);
  if (!mode.operations) $('city').append(button('Enter the city', () => go('Opening the city', false), !goOn));
  else $('city').append(cities.includes(AUTOSAVE) ? button('Continue city', () => load(AUTOSAVE, false)) : button('New city', () => go('Building the city', false, () => post('/api/new', { seed: 7, tension: 0.5, profile: 'realism' }))));
  if (cities.length) $('city').append(button('Load city', () => { $('cities').hidden = !$('cities').hidden; }));
}
start().catch(() => say('The game does not answer. Is its window still open?', true));
