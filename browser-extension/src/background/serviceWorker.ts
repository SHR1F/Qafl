import { base64url, isObject, randomNonce } from '../protocol/crypto';
import { defaults, safeSettings, siteUrl } from '../shared/messages';
import type {
  FieldKindName, FrameMessage, Listing, Login, LoginSummary, MenuListing, Pairing, RuntimeRequest,
  SaveDraft, Settings, ViewState,
} from '../shared/messages';
import { Vault } from './vault';
import { validPublicKey } from '../content/webauthn';
import { armOffscreenClear, clipboardClearSeconds } from '../shared/clipboard';

interface Context {
  /** The frame's own URL: logins are always looked up by this, never the top page's. */
  url: URL;
  tabId: number;
  frameId: number;
  documentId?: string;
  /** Origin of the frame the request came from (== url.origin). */
  frameOrigin: string;
  /** Origin of the tab's top page. */
  topOrigin: string;
  crossOrigin: boolean;
}

interface PendingSave {
  context: Context;
  draft: SaveDraft;
  expires: number;
  timer: ReturnType<typeof setTimeout>;
}

let settings = defaults;
let manuallyDisconnected = false;
let revision = 0;
let publication = 0;
let preferencesWrite: Promise<void> = Promise.resolve();
let reconnect: Promise<void> | undefined;
let attemptedAt = -Infinity;
interface MenuSession {
  context: Context;
  kind: FieldKindName;
  expires: number;
  timer: ReturnType<typeof setTimeout>;
}

const drafts = new Map<string, PendingSave>();
const menus = new Map<string, MenuSession>();
/** (tab, top origin, frame origin) pairs the user confirmed; cleared when the tab navigates. */
const confirmations = new Set<string>();
const steps = new Map<string, { origin: string; username: string; timer: ReturnType<typeof setTimeout> }>();
const badgedTabs = new Set<number>();
const browsing = new Map<number, number>();
const lookups = new Map<string, Promise<Login[]>>();
const extension = chrome.runtime.getURL('');
const iconSizes = [16, 32, 48, 128];

const vault = new Vault(onVaultChange, async pairing => {
  if (pairing) await chrome.storage.local.set({ pairing });
  else await chrome.storage.local.remove('pairing');
});

const ready = (async () => {
  await chrome.storage.local.setAccessLevel({ accessLevel: 'TRUSTED_CONTEXTS' });
  const data = await chrome.storage.local.get(['pairing', 'preferences']);
  const pairing: unknown = data.pairing;
  if (isObject(pairing) && typeof pairing.id === 'string' && pairing.id
    && typeof pairing.idKey === 'string' && typeof pairing.dbHash === 'string' && typeof pairing.vaultName === 'string') {
    vault.pairing = { id: pairing.id, idKey: pairing.idKey, dbHash: pairing.dbHash, vaultName: pairing.vaultName };
  }
  settings = safeSettings(data.preferences);
  await chrome.action.setBadgeBackgroundColor({ color: '#097B60' });
  const badged = await chrome.tabs.query({});
  await Promise.allSettled(badged.flatMap(tab => tab.id === undefined ? [] : [setBadge(tab.id, 0)]));
  onVaultChange(false);
})();

function state(): ViewState {
  return {
    connection: vault.connection, vaultName: vault.pairing?.vaultName ?? '',
    id: vault.pairing?.id ?? '', settings,
  };
}

function onVaultChange(invalidate: boolean) {
  if (invalidate) {
    revision++;
    for (const key of drafts.keys()) dropDraft(key);
    for (const key of steps.keys()) dropStep(key);
    for (const key of menus.keys()) dropMenu(key);
    confirmations.clear();
    lookups.clear();
    for (const tabId of badgedTabs) void setBadge(tabId, 0);
  }
  const icon = vault.connection === 'connected' ? 'qafl'
    : vault.connection === 'locked' ? 'qafl-locked' : 'qafl-disconnected';
  void chrome.action.setIcon({
    path: Object.fromEntries(iconSizes.map(size => [size, 'icons/' + icon + '-' + size + '.png'])),
  }).catch(() => {});
  publish();
}

