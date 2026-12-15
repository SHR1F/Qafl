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

import { compatibility } from '../shared/compat';
import type {
  Connection, EntrySecrets, EntrySummary, Group, PopupHome, SecretField, SessionState,
} from '../shared/contract';
import { registrableDomain } from '../shared/psl';
import { base64, isObject, newKeyPair } from '../protocol/crypto';
import type { JsonObject } from '../protocol/crypto';
import { NativeError } from '../protocol/nativeClient';
import type { NativeEvent } from '../protocol/nativeClient';

/** The part of the native client the session uses (see protocol/nativeClient.ts). */
export interface NativeClientLike {
  request(action: string, fields?: JsonObject, triggerUnlock?: boolean): Promise<JsonObject>;
  disconnect(): void;
}

export interface Pairing {
  id: string;
  idKey: string;
  dbHash: string;
  vaultName: string;
}

export interface SaveCandidate {
  uuid: string;
  username: string;
  password: string;
  title?: string;
}

export interface SessionDeps {
  createClient(onEvent: (event: NativeEvent) => void): NativeClientLike;
  loadPairing(): Promise<Pairing | undefined>;
  savePairing(pairing?: Pairing): Promise<void>;
  onChanged?(state: SessionState): void;
  /** Wait between unlock polls (injectable for tests). */
  delay?(ms: number): Promise<void>;
}

const DEFAULT_CLIPBOARD_SECONDS = 30;
// Optional clipboard-timeout fields a protocol-2 desktop may report in its
// qafl-capabilities reply; the spec fixes only protocol/appVersion/features,
// so several spellings are accepted and 30 s is the default.
const CLIPBOARD_TIMEOUT_FIELDS = [
  'clipboardClearSeconds', 'clipboardTimeoutSeconds', 'clipboardClearTimeout',
  'clipboardTimeout', 'clearClipboardTimeout',
] as const;

function asString(value: unknown): string {
  return typeof value === 'string' ? value : '';
}

function parseSummary(value: unknown): EntrySummary | undefined {
  if (!isObject(value) || typeof value.uuid !== 'string' || !value.uuid) return undefined;
  return {
    uuid: value.uuid,
    title: asString(value.title),
    username: asString(value.username),
    url: asString(value.url),
    group: asString(value.group),
    database: asString(value.database),
    hasTotp: value.hasTotp === true,
    hasPasskey: value.hasPasskey === true,
    favorite: value.favorite === true,
    expired: value.expired === true,
  };
}

interface RawLogin extends SaveCandidate {
  title: string;
  hasTotp: boolean;
  expired: boolean;
  skipAutoSubmit: boolean;
}

function parseRawLogin(value: unknown): RawLogin | undefined {
  if (!isObject(value) || typeof value.uuid !== 'string' || !value.uuid
    || typeof value.login !== 'string' || typeof value.password !== 'string') return undefined;
  return {
    uuid: value.uuid,
    title: asString(value.name) || value.login,
    username: value.login,
    password: value.password,
    hasTotp: typeof value.totp === 'string' && value.totp.length > 0,
    expired: value.expired === 'true' || value.expired === true,
    // The item's own "never auto-submit" option in the desktop app.
    skipAutoSubmit: value.skipAutoSubmit === 'true' || value.skipAutoSubmit === true,
  };
}

function flattenGroups(nodes: unknown, ancestors: string[], out: Group[]): Group[] {
  if (!Array.isArray(nodes)) return out;
  for (const node of nodes) {
    if (!isObject(node)) continue;
    const name = asString(node.name);
    const uuid = asString(node.uuid);
    const path = name ? [...ancestors, name] : ancestors;
    if (name && uuid) out.push({ name, uuid, path: path.join(' / ') });
    flattenGroups(node.children, path, out);
  }
  return out;
}

const sleep = (ms: number) => new Promise<void>(resolve => setTimeout(resolve, ms));

/**
 * Connection and vault session over the native client: lazy connect,
 * pairing, protocol negotiation (qafl-capabilities with protocol-1
 * fallback), unlock polling, and the vault data operations. Summaries
 * (never secrets) are cached by uuid; secrets are fetched per request.
 */
export class Session {
  /** Desktop clipboard-clear timeout in seconds; 0 means never clear. */
  clipboardClearSeconds = DEFAULT_CLIPBOARD_SECONDS;

  private client?: NativeClientLike;
  private pairing?: Pairing;
  private pairingLoaded?: Promise<void>;
  private tail: Promise<unknown> = Promise.resolve();
  private epoch = 0;
  private protocol: 1 | 2 = 1;
  private capabilitiesTried = false;
  private features: string[] = [];
  private desktopVersion?: string;
  private connection: Connection = { kind: 'disconnected', reason: 'noHost' };
  private state: SessionState = this.buildState();
  private summaries = new Map<string, EntrySummary>();
  private siteUrls = new Map<string, string>();

