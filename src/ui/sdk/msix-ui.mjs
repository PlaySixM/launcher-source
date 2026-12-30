// MSix UI SDK as an ES module. Loads the classic script (which defines `globalThis.msix`)
// and re-exports it, so script and module users share one bridge connection.
import './msix-ui.js';

const msix = globalThis.msix;
export default msix;
export const { request, on, once, onError, info, ui, script, createStore, dev, MsixError, version, protocol, hosted } = msix;