function publish() {
  const current = ++publication;
  const message: FrameMessage = { type: 'stateChanged', state: state() };
  void chrome.runtime.sendMessage(message).catch(() => {});
  void chrome.tabs.query({}).then(tabs => current !== publication ? [] : Promise.allSettled(tabs.flatMap(tab =>
    tab.id === undefined || !siteUrl(tab.url) ? [] : [chrome.tabs.sendMessage(tab.id, message)],
  ))).catch(() => {});
}

async function setBadge(tabId: number, count: number) {
  if (count) badgedTabs.add(tabId);
  else badgedTabs.delete(tabId);
  await chrome.action.setBadgeText({ tabId, text: count ? (count > 99 ? '99+' : String(count)) : '' }).catch(() => {});
}

function frameContext(sender: chrome.runtime.MessageSender): Context | undefined {
  if (sender.tab?.id === undefined || sender.frameId === undefined || !sender.documentId
    || (sender.documentLifecycle && sender.documentLifecycle !== 'active')) return;
  const url = siteUrl(sender.url);
  const top = siteUrl(sender.tab.url);
  // sender.origin is the frame's real origin: an opaque ('null') origin, as
  // reported for a sandboxed frame, never equals the URL's origin. siteUrl()
  // has already refused data:/blob:/about:/file: and non-localhost http:.
  if (!url || !top || sender.origin !== url.origin) return;
  const crossOrigin = url.origin !== top.origin;
  // A cross-origin frame is trusted only on a real https: origin. The
  // same-origin localhost http: case keeps the pre-existing behaviour.
  if (crossOrigin && url.protocol !== 'https:') return;
  return {
    url, tabId: sender.tab.id, frameId: sender.frameId, documentId: sender.documentId,
    frameOrigin: url.origin, topOrigin: top.origin, crossOrigin,
  };
}

function confirmationKey(context: Context) {
  return context.tabId + ':' + context.topOrigin + ':' + context.frameOrigin;
}

function crossConfirmed(context: Context): boolean {
  return !context.crossOrigin || confirmations.has(confirmationKey(context));
}

function dropConfirmations(tabId: number) {
  const prefix = tabId + ':';
  for (const key of confirmations) if (key.startsWith(prefix)) confirmations.delete(key);
}

async function activeContext(): Promise<Context | undefined> {
  const [tab] = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
  const url = siteUrl(tab?.url);
  if (!url || tab?.id === undefined || tab.pendingUrl) return;
  return {
    url, tabId: tab.id, frameId: 0,
    frameOrigin: url.origin, topOrigin: url.origin, crossOrigin: false,
  };
}

function contextKey(context: Context) {
  return context.tabId + ':' + context.frameId;
}

function dropDraft(key: string) {
  const entry = drafts.get(key);
  if (entry) clearTimeout(entry.timer);
  drafts.delete(key);
}

function dropStep(key: string) {
  const step = steps.get(key);
  if (step) clearTimeout(step.timer);
  steps.delete(key);
}

function dropMenu(token: string) {
  const entry = menus.get(token);
  if (entry) clearTimeout(entry.timer);
  menus.delete(token);
}

function menuFor(token: string): MenuSession | undefined {
  const entry = menus.get(token);
  if (!entry) return;
  if (entry.expires <= Date.now()) {
    dropMenu(token);
    return;
  }
  return entry;
}

function sameContext(now: Context | undefined, before: Context) {
  return now?.tabId === before.tabId && now.url.href === before.url.href;
}

function bounded(value: unknown, length: number): value is string {
  return typeof value === 'string' && value.length <= length;
}

