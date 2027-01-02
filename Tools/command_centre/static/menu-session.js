// SPDX-License-Identifier: Apache-2.0
// A named checkpoint protects the session from replacement by another save or campaign.
// The server already autosaves when switching between Living City and Operations.
export function checkpointName(names, now = new Date()) {
  const stamp = now.toISOString().replace('T', ' ').slice(0, 19).replaceAll(':', '');
  const base = 'Checkpoint ' + stamp;
  const used = new Set(names.map(n => n.toLowerCase()));
  let name = base, n = 2;
  while (used.has(name.toLowerCase())) name = base + ' ' + n++;
  return name;
}

export async function replaceSession({ sameMode, choose, list, save, open, now }) {
  if (!sameMode) return open();
  const choice = await choose();
  if (choice === 'discard') return open();
  if (choice !== 'save') return { cancelled: true };
  const names = await list();
  if (!Array.isArray(names)) return { error: 'Could not check existing saves. The current session has not been replaced' };
  const name = checkpointName(names, now?.());
  const result = await save(name);
  if (!result?.ok || result.error) return { error: result?.error || 'Checkpoint could not be saved. The current session has not been replaced' };
  try {
    const reply = await open();
    return { ...reply, checkpoint: name };
  } catch {
    return { error: 'The game did not confirm the replacement', checkpoint: name };
  }
}
