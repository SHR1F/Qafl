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

import { validPublicKey } from '../content/webauthn';
import type {
  EntrySummary, FieldKind, FormIntent, GeneratorOptions, Reply, RequestName, SaveDraft, SecretField, Settings,
} from '../shared/contract';
import { generate } from '../shared/generator';
import { hostOf, registrableDomain } from '../shared/psl';
import { openableUrl } from '../shared/url';
import { copyWithAutoClear } from '../shared/clipboard';
import type { ClipboardTarget } from '../shared/clipboard';
import type { SettingsPatch } from '../shared/settings';
import type { Filler, FrameRegistry } from './fill';
import type { SavePipeline } from './savePipeline';
import type { SaveUndo } from './saveUndo';
import type { Session } from './session';
import type { AutoSignIn } from './autoSignIn';
import { resolveAccount, SignInSessions } from './signIn';
import { PersistedMap } from './sessionStore';

export interface RouterDeps {
  session: Session;
  filler: Filler;
  frames: FrameRegistry;
  pipeline: SavePipeline;
  /** Undo for the save card's last save. */
  saveUndo?: SaveUndo;
  /** Sites the person said are right ("This is right"): never compared again. */
  rightSites?: { has(site: string): Promise<boolean>; add(site: string): Promise<void> };
  getSettings(): Promise<Settings>;
  setSettings(patch: SettingsPatch): Promise<Settings>;
  getTab(tabId: number): Promise<{ url?: string }>;
  clipboardTarget: ClipboardTarget;
  writeViaOffscreen(value: string, hash: string, delayMs: number): Promise<boolean>;
  writeDirect(value: string): Promise<void>;
  armBackgroundClear(hash: string, delayMs: number): void;
  armOffscreen(hash: string, delayMs: number): Promise<boolean>;
  /** Persist non-secret clipboard clear deadline (hash + timestamp) across worker restarts. */
  recordClipboardClear?(hash: string, delayMs: number): void;
  /** Remove persisted clipboard clear record once cleared. */
  clearClipboardRecord?(hash?: string): void;
  /** Open inline-menu sessions; persisted so a worker restart keeps them. */
  menuSessions?: PersistedMap<MenuSession>;
  /** Two-step sign-ins in progress, one per tab (see signIn.ts). */
  signIns?: SignInSessions;
  /** "Sign in automatically" runs (see autoSignIn.ts); absent means fill only. */
  autoSignIn?: AutoSignIn;
  /** Open a page in a new, focused tab; resolves to its tab id. */
  openTab?(url: string): Promise<number | undefined>;
  /** The number of logins the page in a tab has, when it was asked anyway (toolbar badge). */
  onLoginCount?(tabId: number, url: string, count: number): void;
}

interface SenderLike {
  id?: string;
  url?: string;
  origin?: string;
  frameId?: number;
  documentId?: string;
  documentLifecycle?: string;
  tab?: { id?: number; url?: string };
}

interface ContentContext {
  tabId: number;
  frameId: number;
  url: URL;
  origin: string;
  topOrigin: string;
  crossOrigin: boolean;
}

export interface MenuSession {
  tabId: number;
  frameId: number;
  url: string;
  kind: string;
  expiresAt: number;
  /** The frame's site differs from the tab's: a choice must be confirmed. */
  crossOrigin?: boolean;
  /** The account the page showed when the menu opened ('' when none). */
  account?: string;
}

const REQUEST_TYPES = new Set<string>([
  'getSession', 'connect', 'unlock', 'lock', 'popupHome', 'search', 'siteLogins', 'secrets', 'copy',
  'fillTab', 'fillGenerated', 'openInQafl', 'openAndFill', 'generate', 'groups', 'saveLogin', 'neverSave',
  'getSettings', 'setSettings', 'menuLogins', 'siteReport', 'saveTargets', 'undoSave', 'lookAlike', 'siteIsRight',
  'menuPasskeys',
]);
const PAGE_EVENT_TYPES = new Set<string>([
  'fieldsDetected', 'loginSubmitted', 'loginSucceeded', 'loginFailed', 'identifierEntered', 'pageAccount',
]);
/** Requests a content script may make about its own frame; never a secret in the reply. */
const PAGE_REQUEST_TYPES = new Set<string>(['pageLoginCount']);
const MENU_MESSAGE_TYPES = new Set<string>([
  'menuOpen', 'menuSelect', 'menuUseGenerated', 'menuClose', 'promptDone',
]);
const FIELD_KINDS = new Set<string>(['username', 'password', 'newPassword', 'otp']);
const FORM_INTENTS = new Set<string>(['login', 'signup', 'changePassword', 'otp', 'identifierFirst']);
const SECRET_FIELDS = new Set<string>(['username', 'password', 'totp', 'notes']);

const memoryMenus = new PersistedMap<MenuSession>('menu:');
const memorySignIns = new SignInSessions();