async function refresh(force = false, unlock = false) {
  if (force) manuallyDisconnected = false;
  if (manuallyDisconnected || (!force && vault.connection !== 'disconnected')) return;
  if (!force && reconnect) return reconnect;
  if (!force && Date.now() - attemptedAt < 2000) return;
  attemptedAt = Date.now();
  const pending = vault.refresh(unlock).catch(() => {});
  reconnect = pending;
  await pending;
  if (reconnect === pending) reconnect = undefined;
}

async function matches(context: Context): Promise<Login[]> {
  if (manuallyDisconnected || !vault.pairing || vault.connection === 'locked') return [];
  const epoch = revision;
  const navigation = browsing.get(context.tabId);
  const key = contextKey(context) + ':' + context.documentId + ':' + context.url.href;
  let pending = lookups.get(key);
  if (!pending) {
    pending = vault.logins(context.url.href);
    lookups.set(key, pending);
  }
  try {
    const logins = await pending;
    if (epoch !== revision || navigation !== browsing.get(context.tabId)) return [];
    if (context.frameId === 0) await setBadge(context.tabId, logins.length);
    if (epoch !== revision || navigation !== browsing.get(context.tabId)) return [];
    return logins;
  } finally {
    if (lookups.get(key) === pending) lookups.delete(key);
  }
}

function summarize({ uuid, title, username, hasOtp, expired }: Login): LoginSummary {
  return { uuid, title, username, hasOtp, expired };
}

async function listing(context?: Context): Promise<Listing> {
  const entries = context ? await matches(context).catch(() => []) : [];
  return {
    entries: entries.map(summarize), url: context?.url.href ?? '', host: context?.url.host ?? '',
    tabId: context?.tabId, state: state(),
  };
}

async function saveSettings(patch: Partial<Settings>) {
  const pending = preferencesWrite.then(async () => {
    const updated = safeSettings({ ...settings, ...patch });
    await chrome.storage.local.set({ preferences: updated });
    settings = updated;
    for (const [key, draft] of drafts) {
      if (!settings.save || settings.neverAsk.includes(draft.context.url.origin)) dropDraft(key);
    }
    for (const [key, step] of steps) {
      if (!settings.save || settings.neverAsk.includes(step.origin)) dropStep(key);
    }
    publish();
  });
  preferencesWrite = pending.catch(() => {});
  await pending;
  return state();
}

async function fillBestLogin() {
  await refresh();
  if (vault.connection !== 'connected') return;
  const context = await activeContext();
  if (!context) return;
  const epoch = revision;
  const entry = (await matches(context).catch(() => []))[0];
  if (!entry || epoch !== revision || !sameContext(await activeContext(), context)) return;
  // Top frame only: the fill-login command never targets a subframe, let
  // alone a cross-origin one. Same frameFill path as the popup: the content
  // script still applies its origin, visibility, field and safe-destination
  // checks before filling.
  if (context.frameId !== 0 || context.crossOrigin) return;
  await chrome.tabs.sendMessage(context.tabId, {
    type: 'frameFill', expectedUrl: context.url.href, uuid: entry.uuid,
  } satisfies FrameMessage, { frameId: context.frameId }).catch(() => false);
}

async function openGeneratorPopup() {
  await chrome.storage.local.set({ popupView: 'generator' });
  try {
    await chrome.action.openPopup();
  } catch {
    // The popup still opens on its generator view next time it is shown.
  }
}

async function menuListing(session: MenuSession): Promise<MenuListing> {
  // A cross-origin frame gets no listings until the user confirms it in the
  // menu. The lookup itself always uses the frame's own URL (session context).
  if (!crossConfirmed(session.context)) {
    return {
      entries: [], url: session.context.url.href, host: session.context.url.host,
      tabId: session.context.tabId, state: state(), kind: session.kind,
      confirmation: { frameOrigin: session.context.frameOrigin, topOrigin: session.context.topOrigin },
    };
  }
  const base = await listing(session.context);
  return { ...base, kind: session.kind };
}

