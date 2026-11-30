// node tests/gamepad-focus.test.cjs
const assert = require("node:assert/strict");
const path = require("node:path");
const { pathToFileURL } = require("node:url");

(async () => {
  const { installGamepadFocusFilter } = await import(
    pathToFileURL(path.join(__dirname, "../web/gamepad-focus.mjs")).href);
  const pad = {
    id: "Xbox", index: 0, mapping: "standard", connected: true, timestamp: 100,
    axes: [0.9, -0.4], buttons: [{ pressed: true, touched: true, value: 1 }, { pressed: false, touched: false, value: 0 }],
  };
  let focused = true, clock = 500;
  const nav = { getGamepads: () => [pad, null] };
  const doc = { hasFocus: () => focused };
  const restore = installGamepadFocusFilter(nav, doc, () => clock);

  // Focused: the real pads, untouched.
  assert.equal(nav.getGamepads()[0], pad);

  // Unfocused: same pad at rest, one changed timestamp, empty slots kept.
  focused = false;
  const [rest, empty] = nav.getGamepads();
  assert.equal(empty, null);
  assert.equal(rest.id, "Xbox");
  assert.equal(rest.index, 0);
  assert.deepEqual(rest.axes, [0, 0]);
  assert.ok(rest.buttons.every((b) => !b.pressed && b.value === 0));
  assert.equal(rest.buttons.length, 2);
  assert.notEqual(rest.timestamp, pad.timestamp);
  clock = 900;
  assert.equal(nav.getGamepads()[0].timestamp, rest.timestamp, "timestamp stays put while unfocused");

  // Focus back: real input again; next blur gets a new rest timestamp.
  focused = true;
  assert.equal(nav.getGamepads()[0], pad);
  focused = false;
  assert.equal(nav.getGamepads()[0].timestamp, 900);

  restore();
  focused = false;
  assert.equal(nav.getGamepads()[0], pad, "restore puts the real getGamepads back");
  console.log("gamepad-focus: ok");
})().catch((e) => { console.error(e); process.exit(1); });
