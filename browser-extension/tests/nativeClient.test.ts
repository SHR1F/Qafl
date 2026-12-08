import nacl from 'tweetnacl';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { Vault } from '../src/background/vault';
import { base64, fromBase64, incrementNonceLE, newKeyPair, seal } from '../src/protocol/crypto';
import type { JsonObject } from '../src/protocol/crypto';
import { LEGACY_NATIVE_HOST, NATIVE_HOST, NativeClient } from '../src/protocol/nativeClient';
import type { Pairing } from '../src/shared/messages';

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
          case 'passkeys-register':
          case 'passkeys-get':
            expect(fields).toMatchObject({ origin: 'https://site.example', publicKey: { challenge: 'AQID' },
              keys: [{ id: 'fixture-vault', key: known }] });
            response.response = { id: 'AQID', type: 'public-key' };
            break;
          case 'lock-database': session.notify('database-locked'); break;
          default: throw new Error('Unexpected action ' + action);
        }
        session.beforeReply?.(action);
        receive({ action, nonce: base64(next), message: seal(response, next, client!, server.secretKey) });
      },
    } as unknown as chrome.runtime.Port;
  };

  return { connect, sessions, inner, attemptedHosts };
}

afterEach(() => {
  vi.unstubAllGlobals();
});

describe('native host and vault state', () => {
  it('pairs, revalidates on worker wake, handles all actions, and starts a new encrypted session on disconnect', async () => {
    const mock = desktop();
    const persist = vi.fn(async (_pairing?: Pairing) => {});
    const change = vi.fn();
    const createVault = () => new Vault(change, persist, event => new NativeClient(event, mock.connect));
    const original = createVault();
    await original.pair();
    expect(mock.sessions[0].messages.map(message => message.action)).toEqual(['change-public-keys', 'get-databasehash', 'associate']);
    expect(persist.mock.calls[0][0]).toEqual({ id: 'fixture-vault', idKey: expect.any(String), dbHash: 'hash', vaultName: 'fixture-vault' });

    const vault = createVault();
    vault.pairing = persist.mock.calls[0][0];
    expect(await vault.logins(url)).toEqual([expect.objectContaining({ username: 'alice', password: record.password, hasOtp: true })]);
    await vault.save(url, 'alice', 'changed-fixture', record.uuid);
    expect(await vault.otp(record.uuid)).toBe(record.totp);
    for (const action of ['passkeys-register', 'passkeys-get'] as const) {
      expect(await vault.passkey(action, 'https://site.example', { challenge: 'AQID' })).toEqual({ id: 'AQID', type: 'public-key' });
    }
    expect(mock.sessions[1].messages.map(message => message.action)).toEqual([
      'change-public-keys', 'test-associate', 'get-logins', 'set-login', 'get-totp', 'passkeys-register', 'passkeys-get',
    ]);
    mock.sessions[1].beforeReply = action => {
      if (action === 'get-logins') mock.sessions[1].notify('database-locked');
    };
    await expect(vault.logins(url)).rejects.toThrow('Vault changed during request');
    expect(change).toHaveBeenLastCalledWith(true);
    expect(vault.connection).toBe('locked');
    await expect(vault.otp(record.uuid)).rejects.toMatchObject({ code: 1 });

    mock.sessions[1].drop();
    expect(vault.connection).toBe('disconnected');
    expect(change).toHaveBeenLastCalledWith(true);
    await expect(vault.logins(url)).resolves.toHaveLength(1);
    expect(mock.sessions[2].messages.map(message => message.action)).toEqual(['change-public-keys', 'test-associate', 'get-logins']);
    expect(new Set(mock.sessions.map(session => session.messages[0].clientID)).size).toBe(3);
    expect(new Set(mock.sessions.map(session => session.messages[0].publicKey)).size).toBe(3);
  });

  it('handles plaintext errors, explicit unlock, and the lock notification before the reply', async () => {
    const mock = desktop();
    const vault = new Vault(() => {}, async () => {}, event => new NativeClient(event, mock.connect));
    await vault.pair();
    mock.sessions[0].fail('get-logins', 15);
    await expect(vault.logins(url)).resolves.toEqual([]);
    mock.sessions[0].fail('passkeys-get', 26);
    await expect(vault.passkey('passkeys-get', 'https://site.example', { challenge: 'AQID' })).rejects.toMatchObject({ code: 26 });
    await vault.lock();
    expect(vault.connection).toBe('locked');
    await vault.refresh(true);
    expect(vault.connection).toBe('connected');
    expect(mock.sessions[0].messages.filter(message => message.action === 'get-databasehash').at(-1)).toMatchObject({ triggerUnlock: 'true' });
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

  it('rejects queued actions on explicit disconnect and removes the persisted pairing', async () => {
    const mock = desktop();
    const persist = vi.fn(async (_pairing?: Pairing) => {});
    const vault = new Vault(() => {}, persist, event => new NativeClient(event, mock.connect));
    await vault.pair();
    const logins = vault.logins(url);
    const forgotten = vault.forget();
    await expect(logins).rejects.toThrow('Connection was reset');
    await forgotten;
    expect(vault.pairing).toBeUndefined();
    expect(persist).toHaveBeenLastCalledWith();
    expect(mock.sessions).toHaveLength(1);
  });
});