// True only for our own extension page at `path`. Checked by extension id and path, not by URL prefix,
// because web-accessible pages with use_dynamic_url load from a per-session dynamic origin.
function isOwnPage(sender: chrome.runtime.MessageSender, path: string): boolean {
  if (sender.id !== chrome.runtime.id || !sender.url) return false;
  try {
    const url = new URL(sender.url);
    return url.protocol === 'chrome-extension:' && url.pathname === path;
  } catch {
    return false;
  }
}

async function menuRequest(message: RuntimeRequest, sender: chrome.runtime.MessageSender): Promise<unknown> {
  if (!isOwnPage(sender, '/menu.html')) {
    throw new Error('Request rejected');
  }
  if (message.type === 'menuDismiss') {
    const closing = menuFor((message as { token: string }).token);
    dropMenu((message as { token: string }).token);
    // Tell the frame that opened the menu to remove it (e.g. confirmation Cancel).
    if (closing && sender.tab?.id === closing.context.tabId) {
      void chrome.tabs.sendMessage(closing.context.tabId, {
        type: 'menuControl', token: (message as { token: string }).token, control: 'dismiss',
      } satisfies FrameMessage, { frameId: closing.context.frameId, documentId: closing.context.documentId })
        .catch(() => false);
    }
    return true;
  }
  const session = menuFor((message as { token: string }).token);
  // The token is bound to the tab it was issued for: the menu iframe must live in that tab,
  // under the same top origin the opening frame recorded. The relayed actions below are
  // additionally sent only to the exact frame/document the session context names.
  if (!session || sender.tab?.id !== session.context.tabId
    || siteUrl(sender.tab?.url)?.origin !== session.context.topOrigin) throw new Error('Request rejected');
  switch (message.type) {
    case 'menuRequest':
      await refresh();
      return menuListing(session);
    case 'menuConfirm': {
      if (message.isTrusted !== true) throw new Error('Request rejected');
      confirmations.add(confirmationKey(session.context));
      return true;
    }
    case 'menuSelect': {
      if (!crossConfirmed(session.context)) throw new Error('Request rejected');
      if (!bounded(message.uuid, 128)) throw new Error('Request rejected');
      const entry = (await matches(session.context)).find(item => item.uuid === message.uuid);
      if (!entry) throw new Error('Request rejected');
      const sent = await chrome.tabs.sendMessage(session.context.tabId, {
        type: 'menuSelect', token: (message as { token: string }).token,
        uuid: message.uuid, isTrusted: message.isTrusted === true,
      } satisfies FrameMessage, { frameId: session.context.frameId, documentId: session.context.documentId })
        .catch(() => false);
      // A too-early click is ignored by the page and the menu stays open, so keep its token unless the click was used.
      if (sent === true) dropMenu((message as { token: string }).token);
      return sent === true;
    }
    case 'menuGenerated': {
      if (!crossConfirmed(session.context)) throw new Error('Request rejected');
      if (!bounded(message.password, 64) || message.password.length < 8) throw new Error('Request rejected');
      const sent = await chrome.tabs.sendMessage(session.context.tabId, {
        type: 'menuGenerated', token: (message as { token: string }).token,
        password: message.password, isTrusted: message.isTrusted === true,
      } satisfies FrameMessage, { frameId: session.context.frameId, documentId: session.context.documentId })
        .catch(() => false);
      if (sent === true) dropMenu((message as { token: string }).token);
      return sent === true;
    }
    case 'menuUnlock': {
      if (message.isTrusted !== true) throw new Error('Request rejected');
      dropMenu((message as { token: string }).token);
      const sent = await chrome.tabs.sendMessage(session.context.tabId, {
        type: 'menuControl', token: (message as { token: string }).token, control: 'unlock',
      } satisfies FrameMessage, { frameId: session.context.frameId, documentId: session.context.documentId })
        .catch(() => false);
      return sent === true;
    }
  }
  throw new Error('Request rejected');
}

