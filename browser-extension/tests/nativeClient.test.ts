import nacl from 'tweetnacl';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { Session } from '../src/background/session';
import type { Pairing } from '../src/background/session';
import { base64, fromBase64, incrementNonceLE, newKeyPair, seal } from '../src/protocol/crypto';
import type { JsonObject } from '../src/protocol/crypto';
import { LEGACY_NATIVE_HOST, NATIVE_HOST, NativeClient } from '../src/protocol/nativeClient';

const record = { uuid: '63f4b46b375c43b78000eb13316ba7cb', name: 'Site', login: 'alice', password: 'fixture-secret', totp: '654321' };
const url = 'https://site.example/sign-in';

function desktop() {
  let known: string | undefined;
  const sessions: Array<{
    messages: JsonObject[];
    notify: (action: string) => void;
    drop: () => void;
    fail: (action: string, code: number) => void;
    beforeReply?: (action: string) => void;
    error?: { action: string; code: number };
  }> = [];
  const inner: JsonObject[] = [];
  const attemptedHosts: string[] = [];

  const connect = (host?: string) => {
    attemptedHosts.push(host ?? '');
    const server = newKeyPair();
    const messages: JsonObject[] = [];
    let client: Uint8Array | undefined;
    let clientID: unknown;
    let associated = false;
    let locked = false;
    let receive = (_reply: unknown) => {};
    let disconnected = () => {};
    const session = {
      messages,
      notify: (action: string) => {
        locked = action === 'database-locked';
        receive({ action });
      },
      drop: () => disconnected(),
      fail: (action: string, code: number) => { session.error = { action, code }; },
      beforeReply: undefined as ((action: string) => void) | undefined,
      error: undefined as { action: string; code: number } | undefined,
    };
    sessions.push(session);
    return {
      onMessage: { addListener: (listener: typeof receive) => { receive = listener; } },
      onDisconnect: { addListener: (listener: typeof disconnected) => { disconnected = listener; } },
      disconnect: () => {},
      postMessage: (packet: Record<string, string>) => {
        messages.push(packet);
        expect(Object.values(packet).every(value => typeof value === 'string')).toBe(true);
        expect(fromBase64(packet.clientID)).toHaveLength(24);
        clientID ??= packet.clientID;
        expect(packet.clientID).toBe(clientID);
        const { action } = packet;
        const nonce = fromBase64(packet.nonce);
        const next = incrementNonceLE(nonce);
        if (action === 'change-public-keys') {
          client = fromBase64(packet.publicKey);
          associated = false;
          receive({ action, nonce: base64(next), publicKey: base64(server.publicKey), version: '2.7', success: 'true' });
          return;
        }
        const clear = nacl.box.open(fromBase64(packet.message), nonce, client!, server.secretKey);
        expect(clear).not.toBeNull();
        const fields = JSON.parse(new TextDecoder().decode(clear!)) as JsonObject;
        expect(fields.action).toBe(action);
        inner.push(fields);
        if (session.error?.action === action) {
          const { code } = session.error;
          session.error = undefined;
          receive({ action, errorCode: String(code), error: 'Fixture error' });
          return;
        }
        if (locked && packet.triggerUnlock !== 'true') {
          receive({ action, errorCode: '1', error: 'Database not opened' });
          return;
        }
        if (locked) session.notify('database-unlocked');
        let response: JsonObject = { success: 'true', version: '2.7', nonce: base64(next) };
        switch (action) {
          case 'get-databasehash': response.hash = 'hash'; break;
          case 'associate':
            expect(fields.key).toBe(base64(client!));
            expect(fromBase64(String(fields.idKey))).toHaveLength(32);
            known = String(fields.idKey);
            associated = true;
            response = { ...response, hash: 'hash', id: 'fixture-vault' };
            break;
          case 'test-associate':
            expect(fields).toMatchObject({ id: 'fixture-vault', key: known });
            associated = true;
            response = { ...response, hash: 'hash', id: 'fixture-vault' };
            break;
          case 'qafl-capabilities':
            // A protocol-1 desktop: capabilities is an incorrect action.
            receive({ action, errorCode: '9', error: 'Incorrect action' });
            return;
          case 'get-logins':
            expect(associated).toBe(true);
            expect(fields).toMatchObject({ url, httpAuth: 'false', keys: [{ id: 'fixture-vault', key: known }] });
            response = { ...response, count: 1, hash: 'hash', entries: [record] };
            break;
          case 'set-login':
            expect(fields).toMatchObject({ url, login: 'alice', password: 'changed-fixture', id: 'fixture-vault',
              uuid: record.uuid, downloadFavicon: 'false' });
            response = { ...response, hash: 'hash', error: 'success' };
            break;
          case 'get-totp':
            expect(fields.uuid).toBe(record.uuid);
            response.totp = record.totp;
            break;
          default: throw new Error('Unexpected action ' + action);
        }
        session.beforeReply?.(action);
        receive({ action, nonce: base64(next), message: seal(response, next, client!, server.secretKey) });
      },
    } as unknown as chrome.runtime.Port;
  };

  return { connect, sessions, inner, attemptedHosts };
}