function signInsOf(deps: RouterDeps): SignInSessions {
  return deps.signIns ?? memorySignIns;
}

/** The item's summary, asking the desktop again when a worker restart forgot it. */
async function summaryOf(deps: RouterDeps, uuid: string, url: string): Promise<EntrySummary | undefined> {
  return deps.session.summaryFor(uuid)
    ?? (await deps.session.siteLogins(url).catch(() => [])).find(entry => entry.uuid === uuid);
}

/** The person chose this item: the next step of the sign-in offers only its account. */
async function notePick(deps: RouterDeps, tabId: number, url: string, uuid: string): Promise<void> {
  const username = deps.session.summaryFor(uuid)?.username ?? '';
  await signInsOf(deps).picked(tabId, url, uuid, username).catch(() => undefined);
}

/**
 * The login the keyboard command fills: the signing-in account's when one
 * is known (never another account), else the site's first login.
 */
export async function commandLogin(deps: Pick<RouterDeps, 'session' | 'signIns'>, tabId: number, url: string):
Promise<string | undefined> {
  const entries = await deps.session.siteLogins(url).catch(() => []);
  const match = resolveAccount(entries, await (deps.signIns ?? memorySignIns).hints(tabId, url));
  if (match.mode === 'none') return undefined;
  return match.matches[0]?.uuid;
}

/**
 * A generated password the person just used goes into the vault at once,
 * with the account typed in the form, so it is never lost if the sign-up
 * fails or the tab closes. Not on a form that changes an existing password
 * (the save card offers to update that login after it succeeds), and only
 * where Qafl may offer to save. A locked or absent desktop keeps nothing;
 * the save card still comes after the sign-up.
 */
async function keepGenerated(
  deps: RouterDeps, url: string, password: string, fill: { account?: string; change?: boolean },
): Promise<void> {
  if (fill.change || !webUrl(url)) return;
  const settings = await deps.getSettings().catch(() => undefined);
  if (!settings?.offerToSave) return;
  const site = registrableDomain(url);
  const names = [site, hostOf(url), new URL(url).origin];
  if (settings.neverSaveSites.some(entry => names.includes(entry))) return;
  try {
    await deps.session.saveLogin({ url, username: fill.account ?? '', password, title: site || hostOf(url) });
  } catch {
    // Nothing kept; the save card after the sign-up still offers it.
  }
}

export { openableUrl };

/**
 * How long a copy stays on the clipboard: Settings → Clear clipboard after
 * (10, 30 or 60 s, or never). The desktop's own value is used only if the
 * settings cannot be read.
 */
async function clipboardSeconds(deps: Pick<RouterDeps, 'getSettings' | 'session'>): Promise<number> {
  const settings = await deps.getSettings().catch(() => undefined);
  if (settings) return settings.clipboardClearSeconds;
  const desktop = deps.session.clipboardClearSeconds;
  return desktop > 0 ? Math.trunc(desktop) : 0;
}

