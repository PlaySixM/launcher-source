// Written with render functions (h) so the runtime-only Vue build is enough: in-browser
// template compilation needs eval, which the page's Content-Security-Policy forbids.
// Single-file components (.vue) also work if your build compiles them (e.g. Vite).
import { defineComponent, h, onMounted, onUnmounted, ref } from 'vue';
import { msix, takeFocus, useServerState } from './useMsix.js';

export default defineComponent({
  setup() {
    const { state, error: loadError } = useServerState('example.get', 'example.changed');
    const error = ref(null);
    const button = ref(null);
    const onKey = (e) => { if (e.key === 'Escape') msix.ui.close(); };
    onMounted(() => {
      document.addEventListener('keydown', onKey);
      takeFocus().then((ok) => ok && button.value && button.value.focus());
    });
    onUnmounted(() => document.removeEventListener('keydown', onKey));

    async function increment() {
      try {
        state.value = await msix.request('example.increment', { by: 1 }); // render the server's answer
        error.value = null;
      } catch (e) {
        error.value = e.code === 'permission_denied' ? 'This server does not allow that.' : e.message;
      }
    }

    return () => {
      const message = error.value || (loadError.value && loadError.value.message);
      return h('main', { class: 'panel', 'aria-labelledby': 'title' }, [
        h('header', [
          h('h1', { id: 'title' }, 'My Vue panel'),
          h('button', { class: 'ghost', 'aria-label': 'Close', onClick: () => msix.ui.close() }, 'Esc'),
        ]),
        h('p', ['Count: ', h('strong', state.value ? String(state.value.count) : '…')]),
        h('button', { ref: button, class: 'primary', onClick: increment }, 'Add one'),
        h('p', { class: 'status' + (message ? ' bad' : ''), role: 'status' }, message || ''),
      ]);
    };
  },
});
