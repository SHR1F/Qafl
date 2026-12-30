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
  LookAlike,
  Connection, EntrySecrets, EntrySummary, Group, PopupHome, SecretField, SessionState,
} from '../shared/contract';
import { APP_PASSKEY_FOLDER, usualFolder } from '../shared/folders';
import { lookAlikeSearches, looksLike } from '../shared/lookAlike';
import { registrableDomain } from '../shared/psl';
import { base64, isObject, newKeyPair } from '../protocol/crypto';
import type { JsonObject } from '../protocol/crypto';
import { NativeError } from '../protocol/nativeClient';
import type { NativeEvent } from '../protocol/nativeClient';
import type { KeyValueArea } from './sessionStore';

/** The part of the native client the session uses (see protocol/nativeClient.ts). */
export interface NativeClientLike {
  request(action: string, fields?: JsonObject, triggerUnlock?: boolean): Promise<JsonObject>;
  disconnect(): void;
  warm?(): Promise<void>;
  isConnected?(): boolean;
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

export const SESSION_CACHE_KEY = 'session:facts';

/** Non-secret session facts cached in chrome.storage.session across worker restarts. */
export interface CachedSessionFacts {
  connected: boolean;
  connection: Connection;
  dbHash?: string;
  associationId?: string;
  vaultName?: string;
  desktopVersion?: string;
  protocol: 1 | 2;
  features: string[];
  clipboardClearSeconds: number;
  capabilitiesVersion?: string;
  updatedAt: number;
}

export interface SessionDeps {
  createClient(onEvent: (event: NativeEvent) => void): NativeClientLike;
  loadPairing(): Promise<Pairing | undefined>;
  savePairing(pairing?: Pairing): Promise<void>;
  /** Session storage area for non-secret connection facts (chrome.storage.session). */
  sessionCache?: KeyValueArea;
  onChanged?(state: SessionState): void;
  /** Maximum time to wait for a database-unlocked push during unlock(). */
  unlockTimeoutMs?: number;
  /** Retained for compatibility with older tests; unlock is push-driven. */
  delay?(ms: number): Promise<void>;
}

const DEFAULT_CLIPBOARD_SECONDS = 30;
const DEFAULT_UNLOCK_TIMEOUT_MS = 60_000;
const SUMMARY_CACHE_TTL_MS = 5_000;
/** Page addresses remembered per item; the last few are all a fill needs. */
const MAX_OFFERED_URLS = 20;
/** The most items one search answers with; the popup's list of everything stops there too. */
const HOME_LIMIT = 50;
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

function parseConnection(value: unknown): Connection | undefined {
  if (!isObject(value) || typeof value.kind !== 'string') return undefined;
  switch (value.kind) {
    case 'locked':
      return { kind: 'locked' };
    case 'unassociated':
      return typeof value.databaseName === 'string'
        ? { kind: 'unassociated', databaseName: value.databaseName }
        : { kind: 'unassociated' };
    case 'unlocked':
      if (!Array.isArray(value.databases) || !value.databases.every(d => typeof d === 'string')) return undefined;
      return { kind: 'unlocked', databases: [...value.databases] };
    case 'disconnected':
      if (value.reason !== 'noHost' && value.reason !== 'hostError') return undefined;
      return { kind: 'disconnected', reason: value.reason };
    default:
      return undefined;
  }
}

function parseCachedFacts(raw: unknown): CachedSessionFacts | undefined {
  if (!isObject(raw) || typeof raw.connected !== 'boolean') return undefined;
  const connection = parseConnection(raw.connection);
  if (!connection) return undefined;
  const protocol: 1 | 2 = raw.protocol === 2 ? 2 : 1;
  const features = Array.isArray(raw.features)
    ? raw.features.filter((f): f is string => typeof f === 'string')
    : [];
  const rawClip = Number(raw.clipboardClearSeconds);
  const clipboardClearSeconds = Number.isFinite(rawClip) && rawClip >= 0 && rawClip <= 600
    ? Math.trunc(rawClip) : DEFAULT_CLIPBOARD_SECONDS;
  return {
    connected: raw.connected,
    connection,
    ...(typeof raw.dbHash === 'string' && raw.dbHash ? { dbHash: raw.dbHash } : {}),
    ...(typeof raw.associationId === 'string' && raw.associationId ? { associationId: raw.associationId } : {}),
    ...(typeof raw.vaultName === 'string' && raw.vaultName ? { vaultName: raw.vaultName } : {}),
    ...(typeof raw.desktopVersion === 'string' && raw.desktopVersion ? { desktopVersion: raw.desktopVersion } : {}),
    protocol,
    features,
    clipboardClearSeconds,
    ...(typeof raw.capabilitiesVersion === 'string' && raw.capabilitiesVersion
      ? { capabilitiesVersion: raw.capabilitiesVersion } : {}),
    updatedAt: typeof raw.updatedAt === 'number' && Number.isFinite(raw.updatedAt) ? raw.updatedAt : 0,
  };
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

/** The vault itself first (its path is empty), then its folders by path. The app answers one tree inside another object. */
function parseGroups(value: unknown): Group[] {
  const trees = isObject(value) ? value.groups : value;
  const root = Array.isArray(trees) && trees.length === 1 && isObject(trees[0]) ? trees[0] : undefined;
  if (!root) return flattenGroups(trees, [], []);
  const uuid = asString(root.uuid);
  return [...(uuid ? [{ name: asString(root.name), uuid, path: '' }] : []), ...flattenGroups(root.children, [], [])];
}

/**
 * Connection and vault session over the native client: single-flight connect,
 * pairing, protocol negotiation (qafl-capabilities with protocol-1 fallback),
 * non-secret session caching across MV3 worker restarts, push-driven lock and
 * unlock handling, and the vault data operations. Summaries (never secrets)
 * are cached in memory; secrets are fetched per request.
 */
export class Session {
  /** Desktop clipboard-clear timeout in seconds; 0 means never clear. */
  clipboardClearSeconds = DEFAULT_CLIPBOARD_SECONDS;

  private client?: NativeClientLike;
  private pairing?: Pairing;
  private pairingLoaded?: Promise<void>;
  private cacheHydrated?: Promise<void>;
  private tail: Promise<unknown> = Promise.resolve();
  private epoch = 0;
  private liveVerified = false;
  private protocol: 1 | 2 = 1;
  private capabilitiesTried = false;
  private capabilitiesVersion?: string;
  private hasAppVersion = false;
  private features: string[] = [];
  private desktopVersion?: string;
  private connection: Connection = { kind: 'disconnected', reason: 'noHost' };
  private state: SessionState = this.buildState();
  private summaries = new Map<string, EntrySummary>();
  /** Page addresses the desktop itself listed an item for: its own rules, additional addresses included. */
  private offered = new Map<string, string[]>();
  private siteUrls = new Map<string, string>();
  private homeAllCache?: { entries: EntrySummary[]; fetchedAt: number };
  private siteCache = new Map<string, { entries: EntrySummary[]; fetchedAt: number }>();
  private homeRefreshing = false;
  private siteRefreshing = new Set<string>();
  private refreshing?: { epoch: number; promise: Promise<SessionState> };
  private unlocking?: Promise<SessionState>;
  /** The desktop was asked to unlock and has not answered yet. */
  private awaitingUnlock = false;
  private unlockWaiters = new Set<(event: 'database-unlocked' | 'disconnected') => void>();

  constructor(private readonly deps: SessionDeps) {}

  /** Load the stored pairing and probe the desktop once. */
  async init(): Promise<SessionState> {
    await this.loadPairingOnce();
    return this.refresh();
  }

  getState(): SessionState {
    return structuredClone(this.state);
  }

  /**
   * Fast session read for popup / UI startup.
   * - If already live-verified and unlocked: returns immediately (0 ms).
   * - If freshly woken: hydrates non-secret facts from chrome.storage.session,
   *   answers immediately when a connected state was cached, and verifies in the background.
   * - If locked: answers immediately and triggers a background refresh.
   * - If disconnected / unassociated: probes the desktop (single-flight).
   */
  async getSession(): Promise<SessionState> {
    if (this.liveVerified && this.connection.kind === 'unlocked') {
      return this.getState();
    }
    await this.hydrateCacheOnce();
    if (this.liveVerified && this.connection.kind === 'unlocked') {
      return this.getState();
    }
    if (this.connection.kind === 'unlocked' || this.connection.kind === 'locked') {
      void this.refresh().catch(() => {});
      return this.getState();
    }
    return this.refresh();
  }

  /**
   * Pre-warm the native connection and (when unlocked on protocol 2) the
   * non-secret home/site summary caches without triggering an unlock dialog.
   */
  async warm(url?: string): Promise<SessionState> {
    let state: SessionState;
    if (this.liveVerified && this.connection.kind === 'unlocked') {
      state = this.getState();
    } else {
      state = await this.refresh();
    }
    if (this.liveVerified && state.connection.kind === 'unlocked') {
      if (this.protocol === 2 && !this.isFresh(this.homeAllCache)) {
        void this.refreshHomeCache();
      }
      if (url && !this.isFresh(this.siteCache.get(url))) {
        void this.refreshSiteCache(url);
      }
    }
    return state;
  }

  /** Single-flight probe of the desktop and update of session state. */
  refresh(): Promise<SessionState> {
    if (this.refreshing && this.refreshing.epoch === this.epoch) {
      return this.refreshing.promise;
    }
    const epoch = this.epoch;
    const entry: { epoch: number; promise: Promise<SessionState> } = {
      epoch,
      promise: Promise.resolve(this.getState()),
    };
    entry.promise = this.enqueue(() => this.probe(epoch)).finally(() => {
      if (this.refreshing === entry) this.refreshing = undefined;
    });
    this.refreshing = entry;
    return entry.promise;
  }

  /** Run associate; the desktop shows its own confirmation. */
  associate(): Promise<SessionState> {
    return this.enqueue(async () => {
      await this.loadPairingOnce();
      let epoch = this.epoch;
      try {
        const client = this.ensureClient();
        const ignoreUnlockPush = () => {};
        this.unlockWaiters.add(ignoreUnlockPush);
        let hashReply: JsonObject;
        try {
          hashReply = await client.request('get-databasehash', {}, true);
        } finally {
          this.unlockWaiters.delete(ignoreUnlockPush);
        }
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
          vaultName: asString(reply.name),
        };
        await this.deps.savePairing(pairing);
        this.pairing = pairing;
        this.assertEpoch(epoch);
        const assocVersion = typeof reply.version === 'string' && reply.version ? reply.version : undefined;
        this.liveVerified = true;
        this.capabilitiesTried = false;
        this.capabilitiesVersion = undefined;
        this.setConnection(this.openVault(pairing));
        await this.ensureCapabilities(epoch, assocVersion);
        await this.askVaultName(epoch);
      } catch (error) {
        if (epoch === this.epoch) this.handleError(error);
      }
      return this.getState();
    });
  }

  /**
   * Ask the desktop to show its unlock screen (get-databasehash with
   * triggerUnlock), then wait for its database-unlocked push notification
   * rather than polling.
   */
  unlock(): Promise<SessionState> {
    if (this.unlocking) {
      if (this.awaitingUnlock) this.showUnlockAgain();
      return this.unlocking;
    }
    const pending: Promise<SessionState> = this.enqueue(async () => {
      await this.loadPairingOnce();
      let alreadyUnlocked = false;
      let unlockedDuringTrigger = false;
      const onEarlyPush = (event: 'database-unlocked' | 'disconnected') => {
        if (event === 'database-unlocked') unlockedDuringTrigger = true;
      };
      this.unlockWaiters.add(onEarlyPush);
      try {
        this.noteVersion(await this.ensureClient().request('get-databasehash', {}, true));
        alreadyUnlocked = true;
      } catch (error) {
        // A locked vault answers code 1 while showing the unlock dialog.
        // Any other error (including transport failure) fails immediately.
        if (!(error instanceof NativeError && error.code === 1)) {
          this.handleError(error);
          return this.getState();
        }
      } finally {
        this.unlockWaiters.delete(onEarlyPush);
      }

      if (alreadyUnlocked || unlockedDuringTrigger) {
        const state = await this.probe(this.epoch);
        if (state.connection.kind === 'unlocked' || state.connection.kind === 'unassociated'
          || state.connection.kind === 'disconnected') {
          return state;
        }
      }

      const timeoutMs = this.deps.unlockTimeoutMs ?? DEFAULT_UNLOCK_TIMEOUT_MS;
      const deadline = Date.now() + timeoutMs;
      while (Date.now() < deadline) {
        const remaining = deadline - Date.now();
        if (remaining <= 0) break;
        this.awaitingUnlock = true;
        const event = await this.waitForUnlockEvent(remaining).finally(() => {
          this.awaitingUnlock = false;
        });
        if (!event || event === 'disconnected') return this.getState();
        const state = await this.probe(this.epoch);
        if (state.connection.kind === 'unlocked' || state.connection.kind === 'unassociated'
          || state.connection.kind === 'disconnected') {
          return state;
        }
      }
      return this.getState();
    }).finally(() => {
      if (this.unlocking === pending) this.unlocking = undefined;
    });
    this.unlocking = pending;
    return pending;
  }

  /**
   * Unlock was pressed again while the first press still waits: the desktop's
   * unlock window was closed or lost behind others, so ask for it once more.
   */
  private showUnlockAgain(): void {
    this.ensureClient().request('get-databasehash', {}, true).then(
      () => this.notifyUnlockWaiters('database-unlocked'),
      error => {
        if (!(error instanceof NativeError && error.code === 1)) this.notifyUnlockWaiters('disconnected');
      },
    );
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
    const clampedLimit = Math.min(HOME_LIMIT, Math.max(1, Math.trunc(limit) || 1));
    const reply = await this.call('qafl-search', () => ({
      query,
      limit: clampedLimit,
      keys: this.associationKeys(),
    }));
    if (!Array.isArray(reply.entries)) throw new Error('Invalid search reply');
    const entries = reply.entries.flatMap(entry => {
      const summary = parseSummary(entry);
      return summary ? [summary] : [];
    });
    this.remember(entries);
    this.learnVaultName(entries);
    if (query === '' && clampedLimit >= HOME_LIMIT) {
      this.homeAllCache = { entries: entries.map(e => ({ ...e })), fetchedAt: Date.now() };
    }
    return entries;
  }

  /** Passkeys saved for the page's site. The desktop app decides which of them the page may use. */
  async passkeyCount(url: string): Promise<number> {
    const site = registrableDomain(url);
    if (this.protocol !== 2 || !site) return 0;
    const items = await this.search(site.split('.')[0]!, HOME_LIMIT);
    return items.filter(item => item.hasPasskey && registrableDomain(item.url) === site).length;
  }

  /** The saved site that this page's address passes itself off as, when nothing is saved for the page itself. */
  async lookAlike(url: string): Promise<LookAlike | null> {
    if (this.protocol !== 2) return null;
    if ((await this.siteLoginsCached(url)).length) return null;
    const recent = this.isFresh(this.homeAllCache) ? this.homeAllCache!.entries : [];
    const found = await Promise.all([
      this.search('', HOME_LIMIT).catch(() => recent),
      ...lookAlikeSearches(url).map(query => this.search(query, HOME_LIMIT).catch(() => [])),
    ]);
    const saved = found.flat();
    const own = registrableDomain(url);
    // A site that is saved in any form is known, whatever else it resembles.
    if (saved.some(entry => registrableDomain(entry.url) === own)) return null;
    const match = saved.find(entry => entry.url && looksLike(url, entry.url));
    return match ? { uuid: match.uuid, title: match.title, site: registrableDomain(match.url) } : null;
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
    this.siteCache.set(url, { entries: entries.map(e => ({ ...e })), fetchedAt: Date.now() });
    return entries;
  }

  /**
   * Site logins for interactive menus: serves warm non-secret summaries
   * immediately when fresh and revalidates in the background.
   */
  async siteLoginsCached(url: string): Promise<EntrySummary[]> {
    if (this.liveVerified && this.connection.kind === 'unlocked') {
      const cached = this.siteCache.get(url);
      if (this.isFresh(cached)) {
        void this.refreshSiteCache(url);
        return cached.entries.map(e => ({ ...e }));
      }
    }
    return this.siteLogins(url);
  }

  async popupHome(url?: string): Promise<PopupHome> {
    const site = url ? registrableDomain(url) || undefined : undefined;
    if (!this.liveVerified || this.connection.kind !== 'unlocked') {
      await this.ensureUnlocked().catch(() => {});
    }
    if (this.liveVerified && this.state.connection.kind === 'unlocked' && this.protocol === 2) {
      const cachedSite = url ? this.siteCache.get(url) : undefined;
      const siteHit = Boolean(url && this.isFresh(cachedSite));
      const homeHit = this.isFresh(this.homeAllCache);

      const forSitePromise = !url
        ? Promise.resolve<EntrySummary[]>([])
        : siteHit
          ? Promise.resolve(cachedSite!.entries.map(e => ({ ...e })))
          : this.siteLogins(url).catch(() => []);
      const allPromise = homeHit
        ? Promise.resolve(this.homeAllCache!.entries.map(e => ({ ...e })))
        : this.search('', HOME_LIMIT).catch(() => undefined);

      if (siteHit && url) void this.refreshSiteCache(url);
      if (homeHit) void this.refreshHomeCache();

      const [forSite, listed] = await Promise.all([forSitePromise, allPromise]);
      const all = listed ?? [];
      const favorites = all.filter(entry => entry.favorite).slice(0, 5);
      const recent = all.filter(entry => !entry.favorite).slice(0, 5);
      return { site, forSite, favorites, recent, ...(listed && all.length < HOME_LIMIT ? { total: all.length } : {}) };
    }
    const forSite = url && this.connection.kind === 'unlocked' ? await this.siteLogins(url).catch(() => []) : [];
    return { site, forSite, favorites: [], recent: [] };
  }

  async entrySecrets(uuid: string, fields: SecretField[]): Promise<EntrySecrets> {
    await this.ensureUnlocked();
    if (this.protocol === 2) {
      const reply = await this.call('qafl-entry', () => ({ uuid, fields, keys: this.associationKeys() }));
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
    const epoch = this.epoch;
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
    const reply = await this.call('get-database-groups', {});
    return parseGroups(reply.groups);
  }

  async saveLogin(input: {
    url: string;
    username: string;
    password: string;
    uuid?: string;
    groupUuid?: string;
  }): Promise<void> {
    await this.ensureUnlocked();
    // Without a folder the app makes one of its own, under an old name.
    const groupUuid = input.uuid ? undefined
      : input.groupUuid ?? usualFolder(await this.groups().catch(() => []))?.uuid;
    const reply = await this.call('set-login', () => {
      const fields: JsonObject = {
        url: input.url,
        login: input.username,
        password: input.password,
        id: this.pairing?.id,
        downloadFavicon: 'false',
      };
      if (input.uuid) fields.uuid = input.uuid;
      if (groupUuid) {
        fields.groupUuid = groupUuid;
        // The desktop looks the group up by uuid when a group is named.
        fields.group = groupUuid;
      }
      return fields;
    });
    if (reply.error !== 'success') throw new Error('Desktop could not save the login');
    this.homeAllCache = undefined;
    this.siteCache.clear();
  }

  /**
   * Moves a login to the recycle bin; the desktop asks the person first. Only the save card's Undo
   * uses it, for the login it saved a moment before (see saveUndo.ts).
   */
  async deleteLogin(uuid: string): Promise<boolean> {
    await this.ensureUnlocked();
    const reply = await this.call('delete-entry', { uuid });
    this.homeAllCache = undefined;
    this.siteCache.clear();
    return reply.success === 'true';
  }

  /** Existing logins (with passwords) for the save pipeline's exact-match check. Internal only. */
  async findForSave(url: string): Promise<SaveCandidate[]> {
    const raw = await this.rawLogins(url);
    return raw.map(({ uuid, username, password, title }) => ({ uuid, username, password, title }));
  }

  /** Cached summary for a uuid from earlier listings, when known. */
  summaryFor(uuid: string): EntrySummary | undefined {
    const summary = this.summaries.get(uuid);
    return summary ? { ...summary } : undefined;
  }

  /** Pages the desktop listed this item for, newest last. */
  offeredUrls(uuid: string): readonly string[] {
    return this.offered.get(uuid) ?? [];
  }

  // -------------------------------------------------------------------------

  private isFresh(entry: { fetchedAt: number } | undefined): entry is { entries: EntrySummary[]; fetchedAt: number } {
    return !!entry && Date.now() - entry.fetchedAt < SUMMARY_CACHE_TTL_MS;
  }

  private async refreshHomeCache(): Promise<void> {
    if (this.homeRefreshing || !this.liveVerified || this.connection.kind !== 'unlocked' || this.protocol !== 2) return;
    this.homeRefreshing = true;
    try {
      await this.search('', HOME_LIMIT);
    } catch {
      // State transitions (e.g. lock/disconnect) are already applied by call().
    } finally {
      this.homeRefreshing = false;
    }
  }

  private async refreshSiteCache(url: string): Promise<void> {
    if (this.siteRefreshing.has(url) || !this.liveVerified || this.connection.kind !== 'unlocked') return;
    this.siteRefreshing.add(url);
    try {
      await this.siteLogins(url);
    } catch {
      // State transitions (e.g. lock/disconnect) are already applied by call().
    } finally {
      this.siteRefreshing.delete(url);
    }
  }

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
    const changed = JSON.stringify(next) !== JSON.stringify(this.state);
    this.state = next;
    this.persistCache();
    if (!changed) return;
    this.deps.onChanged?.(this.getState());
  }

  private persistCache(): void {
    if (!this.deps.sessionCache) return;
    const connected = this.connection.kind === 'unlocked' || this.connection.kind === 'locked';
    const facts: CachedSessionFacts = {
      connected,
      connection: structuredClone(this.connection),
      ...(this.pairing?.dbHash ? { dbHash: this.pairing.dbHash } : {}),
      ...(this.pairing?.id ? { associationId: this.pairing.id } : {}),
      ...(this.pairing?.vaultName ? { vaultName: this.pairing.vaultName } : {}),
      ...(this.desktopVersion ? { desktopVersion: this.desktopVersion } : {}),
      protocol: this.protocol,
      features: [...this.features],
      clipboardClearSeconds: this.clipboardClearSeconds,
      ...(this.capabilitiesVersion ? { capabilitiesVersion: this.capabilitiesVersion } : {}),
      updatedAt: Date.now(),
    };
    void this.deps.sessionCache.set({ [SESSION_CACHE_KEY]: facts }).catch(() => {});
  }

  private hydrateCacheOnce(): Promise<void> {
    if (!this.deps.sessionCache) return Promise.resolve();
    if (!this.cacheHydrated) {
      const loading: Promise<void> = this.deps.sessionCache.get(SESSION_CACHE_KEY).then(data => {
        if (this.liveVerified || this.epoch > 0) return;
        const cached = parseCachedFacts(data[SESSION_CACHE_KEY]);
        if (!cached) return;
        this.connection = cached.connection;
        this.protocol = cached.protocol;
        this.features = cached.features;
        this.clipboardClearSeconds = cached.clipboardClearSeconds;
        this.desktopVersion = cached.desktopVersion;
        this.capabilitiesVersion = cached.capabilitiesVersion;
        this.hasAppVersion = Boolean(cached.desktopVersion && cached.desktopVersion !== cached.capabilitiesVersion);
        this.state = this.buildState();
      }).catch(() => {
        if (this.cacheHydrated === loading) this.cacheHydrated = undefined;
      });
      this.cacheHydrated = loading;
    }
    return this.cacheHydrated;
  }

  private setConnection(connection: Connection): void {
    this.connection = connection;
    this.setState();
  }

  private openVault(pairing: Pairing): Connection {
    return { kind: 'unlocked', databases: pairing.vaultName ? [pairing.vaultName] : [] };
  }

  /** The app names the vault only on the items it lists, and lists only those of the connected vault. */
  private learnVaultName(entries: readonly EntrySummary[]): void {
    const [name, ...others] = new Set(entries.map(entry => entry.database));
    if (!name || others.length || !this.pairing || name === this.pairing.vaultName
      || this.connection.kind !== 'unlocked') return;
    this.pairing = { ...this.pairing, vaultName: name };
    void this.deps.savePairing(this.pairing).catch(() => {});
    this.setConnection(this.openVault(this.pairing));
  }

  /** A new connection knows no name yet: one look at the list gives it. */
  private async askVaultName(epoch: number): Promise<void> {
    if (this.pairing?.vaultName || this.protocol !== 2) return;
    const reply = await this.ensureClient()
      .request('qafl-search', { query: '', limit: 1, keys: this.associationKeys() }).catch(() => undefined);
    const entries = Array.isArray(reply?.entries) ? reply.entries : [];
    if (epoch === this.epoch) this.learnVaultName(entries.flatMap(entry => parseSummary(entry) ?? []));
  }

  private clearDataCaches(): void {
    this.summaries.clear();
    this.offered.clear();
    this.siteUrls.clear();
    this.homeAllCache = undefined;
    this.siteCache.clear();
  }

  private invalidate(connection: Connection): void {
    this.epoch++;
    this.liveVerified = false;
    this.capabilitiesTried = false;
    this.clearDataCaches();
    if (connection.kind === 'disconnected' || connection.kind === 'unassociated') {
      this.protocol = 1;
      this.features = [];
      this.capabilitiesVersion = undefined;
      this.hasAppVersion = false;
      this.clipboardClearSeconds = DEFAULT_CLIPBOARD_SECONDS;
      if (connection.kind === 'disconnected') this.desktopVersion = undefined;
    }
    this.setConnection(connection);
  }

  private notifyUnlockWaiters(event: 'database-unlocked' | 'disconnected'): void {
    const waiters = [...this.unlockWaiters];
    this.unlockWaiters.clear();
    for (const waiter of waiters) waiter(event);
  }

  private waitForUnlockEvent(timeoutMs: number): Promise<'database-unlocked' | 'disconnected' | undefined> {
    return new Promise(resolve => {
      let timer: ReturnType<typeof setTimeout> | undefined;
      const onEvent = (event: 'database-unlocked' | 'disconnected'): void => finish(event);
      const finish = (event: 'database-unlocked' | 'disconnected' | undefined): void => {
        if (timer !== undefined) clearTimeout(timer);
        this.unlockWaiters.delete(onEvent);
        resolve(event);
      };
      timer = setTimeout(() => finish(undefined), timeoutMs);
      this.unlockWaiters.add(onEvent);
    });
  }

  private handleNativeEvent(event: NativeEvent): void {
    if (event === 'database-unlocked') {
      const waiting = this.unlockWaiters.size > 0;
      this.notifyUnlockWaiters('database-unlocked');
      // A database switch uses the same notification; clear caches and revalidate
      // without flashing a bogus 'locked' state when already unlocked.
      this.epoch++;
      this.liveVerified = false;
      this.capabilitiesTried = false;
      this.clearDataCaches();
      if (!waiting) void this.refresh().catch(() => {});
    } else if (event === 'database-locked') {
      this.invalidate({ kind: 'locked' });
    } else {
      this.notifyUnlockWaiters('disconnected');
      this.invalidate({ kind: 'disconnected', reason: 'hostError' });
    }
  }

  private ensureClient(): NativeClientLike {
    this.client ??= this.deps.createClient(event => this.handleNativeEvent(event));
    return this.client;
  }

  private loadPairingOnce(): Promise<void> {
    if (!this.pairingLoaded) {
      const loading: Promise<void> = this.deps.loadPairing().then(pairing => {
        // Earlier versions kept the connection's own name as the vault's.
        this.pairing = pairing?.vaultName === pairing?.id && pairing ? { ...pairing, vaultName: '' } : pairing;
      }).catch(error => {
        if (this.pairingLoaded === loading) this.pairingLoaded = undefined;
        throw error;
      });
      this.pairingLoaded = loading;
    }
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
    const appVersion = typeof reply.appVersion === 'string' && reply.appVersion ? reply.appVersion : undefined;
    const protoVersion = typeof reply.version === 'string' && reply.version ? reply.version : undefined;
    if (appVersion) {
      this.hasAppVersion = true;
      if (appVersion !== this.desktopVersion) {
        this.desktopVersion = appVersion;
        this.setState();
      }
      return;
    }
    if (protoVersion && !this.hasAppVersion && protoVersion !== this.desktopVersion) {
      this.desktopVersion = protoVersion;
      this.setState();
    }
  }

  private async probe(capturedEpoch?: number): Promise<SessionState> {
    const epoch = capturedEpoch ?? this.epoch;
    try {
      const client = this.ensureClient();
      // Overlap local storage reads (pairing + cached facts) with host spawn + key exchange.
      const [, , warmError] = await Promise.all([
        this.loadPairingOnce(),
        this.hydrateCacheOnce(),
        client.warm ? client.warm().then(() => undefined, error => error) : Promise.resolve(undefined),
      ]);
      if (epoch !== this.epoch) return this.getState();
      if (warmError !== undefined) throw warmError;
      if (!this.pairing) {
        // No stored pairing yet: check if the desktop is reachable and unlocked.
        this.noteVersion(await client.request('get-databasehash'));
        if (epoch !== this.epoch) return this.getState();
        this.liveVerified = false;
        this.setConnection({ kind: 'unassociated' });
        return this.getState();
      }
      const pairing = this.pairing;
      // When paired, test-associate validates open database (error 1 if locked),
      // association (error 8 if unpaired), hash, and version in a single round-trip.
      const reply = await client.request('test-associate', { id: pairing.id, key: pairing.idKey });
      const assocVersion = typeof reply.version === 'string' && reply.version ? reply.version : undefined;
      this.noteVersion(reply);
      if (epoch !== this.epoch) return this.getState();
      if (reply.id !== pairing.id || typeof reply.hash !== 'string' || !reply.hash) throw new NativeError(8);
      const nextVaultName = asString(reply.name) || pairing.vaultName;
      if (reply.hash !== pairing.dbHash || nextVaultName !== pairing.vaultName) {
        const updated = { ...pairing, dbHash: reply.hash, vaultName: nextVaultName };
        await this.deps.savePairing(updated);
        this.pairing = updated;
        if (epoch !== this.epoch) return this.getState();
      }
      this.liveVerified = true;
      this.setConnection(this.openVault(this.pairing));
      await this.ensureCapabilities(epoch, assocVersion);
      await this.askVaultName(epoch);
    } catch (error) {
      if (epoch === this.epoch) this.handleError(error);
    }
    return this.getState();
  }

  /** Protocol 2 when the desktop answers qafl-capabilities, else protocol 1. Cached per desktop version. */
  private async ensureCapabilities(epoch: number, assocVersion?: string): Promise<void> {
    if (this.capabilitiesTried) return;
    const versionKey = assocVersion ?? this.desktopVersion;
    if (versionKey && this.capabilitiesVersion === versionKey) {
      this.capabilitiesTried = true;
      return;
    }
    this.capabilitiesTried = true;
    try {
      const reply = await this.ensureClient().request('qafl-capabilities');
      this.noteVersion(reply);
      if (Array.isArray(reply.features)) {
        this.features = reply.features.filter((feature): feature is string => typeof feature === 'string');
      } else {
        this.features = [];
      }
      for (const field of CLIPBOARD_TIMEOUT_FIELDS) {
        const seconds = Number(reply[field]);
        if (reply[field] !== undefined && Number.isFinite(seconds) && seconds >= 0 && seconds <= 600) {
          this.clipboardClearSeconds = Math.trunc(seconds);
          break;
        }
      }
      this.protocol = reply.protocol === 2 ? 2 : 1;
      this.capabilitiesVersion = assocVersion ?? this.desktopVersion;
      if (epoch === this.epoch) this.setState();
    } catch (error) {
      // Any failure (including an incorrect-action error from a protocol-1
      // desktop) keeps protocol 1; a locked vault is handled by the caller.
      if (error instanceof NativeError && error.code === 1) throw error;
      this.protocol = 1;
      this.features = [];
      this.capabilitiesVersion = assocVersion ?? this.desktopVersion;
      if (epoch === this.epoch) this.setState();
    }
  }

  private async ensureUnlocked(): Promise<void> {
    await this.loadPairingOnce();
    if (!this.liveVerified || this.connection.kind !== 'unlocked') {
      await this.refresh();
    }
    if (this.liveVerified && this.connection.kind === 'unlocked') return;
    if (this.connection.kind === 'locked') throw new Error('Vault is locked');
    if (this.connection.kind === 'unassociated') throw new Error('Browser is not connected to Qafl');
    throw new Error('Desktop is not reachable');
  }

  /** Relays a WebAuthn call to the desktop; null when it declines or answers something else. */
  async passkey(
    action: 'passkeys-get' | 'passkeys-register', origin: string, publicKey: Record<string, unknown>,
  ): Promise<Record<string, unknown> | null> {
    await this.ensureUnlocked();
    // Without a folder the app asks a second question, about making one under an old name.
    const groupName = action === 'passkeys-register'
      ? (await this.groups().catch(() => [])).find(group => group.name === APP_PASSKEY_FOLDER)?.path.replaceAll(' / ', '/') ?? '/'
      : undefined;
    const reply = await this.call(action,
      () => ({ origin, publicKey, keys: this.associationKeys(), ...(groupName ? { groupName } : {}) }) as JsonObject);
    const response = reply.response;
    return response && typeof response === 'object' && !Array.isArray(response)
      && (response as Record<string, unknown>).type === 'public-key' ? response as Record<string, unknown> : null;
  }

  /** The desktop answers get-logins, qafl-search and qafl-entry only for databases these keys unlock. */
  private associationKeys(): JsonObject[] {
    return this.pairing ? [{ id: this.pairing.id, key: this.pairing.idKey }] : [];
  }

  /** Native call with single-reconnect recovery on transport/session-reset errors and state mapping. */
  private async call(action: string, fields: JsonObject | (() => JsonObject)): Promise<JsonObject> {
    for (let attempt = 0; attempt < 2; attempt++) {
      const epoch = this.epoch;
      const payload = typeof fields === 'function' ? fields() : fields;
      let reply: JsonObject;
      try {
        reply = await this.ensureClient().request(action, payload);
      } catch (error) {
        const isSessionReset = error instanceof NativeError && (error.code === 3 || error.code === 4);
        const isTransport = !(error instanceof NativeError) || isSessionReset;
        if (attempt === 0 && isTransport && !(error instanceof Error && /not found/i.test(error.message))) {
          this.handleError(error);
          const state = await this.refresh();
          if (state.connection.kind === 'unlocked') continue;
          throw error;
        }
        this.handleCallError(error);
        throw error;
      }
      this.assertEpoch(epoch);
      return reply;
    }
    throw new Error('Desktop is not reachable');
  }

  private handleCallError(error: unknown): void {
    if (error instanceof NativeError) {
      if (error.code === 1 || error.code === 8 || error.code === 3 || error.code === 4) {
        this.handleError(error);
      }
    } else {
      this.handleError(error);
    }
  }

  private async rawLogins(url: string): Promise<RawLogin[]> {
    await this.ensureUnlocked();
    let reply: JsonObject;
    try {
      reply = await this.call('get-logins', () => ({
        url,
        httpAuth: 'false',
        keys: this.associationKeys(),
      }));
    } catch (error) {
      if (error instanceof NativeError && error.code === 15) return []; // no logins for this site
      throw error;
    }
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
      if (url) {
        const known = (this.offered.get(entry.uuid) ?? []).filter(address => address !== url);
        this.offered.set(entry.uuid, [...known, url].slice(-MAX_OFFERED_URLS));
      }
    }
  }

  private assertEpoch(epoch: number): void {
    if (epoch !== this.epoch) throw new Error('Vault changed during request');
  }
}