  constructor(private readonly deps: SessionDeps) {}

  /** Load the stored pairing and probe the desktop once. */
  async init(): Promise<SessionState> {
    await this.loadPairingOnce();
    return this.refresh();
  }

  getState(): SessionState {
    return structuredClone(this.state);
  }

  /** Probe the desktop (hash, then association) and update the state. */
  refresh(): Promise<SessionState> {
    return this.enqueue(() => this.probe());
  }

  /** Run associate; the desktop shows its own confirmation. */
  associate(): Promise<SessionState> {
    return this.enqueue(async () => {
      await this.loadPairingOnce();
      let epoch = this.epoch;
      try {
        const client = this.ensureClient();
        const hashReply = await client.request('get-databasehash', {}, true);
        this.noteVersion(hashReply);
        // Unlocking the vault to get here may have invalidated the session;
        // pair against the fresh epoch from this point on.
        epoch = this.epoch;
        const keys = newKeyPair();
        const idKey = base64(keys.publicKey);
        keys.secretKey.fill(0);
        const reply = await client.request('associate', { idKey }, true);
        this.assertEpoch(epoch);
        this.noteVersion(reply);
        if (typeof reply.id !== 'string' || !reply.id || typeof reply.hash !== 'string' || !reply.hash) {
          throw new Error('Invalid association');
        }
        const pairing: Pairing = {
          id: reply.id,
          idKey,
          dbHash: reply.hash,
          vaultName: asString(reply.name) || reply.id,
        };
        await this.deps.savePairing(pairing);
        this.pairing = pairing;
        this.assertEpoch(epoch);
        this.setConnection({ kind: 'unlocked', databases: [pairing.vaultName] });
        await this.ensureCapabilities(epoch);
      } catch (error) {
        if (epoch === this.epoch) this.handleError(error);
      }
      return this.getState();
    });
  }

  /**
   * Ask the desktop to show its unlock screen (get-databasehash with
   * triggerUnlock), then poll every second for at most 60 s.
   */
  unlock(): Promise<SessionState> {
    return this.enqueue(async () => {
      await this.loadPairingOnce();
      const delay = this.deps.delay ?? sleep;
      try {
        this.noteVersion(await this.ensureClient().request('get-databasehash', {}, true));
      } catch (error) {
        // A locked vault answers code 1 here; keep polling for the unlock.
        if (error instanceof NativeError && error.code !== 1) {
          this.handleError(error);
          return this.getState();
        }
      }
      for (let attempt = 0; attempt < 60; attempt++) {
        // A database-unlocked notification bumps the epoch mid-poll; the
        // next iteration probes under the fresh epoch.
        const state = await this.probe(this.epoch);
        if (state.connection.kind === 'unlocked' || state.connection.kind === 'unassociated') return state;
        if (state.connection.kind === 'disconnected') return state;
        await delay(1000);
      }
      return this.getState();
    });
  }

  /**
   * Lock the vault in Qafl for desktop (the browser protocol's lock-database).
   * The desktop also sends database-locked; the state turns locked either way.
   */
  lock(): Promise<SessionState> {
    return this.enqueue(async () => {
      if (this.connection.kind !== 'unlocked') return this.getState();
      try {
        await this.ensureClient().request('lock-database');
        this.invalidate({ kind: 'locked' });
      } catch (error) {
        this.handleError(error);
      }
      return this.getState();
    });
  }

  async search(query: string, limit: number): Promise<EntrySummary[]> {
    await this.ensureUnlocked();
    if (this.protocol !== 2) return []; // protocol-1 fallback: site logins only
    const epoch = this.epoch;
    const reply = await this.call('qafl-search', {
      query,
      limit: Math.min(50, Math.max(1, Math.trunc(limit) || 1)),
      keys: this.associationKeys(),
    });
    this.assertEpoch(epoch);
    if (!Array.isArray(reply.entries)) throw new Error('Invalid search reply');
    const entries = reply.entries.flatMap(entry => {
      const summary = parseSummary(entry);
      return summary ? [summary] : [];
    });
    this.remember(entries);
    return entries;
  }

  async siteLogins(url: string): Promise<EntrySummary[]> {
    const raw = await this.rawLogins(url);
    const entries = raw.map(login => ({
      uuid: login.uuid,
      title: login.title,
      username: login.username,
      url,
      group: '',
      database: this.pairing?.vaultName ?? '',
      hasTotp: login.hasTotp,
      hasPasskey: false,
      favorite: false,
      expired: login.expired,
      ...(login.skipAutoSubmit ? { skipAutoSubmit: true } : {}),
    }));
    this.remember(entries, url);
    return entries;
  }