function isObject(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function boundedString(value: unknown, max: number): string | undefined {
  return typeof value === 'string' && value.length <= max ? value : undefined;
}

function intInRange(value: unknown, min: number, max: number): number | undefined {
  return typeof value === 'number' && Number.isInteger(value) && value >= min && value <= max ? value : undefined;
}

/** Web URL a content script may act on (https, or http on localhost only), query/fragment stripped. */
export function webUrl(raw: string | undefined): URL | undefined {
  if (!raw) return undefined;
  try {
    const url = new URL(raw);
    if (url.origin === 'null' || url.username || url.password) return undefined;
    if (url.protocol !== 'https:' && !(url.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(url.hostname))) {
      return undefined;
    }
    url.hash = '';
    url.search = '';
    return url;
  } catch {
    return undefined;
  }
}

function contentContext(sender: SenderLike): ContentContext | undefined {
  if (sender.tab?.id === undefined || sender.frameId === undefined) return undefined;
  if (sender.documentLifecycle && sender.documentLifecycle !== 'active') return undefined;
  const url = webUrl(sender.url);
  const top = webUrl(sender.tab.url);
  // sender.origin is the frame's real origin; an opaque origin never matches.
  if (!url || !top || sender.origin !== url.origin) return undefined;
  const crossOrigin = url.origin !== top.origin;
  // Ported URL check: a cross-origin frame is trusted only on real https.
  if (crossOrigin && url.protocol !== 'https:') return undefined;
  return {
    tabId: sender.tab.id, frameId: sender.frameId, url,
    origin: url.origin, topOrigin: top.origin, crossOrigin,
  };
}

function extensionPagePath(sender: SenderLike, runtimeId: string): string | undefined {
  if (sender.id !== runtimeId || !sender.url) return undefined;
  try {
    const url = new URL(sender.url);
    return url.protocol === 'chrome-extension:' || url.protocol === 'moz-extension:' ? url.pathname : undefined;
  } catch {
    return undefined;
  }
}

async function menuSession(menus: PersistedMap<MenuSession>, token: string): Promise<MenuSession | undefined> {
  const session = await menus.get(token);
  if (!session) return undefined;
  if (session.expiresAt <= Date.now()) {
    await menus.delete(token);
    return undefined;
  }
  return session;
}

async function purgeExpiredMenus(menus: PersistedMap<MenuSession>): Promise<void> {
  const now = Date.now();
  for (const [token, session] of await menus.entries()) {
    if (session.expiresAt <= now) await menus.delete(token);
  }
}

function validGeneratorOptions(value: unknown): GeneratorOptions | undefined {
  if (!isObject(value)) return undefined;
  const mode = value.mode === 'password' || value.mode === 'passphrase' ? value.mode : undefined;
  const length = intInRange(value.length, 0, 1000);
  const words = intInRange(value.words, 0, 100);
  const separator = boundedString(value.separator, 8);
  const bools = ['letters', 'digits', 'symbols', 'avoidLookAlikes', 'capitalize']
    .every(key => typeof value[key] === 'boolean');
  if (!mode || length === undefined || words === undefined || separator === undefined || !bools) return undefined;
  return {
    mode, length, words, separator,
    letters: value.letters as boolean,
    digits: value.digits as boolean,
    symbols: value.symbols as boolean,
    avoidLookAlikes: value.avoidLookAlikes as boolean,
    capitalize: value.capitalize as boolean,
  };
}

function validSettingsPatch(value: unknown): SettingsPatch | undefined {
  if (!isObject(value)) return undefined;
  const patch: SettingsPatch = {};
  if (value.language !== undefined) {
    if (value.language !== 'auto' && value.language !== 'en' && value.language !== 'ar') return undefined;
    patch.language = value.language;
  }
  for (const key of ['fieldIcon', 'openMenuOnFocus', 'offerToSave', 'autoSignIn'] as const) {
    if (value[key] !== undefined) {
      if (typeof value[key] !== 'boolean') return undefined;
      patch[key] = value[key] as boolean;
    }
  }
  for (const key of ['fieldIconOffSites', 'neverSaveSites', 'autoSignInOffSites'] as const) {
    if (value[key] !== undefined) {
      if (!Array.isArray(value[key]) || !value[key].every(site => typeof site === 'string' && site.length <= 253)) {
        return undefined;
      }
      patch[key] = value[key] as string[];
    }
  }
  if (value.clipboardClearSeconds !== undefined) {
    const seconds = value.clipboardClearSeconds;
    if (seconds !== 0 && seconds !== 10 && seconds !== 30 && seconds !== 60) return undefined;
    patch.clipboardClearSeconds = seconds;
  }
  if (value.generator !== undefined) {
    if (!isObject(value.generator)) return undefined;
    const generator: Partial<GeneratorOptions> = {};
    const raw = value.generator;
    if (raw.mode !== undefined) {
      if (raw.mode !== 'password' && raw.mode !== 'passphrase') return undefined;
      generator.mode = raw.mode;
    }
    if (raw.length !== undefined) {
      const length = intInRange(raw.length, 0, 1000);
      if (length === undefined) return undefined;
      generator.length = length;
    }
    if (raw.words !== undefined) {
      const words = intInRange(raw.words, 0, 100);
      if (words === undefined) return undefined;
      generator.words = words;
    }
    if (raw.separator !== undefined) {
      const separator = boundedString(raw.separator, 8);
      if (separator === undefined) return undefined;
      generator.separator = separator;
    }
    for (const key of ['letters', 'digits', 'symbols', 'avoidLookAlikes', 'capitalize'] as const) {
      if (raw[key] !== undefined) {
        if (typeof raw[key] !== 'boolean') return undefined;
        generator[key] = raw[key] as boolean;
      }
    }
    patch.generator = generator;
  }
  return patch;
}

function validSaveDraft(value: unknown): SaveDraft | undefined {
  if (!isObject(value)) return undefined;
  const site = boundedString(value.site, 253);
  const url = boundedString(value.url, 2048);
  const username = boundedString(value.username, 2048);
  const password = boundedString(value.password, 4096);
  if (!site || !url || username === undefined || !password) return undefined;
  if (!webUrl(url)) return undefined;
  const draft: SaveDraft = { site, url, username, password };
  if (value.updateUuid !== undefined) {
    const updateUuid = boundedString(value.updateUuid, 128);
    if (!updateUuid) return undefined;
    draft.updateUuid = updateUuid;
  }
  return draft;
}

/** The page a question is about: the menu names it by its token, the popup by its tab. Never an address of their own. */
async function askedPage(
  message: Record<string, unknown>, sender: SenderLike, deps: RouterDeps,
): Promise<string | undefined> {
  const page = extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id);
  if (page === '/menu.html') {
    const token = boundedString(message.token, 256);
    const menu = token ? await menuSession(deps.menuSessions ?? memoryMenus, token) : undefined;
    // A sign-in frame from another site has its own address and its own reasons.
    return menu && sender.tab?.id === menu.tabId && !menu.crossOrigin ? menu.url : undefined;
  }
  const tabId = page === '/popup.html' ? intInRange(message.tabId, 0, Number.MAX_SAFE_INTEGER) : undefined;
  const tab = tabId === undefined ? undefined : await deps.getTab(tabId).catch(() => undefined);
  return tab?.url ? webUrl(tab.url)?.href : undefined;
}

