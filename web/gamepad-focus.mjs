// gamepad-focus.mjs - controller input only while this page has focus.
//
// The Gamepad API keeps reporting a controller while the browser window is in
// the background, so playing another game with the same pad also drove WA's
// menus. SDL (and through it the game) reads navigator.getGamepads(); while
// the document is unfocused this returns each pad at rest (no buttons, centred
// axes) under a timestamp that changes once, so SDL releases anything that was
// held instead of keeping it down. Real input returns with focus.
"use strict";

export function neutralPad(pad, timestamp) {
  return {
    id: pad.id,
    index: pad.index,
    mapping: pad.mapping,
    connected: pad.connected,
    timestamp,
    axes: Array.from(pad.axes, () => 0),
    buttons: Array.from(pad.buttons, () => ({ pressed: false, touched: false, value: 0 })),
    vibrationActuator: pad.vibrationActuator ?? null,
  };
}

export function installGamepadFocusFilter(nav = navigator, doc = document, now = () => performance.now()) {
  if (!nav || typeof nav.getGamepads !== "function") return () => {};
  const real = nav.getGamepads.bind(nav);
  let restingSince = null; // timestamp of the at-rest snapshot while unfocused
  const filtered = () => {
    const pads = real();
    if (doc.hasFocus()) {
      restingSince = null;
      return pads;
    }
    if (restingSince === null) restingSince = now();
    return Array.from(pads, (pad) => (pad ? neutralPad(pad, restingSince) : pad));
  };
  Object.defineProperty(nav, "getGamepads", { value: filtered, configurable: true, writable: true });
  return () => Object.defineProperty(nav, "getGamepads", { value: real, configurable: true, writable: true });
}
