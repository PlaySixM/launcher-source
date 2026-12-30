// Notifications and dialogs. Toasts are display-only; a dialog answer is a request the
// server validates (it knows which dialogs are open and which buttons they have).
// Keyboard and pad: focus starts on the first (default) button, arrows move between
// buttons, Enter/A answers, Esc/B picks the last button (the cancel choice) when there is
// more than one.
'use strict';
const { h, $ } = mx;
let current = null; // open dialog {id, ...}
const queue = [];

function toast(n) { mx.toast($('#toasts'), n, { timeout: 6000, max: 5 }); }

function showNext() {
  if (current || queue.length === 0) return;
  current = queue.shift();
  $('#dlg-title').textContent = current.title || '';
  $('#dlg-text').textContent = current.text || '';
  $('#dlg-error').textContent = '';
  const buttons = current.buttons || [];
  $('#dlg-buttons').replaceChildren(...buttons.map((label, i) =>
    h('button', { class: 'mx-btn ' + (i === 0 ? 'primary' : ''), type: 'button', 'data-key': 'choice:' + i, onclick: () => answer(label) }, label)));
  $('#dlg-hints').replaceChildren(mx.keyHints(buttons.length > 1 ? [['Enter', 'Confirm'], ['Esc', buttons[buttons.length - 1]]] : [['Enter', 'Confirm']]));
  $('#scrim').hidden = false;
  const first = $('#dlg-buttons button');
  if (first) first.focus();
  // In the game a HUD-kind view takes input only after asking for focus (C010); the manifest
  // grants ui.focus for that. The request can still fail (the view is not ready or visible
  // yet), so a refusal is ignored: the dialog still works with the mouse where the host
  // routes it.
  msix.ui.focus().catch(() => {});
}

async function answer(choice) {
  if (!current) return;
  const dlg = current;
  try {
    await msix.request('dialog.respond', { id: dlg.id, choice });
    current = null;
    $('#scrim').hidden = true;
    showNext();
  } catch (e) {
    $('#dlg-error').textContent = mx.describe(e);
    if (e.code === 'unknown_dialog') { current = null; $('#scrim').hidden = true; showNext(); }
  }
}

mx.onEscape(() => {
  if (!current || !current.buttons || current.buttons.length < 2) return false;
  answer(current.buttons[current.buttons.length - 1]);
  return true;
});

const seen = { toasts: 0, dialogs: 0 };
msix.on('notify.push', (n) => { seen.toasts++; toast(n); });
msix.on('dialog.show', (d) => { seen.dialogs++; queue.push(d); showNext(); });

selftestReport('notifications', async () => {
  await until(() => seen.dialogs >= 1, 15000);
  expect(document.activeElement === $('#dlg-buttons button'), 'focus starts on the default button');
  // The manifest grants ui.focus: an open dialog may take keyboard and pad input.
  await msix.ui.focus();
  // A forged dialog id is refused by the server.
  await expectReject(msix.request('dialog.respond', { id: 999999, choice: 'OK' }), 'unknown_dialog');
  await expectReject(msix.request('dialog.respond', { id: current.id, choice: 'Delete everything' }), 'invalid_choice');
  await answer('OK');
  expect(current === null, 'dialog closed');
  await until(() => seen.toasts >= 1, 5000);
  return seen.toasts + ' toasts, dialog answered';
});
