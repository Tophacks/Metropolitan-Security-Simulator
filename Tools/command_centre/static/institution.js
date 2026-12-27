// SPDX-License-Identifier: Apache-2.0
// Screens about the security establishment: searches for a chief, agency files, divisions and officers. Below the head of an agency
// everything is read-only: the Director appoints chiefs, sets policy and budget, and judges results.
export function institution({ h, get, order, open, words, money, pct, chart, say, state, map, close, follow, character }) {
  const S = () => state(), agencyName = id => S().agencies[id].short;
  const row = (...cells) => h('tr', {}, cells.map(c => Array.isArray(c) ? h('td', { class: 'r' }, c[0]) : h('td', {}, c)));
  const table = (heads, rows, empty = 'Nothing to show yet.') => rows.length ? h('div', { class: 'scroll' }, h('table', {}, h('thead', {}, h('tr', {}, heads.map(t => Array.isArray(t) ? h('th', { class: 'r' }, t[0]) : h('th', {}, t)))), h('tbody', {}, rows))) : h('p', { class: 'muted' }, empty);
  const link = (text, onclick) => h('button', { class: 'link', onclick }, text);
  const facts = o => h('dl', { class: 'facts' }, Object.entries(o).filter(([, v]) => v !== undefined && v !== '').map(([k, v]) => h('div', {}, h('dt', {}, k), h('dd', {}, String(v)))));
  const list = items => h('ul', { class: 'list' }, items.map(x => h('li', {}, x)));
  const section = (title, items) => items && items.length ? [h('h3', {}, title), list(items)] : [];
  const level = v => v < 0.45 ? 'high' : v < 0.6 ? 'mid' : '';
  const measure = (name, v) => h('div', { class: 'measure' }, h('span', {}, words(name)), h('span', { class: 'bar' }, h('i', { class: level(v), style: `width:${v * 100}%` })), h('span', { class: 'num' }, pct(v)));
  const day = d => 'Day ' + (d + 1);
  const detail = (kind, id) => get(`/api/detail?kind=${kind}&id=${id}`);
  const readOnly = who => h('p', { class: 'muted' }, `For information. ${who}`);

  // --- searching for a chief ----------------------------------------------------------------------------------------------------------
  const searchFor = a => S().establishment.searches.find(q => q.agency === a);
  async function startSearch(a) {
    if (!searchFor(a) && !await order('open_search', { a }, 'The search is open.')) return;
    const q = searchFor(a);
    if (q) await search(q.id);
    else say('The appointment process is no longer open. Review the current chief.');
  }
  async function search(id, chosen) {
    const q = await detail('search', id);
    if (q.error) return say('That search no longer exists.');
    const again = pick => search(id, pick), c = q.candidates.find(c => c.official === chosen);
    if (c) return candidate(q, c, again);
    open(`Chief of the ${agencyName(q.agency)}: appointment board`,
      h('p', { class: 'muted' }, q.open ? `If you have not chosen within ${q.days_left} days, the vice-minister’s office fills a vacant post on its own judgement. Strong outside candidates may withdraw earlier.` : 'This search is closed.'),
      q.open && S().agencies[q.agency].minister_managed && h('div', { class: 'actions' },
        h('button', { disabled: S().establishment.minister_busy_until > S().now, onclick: async () => {
          if (await order('attend_board', { a: id }, 'Attendance recorded. Other executive decisions wait for two simulated hours.')) await search(id);
        } }, 'Attend personally (2 hours)'),
        S().establishment.minister_board === id && h('span', { class: 'muted' }, 'You are attending this board.')),
      table(['Candidate', ['Years'], ['Expects'], 'Evidence so far'], q.candidates.map(c => h('tr', { class: c.withdrawn ? 'muted' : '' },
        h('td', {}, link(c.name, () => again(c.official)), h('div', { class: 'muted' }, words(c.source) + (c.withdrawn ? ', withdrawn' : ''))), h('td', { class: 'r' }, String(c.experience)), h('td', { class: 'r' }, money(c.salary)),
        h('td', {}, ['interview', 'reference', 'assessment'].map(k => [k, c.evidence.filter(e => e.kind === k).length]).filter(x => x[1]).map(([k, n]) => `${n} ${k}${n > 1 ? 's' : ''}`).join(', ') || 'Public record only')))));
  }
  function candidate(q, c, again) {
    const act = async (type, fields, done) => { if (await order(type, { a: q.id, b: c.official, ...fields }, done)) again(c.official); };
    const asked = c.evidence.filter(e => e.kind === 'interview').length, has = k => c.evidence.some(e => e.kind === k);
    const topic = h('select', { 'aria-label': 'Interview topic' }, q.topics.map((t, k) => h('option', { value: String(k) }, words(t))));
    const live = q.open && !c.withdrawn;
    open(c.name,
      h('div', { class: 'actions' }, h('button', { onclick: () => again() }, 'All candidates')),
      facts({ 'Source': words(c.source), 'Experience': c.experience + ' years', 'Expected salary': money(c.salary) }),
      h('h3', {}, 'Proposal for the agency'), h('blockquote', {}, c.proposal), h('p', { class: 'muted' }, 'Hopes ' + c.aspiration + '.'),
      h('h3', {}, 'What you have learned'),
      h('ul', { class: 'list evidence' }, c.evidence.map(e => h('li', {}, h('div', { class: 'line' }, h('span', {}, h('b', {}, words(e.topic)), h('span', { class: 'muted' }, ` ${words(e.kind).toLowerCase()}${e.source && !e.source.includes(e.kind) ? ', ' + e.source : ''}`)), h('span', { class: 'muted' }, words(e.weight))), h('div', {}, e.text)))),
      live && S().agencies[q.agency].minister_managed && h('div', { class: 'actions' }, topic, h('button', { disabled: asked >= 3, onclick: () => act('interview_candidate', { c: +topic.value }) }, asked >= 3 ? 'Three interviews held' : 'Interview'),
        h('button', { disabled: has('reference'), onclick: () => act('check_references', {}) }, 'Check references'),
        h('button', { disabled: has('assessment'), onclick: () => act('commission_assessment', {}) }, 'Commission assessment, $18k')),
      live && h('p', { class: 'muted' }, 'People present themselves favourably in interviews and referees are chosen by the candidate. Tested results are the most reliable and still not certain.'),
      ...section('Employment', c.employment), ...section('Education', c.education), ...section('Career in this city', c.career),
      live && S().agencies[q.agency].minister_managed && h('div', { class: 'actions' }, h('button', { class: 'main', onclick: async () => { if (await order('appoint_leader', { a: q.agency, b: 0, c: c.official }, `${c.name} leads the ${agencyName(q.agency)}.`)) close(); } }, `Appoint ${c.name}`)));
  }
  function dismiss(a, p) {
    open(`Dismiss ${p.holder.name}?`, h('p', {}, `The agency pays half a year’s salary (${money(p.holder.salary / 2)}), projects pause and staff lose a steady hand for months. A deputy acts while a search for a successor opens.`),
      h('div', { class: 'actions' }, h('button', { class: 'main', onclick: async () => { if (await order('dismiss_leader', { a, b: 0 }, 'Dismissed. A deputy will act until a successor is chosen.')) close(); } }, 'Dismiss'), h('button', { onclick: close }, 'Keep')));
  }

  // --- people -------------------------------------------------------------------------------------------------------------------------
  async function official(id) {
    const d = await detail('official', id), o = d.official;
    open(o.name, h('p', { class: 'muted' }, o.post || 'Holds no post at present'),
      facts({ 'Experience': o.experience + ' years', 'Salary': money(o.salary), 'Working relationship': words(o.relationship), 'Appears': words(o.demeanour), 'Known approach': o.approach || 'Not yet clear', 'Mentor': d.mentor }),
      d.proposal && h('blockquote', {}, d.proposal), h('p', { class: 'muted' }, 'Hopes ' + d.aspiration + '.'),
      ...(d.decisions.length ? [h('h3', {}, 'Decisions'), decisions(d.decisions)] : []),
      ...(d.tenures.length ? [h('h3', {}, 'Time as chief'), tenures(d.tenures)] : []),
      ...section('Employment', d.employment), ...section('Education', d.education), ...section('Disciplinary record', d.discipline), ...section('Career in this city', d.career),
      ...section('Remembers', d.memories.slice(-8).reverse().map(m => `${words(m.kind)}, ${m.clock}`)),
      ...(d.relations.length ? [h('h3', {}, 'Relations'), list(d.relations.map(r => h('div', { class: 'line' }, r.name, h('span', { class: 'muted' }, words(r.kind)))))] : []));
  }
  async function officer(id, back) {
    const d = await detail('member', id);
    open(d.name, back && h('div', { class: 'actions' }, h('button', { onclick: back }, 'Back')),
      h('p', { class: 'muted' }, `${words(d.rank)}, ${d.division_name || agencyName(d.agency)}`),
      facts({ 'Status': words(d.status), 'Age': d.age, 'Experience': Math.round(d.experience) + ' years', 'Qualification': words(d.qualification), 'Health': pct(d.health), 'Rest': words(d.fatigue), 'Morale': words(d.morale), 'Injuries': d.injuries, 'Complaints': d.complaints, 'Commendations': d.commendations, 'Equipment weight': d.load + ' kg' }),
      h('div', { class: 'actions' }, d.unit >= 0 && h('button', { onclick: () => { close(); follow(d.unit); } }, 'Follow on the map'), d.unit >= 0 && h('a', { class: 'button', href: `observer.html?follow=officer:${id}`, target: '_blank' }, 'Watch in 3D'), S().individual_officers && h('button', { onclick: () => character(id) }, 'Personal file')),
      h('h3', {}, 'Issued equipment'), table(['Item', 'Category', 'Carried', ['Condition']], d.equipment.map(e => row(e.name, words(e.category), words(e.state), [pct(e.condition)]))),
      readOnly('Commanders assign officers and equipment.'));
  }

  // --- shared pieces ------------------------------------------------------------------------------------------------------------------
  const decisions = v => h('ul', { class: 'list' }, v.map(d => h('li', {}, h('div', { class: 'line' }, h('span', {}, h('b', {}, d.official_name), ' ' + d.text), h('span', { class: 'muted' }, d.clock.split(',').slice(0, 2).join(','))), h('div', { class: 'muted' }, words(d.why) + '.'), h('div', { class: 'muted' }, 'Since then: ' + d.result + '.'))));
  const mean = v => v.reduce((a, b) => a + b, 0) / v.length;
  const tenures = v => table(['Chief', 'From', 'To', ['Results then'], ['At the end'], 'Ended'], [...v].reverse().map(t => row(h('span', {}, link(t.name, () => official(t.official)), t.acting ? ' (acting)' : ''), day(t.from), t.to < 0 ? 'Today' : day(t.to), [pct(mean(t.start))], [pct(mean(t.end))], t.to < 0 ? 'In office' : words(t.why))));

  // --- the file of one agency ---------------------------------------------------------------------------------------------------------
  const PAGES = {
    organisation: ['Organisation', async a => {
      const d = await detail('organisation', a), live = d.divisions.filter(x => x.status !== 'dissolved'), gone = d.divisions.filter(x => x.status === 'dissolved');
      const box = (title, name, open, extra) => h('div', { class: 'post' }, h('small', {}, title), open ? link(name, open) : h('span', {}, name || 'Vacant'), extra ? h('small', {}, extra) : null);
      const [chief, ...deputies] = d.positions, person = p => box(p.title + (p.acting ? ', acting' : ''), p.name, p.official >= 0 && (() => official(p.official)));
      return [h('div', { class: 'chartrow' }, box('Security minister', 'You')), h('div', { class: 'chartrow' }, person(chief)), h('div', { class: 'chartrow' }, deputies.map(person)),
        h('div', { class: 'chartrow wrap' }, live.map(x => box(x.name, x.commander_name, x.commander >= 0 && (() => official(x.commander)), `${x.members} staff${x.members < x.posts ? ` of ${x.posts}` : ''}, ready ${pct(x.readiness)}`))),
        h('p', { class: 'muted' }, `Way of working: ${d.culture.toLowerCase()}. Training standard ${pct(d.training_standard)}.${d.recruitment_focus ? ` Recruiting for ${words(d.recruitment_focus).toLowerCase()}.` : ''}`),
        ...(gone.length ? [h('h3', {}, 'Dissolved'), list(gone.map(x => `${x.name}, ${day(x.dissolved).toLowerCase()}`))] : [])];
    }],
    divisions: ['Divisions', async a => {
      const d = await detail('organisation', a);
      return [readOnly('The chief decides which divisions exist and who commands them.'), table(['Division', 'Commander', ['Staff'], ['Vehicles'], ['Calls'], ['Success'], ['Ready']], d.divisions.filter(x => x.status !== 'dissolved').map(x => row(h('span', {}, link(x.name, () => division(x.id)), x.status === 'active' ? '' : h('div', { class: 'muted' }, words(x.status))), x.commander_name || 'Vacant', [x.members], [x.vehicles], [x.calls], [x.calls ? pct(x.successes / x.calls) : '–'], [pct(x.readiness)])))];
    }],
    results: ['Performance', async a => {
      const d = await detail('results', a), total = Math.floor(S().now / 2592000), rows = d.months.map((m, i) => [(total - d.months.length + i + 1) * 30 - 1, ...m]);
      const past = d.months.at(-13) || d.months[0];
      return [h('p', { class: 'muted' }, 'Twelve measures, judged together. A quiet month on one of them says little about the whole.'), ...d.measures.map((n, k) => measure(n, d.scores[k])),
        ...(rows.length > 1 ? [h('h3', {}, 'Over time'), h('div', { class: 'charts' }, d.measures.map((n, k) => chart(rows, words(n), k + 1, pct, [0, 1])))] : []),
        ...(past ? [h('h3', {}, 'Change ' + (d.months.length > 12 ? 'in a year' : 'since the start')), h('p', {}, d.measures.map((n, k) => [n, d.scores[k] - past[k]]).filter(x => Math.abs(x[1]) >= 0.03).sort((x, y) => y[1] - x[1]).map(([n, v]) => `${words(n)} ${v > 0 ? '+' : '−'}${Math.round(Math.abs(v) * 100)}`).join(', ') || 'Hardly any.')] : []),
        h('h3', {}, 'Reviews by the oversight commission'), d.reviews.length ? list([...d.reviews].reverse().map(r => [h('div', { class: 'line' }, h('b', {}, r.chief), h('span', { class: 'muted' }, r.clock)), h('div', {}, r.finding)]).map(x => h('div', {}, x))) : h('p', { class: 'muted' }, 'The commission reports once a year.'),
        h('div', { class: 'actions' }, h('button', { onclick: () => order('commission_review', { a }, 'The review is published.').then(ok => ok && file(a, 'results')) }, 'Commission a review now, $30k')),
        S().agencies[a].minister_managed && h('h3', {}, 'Your evaluation of the chief'), S().agencies[a].minister_managed && h('p', { class: 'muted' }, 'It is recorded and remembered. Praise builds trust; an unfair verdict costs it.'),
        S().agencies[a].minister_managed && h('div', { class: 'actions' }, [['Strong', 0.9], ['Satisfactory', 0.6], ['Below expectations', 0.2]].map(([t, x]) => h('button', { onclick: () => order('evaluate_chief', { a, x }, 'Your evaluation is on file.') }, t)))];
    }],
    decisions: ['Decisions', async a => { const d = await detail('organisation', a); return [d.decisions.length ? decisions(d.decisions) : h('p', { class: 'muted' }, 'The chief plans once a month. No plan has been made yet.')]; }],
    policy: ['Policy outcomes', async a => {
      const d = await detail('results', a), first = d.months[0] || d.scores;
      return [h('p', { class: 'muted' }, 'Your direction, what the agency practises, and how results moved since records began.'), table(['Policy', ['Direction'], ['Practice'], ['Gap']], d.policies.map(p => row(words(p.policy), [pct(p.directive)], [pct(p.practice)], [Math.round((p.practice - p.directive) * 100) + ' pts']))),
        h('h3', {}, 'Results since records began'), table(['Measure', ['Then'], ['Now']], d.measures.map((n, k) => row(words(n), [pct(first[k])], [pct(d.scores[k])])))];
    }],
    procurement: ['Procurement', async a => {
      const d = await detail('procurement', a);
      return [readOnly('Commanders propose, deputies and the chief approve.'), table(['Order', ['Cost'], 'Supplier', 'State', 'Reason'], d.orders.map(o => row(h('span', {}, `${o.quantity} × ${o.model}`, h('div', { class: 'muted' }, `${day(o.day)}, proposed by ${o.proposed_by || 'the stores'}`)), [money(o.cost)], o.supplier, h('span', { class: { failed: 'sev high', delayed: 'sev mid', refused: 'sev mid' }[o.status] || '' }, words(o.status), o.status === 'ordered' || o.status === 'delayed' ? h('div', { class: 'muted' }, 'due ' + day(o.due).toLowerCase()) : null), h('span', {}, words(o.reason), o.note ? h('div', { class: 'muted' }, o.note) : null))), 'Nothing has been ordered yet.'),
        h('h3', {}, 'Suppliers'), table(['Supplier', ['Price level'], ['Delivered'], ['Late'], ['Failed']], d.suppliers.map(s => row(s.name + (s.trading ? '' : ' (closed)'), [pct(s.price)], [s.delivered], [s.late], [s.failed])))];
    }],
    inventory: ['Equipment', async a => {
      const d = await detail('inventory', a);
      return [readOnly('Agencies choose, issue and maintain their own equipment.'), table(['Category', ['In service'], ['Stored'], ['Workshop'], ['Missing'], ['Condition'], ['Value']], d.categories.map(c => row(words(c.category), [c.in_service], [c.stored], [c.workshop], [c.missing], [pct(c.condition)], [money(c.value)]))),
        h('h3', {}, 'Latest items'), table(['Item', 'Held by', 'State', ['Condition']], d.items.map(i => row(h('span', {}, `No. ${i.id} ${i.model}`, i.replaces >= 0 ? h('div', { class: 'muted' }, `replaces no. ${i.replaces}`) : null), i.holder || i.location || i.division, words(i.status), [pct(i.condition)])))];
    }],
    finance: ['Finances', async a => {
      const d = await detail('finance', a), s = d.spent;
      return [facts({ 'Monthly income': money(d.income), 'General balance': money(d.balance), 'Earmarked accounts': money(d.earmarked_funds), 'Total cash': money(d.total_cash) }), h('h3', {}, 'Internal accounts'), table(['Account', ['Share'], ['Available'], ['Spent in total']], d.accounts.map(x => row(words(x.name), [pct(x.share)], [money(x.available)], [money(x.spent)]))),
        h('h3', {}, 'Other spending since the start'), table(['Purpose', ['Amount']], Object.entries(s).map(([k, v]) => row(words(k), [money(v)]))), h('p', { class: 'muted' }, 'You set the agency’s share of the envelope. The chief divides it.')];
    }],
    complaints: ['Complaints', async a => {
      const { cases } = await detail('complaints', a), part = (title, v) => [h('h3', {}, title), v.length ? list(v.map(c => h('div', {}, h('div', { class: 'line' }, h('b', {}, words(c.kind)), h('span', { class: 'muted' }, words(c.stage))), h('div', {}, c.text), h('div', { class: 'muted' }, `Opened ${day(c.opened).toLowerCase()}, with ${c.reviewer}.`), c.outcome && h('div', { class: c.upheld ? 'sev mid' : 'muted' }, c.outcome)))) : h('p', { class: 'muted' }, 'None.')];
      return [facts({ 'Open': cases.filter(c => c.closed < 0).length, 'Upheld': cases.filter(c => c.upheld).length, 'On record': cases.length }), ...part('Under investigation', cases.filter(c => c.closed < 0)), ...part('Closed', cases.filter(c => c.closed >= 0))];
    }],
    leaders: ['Past chiefs', async a => { const d = await detail('organisation', a); return [h('p', { class: 'muted' }, 'Results are the average of twelve measures. What a chief leaves behind often shows only in the successor’s first year.'), tenures(d.tenures)]; }],
  };
  async function file(a, page = 'organisation') {
    const body = await PAGES[page][1](a);
    open(S().agencies[a].name, h('nav', { class: 'pages', 'aria-label': 'Agency file' }, Object.entries(PAGES).map(([k, [name]]) => h('button', { 'aria-current': k === page ? 'page' : 'false', onclick: () => file(a, k) }, name))), h('div', { class: 'page' }, body));
  }
  async function division(id) {
    const d = await detail('division', id), back = () => division(id);
    open(`${d.name}, ${agencyName(d.agency)}`, h('div', { class: 'actions' }, h('button', { onclick: () => file(d.agency, 'divisions') }, 'All divisions'), d.commander >= 0 && h('a', { class: 'button', href: `observer.html?follow=division:${id}`, target: '_blank' }, 'Watch in 3D')),
      facts({ 'Commander': d.commander_name || 'Vacant', 'Supervisor': d.supervisor || 'None', 'Working on': words(d.focus || 'routine'), 'Calls': d.calls, 'Succeeded': d.successes, 'Failed': d.failures }),
      measure('readiness', d.readiness), measure('training', d.training), measure('equipment', d.equipment),
      h('h3', {}, 'Staff'), table(['Name', 'Status', 'Qualification', ['Health'], ['Equipment']], d.staff.map(p => row(link(p.name, () => officer(p.id, back)), p.unit >= 0 ? 'On patrol' : words(p.status), words(p.qualification), [pct(p.health)], [pct(p.kit)]))),
      h('h3', {}, 'Equipment required'), table(['Category', ['Required'], ['Issued']], d.requirements.map(r => row(words(r.category), [r.required], [h('span', { class: r.issued < r.required ? 'sev mid' : '' }, String(r.issued))]))),
      d.fleet.length > 0 && h('p', {}, h('b', {}, 'Vehicles: '), d.fleet.join(', ')), ...section('History', [...d.history].reverse()), readOnly('The commander runs this division.'));
  }

  // --- parts of existing panels -------------------------------------------------------------------------------------------------------
  /** What officials say to the Director; shown with the other decisions. */
  function concerns() {
    const v = S().establishment.concerns, live = v.filter(c => c.open), past = v.filter(c => !c.open);
    return [h('h3', {}, 'Concerns and advice from chiefs'),
      live.length ? h('ul', { class: 'list' }, live.map(c => h('li', {}, h('div', { class: 'line' }, h('b', {}, agencyName(c.agency)), h('span', { class: 'muted' }, words(c.kind))), h('div', {}, c.text),
        S().agencies[c.agency].minister_managed && h('div', { class: 'actions' }, h('button', { class: 'main', onclick: () => order('answer_concern', { a: c.id, b: 1 }, 'Accepted.') }, c.policy >= 0 && c.suggested > 0 ? `Accept, set ${pct(c.suggested)}` : 'Accept'), c.kind !== 'legal_objection' && h('button', { onclick: () => order('answer_concern', { a: c.id, b: 0 }, 'Your reasons are on file.') }, 'Decline'))))) : h('p', { class: 'muted' }, 'No chief has raised a concern.'),
      past.length > 0 && h('details', {}, h('summary', {}, `Answered recently (${past.length})`), list(past.map(c => `${agencyName(c.agency)}: ${c.text} ${words(c.outcome)}.`)))];
  }
  /** Active searches are existing simulation state, not manufactured meetings.
   * Attendance is optional: the delegated office fills vacancies if no choice
   * is made. Viewing a board does not change the state or postpone its deadline.
   */
  function boards() {
    const active = S().establishment.searches.filter(q => S().agencies[q.agency].minister_managed).sort((a, b) => a.days_left - b.days_left || a.agency - b.agency);
    return [h('h3', {}, 'Appointment boards'),
      h('p', { class: 'muted' }, 'Routine searches are delegated to the vice-minister’s office. Review a search at any time. Personal attendance takes two simulated hours; otherwise vacant posts are filled without you.'),
      S().establishment.minister_busy_until > S().now && h('p', { class: 'muted' }, `Minister attending a board · ${Math.ceil((S().establishment.minister_busy_until - S().now) / 60)} minutes remaining.`),
      active.length ? h('ul', { class: 'list' }, active.map(q => h('li', {},
        h('div', { class: 'line' }, h('b', {}, agencyName(q.agency)), h('span', { class: 'muted' }, `${q.days_left} days left`)),
        h('div', { class: 'line' }, h('span', {}, `${q.candidates} available candidates`),
          h('button', { onclick: () => search(q.id), 'aria-label': `Review appointment board: ${S().agencies[q.agency].name}` }, 'Review board'))))) : h('p', { class: 'muted' }, 'No active appointment boards.')];
  }
  /** Leadership part of the agency panel. */
  function leadership(a) {
    const [chief] = a.positions, q = searchFor(a.id), e = S().establishment.agencies[a.id];
    const line = (p, action) => h('li', {}, h('div', { class: 'line' }, h('span', {}, p.holder ? link(p.holder.name, () => official(p.holder.id)) : h('span', { class: 'sev high' }, 'Vacant'), h('span', { class: 'muted' }, ` ${p.title}${p.acting ? ', acting' : ''}`)), action || null), p.holder && p.holder.reason ? h('div', { class: 'muted' }, 'Last decision: ' + words(p.holder.reason) + '.') : null);
    return [h('h3', {}, 'Leadership'),
      h('ul', { class: 'list' }, line(chief, a.minister_managed && chief.holder && !chief.acting && h('button', { onclick: () => dismiss(a.id, chief) }, 'Dismiss'))),
      a.minister_managed && h('div', { class: 'actions' }, h('button', { class: q ? 'main' : '', onclick: () => startSearch(a.id) }, q ? `Candidates for chief (${q.candidates})` : 'Look for a new chief')),
      h('p', { class: 'muted' }, (a.minister_managed ? 'You appoint the chief. The chief appoints deputies and commanders.' : 'An independent authority appoints this leadership. You may review its results.') + (e.successor ? ` ${e.successor} is being prepared as successor.` : ''))];
  }
  return { concerns, boards, leadership, official, officer, division, file, search };
}
