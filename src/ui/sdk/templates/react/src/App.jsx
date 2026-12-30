import { useEffect, useRef, useState } from 'react';
import { msix, takeFocus, useServerState } from './useMsix.js';

export default function App() {
  const [state, setState, loadError] = useServerState('example.get', 'example.changed');
  const [error, setError] = useState(null);
  const button = useRef(null);

  useEffect(() => {
    const onKey = (e) => { if (e.key === 'Escape') msix.ui.close(); };
    document.addEventListener('keydown', onKey);
    takeFocus().then((ok) => ok && button.current && button.current.focus());
    return () => document.removeEventListener('keydown', onKey);
  }, []);

  async function increment() {
    try {
      setState(await msix.request('example.increment', { by: 1 })); // render what the server answers
      setError(null);
    } catch (e) {
      setError(e.code === 'permission_denied' ? 'This server does not allow that.' : e.message);
    }
  }

  const message = error || (loadError && loadError.message);
  return (
    <main className="panel" aria-labelledby="title">
      <header>
        <h1 id="title">My React panel</h1>
        <button className="ghost" aria-label="Close" onClick={() => msix.ui.close()}>Esc</button>
      </header>
      <p>Count: <strong>{state ? state.count : '…'}</strong></p>
      <button ref={button} className="primary" onClick={increment}>Add one</button>
      <p className={'status' + (message ? ' bad' : '')} role="status">{message}</p>
    </main>
  );
}
