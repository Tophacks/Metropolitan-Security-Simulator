// SPDX-License-Identifier: Apache-2.0
// Only the registry can authorize a character ID. These are visual avatars,
// never appointments or operational commands to institutional officers.
export const DEFAULT_AVATAR = 'investigative_agent';
export function characterOptions(registry) {
  return registry.filter(e => e.category === 'character' && typeof e.id === 'string' && typeof e.name === 'string');
}
export function selectAvatar(registry, requested) {
  const options = characterOptions(registry);
  return options.some(e => e.id === requested) ? requested : DEFAULT_AVATAR;
}
export function configureAvatar(select, registry, requested) {
  for (const e of characterOptions(registry)) select.append(new Option(e.name, e.id));
  if (!select.options.length) select.append(new Option('Federal investigative agent (stand-in)', DEFAULT_AVATAR));
  select.value = selectAvatar(registry, requested);
  return select.value;
}