async function contentRequest(message: RuntimeRequest, context: Context): Promise<unknown> {
  const epoch = revision;
  const key = contextKey(context);
  switch (message.type) {
    case 'state':
      await refresh();
      return state();
    case 'unlock':
      await refresh(true, true);
      return state();
    case 'matches':
      return listing(context);
    case 'menuOpen': {
      if (!/^[0-9a-f]{32}$/.test(message.token)
        || !['username', 'password', 'new-password', 'otp'].includes(message.kind)) break;
      for (const [token, session] of menus) {
        if (session.context.tabId === context.tabId) dropMenu(token);
      }
      menus.set(message.token, {
        context, kind: message.kind, expires: Date.now() + 120_000,
        timer: setTimeout(() => dropMenu(message.token), 120_000),
      });
      return true;
    }
    case 'menuDismiss':
      dropMenu(message.token);
      return true;
    case 'rememberStep':
      if (!settings.save || settings.neverAsk.includes(context.url.origin) || vault.connection !== 'connected'
        || !bounded(message.username, 2048) || !message.username) break;
      dropStep(key);
      steps.set(key, { origin: context.url.origin, username: message.username, timer: setTimeout(() => dropStep(key), 120_000) });
      return true;
    case 'fill': {
      // A cross-origin frame never receives credentials before its menu confirmation.
      if (!crossConfirmed(context)) break;
      if (!bounded(message.uuid, 128) || !['login', 'otp'].includes(message.kind)) break;
      const entry = (await matches(context)).find(item => item.uuid === message.uuid);
      if (!entry || epoch !== revision) break;
      if (message.kind === 'otp') {
        if (!settings.otp || !entry.hasOtp) break;
        const otp = await vault.otp(entry.uuid);
        if (epoch !== revision || !settings.otp) break;
        return { otp };
      }
      return { username: entry.username, password: entry.password,
        // Auto-submit stays same-origin only (see the settings hint).
        autoSubmit: settings.autoSubmit && !context.crossOrigin && !entry.expired && !entry.skipAutoSubmit };
    }
    case 'submit': {
      if (!settings.save || settings.neverAsk.includes(context.url.origin) || vault.connection !== 'connected'
        || !bounded(message.username, 2048) || !bounded(message.password, 4096) || !message.password) break;
      const navigation = browsing.get(context.tabId);
      const previous = steps.get(key);
      const username = message.username || (previous?.origin === context.url.origin ? previous.username : '');
      dropStep(key);
      const entries = await vault.logins(context.url.href);
      if (epoch !== revision || !settings.save || settings.neverAsk.includes(context.url.origin)
        || entries.some(item => item.username === username && item.password === message.password)) break;
      // A form can navigate during this lookup. Keep the offer for a subsequent same-origin document in this frame.
      const tab = await chrome.tabs.get(context.tabId);
      if (epoch !== revision || !settings.save
        || (navigation !== browsing.get(context.tabId) && siteUrl(tab.url)?.origin !== context.url.origin)) break;
      const matching = entries.filter(item => item.username === username);
      const draft: SaveDraft = {
        token: base64url(randomNonce()), title: matching[0]?.title || context.url.host,
        username, password: message.password,
        updateUsername: matching.length === 1 ? username : undefined,
      };
      dropDraft(key);
      drafts.set(key, { context, draft, expires: Date.now() + 60_000, timer: setTimeout(() => dropDraft(key), 60_000) });
      void chrome.tabs.sendMessage(context.tabId, { type: 'draftAvailable' } satisfies FrameMessage,
        { frameId: context.frameId }).catch(() => {});
      return draft;
    }
    case 'draft':
    case 'dismiss':
    case 'never':
    case 'save': {
      const pending = drafts.get(key);
      // The draft belongs to the frame that submitted: tab, frame and both
      // origins must match the sender-derived context. The document may
      // differ (the login navigated), which the save path re-checks below.
      if (!pending || pending.context.tabId !== context.tabId || pending.context.frameId !== context.frameId
        || pending.context.frameOrigin !== context.frameOrigin || pending.context.topOrigin !== context.topOrigin
        || pending.context.url.origin !== context.url.origin || pending.expires <= Date.now()) return null;
      if (message.type === 'draft') return pending.draft;
      if (message.token !== pending.draft.token) break;
      if (message.type === 'dismiss') {
        dropDraft(key);
        return true;
      }
      if (message.type === 'never') {
        await saveSettings({ neverAsk: [...settings.neverAsk, context.url.origin] });
        dropDraft(key);
        return true;
      }
      if (!settings.save || settings.neverAsk.includes(context.url.origin)
        || !bounded(message.username, 2048) || !bounded(message.password, 4096) || !message.password) break;
      const entries = await matches(pending.context);
      const sameDocument = await chrome.tabs.sendMessage(context.tabId, {
        type: 'frameCheck', expectedUrl: context.url.href,
      } satisfies FrameMessage, { frameId: context.frameId, documentId: context.documentId }).catch(() => false);
      if (!sameDocument || epoch !== revision || drafts.get(key) !== pending || !settings.save
        || settings.neverAsk.includes(context.url.origin)) break;
      const candidates = entries.filter(item => item.username === message.username);
      if (!candidates.some(item => item.password === message.password)) {
        // Only update the entry that the card described. An edited username creates a separate login.
        const uuid = candidates.length === 1 && pending.draft.updateUsername === message.username
          ? candidates[0].uuid : undefined;
        await vault.save(pending.context.url.href, message.username, message.password, uuid);
      }
      dropDraft(key);
      return true;
    }
    case 'passkey': {
      if (!settings.passkeys || manuallyDisconnected || context.frameId !== 0 || !vault.pairing
        || !['passkeys-get', 'passkeys-register'].includes(message.action)
        || !validPublicKey(message.publicKey, context.url, message.action === 'passkeys-register')
        || JSON.stringify(message.publicKey).length > 65536) return null;
      const result = await vault.passkey(message.action, context.url.origin, message.publicKey).catch(() => null);
      return epoch === revision && settings.passkeys ? result : null;
    }
  }
  throw new Error('Request rejected');
}

