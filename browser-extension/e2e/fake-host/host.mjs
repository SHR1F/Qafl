// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { createHmac, randomBytes } from 'node:crypto';
import { appendFileSync, existsSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import nacl from 'tweetnacl';

// Fake Qafl desktop for end-to-end tests. Speaks Chrome native messaging
// (4-byte little-endian length + JSON) on stdin/stdout and implements the
// KeePassXC browser protocol subset the extension uses, with the same NaCl
// box encryption. Request log entries never contain secrets.
const here = dirname(fileURLToPath(import.meta.url));
const vaultPath = process.env.QAFL_E2E_VAULT || resolve(here, 'vault.json');
const logPath = process.env.QAFL_E2E_HOST_LOG || resolve(here, 'host.log');
const statePath = process.env.QAFL_E2E_HOST_STATE || resolve(here, 'host-state.json');
const controlPath = process.env.QAFL_E2E_CONTROL || resolve(here, 'control.json');

const vault = JSON.parse(readFileSync(vaultPath, 'utf8'));
const entries = vault.entries.map(entry => ({ ...entry }));
let stored = existsSync(statePath) ? JSON.parse(readFileSync(statePath, 'utf8') || '{}') : {};

const serverKeys = nacl.box.keyPair();
let clientPublic;
let associated = false;
let unlockedLatch = false;
let lockedOverride = false;
let lastControlRaw;

/** The tests toggle the lock by rewriting the control file; a new file resets the latch. */
function readControl() {
  if (!existsSync(controlPath)) return { locked: false };
  const raw = readFileSync(controlPath, 'utf8');
  if (raw !== lastControlRaw) {
    lastControlRaw = raw;
    unlockedLatch = false;
  }
  try {
    return JSON.parse(raw || '{}');
  } catch {
    return { locked: false };
  }
}

const base64 = bytes => Buffer.from(bytes).toString('base64');
const fromBase64 = value => Uint8Array.from(Buffer.from(value, 'base64'));

function incrementNonceLE(nonce) {
  const result = Uint8Array.from(nonce);
  for (let i = 0; i < result.length; i++) {
    result[i]++;
    if (result[i] !== 0) break;
  }
  return result;
}

function send(value) {
  const payload = Buffer.from(JSON.stringify(value), 'utf8');
  const framed = Buffer.alloc(4 + payload.length);
  framed.writeUInt32LE(payload.length, 0);
  payload.copy(framed, 4);
  process.stdout.write(framed);
}

function seal(value, nonce) {
  const bytes = Buffer.from(JSON.stringify(value), 'utf8');
  return base64(nacl.box(bytes, nonce, clientPublic, serverKeys.secretKey));
}

function log(entry) {
  try {
    appendFileSync(logPath, JSON.stringify({ ts: Date.now(), ...entry }) + '\n');
  } catch {
    // Logging must never break the protocol.
  }
}

/** Fields safe to write to the test log: urls, usernames and ids, never secrets. */
function sanitized(action, fields) {
  switch (action) {
    case 'get-logins':
    case 'set-login':
      return {
        action, url: String(fields.url ?? ''),
        ...(action === 'set-login' ? { login: String(fields.login ?? ''), uuid: fields.uuid ?? null } : {}),
      };
    case 'delete-entry':
    case 'get-totp':
      return { action, uuid: String(fields.uuid ?? '') };
    case 'qafl-search':
      return { action, queryLength: String(fields.query ?? '').length };
    case 'qafl-entry':
      return { action, uuid: String(fields.uuid ?? '') };
    case 'associate':
    case 'test-associate':
      return { action, id: String(fields.id ?? '') };
    case 'passkeys-get':
    case 'passkeys-register':
      return { action, origin: String(fields.origin ?? '') };
    default:
      return { action };
  }
}

function base32Decode(value) {
  const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';
  const bits = [];
  for (const char of value.toUpperCase().replace(/=+$/, '')) {
    const digit = alphabet.indexOf(char);
    if (digit < 0) throw new Error('Invalid base32 secret in e2e fixture');
    for (let i = 4; i >= 0; i--) bits.push((digit >> i) & 1);
  }
  const bytes = [];
  for (let i = 0; i + 8 <= bits.length; i += 8) {
    bytes.push(bits.slice(i, i + 8).reduce((acc, bit) => (acc << 1) | bit, 0));
  }
  return Buffer.from(bytes);
}

function totpCode(secret, at = Date.now()) {
  const counter = Math.floor(at / 30000);
  const message = Buffer.alloc(8);
  message.writeBigUInt64BE(BigInt(counter));
  const digest = createHmac('sha1', base32Decode(secret)).update(message).digest();
  const offset = digest[digest.length - 1] & 0x0f;
  const binary = ((digest[offset] & 0x7f) << 24) | (digest[offset + 1] << 16)
    | (digest[offset + 2] << 8) | digest[offset + 3];
  return String(binary % 1000000).padStart(6, '0');
}

function keysMatch(fields) {
  return Array.isArray(fields.keys) && fields.keys.length === 1
    && fields.keys[0].id === vault.id && fields.keys[0].key === stored.idKey;
}

/**
 * Returns an error code when the database is locked for this request.
 * A triggerUnlock request unlocks this session (and notifies first),
 * mirroring the extension's mocked desktop in tests/nativeClient.test.ts.
 */
function lockedError(action, packet) {
  const control = readControl();
  const locked = !unlockedLatch && (lockedOverride || control.locked === true);
  if (!locked) return undefined;
  if (packet.triggerUnlock !== 'true') {
    log({ ...sanitized(action, {}), errorCode: 1 });
    return 1;
  }
  unlockedLatch = true;
  lockedOverride = false;
  send({ action: 'database-unlocked' });
  return undefined;
}

function replyError(action, code) {
  send({ action, errorCode: String(code), error: 'Fake desktop error ' + code });
}

function handle(packet) {
  const { action } = packet;
  if (action === 'change-public-keys') {
    clientPublic = fromBase64(packet.publicKey);
    associated = false;
    const nonce = fromBase64(packet.nonce);
    log({ action });
    send({
      action, success: 'true', nonce: base64(incrementNonceLE(nonce)),
      publicKey: base64(serverKeys.publicKey), version: '2.7',
    });
    return;
  }
  if (!clientPublic || typeof packet.message !== 'string' || typeof packet.nonce !== 'string') {
    if (typeof action === 'string') replyError(action, 9);
    return;
  }
  const nonce = fromBase64(packet.nonce);
  const clear = nacl.box.open(fromBase64(packet.message), nonce, clientPublic, serverKeys.secretKey);
  if (!clear) {
    replyError(action, 9);
    return;
  }
  let fields;
  try {
    fields = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(clear));
  } catch {
    replyError(action, 9);
    return;
  }
  if (!fields || fields.action !== action) {
    replyError(action, 9);
    return;
  }
  log(sanitized(action, fields));

  const locked = lockedError(action, packet);
  if (locked !== undefined) {
    replyError(action, locked);
    return;
  }

  const next = incrementNonceLE(nonce);
  let response = { success: 'true', version: '2.7' };
  switch (action) {
    case 'get-databasehash':
      response.hash = vault.hash;
      break;
    case 'associate':
      stored = { id: vault.id, idKey: String(fields.idKey ?? '') };
      writeFileSync(statePath, JSON.stringify(stored));
      associated = true;
      response = { ...response, hash: vault.hash, id: vault.id };
      break;
    case 'test-associate':
      if (fields.id !== vault.id || !stored.idKey || fields.key !== stored.idKey) {
        replyError(action, 8);
        return;
      }
      associated = true;
      response = { ...response, hash: vault.hash, id: vault.id };
      break;
    case 'get-logins': {
      if (!keysMatch(fields)) {
        replyError(action, 8);
        return;
      }
      const host = new URL(String(fields.url)).hostname;
      const matched = entries.filter(entry => entry.host === host);
      response = {
        ...response, count: matched.length, hash: vault.hash,
        entries: matched.map(entry => ({
          uuid: entry.uuid, name: entry.name, login: entry.login, password: entry.password,
          ...(entry.totpSecret ? { totp: 'present' } : {}),
          expired: 'false', skipAutoSubmit: entry.skipAutoSubmit ? 'true' : 'false',
        })),
      };
      break;
    }
    case 'get-totp': {
      const entry = entries.find(candidate => candidate.uuid === fields.uuid);
      if (!entry?.totpSecret) {
        replyError(action, 15);
        return;
      }
      response.totp = totpCode(entry.totpSecret);
      break;
    }
    case 'get-database-groups':
      // The app wraps its one tree twice.
      response.groups = { groups: [{
        name: 'Root', uuid: 'e2e-root', children: [{ name: 'Browser', uuid: 'e2e-browser', children: [] }],
      }] };
      break;
    case 'set-login': {
      if (fields.id !== vault.id || typeof fields.url !== 'string' || typeof fields.login !== 'string'
        || typeof fields.password !== 'string' || !fields.password) {
        replyError(action, 8);
        return;
      }
      const host = new URL(fields.url).hostname;
      const existing = (fields.uuid && entries.find(entry => entry.uuid === fields.uuid))
        || entries.find(entry => entry.host === host && entry.login === fields.login);
      if (existing) {
        existing.login = fields.login;
        existing.password = fields.password;
      } else {
        entries.push({
          uuid: 'e2e-saved-' + entries.length, name: host, host,
          login: fields.login, password: fields.password,
        });
      }
      response = { ...response, hash: vault.hash, error: 'success' };
      break;
    }
    case 'delete-entry': {
      // The desktop asks the person here; the fixture's person says yes.
      const at = entries.findIndex(entry => entry.uuid === fields.uuid);
      if (at >= 0) entries.splice(at, 1);
      response = { ...response, success: at >= 0 ? 'true' : 'false' };
      break;
    }
    case 'lock-database':
      lockedOverride = true;
      unlockedLatch = false;
      send({ action: 'database-locked' });
      break;
    case 'qafl-capabilities':
      response = { ...response, protocol: 2, appVersion: '3.0.0', features: ['search', 'entry', 'favorites'] };
      break;
    case 'qafl-search': {
      const query = String(fields.query ?? '').toLowerCase();
      const limit = Math.min(50, Math.max(1, Number(fields.limit ?? 50) || 50));
      const matched = entries.filter(entry => !query
        || [entry.name, entry.login, entry.host].some(value => String(value).toLowerCase().includes(query)));
      response = {
        ...response, count: Math.min(matched.length, limit), hash: vault.hash,
        entries: matched.slice(0, limit).map(entry => ({
          uuid: entry.uuid, title: entry.name, username: entry.login,
          url: 'https://' + entry.host + '/', group: 'Browser', database: vault.name ?? 'vault',
          hasTotp: !!entry.totpSecret, hasPasskey: !!entry.passkey, favorite: false, expired: false,
        })),
      };
      break;
    }
    case 'qafl-entry': {
      const entry = entries.find(candidate => candidate.uuid === fields.uuid);
      if (!entry) {
        replyError(action, 8);
        return;
      }
      const wanted = Array.isArray(fields.fields) ? fields.fields : [];
      response = { ...response, uuid: entry.uuid };
      if (wanted.includes('username')) response.username = entry.login;
      if (wanted.includes('password')) response.password = entry.password;
      if (wanted.includes('totp') && entry.totpSecret) response.totp = totpCode(entry.totpSecret);
      if (wanted.includes('notes')) response.notes = entry.notes ?? '';
      break;
    }
    case 'generate-password':
      response.password = 'E2e-' + base64(randomBytes(12)).replace(/[^A-Za-z0-9]/g, 'x') + '-9a';
      break;
    case 'passkeys-get':
    case 'passkeys-register':
      if (!keysMatch(fields)) {
        replyError(action, 8);
        return;
      }
      response.response = { id: 'AA', rawId: 'AA', type: 'public-key' };
      break;
    default:
      replyError(action, 9);
      return;
  }
  if (action === 'lock-database') log({ action });
  send({ action, nonce: base64(next), message: seal(response, next) });
}

let buffer = Buffer.alloc(0);
process.stdin.on('data', chunk => {
  buffer = Buffer.concat([buffer, chunk]);
  while (buffer.length >= 4) {
    const length = buffer.readUInt32LE(0);
    if (buffer.length < 4 + length) break;
    const payload = buffer.subarray(4, 4 + length);
    buffer = buffer.subarray(4 + length);
    try {
      handle(JSON.parse(payload.toString('utf8')));
    } catch (error) {
      process.stderr.write('fake host: ' + (error instanceof Error ? error.message : 'error') + '\n');
    }
  }
});
