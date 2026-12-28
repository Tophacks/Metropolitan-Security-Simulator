// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { readFileSync } from 'node:fs';
import { characterOptions, selectAvatar, DEFAULT_AVATAR } from '../../Tools/command_centre/static/physical/character-selection.js';
import { world, run } from './common.mjs';
const registry = JSON.parse(readFileSync(new URL('../../CityAssets/registry.json', import.meta.url)));
const chars = characterOptions(registry);

test('all 50 registered character types, not vehicle/building IDs, may be selected', () => {
    assert.equal(chars.length, 50);
    for (const c of chars) assert.equal(selectAvatar(registry, c.id), c.id);
    assert.equal(selectAvatar(registry, 'police_headquarters'), DEFAULT_AVATAR);
    assert.equal(selectAvatar(registry, '../malicious'), DEFAULT_AVATAR);
    assert.equal(selectAvatar([], 'response_officer'), DEFAULT_AVATAR);
});
test('every avatar can be joined and moved by actual existing Jolt character controller', () => {
    for (const c of chars) {
        const w = world();
        try {
            const id = w.join({ model: c.id, x: 0, y: 0.2, z: 0, yaw: 0 });
            run(w, 0.5);
            const origin = w.frame(id).people.find(p => p.id === id);
            run(w, 1, { [id]: { mx: 1, mz: 0, gait: 'walk' } });
            const moved = w.frame(id).people.find(p => p.id === id);
            assert.equal(moved.model, c.id);
            assert.ok(Math.hypot(moved.x-origin.x, moved.z-origin.z) > 0.1, c.id);
        } finally { w.free(); }
    }
});
