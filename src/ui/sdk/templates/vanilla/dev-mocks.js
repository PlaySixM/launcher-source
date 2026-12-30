// Only used when the page is opened in a normal browser (msix.hosted === false): answers the
// server's methods locally so the page can be developed without the game. Inside the host
// this file does nothing. Delete it, or keep it in sync with the server's real API.
'use strict';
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