async function handleRequest(
  type: string, message: Record<string, unknown>, sender: SenderLike, deps: RouterDeps,
): Promise<unknown> {
  switch (type) {
    case 'getSession':
      return typeof deps.session.getSession === 'function' ? deps.session.getSession() : deps.session.refresh();
    case 'connect':
      return deps.session.associate();
    case 'unlock':
      return deps.session.unlock();
    case 'lock':
      return deps.session.lock();
    case 'popupHome': {
      const tabId = intInRange(message.tabId, 0, Number.MAX_SAFE_INTEGER);
      if (tabId === undefined) throw new Error('Invalid tabId');
      const tab = await deps.getTab(tabId).catch(() => undefined);
      const url = tab?.url && webUrl(tab.url) ? webUrl(tab.url)!.href : undefined;
      const home = await deps.session.popupHome(url);
      if (url) deps.onLoginCount?.(tabId, url, home.forSite.length);
      if (!url || !home.forSite.length) return home;
      const match = resolveAccount(home.forSite, await signInsOf(deps).hints(tabId, url));
      if (match.mode === 'open') return home;
      return {
        ...home,
        forSite: match.matches,
        otherAccounts: match.others,
        account: { mode: match.mode, identifier: match.identifier },
      };
    }
    case 'search': {
      const query = boundedString(message.query, 500);
      const limit = intInRange(message.limit, 1, 10_000);
      if (query === undefined || limit === undefined) throw new Error('Invalid search');
      return deps.session.search(query, limit);
    }
    case 'siteLogins': {
      const url = boundedString(message.url, 2048);
      const parsed = url ? webUrl(url) : undefined;
      if (!parsed) throw new Error('Invalid url');
      return deps.session.siteLogins(parsed.href);
    }
    case 'menuLogins': {
      const token = boundedString(message.token, 256);
      if (!token || extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id) !== '/menu.html') {
        throw new Error('Invalid menu request');
      }
      const menu = await menuSession(deps.menuSessions ?? memoryMenus, token);
      if (!menu || sender.tab?.id !== menu.tabId) throw new Error('Menu closed');
      const entries = typeof deps.session.siteLoginsCached === 'function'
        ? await deps.session.siteLoginsCached(menu.url)
        : await deps.session.siteLogins(menu.url);
      const hints = await signInsOf(deps).hints(menu.tabId, menu.url);
      // What the page shows right now beats anything remembered.
      if (menu.account !== undefined) hints.pageAccount = menu.account || undefined;
      return resolveAccount(entries, hints);
    }
    case 'secrets': {
      const uuid = boundedString(message.uuid, 128);
      if (!uuid || !Array.isArray(message.fields) || message.fields.length === 0 || message.fields.length > 4
        || !message.fields.every(field => typeof field === 'string' && SECRET_FIELDS.has(field))) {
        throw new Error('Invalid secrets request');
      }
      return deps.session.entrySecrets(uuid, [...new Set(message.fields as SecretField[])]);
    }
    case 'copy': {
      const uuid = boundedString(message.uuid, 128);
      const field = message.field === 'username' || message.field === 'password' || message.field === 'totp'
        ? message.field : undefined;
      if (!uuid || !field) throw new Error('Invalid copy request');
      const value = await deps.session.secretValue(uuid, field);
      const clearsInSeconds = await copyWithAutoClear(value, {
        seconds: await clipboardSeconds(deps),
        target: deps.clipboardTarget,
        writeViaOffscreen: deps.writeViaOffscreen,
        writeDirect: deps.writeDirect,
        armBackgroundClear: deps.armBackgroundClear,
        onArmed: (hash, delayMs) => deps.recordClipboardClear?.(hash, delayMs),
      });
      return { clearsInSeconds };
    }
    case 'fillTab': {
      const tabId = intInRange(message.tabId, 0, Number.MAX_SAFE_INTEGER);
      const uuid = boundedString(message.uuid, 128);
      const kind = message.kind === 'login' || message.kind === 'otp' ? message.kind : undefined;
      if (tabId === undefined || !uuid || !kind) throw new Error('Invalid fillTab request');
      const tab = await deps.getTab(tabId).catch(() => undefined);
      const tabUrl = tab?.url && webUrl(tab.url)?.href;
      const summary = tabUrl ? await summaryOf(deps, uuid, tabUrl) : undefined;
      const submit = kind === 'login' && !!tabUrl && !!deps.autoSignIn && await deps.autoSignIn.allowed(tabUrl, summary);
      const startedAt = Date.now();
      const outcome = await deps.filler.fillTabDetailed(tabId, uuid, kind, submit);
      if (outcome.filled && kind === 'login' && tabUrl) {
        await notePick(deps, tabId, outcome.frameUrl ?? tabUrl, uuid);
        // Only a fill that was asked to press a button can start a run.
        if (summary) {
          await deps.autoSignIn?.picked(tabId, outcome.frameUrl ?? tabUrl, summary, submit ? outcome : { filled: false }, startedAt);
        }
      }
      return { filled: outcome.filled };
    }
    case 'fillGenerated': {
      const tabId = intInRange(message.tabId, 0, Number.MAX_SAFE_INTEGER);
      const password = boundedString(message.password, 512);
      if (tabId === undefined || !password) throw new Error('Invalid fillGenerated request');
      const result = await deps.filler.fillGeneratedDetailed(tabId, password);
      if (result.filled && result.frameUrl) await keepGenerated(deps, result.frameUrl, password, result);
      return { filled: result.filled };
    }
    case 'openInQafl': {
      const uuid = boundedString(message.uuid, 128);
      if (!uuid) throw new Error('Invalid uuid');
      await deps.session.showEntry(uuid);
      return {};
    }
    case 'openAndFill': {
      const uuid = boundedString(message.uuid, 128);
      if (!uuid) throw new Error('Invalid uuid');
      let summary = deps.session.summaryFor(uuid);
      if (!summary && typeof deps.session.search === 'function') {
        const all = await deps.session.search('', 50).catch(() => []);
        summary = all.find(entry => entry.uuid === uuid);
      }
      const target = summary ? openableUrl(summary.url) : undefined;
      if (!summary || !target || !deps.openTab || !deps.autoSignIn) return { opened: false };
      const tabId = await deps.openTab(target);
      if (tabId === undefined) return { opened: false };
      // The opened site's sign-in uses this item: its next step offers only this account.
      await signInsOf(deps).picked(tabId, target, uuid, summary.username).catch(() => undefined);
      const submit = await deps.autoSignIn.allowed(target, summary);
      await deps.autoSignIn.opened(tabId, target, summary, submit);
      return { opened: true };
    }
    case 'generate': {
      const options = validGeneratorOptions(message.options);
      if (!options) throw new Error('Invalid generator options');
      return generate(options);
    }
    case 'menuPasskeys': {
      const page = extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id);
      const url = page === '/menu.html' ? await askedPage(message, sender, deps) : undefined;
      return { count: url ? await deps.session.passkeyCount(url).catch(() => 0) : 0 };
    }
    case 'lookAlike':
    case 'siteIsRight': {
      const url = await askedPage(message, sender, deps);
      const site = url && registrableDomain(url);
      if (type === 'siteIsRight') {
        if (!site) throw new Error('Invalid page');
        await deps.rightSites?.add(site);
        return {};
      }
      if (!site || await deps.rightSites?.has(site)) return null;
      return deps.session.lookAlike(url).catch(() => null);
    }
    case 'groups':
      return deps.session.groups();
    case 'saveLogin': {
      const draft = validSaveDraft(message.draft);
      const title = boundedString(message.title, 2048);
      const groupUuid = message.groupUuid === undefined ? undefined : boundedString(message.groupUuid, 128);
      if (!draft || title === undefined || (message.groupUuid !== undefined && !groupUuid)) {
        throw new Error('Invalid saveLogin request');
      }
      const fromCard = sender.tab?.id !== undefined
        && extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id) === '/prompt.html';
      const own = draft.updateUuid || fromCard
        ? await deps.session.findForSave(draft.url).catch(() => undefined) : undefined;
      const old = draft.updateUuid ? own?.find(candidate => candidate.uuid === draft.updateUuid) : undefined;
      // Only one of the site's own logins can be updated from a save card.
      if (draft.updateUuid && !old) {
        if (sender.tab?.id !== undefined) await deps.pipeline.holdDraft(sender.tab.id).catch(() => {});
        return { saved: false };
      }
      // Qafl for desktop never updates a login that has no username, so the account becomes its own login.
      const uuid = old && (old.username || !draft.username) ? old.uuid : undefined;
      try {
        await deps.session.saveLogin({
          url: draft.url, username: draft.username, password: draft.password,
          title, uuid, groupUuid,
        });
      } catch {
        if (sender.tab?.id !== undefined) await deps.pipeline.holdDraft(sender.tab.id).catch(() => {});
        return { saved: false };
      }
      const tabId = sender.tab?.id;
      if (tabId !== undefined) await deps.pipeline.clearDraft(tabId).catch(() => {});
      if (tabId === undefined || !fromCard || !own || !deps.saveUndo) return { saved: true };
      deps.saveUndo.keep(tabId, {
        url: draft.url, username: draft.username, password: draft.password, title,
        ...(uuid ? { old } : {}), before: new Set(own.map(login => login.uuid)),
      });
      return { saved: true, undo: true };
    }
    case 'undoSave': {
      const tabId = sender.tab?.id;
      const page = extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id);
      if (tabId === undefined || page !== '/prompt.html' || !deps.saveUndo) return { undone: false };
      return { undone: await deps.saveUndo.undo(tabId) };
    }
    case 'saveTargets': {
      // Asked by the save card itself; the content script never sees the list.
      const tabId = sender.tab?.id;
      const page = extensionPagePath(sender, (globalThis.chrome as typeof chrome).runtime.id);
      if (tabId === undefined || page !== '/prompt.html') return [];
      const draft = await deps.pipeline.getDraft(tabId);
      if (!draft) return [];
      const own = await deps.session.findForSave(draft.url).catch(() => []);
      return own.slice(0, 8).map(({ uuid, title, username }) => ({ uuid, title: title ?? '', username }));
    }
    case 'neverSave': {
      const site = boundedString(message.site, 253);
      if (!site) throw new Error('Invalid site');
      const cleaned = registrableDomain(site) || site.trim().toLowerCase();
      const settings = await deps.getSettings();
      await deps.setSettings({ neverSaveSites: [...new Set([...settings.neverSaveSites, cleaned])] });
      const tabId = sender.tab?.id;
      if (tabId !== undefined) await deps.pipeline.clearDraft(tabId).catch(() => {});
      return {};
    }
    case 'getSettings':
      return deps.getSettings();
    case 'siteReport': {
      const tabId = intInRange(message.tabId, 0, Number.MAX_SAFE_INTEGER);
      if (tabId === undefined) throw new Error('Invalid tabId');
      const tab = await deps.getTab(tabId).catch(() => undefined);
      const tabUrl = tab?.url && webUrl(tab.url)?.href;
      if (!tabUrl) throw new Error('No web page');
      await deps.frames.hydrate(tabId);
      const parts: string[] = [];
      for (const frame of deps.frames.candidates(tabId, tabUrl, 'login').sort((a, b) => a.frameId - b.frameId)) {
        const text = await deps.filler.describeFrame(tabId, frame.frameId);
        if (text) parts.push(text);
      }
      const version = (globalThis.chrome as typeof chrome | undefined)?.runtime?.getManifest?.().version ?? '';
      return {
        text: ['Qafl site report: structure only, no passwords or typed values.', `Extension ${version}`, '',
          parts.join('\n\n') || 'No sign-in form found on this page.'].join('\n'),
      };
    }
    case 'setSettings': {
      const patch = validSettingsPatch(message.patch);
      if (!patch) throw new Error('Invalid settings patch');
      return deps.setSettings(patch);
    }
    default:
      throw new Error('Unknown request type');
  }
}

