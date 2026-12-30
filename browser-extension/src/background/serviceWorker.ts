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

import { isObject } from '../protocol/crypto';
import { NativeClient } from '../protocol/nativeClient';
import type { BackgroundEvent, SessionState } from '../shared/contract';
import {
  armBackgroundTimer, armOffscreenClear, clearIfHashMatches, clearPendingClipboardClear,
  clipboardTarget, navigatorClipboardPort, offscreenClearNow, offscreenCopy,
  reconcilePendingClipboardClear, recordPendingClipboardClear,
} from '../shared/clipboard';
import { loadSettings, saveSettings } from '../shared/settings';
import { Filler, FrameRegistry, originOf } from './fill';
import { SavePipeline } from './savePipeline';
import { SaveUndo } from './saveUndo';
import type { SessionStorageLike } from './savePipeline';
import { commandLogin, handleMessage, webUrl } from './router';
import type { MenuSession, RouterDeps } from './router';
import { PersistedMap, sessionArea } from './sessionStore';
import { Session } from './session';
import type { Pairing } from './session';
import { SignInSessions } from './signIn';
import { AutoSignIn } from './autoSignIn';
import { Toolbar } from './toolbar';
import type { ToolbarLook } from './toolbar';
import { resolveLanguage } from '../shared/language';

async function loadPairing(): Promise<Pairing | undefined> {
  try {
    const data = await chrome.storage.local.get('pairing');
    const pairing: unknown = data.pairing;
    if (isObject(pairing) && typeof pairing.id === 'string' && pairing.id
      && typeof pairing.idKey === 'string' && typeof pairing.dbHash === 'string'
      && typeof pairing.vaultName === 'string') {
      return {
        id: pairing.id, idKey: pairing.idKey, dbHash: pairing.dbHash, vaultName: pairing.vaultName,
      };
    }
  } catch {
    // No stored pairing.
  }
  return undefined;
}

async function savePairing(pairing?: Pairing): Promise<void> {
  if (pairing) await chrome.storage.local.set({ pairing });
  else await chrome.storage.local.remove('pairing');
}

class MemorySessionStorage implements SessionStorageLike {
  private data = new Map<string, unknown>();

  async get(key: string): Promise<Record<string, unknown>> {
    return { [key]: this.data.get(key) };
  }

  async set(items: Record<string, unknown>): Promise<void> {
    for (const [key, value] of Object.entries(items)) this.data.set(key, value);
  }

  async remove(key: string): Promise<void> {
    this.data.delete(key);
  }
}

/** chrome.storage.session where available (Chromium, Firefox 128+), else memory. */
function draftStorage(): SessionStorageLike {
  const area = chrome.storage?.session;
  if (!area) return new MemorySessionStorage();
  return {
    get: key => area.get(key),
    set: items => area.set(items),
    remove: key => area.remove(key),
  };
}

const sessionStoreArea = sessionArea();
const signIns = new SignInSessions(sessionStoreArea);

function broadcastSession(state: SessionState): void {
  // Locking (or losing) the vault ends every sign-in in progress.
  if (state.connection.kind !== 'unlocked') {
    void signIns.endAll().catch(() => {});
    void autoSignIn.endAll().catch(() => {});
    saveUndo.forgetAll();
  } else {
    void pipeline.onUnlocked().catch(() => {});
  }
  const event: BackgroundEvent = { type: 'sessionChanged', session: state };
  void toolbar.stateChanged().catch(() => {});
  void chrome.runtime.sendMessage(event).catch(() => {});
  void chrome.tabs.query({}).then(tabs => Promise.allSettled(tabs.flatMap(tab =>
    tab.id === undefined ? [] : [chrome.tabs.sendMessage(tab.id, event)],
  ))).catch(() => {});
}

const ICONS: Record<ToolbarLook, string> = { ready: 'qafl', locked: 'qafl-locked', disconnected: 'qafl-disconnected' };

const toolbar = new Toolbar({
  state: () => session.getState(),
  language: async () => resolveLanguage((await loadSettings().catch(() => undefined))?.language),
  setIcon: async look => {
    const name = ICONS[look];
    await chrome.action?.setIcon?.({
      path: { 16: `icons/${name}-16.png`, 32: `icons/${name}-32.png`, 48: `icons/${name}-48.png`, 128: `icons/${name}-128.png` },
    });
  },
  setBadge: async (tabId, text) => {
    await chrome.action?.setBadgeBackgroundColor?.({ tabId, color: '#007866' });
    await chrome.action?.setBadgeText?.({ tabId, text });
  },
  setTitle: async (tabId, title) => {
    await chrome.action?.setTitle?.(tabId === undefined ? { title } : { tabId, title });
  },
});

