// SPDX-License-Identifier: Apache-2.0
// Playwright serializes this function into the browser. Count distinct rendered
// frames, not polling intervals: software rendering can take several seconds.
export function selectionReady(pausedAt) {
  const o = window.observer, s = o.spectator, item = s.picked.first;
  if (o.state().now !== pausedAt || o.time() !== pausedAt || o.travelling() || !item) {
    window.__metroSelectionStable = null;
    return false;
  }
  const w = s.where(item), p = w && s.project(w.x, w.y + 0.9, w.z);
  if (!p?.seen || !Number.isFinite(p.px) || !Number.isFinite(p.py)) {
    window.__metroSelectionStable = null;
    return false;
  }
  const frame = o.renderer.info.render.frame, previous = window.__metroSelectionStable;
  if (previous?.key === item.key && previous.frame === frame) return false;
  const stable = previous?.key === item.key && Math.hypot(p.px - previous.px, p.py - previous.py) < 1;
  const count = stable ? previous.count + 1 : 1;
  window.__metroSelectionStable = { key: item.key, frame, px: p.px, py: p.py, count };
  return count >= 3;
}