  async popupHome(url?: string): Promise<PopupHome> {
    const site = url ? registrableDomain(url) || undefined : undefined;
    if (this.state.connection.kind === 'unlocked' && this.protocol === 2) {
      // Already unlocked on protocol 2: fetch site logins and vault summary in parallel.
      const [forSite, all] = await Promise.all([
        url ? this.siteLogins(url).catch(() => []) : Promise.resolve([]),
        this.search('', 50).catch(() => []),
      ]);
      const favorites = all.filter(entry => entry.favorite).slice(0, 5);
      const recent = all.filter(entry => !entry.favorite).slice(0, 5);
      return { site, forSite, favorites, recent };
    }
    const forSite = url ? await this.siteLogins(url).catch(() => []) : [];
    let favorites: EntrySummary[] = [];
    let recent: EntrySummary[] = [];
    if (this.state.connection.kind === 'unlocked' && this.protocol === 2) {
      // An empty protocol-2 query returns favourites, then recently used.
      const all = await this.search('', 50).catch(() => []);
      favorites = all.filter(entry => entry.favorite).slice(0, 5);
      recent = all.filter(entry => !entry.favorite).slice(0, 5);
    }
    return { site, forSite, favorites, recent };
  }

  async entrySecrets(uuid: string, fields: SecretField[]): Promise<EntrySecrets> {
    await this.ensureUnlocked();
    const epoch = this.epoch;
    if (this.protocol === 2) {
      const reply = await this.call('qafl-entry', { uuid, fields, keys: this.associationKeys() });
      this.assertEpoch(epoch);
      if (reply.uuid !== undefined && reply.uuid !== uuid) throw new Error('Invalid entry reply');
      const secrets: EntrySecrets = { uuid };
      for (const field of fields) {
        if (field === 'totp') {
          if (typeof reply.totp === 'string') secrets.totp = reply.totp;
          if (typeof reply.totpPeriod === 'number') secrets.totpPeriod = reply.totpPeriod;
          if (typeof reply.totpRemaining === 'number') secrets.totpRemaining = reply.totpRemaining;
        } else if (typeof reply[field] === 'string') {
          secrets[field] = reply[field];
        }
      }
      return secrets;
    }
    // Protocol 1: get-logins carries username/password for one site; the
    // site for this uuid is the one it was listed under. No notes support.
    const url = this.siteUrls.get(uuid) ?? this.summaries.get(uuid)?.url;
    if (!url) throw new Error('Item is not available for this site');
    const raw = (await this.rawLogins(url)).find(login => login.uuid === uuid);
    if (!raw) throw new Error('Item is not available for this site');
    const secrets: EntrySecrets = { uuid };
    if (fields.includes('username')) secrets.username = raw.username;
    if (fields.includes('password')) secrets.password = raw.password;
    if (fields.includes('totp')) {
      try {
        const reply = await this.call('get-totp', { uuid });
        this.assertEpoch(epoch);
        if (typeof reply.totp === 'string' && reply.totp) secrets.totp = reply.totp;
      } catch (error) {
        if (!(error instanceof NativeError && error.code === 15)) throw error;
      }
    }
    return secrets;
  }

  /** One secret field for copying; throws when the field is unavailable. */
  async secretValue(uuid: string, field: 'username' | 'password' | 'totp'): Promise<string> {
    const secrets = await this.entrySecrets(uuid, [field]);
    const value = secrets[field];
    if (value === undefined) throw new Error('Field is not available for this item');
    return value;
  }

  async groups(): Promise<Group[]> {
    await this.ensureUnlocked();
    const epoch = this.epoch;
    const reply = await this.call('get-database-groups', {});
    this.assertEpoch(epoch);
    return flattenGroups(reply.groups, [], []);
  }

  async saveLogin(input: {
    url: string;
    username: string;
    password: string;
    title: string;
    uuid?: string;
    groupUuid?: string;
  }): Promise<void> {
    await this.ensureUnlocked();
    const epoch = this.epoch;
    const fields: JsonObject = {
      url: input.url,
      login: input.username,
      password: input.password,
      id: this.pairing?.id,
      title: input.title,
      downloadFavicon: 'false',
    };
    if (input.uuid) fields.uuid = input.uuid;
    if (input.groupUuid) {
      fields.groupUuid = input.groupUuid;
      // The desktop looks the group up by uuid when a group is named.
      fields.group = input.groupUuid;
    }
    const reply = await this.call('set-login', fields);
    this.assertEpoch(epoch);
    if (reply.error !== 'success') throw new Error('Desktop could not save the login');
  }