async function handlePageEvent(
  type: string, message: Record<string, unknown>, context: ContentContext, deps: RouterDeps,
): Promise<boolean> {
  const url = context.url.href;
  switch (type) {
    case 'fieldsDetected': {
      if (!FORM_INTENTS.has(message.intent as string) || !Array.isArray(message.kinds) || message.kinds.length > 8
        || !message.kinds.every(kind => typeof kind === 'string' && FIELD_KINDS.has(kind))) return false;
      const account = message.account === undefined ? undefined : boundedString(message.account, 254);
      if (message.account !== undefined && account === undefined) return false;
      const frame = {
        tabId: context.tabId, frameId: context.frameId, url, origin: context.origin,
        intent: message.intent as FormIntent, kinds: message.kinds as FieldKind[], ts: Date.now(),
        ...(account?.trim() ? { account: account.trim() } : {}),
      };
      deps.frames.record(frame);
      // Warm the native desktop link as soon as a tab shows a sign-in form so
      // the inline menu and popup never wait for a cold start.
      void deps.session.warm?.(url).catch(() => {});
      if (message.afterSubmit !== true) await deps.pipeline.onPageFields(context.tabId, frame).catch(() => {});
      // The next step of a sign-in the person started with one pick.
      await deps.autoSignIn?.fieldsDetected(context.tabId, frame).catch(() => undefined);
      return true;
    }
    case 'loginSubmitted': {
      let username = boundedString(message.username, 2048);
      const password = boundedString(message.password, 4096);
      if (username === undefined || password === undefined || !FORM_INTENTS.has(message.intent as string)
        || boundedString(message.url, 2048) === undefined) return false;
      if (!username) {
        // A password step without an account field: the account the page
        // shows, or the one picked or typed on the first step.
        const hints = await signInsOf(deps).hints(context.tabId, url);
        username = hints.pageAccount ?? hints.pickedUsername ?? hints.identifier ?? '';
      }
      deps.pipeline.onLoginSubmitted(context.tabId, {
        url, username, password, intent: message.intent as FormIntent,
      });
      return true;
    }
    case 'loginSucceeded':
      if (boundedString(message.url, 2048) === undefined) return false;
      await deps.pipeline.onLoginSucceeded(context.tabId);
      await signInsOf(deps).end(context.tabId);
      return true;
    case 'loginFailed':
      if (boundedString(message.url, 2048) === undefined) return false;
      deps.pipeline.onLoginFailed(context.tabId);
      await deps.autoSignIn?.failed(context.tabId);
      return true;
    case 'identifierEntered': {
      const username = boundedString(message.username, 2048);
      if (!username || boundedString(message.url, 2048) === undefined) return false;
      deps.pipeline.onIdentifierEntered(context.tabId, { url, username });
      await signInsOf(deps).typed(context.tabId, url, username);
      return true;
    }
    case 'pageAccount': {
      const account = typeof message.account === 'string' && message.account.length <= 254 ? message.account : undefined;
      if (account === undefined) return false;
      await signInsOf(deps).pageAccount(context.tabId, url, account.trim());
      return true;
    }
    default:
      return false;
  }
}

