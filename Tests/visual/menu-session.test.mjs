// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { checkpointName, replaceSession } from '../../Tools/command_centre/static/menu-session.js';

const now = () => new Date('2027-01-02T04:11:06Z');
test('a same-second checkpoint cannot replace an existing save, even on Windows', () => {
  const first = checkpointName([], now());
  const second = checkpointName([first.toLowerCase()], now());
  assert.notEqual(first, second);
  assert.match(second, /^[A-Za-z0-9][A-Za-z0-9 _-]{0,39}$/);
  assert.equal(checkpointName([first, second], now()), first + ' 3');
});

function fixture(choice, sameMode = true, saveReply = { ok: true }) {
  const events = [], first = checkpointName([], now());
  const args = {
    sameMode, now,
    choose: async () => { events.push('choose'); return choice; },
    list: async () => { events.push('list'); return [first]; },
    save: async name => { events.push(['save', name]); return saveReply; },
    open: async () => { events.push('open'); return { ok: true }; },
  };
  return { events, args, first };
}

test('save creates a distinct checkpoint before replacing the current session', async () => {
  const { events, args, first } = fixture('save');
  assert.deepEqual(await replaceSession(args), { ok: true, checkpoint: first + ' 2' });
  assert.deepEqual(events, ['choose', 'list', ['save', first + ' 2'], 'open']);
});
test('cancelling never touches the active session', async () => {
  const { events, args } = fixture('cancel');
  assert.deepEqual(await replaceSession(args), { cancelled: true });
  assert.deepEqual(events, ['choose']);
});
test('failing to save blocks replacement', async () => {
  const { events, args } = fixture('save', true, { error: 'disk full' });
  assert.equal((await replaceSession(args)).error, 'disk full');
  assert.equal(events.includes('open'), false);
});
test('an unavailable save list blocks replacement', async () => {
  const { events, args } = fixture('save');
  args.list = async () => ({ error: 'not available' });
  assert.match((await replaceSession(args)).error, /not been replaced/);
  assert.deepEqual(events, ['choose']);
});
test('explicit discard and cross-mode autosaves keep their original path', async () => {
  const discard = fixture('discard'), switchMode = fixture('save', false);
  await replaceSession(discard.args); await replaceSession(switchMode.args);
  assert.deepEqual(discard.events, ['choose', 'open']);
  assert.deepEqual(switchMode.events, ['open']);
});
test('failed replacement returns the name of the saved checkpoint', async () => {
  const { args, first } = fixture('save');
  args.open = async () => ({ error: 'cannot load' });
  assert.deepEqual(await replaceSession(args), { error: 'cannot load', checkpoint: first + ' 2' });
});

test('a lost response after saving still identifies the checkpoint', async () => {
  const { args, first } = fixture('save');
  args.open = async () => { throw new Error('connection closed'); };
  const result = await replaceSession(args);
  assert.match(result.error, /did not confirm/);
  assert.equal(result.checkpoint, first + ' 2');
});
