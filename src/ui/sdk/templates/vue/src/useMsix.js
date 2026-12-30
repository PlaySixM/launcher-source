// Small Vue bindings for the MSix UI SDK. Copy freely.
import { onMounted, onUnmounted, ref } from 'vue';
import msix from '/_msix/msix-ui.mjs';

/** Server state: requests it once, then follows an event that carries the new value. */
export function useServerState(method, event, initial = null) {
  const state = ref(initial);
  const error = ref(null);
  let off = null;
  onMounted(() => {
    off = msix.on(event, (v) => { state.value = v; }); // subscribe first: events are not replayed
    msix.request(method).then((v) => { state.value = v; }, (e) => { error.value = e; });
  });
  onUnmounted(() => off && off());
  return { state, error };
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