function makeSession(mock: ReturnType<typeof desktop>, stored: { pairing?: Pairing }) {
  const persist = vi.fn(async (pairing?: Pairing) => {
    stored.pairing = pairing;
  });
  const session = new Session({
    createClient: event => new NativeClient(event, mock.connect),
    loadPairing: async () => stored.pairing,
    savePairing: persist,
    delay: async () => {},
  });
  return { session, persist };
}

afterEach(() => {
  vi.unstubAllGlobals();
});

describe('native host and session state (real NativeClient, fake transport)', () => {
  it('pairs, falls back to protocol 1, and starts a new encrypted session on disconnect', async () => {
    const mock = desktop();
    const stored: { pairing?: Pairing } = {};
    const { session, persist } = makeSession(mock, stored);
    const state = await session.associate();
    expect(state.connection.kind).toBe('unlocked');
    expect(state.protocol).toBe(1);
    expect(state.desktopVersion).toBe('2.7');
    expect(mock.sessions[0].messages.map(message => message.action)).toEqual([
      'change-public-keys', 'get-databasehash', 'associate', 'qafl-capabilities',
    ]);
    expect(persist.mock.calls[0][0]).toEqual({
      id: 'fixture-vault', idKey: expect.any(String), dbHash: 'hash', vaultName: 'fixture-vault',
    });

    const logins = await session.siteLogins(url);
    expect(logins).toEqual([expect.objectContaining({ uuid: record.uuid, username: 'alice', hasTotp: true })]);
    expect(JSON.stringify(logins)).not.toContain(record.password);
    const secrets = await session.entrySecrets(record.uuid, ['username', 'password', 'totp']);
    expect(secrets).toEqual({ uuid: record.uuid, username: 'alice', password: record.password, totp: record.totp });
    await session.saveLogin({
      url, username: 'alice', password: 'changed-fixture', title: 'Site', uuid: record.uuid,
    });
    expect(mock.sessions[0].messages.map(message => message.action)).toEqual([
      'change-public-keys', 'get-databasehash', 'associate', 'qafl-capabilities',
      'get-logins', 'get-logins', 'get-totp', 'set-login',
    ]);

    // A lock arriving before the get-logins reply invalidates it.
    mock.sessions[0].beforeReply = action => {
      if (action === 'get-logins') mock.sessions[0].notify('database-locked');
    };
    await expect(session.siteLogins(url)).rejects.toThrow('Vault changed during request');
    expect(session.getState().connection).toEqual({ kind: 'locked' });
    await expect(session.entrySecrets(record.uuid, ['password'])).rejects.toThrow('locked');

    mock.sessions[0].drop();
    expect(session.getState().connection).toEqual({ kind: 'disconnected', reason: 'hostError' });
    await expect(session.siteLogins(url)).resolves.toHaveLength(1);
    expect(mock.sessions).toHaveLength(2);
    expect(new Set(mock.sessions.map(s => s.messages[0].clientID)).size).toBe(2);
    expect(new Set(mock.sessions.map(s => s.messages[0].publicKey)).size).toBe(2);
  });

  it('handles no-logins errors and explicit unlock with triggerUnlock', async () => {
    const mock = desktop();
    const stored: { pairing?: Pairing } = {};
    const { session } = makeSession(mock, stored);
    await session.associate();
    mock.sessions[0].fail('get-logins', 15);
    await expect(session.siteLogins(url)).resolves.toEqual([]);
    mock.sessions[0].notify('database-locked');
    expect(session.getState().connection).toEqual({ kind: 'locked' });
    const state = await session.unlock();
    expect(state.connection.kind).toBe('unlocked');
    expect(mock.sessions[0].messages.filter(message => message.action === 'get-databasehash'))
      .toContainEqual(expect.objectContaining({ triggerUnlock: 'true' }));
  });

  it('prefers the Qafl host name and remembers the working host', async () => {
    const mock = desktop();
    const client = new NativeClient(() => {}, mock.connect);
    await client.request('get-databasehash');
    expect(mock.attemptedHosts).toEqual([NATIVE_HOST]);
    mock.sessions[0].drop();
    await client.request('get-databasehash');
    expect(mock.attemptedHosts).toEqual([NATIVE_HOST, NATIVE_HOST]);
  });

  it('falls back to the legacy host name once when the Qafl host is missing', async () => {
    const mock = desktop();
    vi.stubGlobal('chrome', { runtime: { lastError: { message: 'Specified native messaging host not found' } } });
    const missing = {
      onMessage: { addListener: () => {} },
      onDisconnect: { addListener: (listener: () => void) => { queueMicrotask(listener); } },
      disconnect: () => {},
      postMessage: () => {},
    } as unknown as chrome.runtime.Port;
    const connect = (host: string) => host === NATIVE_HOST ? missing : mock.connect(host);
    const client = new NativeClient(() => {}, connect);
    await client.request('get-databasehash');
    expect(mock.attemptedHosts).toEqual([LEGACY_NATIVE_HOST]);
    mock.sessions[0].drop();
    await client.request('get-databasehash');
    expect(mock.attemptedHosts).toEqual([LEGACY_NATIVE_HOST, LEGACY_NATIVE_HOST]);
  });
});