async function pageRequest(message: RuntimeRequest, popup: boolean, sender: chrome.runtime.MessageSender): Promise<unknown> {
  if (message.type === 'armClipboardClear') {
    const seconds = clipboardClearSeconds(settings);
    if (seconds <= 0) return false;
    return armOffscreenClear(message.hash, seconds * 1000);
  }
  if (message.type.startsWith('menu')) return menuRequest(message, sender);
  switch (message.type) {
    case 'state': await refresh(); return state();
    case 'retry': await refresh(true); return state();
    case 'unlock': await refresh(true, true); return state();
    case 'pair':
      manuallyDisconnected = false;
      await vault.pair();
      return state();
    case 'lock': await vault.lock(); return state();
    case 'disconnect':
      manuallyDisconnected = true;
      await vault.forget();
      return state();
    case 'preferences':
      if (!isObject(message.patch)) break;
      return saveSettings(message.patch);
  }
  if (!popup) throw new Error('Popup only');
  const context = await activeContext();
  if (message.type === 'save') {
    // Popup-initiated save on the active site. There is no content-script draft,
    // so the token is empty; the bounds and vault call mirror the draft save.
    if (!context || !settings.save || settings.neverAsk.includes(context.url.origin)
      || !bounded(message.username, 2048) || !bounded(message.password, 4096) || !message.password
      || !bounded(message.title, 2048)) throw new Error('Request rejected');
    await refresh();
    if (vault.connection !== 'connected') throw new Error('Request rejected');
    const epoch = revision;
    const entries = await matches(context).catch(() => null);
    if (!entries || epoch !== revision || !sameContext(await activeContext(), context)
      || !settings.save || settings.neverAsk.includes(context.url.origin)) throw new Error('Request rejected');
    if (!entries.some(item => item.username === message.username && item.password === message.password)) {
      await vault.save(context.url.href, message.username, message.password);
    }
    return true;
  }
  if (message.type === 'matches') {
    await refresh();
    return listing(context);
  }
  if (!context || !('expectedUrl' in message) || message.tabId !== context.tabId
    || message.expectedUrl !== context.url.href) throw new Error('Tab changed');
  const epoch = revision;
  const frame = async (data: FrameMessage) => {
    if (!sameContext(await activeContext(), context)) throw new Error('Tab changed');
    if (!await chrome.tabs.sendMessage(context.tabId, data, { frameId: 0 })) throw new Error('No target field');
    return true;
  };
  if (message.type === 'generatedFill' && bounded(message.password, 64) && message.password.length >= 8) {
    return frame({ type: 'frameGenerate', expectedUrl: context.url.href, password: message.password });
  }
  if (message.type === 'popupFill' && bounded(message.uuid, 128)) {
    return frame({ type: 'frameFill', expectedUrl: context.url.href, uuid: message.uuid });
  }
  if ((message.type === 'copyOtp' || message.type === 'copyPassword') && bounded(message.uuid, 128)) {
    const entry = (await matches(context)).find(item => item.uuid === message.uuid);
    if (entry) {
      const value = message.type === 'copyPassword' ? entry.password : entry.hasOtp ? await vault.otp(entry.uuid) : null;
      if (value !== null && sameContext(await activeContext(), context) && epoch === revision) return value;
    }
  }
  throw new Error('Request rejected');
}

