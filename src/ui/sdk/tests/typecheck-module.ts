// ES module form: default and named imports type-check.
import msix, { request, createStore } from '../msix-ui.mjs';

async function viaModule(): Promise<void> {
  const info = await msix.info();
  const p: string[] = info.permissions;
  await request('x.y');
  createStore({ a: 1 }).get().a.toFixed();
  void p;
}
void viaModule;
