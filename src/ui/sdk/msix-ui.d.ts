// Type definitions for the MSix UI SDK 0.1.0 (bridge protocol 1).
// Global script usage: reference this file (or add it to tsconfig "files") and use `msix`.
// ES module usage: import msix from './msix-ui.mjs' (types in msix-ui.d.mts).
//
// Typed methods and events: augment the MsixUI.Methods / MsixUI.Events interfaces, e.g.
//
//   declare global {
//     namespace MsixUI {
//       interface Methods {
//         'bank.transfer': { params: { to: string; amount: number }; result: { balance: number } };
//       }
//       interface Events { 'wallet.changed': { cash: number; bank: number } }
//     }
//   }
//
// Requests and events not listed there remain available with `unknown` types.

declare namespace MsixUI {
  /** Augment with `{ params: P; result: R }` entries to type msix.request(). */
  interface Methods {}
  /** Augment with event payload types to type msix.on(). */
  interface Events {}
  /** Augment with script function signatures `{ args: A; result: R }` to type msix.script.call(). */
  interface ScriptFunctions {}
  /** Augment with script event payload types to type msix.script.on(). */
  interface ScriptEvents {}

  /** Codes produced by the bridge (BRIDGE_PROTOCOL.md §6) and by the SDK itself. */
  type BridgeErrorCode =
    | 'bad_message'
    | 'unsupported_version'
    | 'too_large'
    | 'rate_limited'
    | 'too_many_pending'
    | 'duplicate_id'
    | 'unknown_method'
    | 'permission_denied'
    | 'invalid_params'
    | 'timeout'
    | 'handler_failed'
    | 'unavailable'
    | 'view_reset'
    | 'not_hosted'
    | 'aborted'
    | 'invalid_argument'
    | 'invalid_state';

  interface MsixError extends Error {
    readonly name: 'MsixError';
    /** A bridge code, or an application code such as "insufficient_funds". */
    readonly code: BridgeErrorCode | (string & {});
    readonly details: unknown;
    readonly method: string | null;
  }

  interface RequestOptions {
    /** Client-side timeout in milliseconds (default 15000). The host has its own limit. */
    timeout?: number;
    signal?: AbortSignal;
  }

  interface EventMeta {
    event: string;
    source: 'app' | 'script';
  }

  /** Call it to unsubscribe. `ready` settles when the host accepted the subscription. */
  interface Unsubscribe {
    (): void;
    readonly ready: Promise<unknown>;
  }

  interface Info {
    resource: string;
    view: string;
    protocol: number;
    permissions: string[];
  }

  interface Store<S extends object> {
    get(): Readonly<S>;
    set(patch: Partial<S> | ((current: Readonly<S>) => Partial<S>)): Readonly<S>;
    subscribe(listener: (next: Readonly<S>, previous: Readonly<S>) => void): () => void;
  }

  type ParamsOf<M> = M extends keyof Methods ? (Methods[M] extends { params: infer P } ? P : unknown) : unknown;
  type ResultOf<M> = M extends keyof Methods ? (Methods[M] extends { result: infer R } ? R : unknown) : unknown;
  type EventOf<E> = E extends keyof Events ? Events[E] : unknown;
  type ScriptArgsOf<F> = F extends keyof ScriptFunctions
    ? ScriptFunctions[F] extends { args: infer A extends unknown[] }
      ? A
      : unknown[]
    : unknown[];
  type ScriptResultOf<F> = F extends keyof ScriptFunctions
    ? ScriptFunctions[F] extends { result: infer R }
      ? R
      : unknown
    : unknown;
  type ScriptEventOf<E> = E extends keyof ScriptEvents ? ScriptEvents[E] : unknown;

  interface Sdk {
    readonly version: string;
    readonly protocol: number;
    /** False when the page runs in a normal browser (use msix.dev.mock there). */
    readonly hosted: boolean;
    readonly MsixError: { readonly prototype: MsixError };

    request<M extends keyof Methods | (string & {})>(
      method: M,
      params?: ParamsOf<M>,
      options?: RequestOptions,
    ): Promise<ResultOf<M>>;

    on<E extends keyof Events | (string & {})>(
      event: E,
      handler: (data: EventOf<E>, meta: EventMeta) => void,
    ): Unsubscribe;
    once<E extends keyof Events | (string & {})>(
      event: E,
      handler: (data: EventOf<E>, meta: EventMeta) => void,
    ): Unsubscribe;
    /** Protocol errors the host reported without a request (malformed or rate-limited messages). */
    onError(handler: (error: MsixError) => void): () => void;

    info(): Promise<Info>;

    readonly ui: {
      /** Closes this view. */
      close(): Promise<null>;
      /** Asks the host to open another view of this resource (permission ui.open:<view>). */
      open(view: string, params?: unknown): Promise<{ view: number }>;
      /** Takes keyboard focus (permission ui.focus). */
      focus(): Promise<null>;
    };

    readonly script: {
      call<F extends keyof ScriptFunctions | (string & {})>(fn: F, ...args: ScriptArgsOf<F>): Promise<ScriptResultOf<F>>;
      on<E extends keyof ScriptEvents | (string & {})>(
        event: E,
        handler: (data: ScriptEventOf<E>, meta: EventMeta) => void,
      ): Unsubscribe;
    };

    createStore<S extends object>(initial: S): Store<S>;

    readonly dev: {
      /** Outside a host only: answer requests locally while developing in a browser. */
      mock(handlers: { [method: string]: (params: any) => unknown }): void;
      /** Outside a host only: deliver an event to local handlers. */
      emit(event: string, data?: unknown, source?: 'app' | 'script'): void;
    };
  }
}

declare const msix: MsixUI.Sdk;
