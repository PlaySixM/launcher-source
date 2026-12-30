// Answers the server's methods when the page runs in a normal browser (msix.hosted false).
import msix from '/_msix/msix-ui.mjs';

if (!msix.hosted) {
  let count = 3;
  msix.dev.mock({
    'example.get': () => ({ count }),
    'example.increment': ({ by }) => {
      count += by;
      setTimeout(() => msix.dev.emit('example.changed', { count }), 0);
      return { count };
    },
  });
}
