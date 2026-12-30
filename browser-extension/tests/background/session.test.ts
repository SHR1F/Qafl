import { describe, expect, it, vi } from 'vitest';
import { Session } from '../../src/background/session';
import type { NativeClientLike, Pairing } from '../../src/background/session';
import { NativeError } from '../../src/protocol/nativeClient';
import type { NativeEvent } from '../../src/protocol/nativeClient';
import type { JsonObject } from '../../src/protocol/crypto';

type Handler = (fields: JsonObject, triggerUnlock: boolean) => JsonObject | Promise<JsonObject>;

class FakeNative implements NativeClientLike {
  calls: Array<{ action: string; fields: JsonObject; triggerUnlock: boolean }> = [];
  handlers = new Map<string, Handler>();
  event?: (event: NativeEvent) => void;
  onRequest?: (action: string) => void;

  async request(action: string, fields: JsonObject = {}, triggerUnlock = false): Promise<JsonObject> {
    this.calls.push({ action, fields, triggerUnlock });
    this.onRequest?.(action);
    const handler = this.handlers.get(action);
    if (!handler) throw new NativeError(9);
    return handler(fields, triggerUnlock);
  }

  disconnect(): void {}

  actions(): string[] {
    return this.calls.map(call => call.action);
  }
}

const pairing: Pairing = { id: 'pair', idKey: 'key', dbHash: 'hash', vaultName: 'Vault' };

function makeSession(fake: FakeNative, stored?: Pairing) {
  const savePairing = vi.fn(async (_pairing?: Pairing) => {});
  const delay = vi.fn(async (_ms: number) => {});
  const session = new Session({
    createClient: onEvent => {
      fake.event = onEvent;
      return fake;
    },
    loadPairing: async () => stored,
    savePairing,
    delay,
  });
  return { session, savePairing, delay };
}

function unlockedFake(overrides: Partial<Record<string, Handler>> = {}): FakeNative {
  const fake = new FakeNative();
  fake.handlers.set('get-databasehash', () => ({ hash: 'hash', version: '1.2.1' }));
  fake.handlers.set('test-associate', () => ({ id: 'pair', hash: 'hash', version: '1.2.1' }));
  fake.handlers.set('qafl-capabilities', () => ({ protocol: 2, appVersion: '1.2.1', features: ['search'] }));
  for (const [action, handler] of Object.entries(overrides)) {
    if (handler) fake.handlers.set(action, handler);
  }
  return fake;
}