const session = new Session({
  createClient: onEvent => new NativeClient(onEvent),
  loadPairing,
  savePairing,
  sessionCache: sessionStoreArea,
  onChanged: broadcastSession,
});

const frames = new FrameRegistry(sessionStoreArea);
const menuSessions = new PersistedMap<MenuSession>('menu:', sessionStoreArea);

const filler = new Filler({
  session,
  frames,
  getTab: tabId => chrome.tabs.get(tabId),
  sendToFrame: (tabId, frameId, message) => chrome.tabs.sendMessage(tabId, message, { frameId }),
});

const autoSignIn = new AutoSignIn({
  getSettings: () => loadSettings(),
  fillFrame: (tabId, frameId, frameUrl, uuid, kind, submit) =>
    filler.fillFrameDetailed(tabId, frameId, frameUrl, uuid, kind, submit),
  area: sessionStoreArea,
});

const saveUndo = new SaveUndo(session);

const pipeline = new SavePipeline({
  session,
  getSettings: () => loadSettings(),
  storage: draftStorage(),
  sendToTopFrame: (tabId, draft) => chrome.tabs.sendMessage(tabId, { type: 'saveDraft', draft }, { frameId: 0 }),
  withdraw: tabId => chrome.tabs.sendMessage(tabId, { type: 'withdrawDraft' }, { frameId: 0 }),
  tabUrl: async tabId => (await chrome.tabs.get(tabId)).url,
});

const clearTarget = clipboardTarget();

/** Sites answered with "This is right", newest last. Kept on this device: they say where the person has been. */
const rightSites = {
  async list(): Promise<string[]> {
    const stored = (await chrome.storage.local.get('rightSites')).rightSites;
    return Array.isArray(stored) ? stored.filter((site): site is string => typeof site === 'string') : [];
  },
  async has(site: string): Promise<boolean> {
    return (await this.list()).includes(site);
  },
  async add(site: string): Promise<void> {
    await chrome.storage.local.set({ rightSites: [...(await this.list()).filter(item => item !== site), site].slice(-200) });
  },
};

const routerDeps: RouterDeps = {
  openTab: async url => (await chrome.tabs.create({ url, active: true })).id,
  session,
  filler,
  frames,
  pipeline,
  saveUndo,
  rightSites,
  getSettings: () => loadSettings(),
  setSettings: patch => saveSettings(patch),
  getTab: tabId => chrome.tabs.get(tabId),
  clipboardTarget: clearTarget,
  writeViaOffscreen: offscreenCopy,
  writeDirect: value => navigator.clipboard.writeText(value),
  armBackgroundClear: (hash, delayMs) => armBackgroundTimer(
    hash, delayMs, undefined, undefined, clearedHash => void clearPendingClipboardClear(sessionStoreArea, clearedHash),
  ),
  armOffscreen: armOffscreenClear,
  recordClipboardClear: (hash, delayMs) => void recordPendingClipboardClear(sessionStoreArea, hash, delayMs),
  clearClipboardRecord: hash => void clearPendingClipboardClear(sessionStoreArea, hash),
  menuSessions,
  signIns,
  autoSignIn,
  onLoginCount: (tabId, url, count) => void toolbar.loginCount(tabId, url, count).catch(() => {}),
};

function reconcileClipboard(): void {
  void reconcilePendingClipboardClear({
    storage: sessionStoreArea,
    target: clearTarget,
    armOffscreen: armOffscreenClear,
    clearViaOffscreen: offscreenClearNow,
    armBackgroundClear: (hash, delayMs) => armBackgroundTimer(
      hash, delayMs, undefined, undefined, clearedHash => void clearPendingClipboardClear(sessionStoreArea, clearedHash),
    ),
    clearDirect: hash => clearIfHashMatches(hash, navigatorClipboardPort()),
  }).catch(() => {});
}

chrome.runtime.onMessage.addListener((message, sender, respond) => {
  // Messages targeted at the offscreen clipboard document are handled there, never here.
  if (isObject(message) && message.target === 'offscreen') return false;
  void handleMessage(message, sender, routerDeps).then(result => {
    respond(result ?? { ok: false, error: 'Request rejected' });
  }, () => respond({ ok: false, error: 'Request failed' }));
  return true;
});