  /** Existing logins (with passwords) for the save pipeline's exact-match check. Internal only. */
  async findForSave(url: string): Promise<SaveCandidate[]> {
    const raw = await this.rawLogins(url);
    return raw.map(({ uuid, username, password, title }) => ({ uuid, username, password, title }));
  }

  /**
   * Ask the desktop to show an item. The protocol-2 spec lists search and
   * entry actions only, so this uses the `qafl-show-entry` action name;
   * a desktop without it answers an incorrect-action error.
   */
  async showEntry(uuid: string): Promise<void> {
    await this.ensureUnlocked();
    const epoch = this.epoch;
    await this.call('qafl-show-entry', { uuid });
    this.assertEpoch(epoch);
  }

  /** Cached summary for a uuid from earlier listings, when known. */
  summaryFor(uuid: string): EntrySummary | undefined {
    const summary = this.summaries.get(uuid);
    return summary ? { ...summary } : undefined;
  }

  // -------------------------------------------------------------------------

  private buildState(): SessionState {
    const state: SessionState = {
      connection: this.connection,
      protocol: this.protocol,
      compatibility: compatibility(this.desktopVersion),
    };
    if (this.desktopVersion !== undefined) state.desktopVersion = this.desktopVersion;
    if (this.features.length) state.features = [...this.features];
    return state;
  }

  private setState(): void {
    const next = this.buildState();
    if (JSON.stringify(next) === JSON.stringify(this.state)) return;
    this.state = next;
    this.deps.onChanged?.(this.getState());
  }

  private setConnection(connection: Connection): void {
    this.connection = connection;
    this.setState();
  }

  private invalidate(connection: Connection): void {
    this.epoch++;
    this.protocol = 1;
    this.capabilitiesTried = false;
    this.features = [];
    this.summaries.clear();
    this.siteUrls.clear();
    this.setConnection(connection);
  }

  private handleNativeEvent(event: NativeEvent): void {
    if (event === 'database-unlocked') {
      // A database switch uses the same notification; revalidate the pairing.
      this.invalidate({ kind: 'locked' });
      void this.refresh();
    } else if (event === 'database-locked') {
      this.invalidate({ kind: 'locked' });
    } else {
      this.invalidate({ kind: 'disconnected', reason: 'hostError' });
    }
  }

  private ensureClient(): NativeClientLike {
    this.client ??= this.deps.createClient(event => this.handleNativeEvent(event));
    return this.client;
  }

  private loadPairingOnce(): Promise<void> {
    this.pairingLoaded ??= this.deps.loadPairing().then(pairing => {
      this.pairing = pairing;
    });
    return this.pairingLoaded;
  }

  private enqueue<T>(operation: () => Promise<T>): Promise<T> {
    const pending = this.tail.then(operation);
    this.tail = pending.catch(() => {});
    return pending;
  }

  private handleError(error: unknown): void {
    if (error instanceof NativeError && error.code === 1) {
      this.invalidate({ kind: 'locked' });
    } else if (error instanceof NativeError && error.code === 8) {
      this.invalidate({ kind: 'unassociated' });
    } else if (error instanceof Error && /not found/i.test(error.message)) {
      this.invalidate({ kind: 'disconnected', reason: 'noHost' });
    } else {
      this.invalidate({ kind: 'disconnected', reason: 'hostError' });
    }
  }

  private noteVersion(reply: JsonObject): void {
    const version = typeof reply.appVersion === 'string' && reply.appVersion ? reply.appVersion
      : typeof reply.version === 'string' && reply.version ? reply.version : undefined;
    if (version && version !== this.desktopVersion) {
      this.desktopVersion = version;
      this.setState();
    }
  }

  private async probe(capturedEpoch?: number): Promise<SessionState> {
    await this.loadPairingOnce();
    const epoch = capturedEpoch ?? this.epoch;
    try {
      const client = this.ensureClient();
      // When already unlocked and paired, test-associate alone validates the
      // open database, association, hash and version in one native round-trip.
      if (this.connection.kind !== 'unlocked' || !this.pairing) {
        this.noteVersion(await client.request('get-databasehash'));
        if (epoch !== this.epoch) return this.getState();
      }
      if (!this.pairing) {
        this.setConnection({ kind: 'unassociated' });
        return this.getState();
      }
      const pairing = this.pairing;
      const reply = await client.request('test-associate', { id: pairing.id, key: pairing.idKey });
      this.noteVersion(reply);
      if (epoch !== this.epoch) return this.getState();
      if (reply.id !== pairing.id || typeof reply.hash !== 'string' || !reply.hash) throw new NativeError(8);
      if (reply.hash !== pairing.dbHash) {
        const updated = { ...pairing, dbHash: reply.hash };
        await this.deps.savePairing(updated);
        this.pairing = updated;
        if (epoch !== this.epoch) return this.getState();
      }
      this.setConnection({ kind: 'unlocked', databases: [this.pairing.vaultName || this.pairing.id] });
      await this.ensureCapabilities(epoch);
    } catch (error) {
      if (epoch === this.epoch) this.handleError(error);
    }
    return this.getState();
  }

