// Character page auto-save (0.2.43): every change to the look is saved by itself, through the same launcher.look set
// the Save row uses (the backend and the server check it as before). Pure model: the page gives it the save call and
// the clock; tests/creator-autosave.test.mjs drives it with a fake clock.
//   changed()  a change was made: save `delay` ms after the last one (holding Left on a selector is one save, not 40)
//   flush()    save now if anything is waiting (the page closes, the player leaves it, Save is pressed)
//   reset()    forget everything waiting (another account's look was loaded)
// One save at a time; a change made while one is in flight is saved after it. A failed save is retried with backoff
// (2, 5, 10, then every 30 s) until one goes through or the next change restarts the wait.
(function (root) {
  'use strict';
  const RETRY = [2000, 5000, 10000, 30000];

  function create(opts) {
    const save = opts.save;
    const delay = opts.delay == null ? 1000 : opts.delay;
    const setTimer = opts.setTimer || ((f, ms) => setTimeout(f, ms));
    const clearTimer = opts.clearTimer || ((t) => clearTimeout(t));
    const onState = opts.onState || (() => {});
    let timer = null, dirty = false, inFlight = false, urgent = false, failures = 0, state = 'idle', epoch = 0;

    const set = (s) => { if (s !== state) { state = s; onState(s); } };
    const stop = () => { if (timer !== null) { clearTimer(timer); timer = null; } };
    const wait = (ms) => { stop(); timer = setTimer(() => { timer = null; run(); }, ms); };

    async function run() {
      if (inFlight || !dirty) return;
      stop();
      dirty = false;
      inFlight = true;
      const mine = epoch;
      set('saving');
      let ok = true;
      try { await save(); } catch { ok = false; }
      inFlight = false;
      if (mine !== epoch) return; // reset() while saving: that answer is for a look the page no longer shows
      if (ok) {
        failures = 0;
        if (dirty && urgent) { urgent = false; return run(); }
        if (dirty) { set('pending'); wait(delay); } else set('saved');
        return;
      }
      dirty = true;
      set('retrying');
      wait(RETRY[Math.min(failures++, RETRY.length - 1)]);
    }

    return {
      changed() {
        dirty = true;
        if (inFlight) return; // saved once the save in flight answers
        failures = 0;
        set('pending');
        wait(delay);
      },
      flush() {
        if (!dirty) return Promise.resolve();
        if (inFlight) { urgent = true; return Promise.resolve(); }
        stop();
        return run();
      },
      reset() { epoch++; stop(); dirty = false; urgent = false; inFlight = false; failures = 0; set('idle'); },
      get state() { return state; },
      get waiting() { return dirty || inFlight; },
    };
  }

  const CreatorAutoSave = { create, RETRY };
  if (typeof module !== 'undefined' && module.exports) module.exports = CreatorAutoSave;
  else root.CreatorAutoSave = CreatorAutoSave;
})(typeof window !== 'undefined' ? window : globalThis);