async function handleMenuMessage(
  type: string, message: Record<string, unknown>, sender: SenderLike,
  context: ContentContext | undefined, pagePath: string | undefined, deps: RouterDeps,
): Promise<boolean> {
  const token = boundedString(message.token, 256);
  if (!token) return false;
  const menus = deps.menuSessions ?? memoryMenus;
  if (type === 'promptDone') {
    // Save prompt is shown in the top frame without menuOpen; validate sender
    // as top frame or /prompt.html and always clear that tab's stored draft.
    const tabId = context?.frameId === 0
      ? context.tabId
      : pagePath === '/prompt.html' && sender.tab?.id !== undefined
        ? sender.tab.id
        : undefined;
    if (tabId === undefined) return false;
    await menus.delete(token).catch(() => {});
    await deps.pipeline.clearDraft(tabId).catch(() => {});
    return true;
  }
  if (type === 'menuOpen') {
    if (!context) return false;
    const kind = boundedString(message.kind, 32);
    if (!kind || !FIELD_KINDS.has(kind)) return false;
    const account = message.account === undefined ? undefined : boundedString(message.account, 254);
    await purgeExpiredMenus(menus);
    await menus.set(token, {
      tabId: context.tabId, frameId: context.frameId, url: context.url.href,
      kind, expiresAt: Date.now() + 120_000, crossOrigin: context.crossOrigin,
      ...(account !== undefined ? { account: account.trim() } : {}),
    });
    return true;
  }
  const session = await menuSession(menus, token);
  if (!session) return false;
  const senderTabId = sender.tab?.id;
  if (senderTabId !== session.tabId) return false;
  const fromMenuPage = pagePath === '/menu.html';
  const fromOwnerFrame = context !== undefined && context.frameId === session.frameId;
  if (!fromMenuPage && !fromOwnerFrame) return false;
  switch (type) {
    case 'menuClose':
      await menus.delete(token);
      return true;
    case 'menuSelect': {
      const uuid = boundedString(message.uuid, 128);
      if (!uuid || message.isTrusted !== true) return false;
      if (session.crossOrigin && message.confirmed !== true) return false;
      // A login found by search for another site: only after the person
      // confirmed it on the menu's own bar, only in the page's own frame,
      // only for a login (never a code), and never pressed for them.
      const otherSite = message.otherSite === true;
      if (otherSite && (message.confirmed !== true || session.crossOrigin || session.kind === 'otp')) return false;
      // A choice consumes the menu: one token, one fill.
      await menus.delete(token);
      const kind = session.kind === 'otp' ? 'otp' : 'login';
      const summary = await summaryOf(deps, uuid, session.url);
      const submit = !otherSite && kind === 'login' && !!deps.autoSignIn && await deps.autoSignIn.allowed(session.url, summary);
      const startedAt = Date.now();
      const outcome = await deps.filler.fillFrameDetailed(
        session.tabId, session.frameId, session.url, uuid, kind, submit, otherSite ? { otherSite: true } : undefined,
      );
      if (outcome.filled && kind === 'login' && !otherSite) {
        await notePick(deps, session.tabId, session.url, uuid);
        // Only a fill that was asked to press a button can start a run.
        if (summary) {
          await deps.autoSignIn?.picked(session.tabId, session.url, summary, submit ? outcome : { filled: false }, startedAt);
        }
      }
      return outcome.filled;
    }
    case 'menuUseGenerated': {
      const password = boundedString(message.password, 512);
      if (!password || message.isTrusted !== true) return false;
      if (session.crossOrigin && message.confirmed !== true) return false;
      await menus.delete(token);
      const result = await deps.filler.fillGeneratedFrameDetailed(session.tabId, session.frameId, password);
      if (result.filled) await keepGenerated(deps, session.url, password, result);
      return result.filled;
    }
    default:
      return false;
  }
}