const tabOrigins = new Map<number, string>();

chrome.tabs.onUpdated.addListener((tabId, change, tab) => {
  if (change.status === 'loading') {
    void pipeline.onNavigation(tabId).catch(() => {});
    frames.forgetTab(tabId);
    void signIns.pageLoaded(tabId).catch(() => {});
  } else if (change.url) {
    void pipeline.onNavigation(tabId).catch(() => {});
    const nextOrigin = originOf(change.url);
    const prevOrigin = tabOrigins.get(tabId);
    if (prevOrigin && nextOrigin && prevOrigin !== nextOrigin) frames.forgetTab(tabId);
  }
  if (change.url) {
    const nextOrigin = originOf(change.url);
    if (nextOrigin) tabOrigins.set(tabId, nextOrigin);
    void signIns.navigated(tabId, change.url).catch(() => {});
    void autoSignIn.navigated(tabId, change.url).catch(() => {});
    void toolbar.navigated(tabId, change.url).catch(() => {});
  }
  if (change.status === 'complete') {
    void pipeline.onTabComplete(tabId).catch(() => {});
    const tabUrl = tab?.url ? webUrl(tab.url)?.href : undefined;
    void frames.hydrate(tabId).then(() => {
      if (frames.hasLoginFrame(tabId)) void session.warm?.(tabUrl)?.catch(() => {});
    }).catch(() => {});
  }
});

chrome.tabs.onRemoved.addListener(tabId => {
  tabOrigins.delete(tabId);
  toolbar.forget(tabId);
  frames.forgetTab(tabId);
  void pipeline.forgetTab(tabId).catch(() => {});
  saveUndo.forget(tabId);
  void signIns.end(tabId).catch(() => {});
  void autoSignIn.forget(tabId).catch(() => {});
});

async function fillBestLogin(): Promise<void> {
  const [tab] = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
  if (tab?.id === undefined || !tab.url) return;
  let current = await (typeof session.getSession === 'function'
    ? session.getSession()
    : session.refresh()).catch(() => session.getState());
  let uuid: string | undefined;
  if (current.connection.kind === 'unlocked') {
    uuid = await commandLogin(routerDeps, tab.id, tab.url);
    if (!uuid) current = session.getState();
  }
  if (current.connection.kind === 'locked') {
    // The shortcut on a locked vault: unlock in the desktop, then carry on,
    // but only if the same page is still in front.
    const state = await session.unlock().catch(() => undefined);
    if (state?.connection.kind !== 'unlocked') return;
    const [front] = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
    if (front?.id !== tab.id || front.url !== tab.url) return;
    uuid = await commandLogin(routerDeps, tab.id, tab.url);
  }
  if (!uuid) return;
  const summary = session.summaryFor(uuid);
  const submit = await autoSignIn.allowed(tab.url, summary);
  const startedAt = Date.now();
  const outcome = await filler.fillTabDetailed(tab.id, uuid, 'login', submit).catch(() => ({ filled: false }));
  if (!outcome.filled) return;
  await signIns.picked(tab.id, tab.url, uuid, summary?.username ?? '').catch(() => {});
  if (summary) await autoSignIn.picked(tab.id, tab.url, summary, submit ? outcome : { filled: false }, startedAt).catch(() => {});
}

async function openGeneratorPopup(): Promise<void> {
  // The popup worker reads this flag on open to start on the Generator tab.
  await chrome.storage.local.set({ popupView: 'generator' }).catch(() => {});
  try {
    await chrome.action?.openPopup?.();
  } catch {
    // The popup still opens on its generator view next time it is shown.
  }
}

chrome.commands?.onCommand.addListener(command => {
  if (command === 'fill-login') void fillBestLogin().catch(() => {});
  else if (command === 'generate-password') void openGeneratorPopup().catch(() => {});
  // _execute_action is handled by the browser, which opens the action popup.
});

// Warm the native connection on browser startup / extension install and
// reconcile any pending clipboard-clear deadline when the service worker wakes.
chrome.runtime.onStartup?.addListener(() => {
  reconcileClipboard();
  void session.warm?.()?.catch(() => {});
});
chrome.runtime.onInstalled?.addListener(() => {
  void session.warm?.()?.catch(() => {});
});
reconcileClipboard();