chrome.runtime.onMessage.addListener((message: RuntimeRequest, sender, respond) => {
  if (sender.id !== chrome.runtime.id || !isObject(message) || typeof message.type !== 'string') return;
  const context = frameContext(sender);
  const popup = sender.url === extension + 'popup.html' && sender.origin === extension.slice(0, -1);
  const options = sender.url === extension + 'options.html' && sender.origin === extension.slice(0, -1);
  const menu = isOwnPage(sender, '/menu.html');
  const offscreen = isOwnPage(sender, '/offscreen.html') && sender.origin === extension.slice(0, -1);
  if (!context && !popup && !options && !menu && !offscreen) return;
  void ready.then(() => context ? contentRequest(message, context) : pageRequest(message, popup, sender))
    .then(value => respond({ ok: true, value }), () => respond({ ok: false }));
  return true;
});

chrome.tabs.onUpdated.addListener((tabId, change) => {
  if (change.status === 'loading' || change.url) {
    browsing.set(tabId, (browsing.get(tabId) ?? 0) + 1);
    // A cross-origin confirmation lives only until the tab navigates.
    dropConfirmations(tabId);
    void setBadge(tabId, 0);
    if (change.url) for (const [key, pending] of drafts) {
      if (pending.context.tabId === tabId && siteUrl(change.url)?.origin !== pending.context.url.origin) dropDraft(key);
    }
    if (change.url) for (const [key, step] of steps) {
      if (key.startsWith(tabId + ':') && siteUrl(change.url)?.origin !== step.origin) dropStep(key);
    }
    if (change.url) for (const [token, session] of menus) {
      if (session.context.tabId === tabId && siteUrl(change.url)?.origin !== session.context.url.origin) dropMenu(token);
    }
  }
});

chrome.commands?.onCommand.addListener(command => {
  if (command === 'fill-login') void ready.then(fillBestLogin).catch(() => {});
  else if (command === 'generate-password') void ready.then(openGeneratorPopup).catch(() => {});
  // _execute_action is handled by the browser, which opens the action popup.
});

chrome.tabs.onRemoved.addListener(tabId => {
  browsing.delete(tabId);
  badgedTabs.delete(tabId);
  dropConfirmations(tabId);
  for (const [key, pending] of drafts) if (pending.context.tabId === tabId) dropDraft(key);
  for (const key of steps.keys()) if (key.startsWith(tabId + ':')) dropStep(key);
  for (const [token, session] of menus) if (session.context.tabId === tabId) dropMenu(token);
});