  /** Protocol 2 when the desktop answers qafl-capabilities, else protocol 1. Once per connection. */
  private async ensureCapabilities(epoch: number): Promise<void> {
    if (this.capabilitiesTried) return;
    this.capabilitiesTried = true;
    try {
      const reply = await this.ensureClient().request('qafl-capabilities');
      this.noteVersion(reply);
      if (Array.isArray(reply.features)) {
        this.features = reply.features.filter((feature): feature is string => typeof feature === 'string');
      }
      for (const field of CLIPBOARD_TIMEOUT_FIELDS) {
        const seconds = Number(reply[field]);
        if (reply[field] !== undefined && Number.isFinite(seconds) && seconds >= 0 && seconds <= 600) {
          this.clipboardClearSeconds = Math.trunc(seconds);
          break;
        }
      }
      if (reply.protocol === 2) this.protocol = 2;
      if (epoch === this.epoch) this.setState();
    } catch (error) {
      // Any failure (including an incorrect-action error from a protocol-1
      // desktop) keeps protocol 1; a locked vault is handled by the caller.
      if (error instanceof NativeError && error.code === 1) throw error;
    }
  }

  private async ensureUnlocked(): Promise<void> {
    await this.loadPairingOnce();
    if (this.connection.kind !== 'unlocked') await this.refresh();
    if (this.connection.kind === 'unlocked') return;
    if (this.connection.kind === 'locked') throw new Error('Vault is locked');
    if (this.connection.kind === 'unassociated') throw new Error('Browser is not connected to Qafl');
    throw new Error('Desktop is not reachable');
  }

  /** Native call with error-code mapping into session state. */
  /** Relays a WebAuthn call to the desktop; null when it declines or answers something else. */
  async passkey(
    action: 'passkeys-get' | 'passkeys-register', origin: string, publicKey: Record<string, unknown>,
  ): Promise<Record<string, unknown> | null> {
    await this.ensureUnlocked();
    const reply = await this.call(action, { origin, publicKey, keys: this.associationKeys() } as JsonObject);
    const response = reply.response;
    return response && typeof response === 'object' && !Array.isArray(response)
      && (response as Record<string, unknown>).type === 'public-key' ? response as Record<string, unknown> : null;
  }

  /** The desktop answers get-logins, qafl-search and qafl-entry only for databases these keys unlock. */
  private associationKeys(): JsonObject[] {
    return this.pairing ? [{ id: this.pairing.id, key: this.pairing.idKey }] : [];
  }

  private async call(action: string, fields: JsonObject): Promise<JsonObject> {
    try {
      return await this.ensureClient().request(action, fields);
    } catch (error) {
      this.handleCallError(error);
      throw error;
    }
  }

  private handleCallError(error: unknown): void {
    if (error instanceof NativeError && (error.code === 1 || error.code === 8)) this.handleError(error);
  }

  private async rawLogins(url: string): Promise<RawLogin[]> {
    await this.ensureUnlocked();
    const epoch = this.epoch;
    let reply: JsonObject;
    try {
      reply = await this.call('get-logins', {
        url,
        httpAuth: 'false',
        keys: this.associationKeys(),
      });
    } catch (error) {
      if (error instanceof NativeError && error.code === 15) return []; // no logins for this site
      throw error;
    }
    this.assertEpoch(epoch);
    if (!Array.isArray(reply.entries)) throw new Error('Invalid login list');
    return reply.entries.flatMap(entry => {
      const login = parseRawLogin(entry);
      return login ? [login] : [];
    });
  }

  private remember(entries: EntrySummary[], url?: string): void {
    for (const entry of entries) {
      this.summaries.set(entry.uuid, entry);
      const siteUrl = url ?? entry.url;
      if (siteUrl) this.siteUrls.set(entry.uuid, siteUrl);
    }
  }

  private assertEpoch(epoch: number): void {
    if (epoch !== this.epoch) throw new Error('Vault changed during request');
  }
}
