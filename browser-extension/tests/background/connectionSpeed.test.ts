import nacl from 'tweetnacl';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { Session, SESSION_CACHE_KEY } from '../../src/background/session';
import type { NativeClientLike, Pairing } from '../../src/background/session';
import type { KeyValueArea } from '../../src/background/sessionStore';
import { base64, fromBase64, incrementNonceLE, newKeyPair, seal } from '../../src/protocol/crypto';
import type { JsonObject } from '../../src/protocol/crypto';
import { NativeClient, NativeError } from '../../src/protocol/nativeClient';
import type { NativeEvent } from '../../src/protocol/nativeClient';
import type { SessionState } from '../../src/shared/contract';

function memoryArea(): KeyValueArea & { data: Map<string, unknown> } {
  const data = new Map<string, unknown>();
  return {
    data,
    get: async key => (key === null ? Object.fromEntries(data) : { [key]: data.get(key) }),
    set: async items => {
      for (const [k, v] of Object.entries(items)) data.set(k, v);
    },
    remove: async keys => {
      for (const k of [keys].flat()) data.delete(k);
    },
  };
}

/**
 * Fake native host port whose handshake and replies can be paused or dropped
 * under fake timers.
 */
function controllableHost(options: {
  delayHandshakeMs?: number;
  dropAttempts?: number;
  locked?: boolean;
  onConnect?: () => void;
} = {}) {
  let connectCount = 0;
  let remainingDrops = options.dropAttempts ?? 0;
  const actions: string[] = [];
  let locked = options.locked ?? false;
  let notifyFn: ((action: string) => void) | undefined;

  const connect = () => {
    connectCount++;
    options.onConnect?.();
    const server = newKeyPair();
    let clientPub: Uint8Array | undefined;
    let receive: (msg: unknown) => void = () => {};
    let disconnect: () => void = () => {};

    notifyFn = (action: string) => {
      locked = action === 'database-locked';
      receive({ action });
    };

    const respond = (packet: Record<string, string>) => {
      const { action } = packet;
      actions.push(action);
      const nonce = fromBase64(packet.nonce);
      const next = incrementNonceLE(nonce);

      if (action === 'change-public-keys') {
        clientPub = fromBase64(packet.publicKey);
        const reply = {
          action,
          nonce: base64(next),
          publicKey: base64(server.publicKey),
          version: '2.7',
          success: 'true',
        };
        if (options.delayHandshakeMs) {
          setTimeout(() => receive(reply), options.delayHandshakeMs);
        } else {
          queueMicrotask(() => receive(reply));
        }
        return;
      }

      if (remainingDrops > 0) {
        remainingDrops--;
        queueMicrotask(() => disconnect());
        return;
      }

      const clear = nacl.box.open(fromBase64(packet.message), nonce, clientPub!, server.secretKey);
      if (!clear) throw new Error('Failed to open client payload');
      const fields = JSON.parse(new TextDecoder().decode(clear)) as JsonObject;
      if (locked && packet.triggerUnlock !== 'true') {
        queueMicrotask(() => receive({ action, errorCode: '1', error: 'Locked' }));
        return;
      }

      let response: JsonObject = { success: 'true', version: '2.7', nonce: base64(next) };
      if (action === 'get-databasehash') {
        response.hash = 'db-hash-1';
      } else if (action === 'test-associate') {
        response = { ...response, id: String(fields.id ?? ''), hash: 'db-hash-1', name: 'Main Vault' };
      } else if (action === 'qafl-capabilities') {
        response = { ...response, protocol: 2, appVersion: '2.3.0', features: ['search', 'entry'] };
      } else if (action === 'qafl-search') {
        response = {
          ...response,
          entries: [{
            uuid: 'u1', title: 'Example', username: 'alice', url: 'https://site.example/',
            group: 'Browser', database: 'Main Vault', hasTotp: false, hasPasskey: false,
            favorite: true, expired: false,
          }],
        };
      }
      queueMicrotask(() => receive({
        action,
        nonce: base64(next),
        message: seal(response, next, clientPub!, server.secretKey),
      }));
    };

    return {
      onMessage: { addListener: (cb: (msg: unknown) => void) => { receive = cb; } },
      onDisconnect: { addListener: (cb: () => void) => { disconnect = cb; } },
      disconnect: () => {},
      postMessage: (packet: Record<string, string>) => respond(packet),
    } as unknown as chrome.runtime.Port;
  };

  return {
    connect,
    get connectCount() { return connectCount; },
    actions,
    setLocked(next: boolean) { locked = next; },
    push(action: 'database-locked' | 'database-unlocked') { notifyFn?.(action); },
  };
}

