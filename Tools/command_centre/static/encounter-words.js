// SPDX-License-Identifier: Apache-2.0
// What happened at one moment of an encounter, in a sentence. People with a key of the form 4n + 2 are officers.
const ORDER = { move_up: 'move up together', surround: 'spread out around the person', take_cover: 'take cover', arrest: 'go and take hold of the person', fall_back: 'fall back' };
const SAY = {
  order: m => `The leading officer tells the others to ${ORDER[m.tool] || 'wait'}`,
  call: () => 'An officer calls on a person to show their hands', show: () => 'The person has something in their hand', put_down: () => 'The person puts down what they held', give_up: () => 'The person gives up',
  attack: m => (m.tool === 'distant' ? 'The person fires' : 'The person lashes out') + (m.effect ? (m.target % 4 === 2 ? ' and an officer is hit' : ' and somebody is hit') : ', nobody is hit'), force: m => `An officer uses a ${(m.tool || 'baton').replaceAll('_', ' ')}` + (m.effect ? '' : ', without effect'),
  fall: m => (m.who % 4 === 2 ? 'An officer goes down' : 'The person goes down'), grapple: () => 'They struggle', restrained: () => 'The person is handcuffed', board: () => 'The person is put into the vehicle', cover: () => 'The person goes behind a corner',
  flee: () => 'The person runs', ask_help: m => (m.tool === 'team' ? 'A response team is requested' : 'An officer asks for assistance'), team_here: () => 'The response team has arrived and forms up', team_moves: () => 'The response team goes forward', aid: () => 'Officers give first aid', hand_over: () => 'An ambulance crew takes over',
  meet: () => 'Two groups face each other',
  draw: m => (m.who % 4 === 2 ? 'An officer draws a sidearm' : 'The person draws a weapon'), holster: m => (m.who % 4 === 2 ? 'An officer puts the sidearm away' : 'The person puts the weapon away'),
  reload: m => (m.who % 4 === 2 ? 'An officer reloads' : 'The person reloads'), wounded: m => (m.who % 4 === 2 ? 'An officer is hurt but goes on' : 'The person is hurt but stays on their feet'),
};
export const words = m => (SAY[m.kind] ? SAY[m.kind](m) : m.kind);
