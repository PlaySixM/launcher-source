// Compile-time checks of msix-ui.d.ts (tsc -p tests/tsconfig.json). Never executed.
declare global {
  namespace MsixUI {
    interface Methods {
      'bank.transfer': { params: { to: string; amount: number }; result: { balance: number } };
    }
    interface Events {
      'wallet.changed': { cash: number; bank: number };
    }
    interface ScriptFunctions {
      'jobs.join': { args: [job: string, shift: number]; result: { joined: boolean } };
    }
  }
}

async function typed(): Promise<void> {
  const r = await msix.request('bank.transfer', { to: 'savings', amount: 10 });
  const n: number = r.balance;
  // @ts-expect-error amount must be a number
  await msix.request('bank.transfer', { to: 'savings', amount: '10' });
  const off = msix.on('wallet.changed', (d) => {
    const c: number = d.cash;
    void c;
  });
  off();
  await off.ready;
  const j = await msix.script.call('jobs.join', 'taxi', 2);
  const b: boolean = j.joined;
  // @ts-expect-error wrong argument type
  await msix.script.call('jobs.join', 'taxi', 'two');
  const untyped: unknown = await msix.request('anything.else', [1, 2]);
  try {
    await msix.ui.open('details');
  } catch (e) {
    const err = e as MsixUI.MsixError;
    if (err.code === 'permission_denied' || err.code === 'insufficient_funds') void err.details;
  }
  const store = msix.createStore({ count: 0 });
  store.set({ count: 1 });
  // @ts-expect-error unknown property
  store.set({ nope: 1 });
  void n;
  void b;
  void untyped;
}
void typed;
export {};
