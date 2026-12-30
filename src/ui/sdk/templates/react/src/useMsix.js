// Small React bindings for the MSix UI SDK. Copy freely.
import { useEffect, useState } from 'react';
import msix from '/_msix/msix-ui.mjs';

/** Server state: requests it once, then follows an event that carries the new value. */
export function useServerState(method, event, initial = null) {
  const [state, setState] = useState(initial);
  const [error, setError] = useState(null);
  useEffect(() => {
    const off = msix.on(event, setState);           // subscribe first: events are not replayed
    msix.request(method).then(setState, setError);
    return off;                                      // msix.on returns the unsubscribe function
  }, [method, event]);
  return [state, setState, error];
}

/** A latest-value subscription to an event (app events by default, or script events). */
export function useMsixEvent(event, initial = null, source = 'app') {
  const [value, setValue] = useState(initial);
  useEffect(() => (source === 'script' ? msix.script.on(event, setValue) : msix.on(event, setValue)), [event, source]);
  return value;
}

export { msix };

/** Takes keyboard focus once the host allows it (the view must be loaded and visible). */
export async function takeFocus(tries = 30) {
  for (let i = 0; i < tries; i++) {
    try { await msix.ui.focus(); return true; } catch (e) {
      if (e.code !== 'unavailable') return false;
      await new Promise((r) => setTimeout(r, 100));
    }
  }
  return false;
}