const pairing: Pairing = {
  id: 'pair-id',
  idKey: 'TOP_SECRET_ASSOCIATION_KEY_DO_NOT_CACHE',
  dbHash: 'db-hash-1',
  vaultName: 'Main Vault',
};

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

describe('connection speed, single-flight connect, caching, and parallel startup', () => {
  it('single-flight connect: concurrent warm() and request() spawn only one native host process', async () => {
    vi.useFakeTimers();
    const host = controllableHost({ delayHandshakeMs: 120 });
    const client = new NativeClient(() => {}, host.connect);

    const w1 = client.warm();
    const w2 = client.warm();
    const req = client.request('get-databasehash');

    expect(host.connectCount).toBe(1);
    await vi.advanceTimersByTimeAsync(120);
    await Promise.all([w1, w2, req]);

    expect(host.connectCount).toBe(1);
    expect(host.actions).toEqual(['change-public-keys', 'get-databasehash']);
  });

  it('reconnects at most once per request with short backoff, then fails without spawning a third host', async () => {
    vi.useFakeTimers();
    const events: NativeEvent[] = [];
    const host = controllableHost({ dropAttempts: 1 });
    const client = new NativeClient(e => events.push(e), host.connect, { reconnectBackoffMs: 50 });

    const pending = client.request('test-associate', { id: 'pair-id', key: pairing.idKey });
    await vi.advanceTimersByTimeAsync(0);
    expect(host.connectCount).toBe(1);
    await vi.advanceTimersByTimeAsync(50);
    const reply = await pending;

    expect(reply.id).toBe('pair-id');
    expect(host.connectCount).toBe(2);
    // Transient single reconnect succeeded, so no spurious disconnected event was emitted.
    expect(events).toEqual([]);

    // Now drop both attempt 0 and attempt 1: must reconnect at most once and emit disconnected.
    const failingHost = controllableHost({ dropAttempts: 5 });
    const failEvents: NativeEvent[] = [];
    const failingClient = new NativeClient(e => failEvents.push(e), failingHost.connect, { reconnectBackoffMs: 50 });
    const failed = failingClient.request('test-associate', { id: 'pair-id', key: pairing.idKey });
    // Attach rejection handler before advancing timers so Vitest sees it handled.
    const rejection = expect(failed).rejects.toThrow('Native port disconnected');
    await vi.advanceTimersByTimeAsync(100);
    await rejection;
    expect(failingHost.connectCount).toBe(2);
    expect(failEvents).toEqual(['disconnected']);
  });

  it('answers getSession instantly from chrome.storage.session cache after worker wake and verifies in background', async () => {
    vi.useFakeTimers();
    const cache = memoryArea();
    const host1 = controllableHost();
    const worker1 = new Session({
      createClient: onEvent => new NativeClient(onEvent, host1.connect),
      loadPairing: async () => pairing,
      savePairing: async () => {},
      sessionCache: cache,
    });
    await worker1.warm();
    await vi.advanceTimersByTimeAsync(10);

    // Non-secret facts are cached; idKey / secrets are NEVER stored in chrome.storage.session.
    const cachedRaw = JSON.stringify(cache.data.get(SESSION_CACHE_KEY));
    expect(cachedRaw).toContain('Main Vault');
    expect(cachedRaw).toContain('db-hash-1');
    expect(cachedRaw).toContain('pair-id');
    expect(cachedRaw).not.toContain(pairing.idKey);

    // Freshly woken service worker over the same chrome.storage.session, with a slow desktop handshake.
    const host2 = controllableHost({ delayHandshakeMs: 300 });
    const changes: SessionState[] = [];
    const worker2 = new Session({
      createClient: onEvent => new NativeClient(onEvent, host2.connect),
      loadPairing: async () => pairing,
      savePairing: async () => {},
      sessionCache: cache,
      onChanged: state => changes.push(state),
    });

    // getSession() resolves BEFORE the 300 ms native handshake completes!
    const fastState = await worker2.getSession();
    expect(fastState.connection).toEqual({ kind: 'unlocked', databases: ['Main Vault'] });
    expect(fastState.protocol).toBe(2);
    // Flush microtasks so the background refresh begins (still at t = 0 ms).
    await Promise.resolve();
    await Promise.resolve();
    expect(host2.connectCount).toBe(1);
    expect(host2.actions).toEqual(['change-public-keys']);

    // Let background verification complete: skips get-databasehash AND cached qafl-capabilities!
    await vi.advanceTimersByTimeAsync(350);
    expect(host2.actions).toEqual(['change-public-keys', 'test-associate']);
    expect(changes).toEqual([]); // state matched cache, no spurious UI flicker

    // If desktop locked while the worker slept, background verification updates state via onChanged.
    const host3 = controllableHost({ delayHandshakeMs: 100, locked: true });
    const lockChanges: SessionState[] = [];
    const worker3 = new Session({
      createClient: onEvent => new NativeClient(onEvent, host3.connect),
      loadPairing: async () => pairing,
      savePairing: async () => {},
      sessionCache: cache,
      onChanged: state => lockChanges.push(state),
    });
    const initial = await worker3.getSession();
    expect(initial.connection.kind).toBe('unlocked');
    await vi.advanceTimersByTimeAsync(150);
    expect(lockChanges.at(-1)?.connection).toEqual({ kind: 'locked' });
  });

  it('runs pairing storage read and native handshake in parallel on startup', async () => {
    const events: string[] = [];
    let resolvePairing!: (value: Pairing) => void;
    let resolveWarm!: () => void;

    const fakeClient: NativeClientLike = {
      warm: () => {
        events.push('warm:start');
        return new Promise<void>(resolve => { resolveWarm = resolve; });
      },
      request: async action => {
        events.push('request:' + action);
        if (action === 'test-associate') return { id: pairing.id, hash: pairing.dbHash, version: '2.7' };
        if (action === 'qafl-capabilities') return { protocol: 2, appVersion: '2.3.0', features: ['search'] };
        throw new NativeError(9);
      },
      disconnect: () => {},
    };

    const session = new Session({
      createClient: () => fakeClient,
      loadPairing: () => {
        events.push('loadPairing:start');
        return new Promise<Pairing>(resolve => { resolvePairing = resolve; });
      },
      savePairing: async () => {},
    });

    const pending = session.refresh();
    // Flush the enqueue() microtask so probe() starts both operations concurrently.
    await Promise.resolve();
    expect(events).toEqual(['loadPairing:start', 'warm:start']);

    resolveWarm();
    resolvePairing(pairing);
    const state = await pending;
    expect(state.connection.kind).toBe('unlocked');
    expect(events).toEqual([
      'loadPairing:start', 'warm:start', 'request:test-associate', 'request:qafl-capabilities',
    ]);
  });

  it('updates lock/unlock state from host push messages without polling', async () => {
    vi.useFakeTimers();
    const host = controllableHost();
    const changes: string[] = [];
    const session = new Session({
      createClient: onEvent => new NativeClient(onEvent, host.connect),
      loadPairing: async () => pairing,
      savePairing: async () => {},
      onChanged: state => changes.push(state.connection.kind),
    });
    await session.warm();
    await vi.advanceTimersByTimeAsync(10);
    expect(session.getState().connection.kind).toBe('unlocked');

    host.push('database-locked');
    expect(session.getState().connection.kind).toBe('locked');
    expect(changes.at(-1)).toBe('locked');

    host.push('database-unlocked');
    await vi.advanceTimersByTimeAsync(10);
    expect(session.getState().connection.kind).toBe('unlocked');
    expect(changes.at(-1)).toBe('unlocked');
  });
});