function fail(error: string): Reply<RequestName> {
  return { ok: false, error };
}

/**
 * The background message router. Returns the value to pass to
 * sendResponse, or undefined to drop the message (foreign sender).
 * Requests (typed replies) come only from extension pages; page events
 * and menu relays only from validated content/frame senders. Unknown
 * types from a trusted sender get { ok: false }.
 */
export async function handleMessage(
  message: unknown, sender: SenderLike, deps: RouterDeps,
): Promise<unknown> {
  const runtimeId = (globalThis.chrome as typeof chrome | undefined)?.runtime?.id;
  if (!runtimeId || sender.id !== runtimeId || !isObject(message) || typeof message.type !== 'string') {
    return undefined;
  }
  const type = message.type;
  const pagePath = extensionPagePath(sender, runtimeId);
  const context = contentContext(sender);

  // Notification from the offscreen document after a clipboard clear timer fires.
  if (type === 'clipboardCleared') {
    if (pagePath !== '/offscreen.html') return fail('Request rejected');
    const hash = boundedString(message.hash, 64);
    deps.clearClipboardRecord?.(hash);
    return { ok: true };
  }

  // Internal clipboard arming from an extension page (notes, generator, shared/ui.ts).
  if (type === 'armClipboardClear') {
    if (!pagePath || pagePath === '/offscreen.html') return fail('Request rejected');
    const hash = boundedString(message.hash, 64);
    const defaultSeconds = await clipboardSeconds(deps);
    const delayMs = message.delayMs === undefined
      ? defaultSeconds * 1000
      : intInRange(message.delayMs, 0, 600_000);
    if (!hash || !/^[0-9a-f]{64}$/.test(hash) || delayMs === undefined) return fail('Invalid clipboard clear');
    if (delayMs === 0) return { ok: true, value: { clearsInSeconds: 0 } };
    const clearsInSeconds = Math.max(1, Math.round(delayMs / 1000));
    if (deps.clipboardTarget === 'background') {
      deps.armBackgroundClear(hash, delayMs);
      deps.recordClipboardClear?.(hash, delayMs);
      return { ok: true, value: { clearsInSeconds } };
    }
    const armed = await deps.armOffscreen(hash, delayMs);
    if (armed) deps.recordClipboardClear?.(hash, delayMs);
    return { ok: armed, value: { clearsInSeconds: armed ? clearsInSeconds : 0 } };
  }

  // WebAuthn relay: only from a page's top frame, validated against the sender's own origin.
  if (type === 'passkey') {
    if (!context || context.frameId !== 0) return fail('Request rejected');
    const action = message.action === 'passkeys-get' || message.action === 'passkeys-register'
      ? message.action : undefined;
    if (!action || !validPublicKey(message.publicKey, context.url, action === 'passkeys-register')
      || JSON.stringify(message.publicKey).length > 65_536) {
      return fail('Invalid passkey request');
    }
    // An active passkey prompt ends any auto sign-in run and leaves the step to the user.
    await deps.autoSignIn?.end(context.tabId).catch(() => undefined);
    const value = await deps.session.passkey(action, context.url.origin, message.publicKey).catch(() => null);
    return { ok: true, value };
  }

  if (MENU_MESSAGE_TYPES.has(type)) {
    const handled = await handleMenuMessage(type, message, sender, context, pagePath, deps).catch(() => false);
    return handled ? { ok: true } : fail('Request rejected');
  }

  if (PAGE_REQUEST_TYPES.has(type)) {
    if (!context) return fail('Request rejected');
    try {
      // Only how many logins this frame's own site has, so the menu knows
      // whether to open on focus. No names, no secrets.
      const entries = await deps.session.siteLogins(context.url.href);
      if (context.frameId === 0) deps.onLoginCount?.(context.tabId, context.url.href, entries.length);
      return { ok: true, value: { count: entries.length } };
    } catch {
      return { ok: true, value: { count: 0, unavailable: true } };
    }
  }

  if (PAGE_EVENT_TYPES.has(type)) {
    if (!context) return fail('Request rejected');
    const handled = await handlePageEvent(type, message, context, deps).catch(() => false);
    return handled ? { ok: true } : fail('Invalid page event');
  }

  if (REQUEST_TYPES.has(type)) {
    if (!pagePath || pagePath === '/offscreen.html') return fail('Request rejected');
    try {
      const value = await handleRequest(type, message, sender, deps);
      return { ok: true, value } as unknown as Reply<RequestName>;
    } catch (error) {
      return fail(error instanceof Error ? error.message : 'Request failed');
    }
  }

  return fail('Unknown message type');
}