describe('session transitions and protocol negotiation', () => {
  it('connects lazily: no native call until first use (paired skips get-databasehash)', async () => {
    const fake = unlockedFake();
    const { session } = makeSession(fake, pairing);
    expect(fake.calls).toEqual([]);
    const state = await session.refresh();
    expect(state.connection).toEqual({ kind: 'unlocked', databases: ['Vault'] });
    expect(fake.actions()).toEqual(['test-associate', 'qafl-capabilities']);
  });

  it('protocol 2 when capabilities answers, with version and compat', async () => {
    const fake = unlockedFake();
    const { session } = makeSession(fake, pairing);
    const state = await session.init();
    expect(state.protocol).toBe(2);
    expect(state.desktopVersion).toBe('1.2.1');
    expect(state.compatibility).toBe('ok');
  });

  it('protocol 1 fallback when capabilities errors (old desktop)', async () => {
    const fake = unlockedFake({ 'qafl-capabilities': () => {
      throw new NativeError(9);
    } });
    const { session } = makeSession(fake, pairing);
    const state = await session.init();
    expect(state.protocol).toBe(1);
    expect(state.connection.kind).toBe('unlocked');
    expect(state.desktopVersion).toBe('1.2.1');
    await expect(session.search('x', 5)).resolves.toEqual([]);
    expect(fake.actions()).not.toContain('qafl-search');
  });

  it('falls back to protocol 1 when capabilities has no protocol field', async () => {
    const fake = unlockedFake({ 'qafl-capabilities': () => ({ appVersion: '2.0.0' }) });
    const { session } = makeSession(fake, pairing);
    const state = await session.init();
    expect(state.protocol).toBe(1);
    expect(state.desktopVersion).toBe('2.0.0');
  });

  it('reports desktopTooOld compatibility from the reply version', async () => {
    const fake = unlockedFake({
      'get-databasehash': () => ({ hash: 'hash', version: '1.2.0' }),
      'test-associate': () => ({ id: 'pair', hash: 'hash', version: '1.2.0' }),
      'qafl-capabilities': () => {
        throw new NativeError(9);
      },
    });
    const { session } = makeSession(fake, pairing);
    const state = await session.init();
    expect(state.compatibility).toBe('desktopTooOld');
  });

  it('unassociated when there is no pairing but the desktop answers', async () => {
    const fake = unlockedFake();
    const { session } = makeSession(fake, undefined);
    const state = await session.init();
    expect(state.connection).toEqual({ kind: 'unassociated' });
    expect(state.protocol).toBe(1);
    expect(fake.actions()).toEqual(['get-databasehash']);
  });

  it('locked when the desktop reports database not opened', async () => {
    const fake = unlockedFake({
      'test-associate': () => {
        throw new NativeError(1);
      },
    });
    const { session } = makeSession(fake, pairing);
    const state = await session.init();
    expect(state.connection).toEqual({ kind: 'locked' });
  });

  it('disconnected noHost when the host is missing, hostError otherwise', async () => {
    const missing = unlockedFake({
      'test-associate': () => {
        throw new Error('Specified native messaging host not found');
      },
    });
    const first = makeSession(missing, pairing);
    expect((await first.session.init()).connection).toEqual({ kind: 'disconnected', reason: 'noHost' });

    const broken = unlockedFake({
      'test-associate': () => {
        throw new Error('socket exploded');
      },
    });
    const second = makeSession(broken, pairing);
    expect((await second.session.init()).connection).toEqual({ kind: 'disconnected', reason: 'hostError' });
  });

  it('broadcasts sessionChanged on transitions', async () => {
    const fake = unlockedFake();
    const changes: unknown[] = [];
    const session = new Session({
      createClient: onEvent => {
        fake.event = onEvent;
        return fake;
      },
      loadPairing: async () => pairing,
      savePairing: async () => {},
      onChanged: state => changes.push(state),
    });
    await session.init();
    expect(changes.length).toBeGreaterThan(0);
    expect(changes.at(-1)).toMatchObject({ protocol: 2 });
    fake.event?.('database-locked');
    expect(session.getState().connection).toEqual({ kind: 'locked' });
    expect(changes.at(-1)).toMatchObject({ connection: { kind: 'locked' } });
  });

  it('adopts the desktop clipboard timeout from capabilities when reported', async () => {
    const fake = unlockedFake({
      'qafl-capabilities': () => ({ protocol: 2, appVersion: '1.2.1', clipboardClearSeconds: 10 }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(session.clipboardClearSeconds).toBe(10);
  });

  it('defaults the clipboard timeout to 30 seconds', async () => {
    const fake = unlockedFake();
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(session.clipboardClearSeconds).toBe(30);
  });
});

describe('associate and unlock', () => {
  it('associate stores the pairing and reaches unlocked', async () => {
    const fake = new FakeNative();
    fake.handlers.set('get-databasehash', () => ({ hash: 'hash', version: '1.2.1' }));
    fake.handlers.set('associate', () => ({ id: 'pair', hash: 'hash', version: '1.2.1' }));
    fake.handlers.set('qafl-capabilities', () => {
      throw new NativeError(9);
    });
    const { session, savePairing } = makeSession(fake, undefined);
    const state = await session.associate();
    expect(state.connection).toEqual({ kind: 'unlocked', databases: [] });
    expect(savePairing).toHaveBeenCalledWith(expect.objectContaining({
      id: 'pair', dbHash: 'hash', vaultName: '',
    }));
    const associateCall = fake.calls.find(call => call.action === 'associate');
    expect(typeof associateCall?.fields.idKey).toBe('string');
    expect(associateCall?.triggerUnlock).toBe(true);
  });

  it('unlock triggers the desktop unlock screen and resolves on database-unlocked push without polling', async () => {
    vi.useFakeTimers();
    try {
      const fake = new FakeNative();
      let unlocked = false;
      fake.handlers.set('get-databasehash', (_fields, triggerUnlock) => {
        expect(triggerUnlock).toBe(true);
        throw new NativeError(1);
      });
      fake.handlers.set('test-associate', () => {
        if (!unlocked) throw new NativeError(1);
        return { id: 'pair', hash: 'hash', version: '1.2.1' };
      });
      fake.handlers.set('qafl-capabilities', () => {
        throw new NativeError(9);
      });
      const { session } = makeSession(fake, pairing);
      const unlocking = session.unlock();
      // Let get-databasehash settle; unlock must NOT poll on a 1 s timer.
      await vi.advanceTimersByTimeAsync(5_000);
      expect(fake.actions()).toEqual(['get-databasehash']);
      unlocked = true;
      fake.event?.('database-unlocked');
      const state = await unlocking;
      expect(state.connection.kind).toBe('unlocked');
      expect(fake.actions()).toEqual(['get-databasehash', 'test-associate', 'qafl-capabilities']);
    } finally {
      vi.useRealTimers();
    }
  });

  it('pressing unlock again while the first press waits shows the desktop window again', async () => {
    vi.useFakeTimers();
    try {
      const fake = new FakeNative();
      let unlocked = false;
      fake.handlers.set('get-databasehash', () => {
        if (!unlocked) throw new NativeError(1);
        return { hash: 'hash', version: '1.2.1' };
      });
      fake.handlers.set('test-associate', () => {
        if (!unlocked) throw new NativeError(1);
        return { id: 'pair', hash: 'hash', version: '1.2.1' };
      });
      fake.handlers.set('qafl-capabilities', () => {
        throw new NativeError(9);
      });
      const { session } = makeSession(fake, pairing);
      const first = session.unlock();
      await vi.advanceTimersByTimeAsync(1_000);
      expect(fake.actions()).toEqual(['get-databasehash']);
      const second = session.unlock();
      await vi.advanceTimersByTimeAsync(1_000);
      expect(fake.actions()).toEqual(['get-databasehash', 'get-databasehash']);
      expect(fake.calls[1]?.triggerUnlock).toBe(true);

      // Unlocked meanwhile, and the push was missed: the third press finds out.
      unlocked = true;
      const third = session.unlock();
      await vi.advanceTimersByTimeAsync(0);
      for (const state of await Promise.all([first, second, third])) {
        expect(state.connection.kind).toBe('unlocked');
      }
    } finally {
      vi.useRealTimers();
    }
  });

  it('unlock times out cleanly without polling if no push arrives', async () => {
    vi.useFakeTimers();
    try {
      const fake = new FakeNative();
      fake.handlers.set('get-databasehash', () => {
        throw new NativeError(1);
      });
      fake.handlers.set('test-associate', () => {
        throw new NativeError(1);
      });
      const session = new Session({
        createClient: onEvent => {
          fake.event = onEvent;
          return fake;
        },
        loadPairing: async () => pairing,
        savePairing: async () => {},
        unlockTimeoutMs: 60_000,
      });
      await session.init();
      fake.calls = [];
      const unlocking = session.unlock();
      await vi.advanceTimersByTimeAsync(60_000);
      const state = await unlocking;
      expect(state.connection).toEqual({ kind: 'locked' });
      expect(fake.actions()).toEqual(['get-databasehash']);
    } finally {
      vi.useRealTimers();
    }
  });

  it('unlock fails immediately on transport error instead of waiting for timeout', async () => {
    const fake = new FakeNative();
    fake.handlers.set('get-databasehash', () => {
      throw new Error('Native port disconnected');
    });
    const { session } = makeSession(fake, pairing);
    const state = await session.unlock();
    expect(state.connection).toEqual({ kind: 'disconnected', reason: 'hostError' });
  });

  it('database-unlocked during vault switch revalidates without flashing locked', async () => {
    const fake = unlockedFake();
    const kinds: string[] = [];
    const session = new Session({
      createClient: onEvent => {
        fake.event = onEvent;
        return fake;
      },
      loadPairing: async () => pairing,
      savePairing: async () => {},
      onChanged: state => kinds.push(state.connection.kind),
    });
    await session.init();
    kinds.length = 0;
    fake.event?.('database-unlocked');
    await new Promise(resolve => setTimeout(resolve, 0));
    expect(kinds).not.toContain('locked');
    expect(session.getState().connection.kind).toBe('unlocked');
  });

  it('recovers from transient loadPairing failure and transport error during RPC', async () => {
    let failLoad = true;
    let failSearchOnce = true;
    const fake = unlockedFake({
      'qafl-search': () => {
        if (failSearchOnce) {
          failSearchOnce = false;
          throw new Error('Native port disconnected');
        }
        return { entries: [] };
      },
    });
    const session = new Session({
      createClient: onEvent => {
        fake.event = onEvent;
        return fake;
      },
      loadPairing: async () => {
        if (failLoad) {
          failLoad = false;
          throw new Error('storage busy');
        }
        return pairing;
      },
      savePairing: async () => {},
    });
    await expect(session.init()).rejects.toThrow('storage busy');
    expect((await session.init()).connection.kind).toBe('unlocked');
    await expect(session.search('a', 5)).resolves.toEqual([]);
  });

  it('clears stale desktopVersion and clipboard timeout on disconnect', async () => {
    const fake = unlockedFake({
      'qafl-capabilities': () => ({ protocol: 2, appVersion: '1.2.1', clipboardClearSeconds: 10 }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(session.getState().desktopVersion).toBe('1.2.1');
    expect(session.clipboardClearSeconds).toBe(10);
    fake.event?.('disconnected');
    expect(session.getState().desktopVersion).toBeUndefined();
    expect(session.clipboardClearSeconds).toBe(30);
  });
});

describe('vault data operations', () => {
  const summary = {
    uuid: 'u1', title: 'Example', username: 'alice', url: 'https://site.example/',
    group: 'Web', database: 'Vault', hasTotp: true, hasPasskey: false, favorite: true, expired: false,
  };

  it('search (protocol 2) parses summaries and skips malformed entries', async () => {
    const fake = unlockedFake({
      'qafl-search': () => ({ entries: [summary, { nope: true }, { uuid: 'u2' }] }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    const results = await session.search('alice', 10);
    expect(results).toHaveLength(2);
    expect(results[0]).toEqual(summary);
    expect(fake.calls.find(call => call.action === 'qafl-search')?.fields).toEqual({
      query: 'alice', limit: 10, keys: [{ id: 'pair', key: 'key' }],
    });
    expect(session.summaryFor('u1')).toEqual(summary);
  });

  it('remembers where the desktop listed an item, also after a search brings its first address back', async () => {
    const fake = unlockedFake({
      'get-logins': () => ({ entries: [{ uuid: 'u1', name: 'Example', login: 'alice', password: 'fixture-secret' }] }),
      'qafl-search': () => ({ entries: [summary] }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(session.offeredUrls('u1')).toEqual([]);
    await session.siteLogins('https://second.example/sign-in');
    await session.search('', 50);
    expect(session.summaryFor('u1')?.url).toBe('https://site.example/');
    expect(session.offeredUrls('u1')).toEqual(['https://second.example/sign-in']);
  });

  it('counts the passkeys saved for a page\'s site, and no others', async () => {
    const items = [
      { ...summary, uuid: 'p1', hasPasskey: true }, { ...summary, uuid: 'p2', hasPasskey: true, url: 'https://accounts.site.example/' },
      { ...summary, uuid: 'p3' }, { ...summary, uuid: 'p4', hasPasskey: true, url: 'https://other.example/' },
    ];
    const { session } = makeSession(unlockedFake({ 'qafl-search': () => ({ entries: items }) }), pairing);
    await session.init();
    expect(await session.passkeyCount('https://www.site.example/login')).toBe(2);
    expect(await session.passkeyCount('https://nothing.example/')).toBe(0);
  });

  describe('an address that dresses up as a saved one', () => {
    const lumen = { ...summary, uuid: 'u9', title: 'Lumen Bank', url: 'https://online.lumen.example/login' };
    const vault = (own: object[], items: object[] = [summary, lumen]) => unlockedFake({
      'get-logins': () => ({ entries: own }),
      'qafl-search': fields => ({ entries: items.filter(item => JSON.stringify(item).toLowerCase().includes(String(fields.query))) }),
    });
    const ask = async (fake: FakeNative, url: string) => {
      const { session } = makeSession(fake, pairing);
      await session.init();
      return session.lookAlike(url);
    };

    it('names the saved site it resembles, and asks the vault only for a few letters', async () => {
      const fake = vault([]);
      expect(await ask(fake, 'https://lumen-support.help/signin')).toEqual({ uuid: 'u9', title: 'Lumen Bank', site: 'lumen.example' });
      const queries = fake.calls.filter(call => call.action === 'qafl-search').map(call => call.fields.query);
      expect(queries).toContain('lum');
      expect(queries.every(query => String(query).length <= 3)).toBe(true);
    });

    it('says nothing where a login is saved, where the site is known, or where nothing resembles it', async () => {
      const own = [{ uuid: 'u5', name: 'Support', login: 'alice', password: 'fixture-secret' }];
      expect(await ask(vault(own), 'https://lumen-support.help/signin')).toBeNull();
      const known = { ...summary, uuid: 'u7', url: 'https://help.lumen-support.help/' };
      expect(await ask(vault([], [lumen, known]), 'https://lumen-support.help/signin')).toBeNull();
      expect(await ask(vault([]), 'https://grove.example/signin')).toBeNull();
    });
  });

  it('siteLogins strips passwords from get-logins replies', async () => {
    const fake = unlockedFake({
      'get-logins': () => ({
        entries: [{
          uuid: 'u1', name: 'Example', login: 'alice', password: 'fixture-secret', totp: 'present',
        }],
      }),
    });
    const { session } = makeSession(fake, pairing);
    const logins = await session.siteLogins('https://site.example/sign-in');
    expect(logins).toEqual([expect.objectContaining({ uuid: 'u1', username: 'alice', hasTotp: true })]);
    expect(JSON.stringify(logins)).not.toContain('fixture-secret');
    expect(JSON.stringify(logins)).not.toContain('password');
  });

  it('protocol 1 secrets come from get-logins for the listed site only', async () => {
    const fake = unlockedFake({
      'qafl-capabilities': () => {
        throw new NativeError(9);
      },
      'get-logins': () => ({
        entries: [{ uuid: 'u1', name: 'Example', login: 'alice', password: 'fixture-secret' }],
      }),
      'get-totp': () => ({ totp: '654321' }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(session.getState().protocol).toBe(1);
    await session.siteLogins('https://site.example/sign-in');
    const secrets = await session.entrySecrets('u1', ['username', 'password', 'totp']);
    expect(secrets).toEqual({ uuid: 'u1', username: 'alice', password: 'fixture-secret', totp: '654321' });
    await expect(session.entrySecrets('unknown', ['password'])).rejects.toThrow('not available');
  });

  it('protocol 2 secrets ask qafl-entry for exactly the requested fields', async () => {
    const fake = unlockedFake({
      'qafl-entry': fields => {
        expect(fields).toEqual({ uuid: 'u1', fields: ['password'], keys: [{ id: 'pair', key: 'key' }] });
        return { uuid: 'u1', password: 'fixture-secret', username: 'alice' };
      },
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(await session.entrySecrets('u1', ['password'])).toEqual({ uuid: 'u1', password: 'fixture-secret' });
  });

  it('a lock landing mid-request invalidates the reply', async () => {
    const fake = unlockedFake({
      'get-logins': () => ({ entries: [{ uuid: 'u1', login: 'alice', password: 'x' }] }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    fake.onRequest = action => {
      if (action === 'get-logins') fake.event?.('database-locked');
    };
    await expect(session.siteLogins('https://site.example/')).rejects.toThrow('Vault changed');
    expect(session.getState().connection).toEqual({ kind: 'locked' });
  });

  const tree = (...children: unknown[]) => ({ groups: { groups: [{ name: 'Vault', uuid: 'root', children }] } });

  it('groups reads the app\'s tree: the top level first, then every folder with its path', async () => {
    const fake = unlockedFake({
      'get-database-groups': () => tree(
        { name: 'Web', uuid: 'g1', children: [{ name: 'Shops', uuid: 'g2', children: [] }] },
        { name: 'Browser', uuid: 'g3', children: [] }),
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(await session.groups()).toEqual([
      { name: 'Vault', uuid: 'root', path: '' },
      { name: 'Web', uuid: 'g1', path: 'Web' },
      { name: 'Shops', uuid: 'g2', path: 'Web / Shops' },
      { name: 'Browser', uuid: 'g3', path: 'Browser' },
    ]);
  });

  it('saveLogin updates a login where it is', async () => {
    const sent: unknown[] = [];
    const fake = unlockedFake({ 'set-login': fields => { sent.push(fields); return { error: 'success' }; } });
    const { session } = makeSession(fake, pairing);
    await session.init();
    await session.saveLogin({ url: 'https://site.example/sign-in', username: 'alice', password: 'changed-fixture', uuid: 'u1' });
    expect(sent).toEqual([expect.objectContaining({
      url: 'https://site.example/sign-in', login: 'alice', password: 'changed-fixture', id: 'pair', uuid: 'u1',
    })]);
    expect(sent[0]).not.toHaveProperty('groupUuid');
  });

  it.each([
    ['the folder that was picked', 'g3', [], 'g3'],
    ['the top level when nobody picked', undefined, [{ name: 'Work', uuid: 'g1', children: [] }], 'root'],
    ['the folder the browser\'s logins are already in', undefined,
      [{ name: 'KeePassXC-Browser Passwords', uuid: 'g9', children: [] }], 'g9'],
  ])('saveLogin puts a new login in %s', async (_, groupUuid, children, expected) => {
    const sent: Record<string, unknown>[] = [];
    const fake = unlockedFake({
      'get-database-groups': () => tree(...children),
      'set-login': fields => { sent.push(fields); return { error: 'success' }; },
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    await session.saveLogin({ url: 'https://site.example/', username: 'a', password: 'b', groupUuid });
    expect(sent).toEqual([expect.objectContaining({ groupUuid: expected, group: expected })]);
  });

  it.each([
    ['/', []],
    ['Keys/KeePassXC-Browser Passkeys', [{ name: 'Keys', uuid: 'g1', children: [
      { name: 'KeePassXC-Browser Passkeys', uuid: 'g2', children: [] }] }]],
  ])('a new passkey names a folder that exists (%s), so the app asks only one question', async (groupName, children) => {
    const sent: Record<string, unknown>[] = [];
    const fake = unlockedFake({
      'get-database-groups': () => tree(...children),
      'passkeys-register': fields => { sent.push(fields); return { response: { type: 'public-key', id: 'x' } }; },
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    await session.passkey('passkeys-register', 'https://site.example', {});
    expect(sent[0].groupName).toBe(groupName);
  });

  it('learns the vault\'s name from the list, since the app names only the connection', async () => {
    const entry = { uuid: 'u1', title: 'One', username: 'a', url: 'https://one.example/', group: '', database: 'Personal' };
    const fake = unlockedFake({
      'test-associate': () => ({ id: 'pair', hash: 'hash' }),
      'qafl-capabilities': () => ({ protocol: 2, features: ['search'] }),
      'qafl-search': () => ({ entries: [entry] }),
    });
    const { session, savePairing } = makeSession(fake, { ...pairing, vaultName: pairing.id });
    const state = await session.init();
    expect(state.connection).toEqual({ kind: 'unlocked', databases: ['Personal'] });
    expect(savePairing).toHaveBeenLastCalledWith(expect.objectContaining({ vaultName: 'Personal' }));
  });

  it('saveLogin surfaces a desktop refusal', async () => {
    const fake = unlockedFake({ 'set-login': () => ({ error: 'error' }) });
    const { session } = makeSession(fake, pairing);
    await session.init();
    await expect(session.saveLogin({
      url: 'https://site.example/', username: 'a', password: 'b',
    })).rejects.toThrow('could not save');
  });

  it('deleteLogin asks the desktop for that one login, and believes only its yes', async () => {
    const asked: unknown[] = [];
    let answer = 'true';
    const fake = unlockedFake({ 'delete-entry': fields => { asked.push(fields.uuid); return { success: answer }; } });
    const { session } = makeSession(fake, pairing);
    await session.init();
    expect(await session.deleteLogin('u1')).toBe(true);
    answer = 'false';
    expect(await session.deleteLogin('u2')).toBe(false);
    expect(asked).toEqual(['u1', 'u2']);
  });

  it('findForSave returns candidates internally (pipeline only)', async () => {
    const fake = unlockedFake({
      'get-logins': () => ({ entries: [{ uuid: 'u1', login: 'alice', password: 'fixture-secret' }] }),
    });
    const { session } = makeSession(fake, pairing);
    expect(await session.findForSave('https://site.example/')).toEqual([
      { uuid: 'u1', username: 'alice', password: 'fixture-secret', title: 'alice' },
    ]);
  });

  it('operations refuse while locked', async () => {
    const fake = unlockedFake({
      'test-associate': () => {
        throw new NativeError(1);
      },
    });
    const { session } = makeSession(fake, pairing);
    await session.init();
    await expect(session.search('x', 1)).rejects.toThrow('locked');
    await expect(session.siteLogins('https://site.example/')).rejects.toThrow('locked');
  });
});
