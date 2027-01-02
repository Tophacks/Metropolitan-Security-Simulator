// SPDX-License-Identifier: Apache-2.0
// The three ways to play a campaign, as settings of the simulation. Whatever is left open is up to the campaign.
const FIELDS = ['control', 'kind', 'ground', 'faction', 'size', 'arms', 'difficulty', 'intensity', 'hour', 'sky'];
export function settings(style, form = {}) {
  if (style === 'command') return { control: 1 };
  if (style !== 'sandbox') return {};
  return Object.fromEntries(FIELDS.filter(k => form[k] !== undefined && form[k] !== '').map(k => [k, +form[k]]));
}
