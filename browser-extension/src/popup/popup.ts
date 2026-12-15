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

import {
  request,
  type BackgroundEvent,
  type EntrySummary,
  type GeneratorOptions,
  type PopupHome,
  type SessionState,
  type Settings,
} from '../shared/contract';
import { renderDetail } from './detail';
import { renderGenerator } from './generator';
import { renderHome, renderSaveForm, type SaveFormData, type SiteOption, type SiteOptions } from './home';
import {
  applySystemTheme,
  clampIndex,
  domainOf,
  el,
  icon,
  mark,
  moveIndex,
  type PopupEnv,
} from './kit';
import { renderResults, tickRowRings, type MountedRows } from './results';
import { makeTranslator } from './strings';
import { applyLanguage, resolveLanguage, watchLanguage, type UiLanguage } from '../shared/language';
import { clipboardDigest } from '../shared/clipboard';
import { renderState, versionCard } from './states';

const DEFAULT_GENERATOR: GeneratorOptions = {
  mode: 'password',
  length: 20,
  letters: true,
  digits: true,
  symbols: true,
  avoidLookAlikes: true,
  words: 4,
  separator: '-',
  capitalize: true,
};

const headerEl = document.querySelector<HTMLElement>('#popup-header')!;
const searchInput = document.querySelector<HTMLInputElement>('#popup-search')!;
const statusEl = document.querySelector<HTMLElement>('#popup-status')!;
const bodyEl = document.querySelector<HTMLElement>('#popup-body')!;
const listEl = document.querySelector<HTMLElement>('#popup-list')!;
const detailEl = document.querySelector<HTMLElement>('#popup-detail')!;
const hintsEl = document.querySelector<HTMLElement>('#popup-hints')!;
const footerEl = document.querySelector<HTMLElement>('#popup-footer')!;
const toastEl = document.querySelector<HTMLElement>('#popup-toast')!;
const vaultTab = document.querySelector<HTMLButtonElement>('#tab-vault')!;
const generatorTab = document.querySelector<HTMLButtonElement>('#tab-generator')!;
const settingsTab = document.querySelector<HTMLButtonElement>('#tab-settings')!;
const newItemButton = document.querySelector<HTMLButtonElement>('#new-item');
const lockButton = document.querySelector<HTMLButtonElement>('#lock-vault');
const vaultNameEl = document.querySelector<HTMLElement>('#vault-name');
const searchRow = document.querySelector<HTMLElement>('.search-row');

// Settings → Language decides (Automatic follows the browser); changing it
// re-labels this popup at once.
let language: UiLanguage = resolveLanguage('auto');
let t = makeTranslator(language);
let rtl = language === 'ar';

function setLanguage(next: UiLanguage): void {
  language = next;
  t = makeTranslator(language);
  rtl = language === 'ar';
}

let session: SessionState | null = null;
let settings: Settings | null = null;
let tabId = -1;
let tabUrl = '';
let currentTab: 'vault' | 'generator' = location.hash === '#generator' ? 'generator' : 'vault';
let home: PopupHome | null = null;
let homeError = false;
let query = '';
let results: EntrySummary[] = [];
let selected = 0;
let detailEntry: EntrySummary | null = null;
let detailCleanup: (() => void) | undefined;
let renderedDetailUuid: string | undefined;
let generatorRendered = false;
let showSave = false;
let saveData: SaveFormData = { site: '', url: '', title: '', username: '', password: '' };
let mounted: MountedRows | undefined;
let firstRowsMarked = false;
let searchTimer: ReturnType<typeof setTimeout> | undefined;
let searchSequence = 0;
let toastTimer: ReturnType<typeof setTimeout> | undefined;
let persistTimer: ReturnType<typeof setTimeout> | undefined;

const env: PopupEnv = {
  t: (key, values) => t(key, values),
  get rtl() {
    return rtl;
  },
  get tabId() {
    return tabId;
  },
  get tabUrl() {
    return tabUrl;
  },
  toast(text, error = false) {
    toastEl.textContent = text;
    toastEl.dataset.error = String(error);
    toastEl.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => {
      toastEl.hidden = true;
    }, 1600);
  },
  async copyField(entry, field) {
    const result = await request('copy', { uuid: entry.uuid, field });
    env.toast(copiedToast(field === 'totp' ? 'code' : field, result.clearsInSeconds));
  },
  async copyText(value, kind = 'password') {
    await navigator.clipboard.writeText(value);
    let clearsInSeconds = 0;
    try {
      const hash = await clipboardDigest(value);
      const reply = (await chrome.runtime.sendMessage({ type: 'armClipboardClear', hash })) as
        { ok?: boolean; value?: { clearsInSeconds?: number } } | undefined;
      if (reply?.ok && typeof reply.value?.clearsInSeconds === 'number') {
        clearsInSeconds = reply.value.clearsInSeconds;
      }
    } catch {
      // Clearing is best effort; copying already succeeded.
    }
    env.toast(copiedToast(kind, clearsInSeconds));
  },
  get supportsShowEntry() {
    return !!session?.features?.some(feature => feature === 'showEntry' || feature === 'show-entry');
  },
  forThisSite(entry) {
    return !!home && [...home.forSite, ...(home.otherAccounts ?? [])].some(item => item.uuid === entry.uuid);
  },
  async openAndFill(entry) {
    try {
      const result = await request('openAndFill', { uuid: entry.uuid });
      if (result.opened) window.close();
      else env.toast(t('openFailed'), true);
    } catch {
      env.toast(t('openFailed'), true);
    }
  },
  async fillEntry(entry, kind) {
    // A login for another site is not filled here: its own site opens and signs in.
    if (kind === 'login' && !env.forThisSite(entry)) {
      await env.openAndFill(entry);
      return;
    }
    try {
      const result = await request('fillTab', { tabId, uuid: entry.uuid, kind });
      if (result.filled) window.close();
      else env.toast(t('fillError'), true);
    } catch {
      env.toast(t('fillError'), true);
    }
  },
  async fillGenerated(password) {
    try {
      const result = await request('fillGenerated', { tabId, password });
      if (result.filled) window.close();
      else env.toast(t('fillError'), true);
    } catch {
      env.toast(t('fillError'), true);
    }
  },
  openDetail(entry) {
    detailEntry = entry;
    render();
  },
  closeDetail() {
    detailCleanup?.();
    detailCleanup = undefined;
    renderedDetailUuid = undefined;
    detailEntry = null;
    detailEl.hidden = true;
    render();
    searchInput.focus();
  },
  async refreshSession() {
    session = await request('getSession', {});
    await afterSessionChange();
  },
  async connect() {
    session = await request('connect', {});
    await afterSessionChange();
  },
  async unlock() {
    session = await request('unlock', {});
    await afterSessionChange();
  },
  persistGenerator(options) {
    if (settings) settings = { ...settings, generator: options };
    clearTimeout(persistTimer);
    persistTimer = setTimeout(() => {
      void request('setSettings', { patch: { generator: options } })
        .then(updated => {
          settings = updated;
        })
        .catch(() => {});
    }, 250);
  },
};

/** "Password copied · clears in 30 s": the toast names what was copied. */
function copiedToast(kind: 'password' | 'username' | 'code' | 'notes', clearsInSeconds: number): string {
  const key = ({ password: 'passwordCopied', username: 'usernameCopied', code: 'codeCopied', notes: 'notesCopied' } as const)[kind];
  return clearsInSeconds > 0 ? t(`${key}Clears`, { seconds: clearsInSeconds }) : t(key);
}

/** Rows-shaped placeholders while the first answer from Qafl is on its way. */
function loadingSkeleton(): HTMLElement {
  const rows = el('div', 'skeleton-rows');
  rows.setAttribute('role', 'status');
  rows.setAttribute('aria-busy', 'true');
  rows.setAttribute('aria-label', t('loading'));
  for (let i = 0; i < 3; i++) {
    rows.append(el('div', 'skeleton-row', el('span', 'skeleton-tile'),
      el('span', 'skeleton-lines', el('span', 'skeleton-line'), el('span', 'skeleton-line short'))));
  }
  return rows;
}

function clearMounted(): void {
  mounted?.destroy();
  mounted = undefined;
}

function updateSelection(nextIndex: number, scroll = false): void {
  selected = clampIndex(nextIndex, flatRows().length);
  mounted?.setSelected(selected);
  if (scroll) mounted?.ensureVisible(selected);
  const active = flatRows()[selected];
  searchInput.setAttribute('aria-activedescendant', active ? `popup-row-${selected}` : '');
}

function hasTextSelection(target: HTMLElement | null): boolean {
  if (target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement) {
    return target.selectionStart !== null && target.selectionEnd !== null
      && target.selectionStart !== target.selectionEnd;
  }
  return !!window.getSelection()?.toString();
}

function isUnlocked(): boolean {
  return session?.connection.kind === 'unlocked';
}

async function afterSessionChange(): Promise<void> {
  clearMounted();
  detailCleanup?.();
  detailCleanup = undefined;
  renderedDetailUuid = undefined;
  detailEntry = null;
  detailEl.hidden = true;
  showSave = false;
  results = [];
  selected = 0;
  if (isUnlocked()) {
    await refreshHome();
  } else {
    home = null;
  }
  render();
  focusDefault();
}

async function refreshHome(): Promise<void> {
  try {
    home = await request('popupHome', { tabId });
    homeError = false;
  } catch {
    homeError = true;
  }
}

function flatRows(): EntrySummary[] {
  if (query.trim()) return session?.protocol === 1 ? [] : results;
  if (!home) return [];
  return [
    ...home.forSite,
    ...(home.otherAccounts ?? []).slice(0, 5),
    ...home.favorites.slice(0, 5),
    ...home.recent.slice(0, 5),
  ];
}

function updateStatus(): void {
  if (!session) {
    // Not known yet (the popup paints before Qafl answers): claim no state.
    delete statusEl.dataset.status;
    statusEl.removeAttribute('title');
    statusEl.setAttribute('aria-label', t('loading'));
    searchInput.disabled = true;
    return;
  }
  const kind = session.connection.kind;
  const label =
    kind === 'unlocked'
      ? t('statusUnlocked')
      : kind === 'locked'
        ? t('statusLocked')
        : kind === 'unassociated'
          ? t('statusUnassociated')
          : t('statusDisconnected');
  statusEl.dataset.status = kind;
  statusEl.title = label;
  statusEl.setAttribute('aria-label', label);
  searchInput.disabled = !isUnlocked();
  // The open vault's name (the first database), and a lock button while it is open.
  const databases = session?.connection.kind === 'unlocked' ? session.connection.databases : [];
  if (vaultNameEl) {
    vaultNameEl.textContent = databases[0] ?? 'Qafl';
    vaultNameEl.title = databases.join(', ');
  }
  if (lockButton) lockButton.hidden = !isUnlocked();
  if (newItemButton) newItemButton.disabled = !isUnlocked();
}

function updateHints(): void {
  hintsEl.hidden = !(currentTab === 'vault' && !detailEntry && document.activeElement === searchInput);
}

function focusDefault(): void {
  if (currentTab !== 'vault') return;
  if (isUnlocked()) searchInput.focus();
  else document.querySelector<HTMLElement>('#state-action')?.focus();
}

function render(): void {
  applySystemTheme(document.documentElement);
  updateStatus();
  vaultTab.setAttribute('aria-selected', String(currentTab === 'vault'));
  generatorTab.setAttribute('aria-selected', String(currentTab === 'generator'));
  settingsTab.setAttribute('aria-selected', 'false');
  vaultTab.classList.toggle('active', currentTab === 'vault');
  generatorTab.classList.toggle('active', currentTab === 'generator');

  if (searchRow) searchRow.hidden = currentTab === 'generator';
  if (currentTab === 'generator') {
    clearMounted();
    detailCleanup?.();
    detailCleanup = undefined;
    detailEl.hidden = true;
    listEl.hidden = false;
    if (!generatorRendered) {
      generatorRendered = true;
      renderGenerator(listEl, env, settings?.generator ?? DEFAULT_GENERATOR);
    }
    updateHints();
    return;
  }

  listEl.hidden = false;
  if (detailEntry) {
    clearMounted();
    listEl.hidden = true;
    detailEl.hidden = false;
    detailEl.className = rtl ? 'detail detail-rtl' : 'detail';
    detailEl.setAttribute('role', 'dialog');
    detailEl.setAttribute('aria-label', detailEntry.title || detailEntry.username);
    if (renderedDetailUuid !== detailEntry.uuid) {
      detailCleanup?.();
      renderedDetailUuid = detailEntry.uuid;
      detailCleanup = renderDetail(detailEl, detailEntry, env);
    }
    updateHints();
    return;
  }
  detailCleanup?.();
  detailCleanup = undefined;
  renderedDetailUuid = undefined;
  detailEl.hidden = true;

  clearMounted();
  listEl.removeAttribute('role');
  listEl.removeAttribute('aria-label');
  listEl.replaceChildren();

  if (!session) {
    listEl.append(loadingSkeleton());
    updateHints();
    return;
  }

  const card = versionCard(session, env);

  if (!isUnlocked()) {
    const wrap = el('div', 'state-host');
    renderState(wrap, session, env);
    listEl.append(wrap);
    if (card) listEl.prepend(card);
    updateHints();
    return;
  }

  if (showSave) {
    renderSaveForm(listEl, env, saveData, {
      onInput: data => {
        saveData = data;
      },
      onSubmit: async data => {
        saveData = data;
        try {
          await request('saveLogin', {
            draft: { site: data.site, url: data.url, username: data.username, password: data.password },
            title: data.title,
          });
          showSave = false;
          env.toast(t('loginSaved'));
          await refreshHome();
          selected = clampIndex(selected, flatRows().length);
          render();
          searchInput.focus();
        } catch {
          env.toast(t('saveError'), true);
        }
      },
      onCancel: () => {
        showSave = false;
        render();
        searchInput.focus();
      },
    });
    if (card) listEl.prepend(card);
    updateHints();
    return;
  }

  selected = clampIndex(selected, flatRows().length);
  if (query.trim()) {
    if (session.protocol === 1) {
      listEl.append(el('div', 'protocol1-notice', t('protocol1Search')));
    } else {
      mounted = renderResults(listEl, bodyEl, results, selected, env, {
        onSelect: index => {
          updateSelection(index);
          searchInput.focus();
        },
        onOpen: entry => env.openDetail(entry),
      });
    }
  } else if (home) {
    mounted = renderHome(listEl, bodyEl, home, selected, env, {
      onSelect: index => {
        updateSelection(index);
        searchInput.focus();
      },
      onOpen: entry => env.openDetail(entry),
      onSaveLogin: () => {
        const site = home?.site ?? domainOf(tabUrl);
        saveData = { site, url: tabUrl, title: site, username: '', password: '' };
        showSave = true;
        render();
      },
      onReportSite: () => void reportSite(),
      siteOptions: () => siteOptions(),
      onSiteOption: (option, on) => void setSiteOption(option, on),
    });
  } else {
    listEl.append(homeError ? el('div', 'state-card', el('p', 'state-loading', t('loadError'))) : loadingSkeleton());
  }

  if (card) listEl.prepend(card);
  const rows = flatRows();
  const active = rows[selected];
  searchInput.setAttribute('aria-activedescendant', active ? `popup-row-${selected}` : '');
  tickRowRings(document);
  updateHints();
  if (!firstRowsMarked && rows.length > 0) {
    firstRowsMarked = true;
    try {
      performance.mark('qafl:popup-first-rows');
      performance.measure('qafl:popup-open-to-rows', 'qafl:popup-boot-start', 'qafl:popup-first-rows');
    } catch {}
  }
}

function switchTab(tab: 'vault' | 'generator'): void {
  currentTab = tab;
  if (tab === 'vault') generatorRendered = false;
  render();
  if (tab === 'vault') focusDefault();
  else document.querySelector<HTMLElement>('#gen-copy')?.focus();
}

async function runSearch(needle: string): Promise<void> {
  const mine = ++searchSequence;
  if (session?.protocol === 1) return;
  try {
    const found = await request('search', { query: needle, limit: 50 });
    if (mine !== searchSequence || query.trim() !== needle) return;
    results = found;
    selected = 0;
    render();
  } catch {
    if (mine === searchSequence) env.toast(t('searchError'), true);
  }
}

function onSearchInput(): void {
  query = searchInput.value;
  if (currentTab !== 'vault') {
    currentTab = 'vault';
    generatorRendered = false;
  }
  clearTimeout(searchTimer);
  const needle = query.trim();
  if (!needle) {
    results = [];
    selected = 0;
    render();
    return;
  }
  selected = 0;
  render();
  searchTimer = setTimeout(() => void runSearch(needle), 60);
}

function copySelected(field: 'username' | 'password' | 'totp'): void {
  const entry = detailEntry ?? flatRows()[selected];
  if (!entry) return;
  if (field === 'totp' && !entry.hasTotp) return;
  void env.copyField(entry, field).catch(() => env.toast(t('copyError'), true));
}

document.addEventListener('keydown', (event: KeyboardEvent) => {
  const target = event.target instanceof HTMLElement ? event.target : null;
  const inField = !!target?.closest('input, textarea, select');
  const ctrl = event.ctrlKey && !event.metaKey && !event.altKey;

  if (detailEntry) {
    const backKey = rtl ? 'ArrowRight' : 'ArrowLeft';
    if (event.key === 'Escape' || event.key === backKey) {
      event.preventDefault();
      env.closeDetail();
      return;
    }
    if (ctrl) {
      const key = event.key.toLowerCase();
      if (key === 'c') {
        if (hasTextSelection(target)) return;
        event.preventDefault();
        copySelected('password');
      }
      else if (key === 'b') { event.preventDefault(); copySelected('username'); }
      else if (key === 't') { event.preventDefault(); copySelected('totp'); }
    }
    return;
  }

  if (event.key === '/' && !inField && !event.ctrlKey && !event.metaKey && !event.altKey) {
    event.preventDefault();
    if (currentTab !== 'vault') switchTab('vault');
    else searchInput.focus();
    return;
  }

  if (event.key === 'Escape') {
    if (currentTab !== 'vault') {
      window.close();
      return;
    }
    event.preventDefault();
    if (showSave) {
      showSave = false;
      render();
      searchInput.focus();
      return;
    }
    if (query) {
      query = '';
      searchInput.value = '';
      searchSequence++;
      clearTimeout(searchTimer);
      results = [];
      selected = 0;
      render();
      searchInput.focus();
      return;
    }
    window.close();
    return;
  }

  if (currentTab !== 'vault') return;
  if (showSave) {
    if (event.key === 'Enter' && target?.closest('form')) {
      event.preventDefault();
      document.querySelector<HTMLButtonElement>('#save-submit')?.click();
    }
    return;
  }
  if (!isUnlocked()) return;

  const rows = flatRows();
  const entry = rows[selected];

  if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
    if (!rows.length) return;
    event.preventDefault();
    updateSelection(moveIndex(selected, rows.length, event.key === 'ArrowDown' ? 1 : -1), true);
    searchInput.focus();
    return;
  }

  if (ctrl) {
    const key = event.key.toLowerCase();
    if (key === 'c') {
      if (hasTextSelection(target)) return;
      event.preventDefault();
      copySelected('password');
      return;
    }
    if (key === 'b') { event.preventDefault(); copySelected('username'); return; }
    if (key === 't') { event.preventDefault(); copySelected('totp'); return; }
  }

  if (event.key === 'Enter') {
    if (target?.closest('button, summary, label, input[type="checkbox"]')) return;
    if (entry) {
      event.preventDefault();
      // Shift+Enter always opens the item's site in a new tab.
      if (event.shiftKey) void env.openAndFill(entry);
      else void env.fillEntry(entry, 'login');
    }
    return;
  }

  const openKey = rtl ? 'ArrowLeft' : 'ArrowRight';
  const spaceOpens =
    event.key === ' ' &&
    (target === searchInput ? !query.trim() : !target?.closest('button, a, input, textarea, select, summary, label'));
  if (event.key === openKey || spaceOpens) {
    if (entry) {
      event.preventDefault();
      env.openDetail(entry);
    }
  }
});

const SITE_LISTS: Record<SiteOption, 'fieldIconOffSites' | 'neverSaveSites' | 'autoSignInOffSites'> = {
  fieldIcon: 'fieldIconOffSites',
  offerToSave: 'neverSaveSites',
  autoSignIn: 'autoSignInOffSites',
};
const GLOBAL_SWITCH: Record<SiteOption, 'fieldIcon' | 'offerToSave' | 'autoSignIn'> = {
  fieldIcon: 'fieldIcon',
  offerToSave: 'offerToSave',
  autoSignIn: 'autoSignIn',
};

/** The names a site goes by in the Settings lists: its site and its host. */
function siteNames(): string[] {
  const names = new Set<string>();
  if (home?.site) names.add(home.site);
  try {
    const host = new URL(tabUrl).hostname.replace(/^www\./, '');
    if (host) names.add(host);
  } catch {
    // No page in the tab: the site name alone.
  }
  return [...names];
}

function siteOptions(): SiteOptions | undefined {
  if (!settings || !home?.site) return undefined;
  const current = settings;
  const names = siteNames();
  const options = ['fieldIcon', 'offerToSave', 'autoSignIn'] as const;
  const values = Object.fromEntries(options.map(option =>
    [option, !current[SITE_LISTS[option]].some(entry => names.includes(entry))])) as Record<SiteOption, boolean>;
  return { values, globallyOff: options.filter(option => !current[GLOBAL_SWITCH[option]]) };
}

/** Turn one of Qafl's behaviours on or off for this site only. */
async function setSiteOption(option: SiteOption, on: boolean): Promise<void> {
  if (!settings || !home?.site) return;
  const key = SITE_LISTS[option];
  const names = siteNames();
  const without = settings[key].filter(entry => !names.includes(entry));
  const next = on ? without : [...without, home.site];
  try {
    settings = await request('setSettings', { patch: { [key]: next } });
    env.toast(t('siteOptionSaved'));
  } catch {
    env.toast(t('settingError'), true);
    render();
  }
}

/**
 * "Report a problem on this site": copy a description of the page's sign-in
 * structure (no values) for the person to paste into a report. Nothing is sent.
 */
async function reportSite(): Promise<void> {
  try {
    const { text } = await request('siteReport', { tabId });
    await navigator.clipboard.writeText(text);
    env.toast(t('reportCopied'));
  } catch {
    env.toast(t('error'), true);
  }
}

async function updateActiveTab(): Promise<void> {
  try {
    const [tab] = (await chrome.tabs?.query({ active: true, lastFocusedWindow: true })) ?? [];
    if (tab) {
      tabId = tab.id ?? -1;
      tabUrl = tab.url ?? '';
    }
  } catch {
    // tabId stays -1; the background reports what it can.
  }
}

/** The popup's fixed labels, in the current language. */
function paintChrome(): void {
  applyLanguage(document, language);
  document.title = t('vault');
  searchInput.placeholder = t('searchPlaceholder');
  searchInput.setAttribute('aria-label', t('searchPlaceholder'));
  searchInput.setAttribute('role', 'combobox');
  searchInput.setAttribute('aria-autocomplete', 'list');
  searchInput.setAttribute('aria-expanded', 'true');
  searchInput.setAttribute('aria-controls', 'popup-list');
  vaultTab.textContent = t('vault');
  generatorTab.textContent = t('generator');
  settingsTab.replaceChildren(icon('settings', 16), el('span', '', t('settings')));
  if (newItemButton) newItemButton.replaceChildren(icon('plus', 16), el('span', '', t('newItem')));
  if (lockButton) {
    lockButton.replaceChildren(icon('lock', 16));
    lockButton.setAttribute('aria-label', t('lockVault'));
    lockButton.title = t('lockVault');
  }
  const chip = (key: string, label: string) =>
    el('span', 'hint-chip', el('kbd', '', key), ` ${label}`);
  hintsEl.replaceChildren(
    chip('↑↓', t('move')),
    chip('Enter', t('fill')),
    chip(rtl ? '←' : '→', t('details')),
    chip('Esc', t('clear')),
  );
}

async function consumePopupView(): Promise<'vault' | 'generator' | undefined> {
  try {
    const local = chrome.storage?.local;
    if (!local) return undefined;
    const data = await local.get('popupView');
    if (data?.popupView === 'generator') {
      void local.remove('popupView').catch(() => {});
      return 'generator';
    }
  } catch {
    // Storage unavailable; keep default tab.
  }
  return undefined;
}

async function boot(): Promise<void> {
  try { performance.mark('qafl:popup-boot-start'); } catch {}
  headerEl.querySelector('.header-bar')?.prepend(mark(20)) ?? headerEl.prepend(mark(20));
  paintChrome();
  // Paint the shell immediately on open; never hold a blank popup on IPC.
  if (currentTab === 'vault') render();
  watchLanguage(next => {
    setLanguage(next);
    paintChrome();
    generatorRendered = false;
    renderedDetailUuid = undefined;
    render();
  }, language);

  // Fire all independent queries in parallel (one settings fetch, zero waterfall).
  const tabPromise = updateActiveTab();
  const sessionPromise = request('getSession', {});
  const settingsPromise = request('getSettings', {});
  const viewPromise = consumePopupView();

  let homeRendered = false;
  const applySettings = settingsPromise.then(loaded => {
    settings = loaded;
    const nextLanguage = resolveLanguage(loaded.language);
    const languageChanged = nextLanguage !== language;
    if (languageChanged) {
      setLanguage(nextLanguage);
      paintChrome();
      generatorRendered = false;
      renderedDetailUuid = undefined;
    }
    if (homeRendered && (languageChanged || currentTab === 'vault' || currentTab === 'generator')) {
      if (currentTab === 'generator') generatorRendered = false;
      render();
    }
  }).catch(() => {});

  const [, sessionResult, viewResult] = await Promise.allSettled([
    tabPromise,
    sessionPromise,
    viewPromise,
  ]);
  if (viewResult.status === 'fulfilled' && viewResult.value === 'generator') {
    currentTab = 'generator';
  }
  if (sessionResult.status === 'fulfilled') session = sessionResult.value;
  if (currentTab === 'generator') {
    await applySettings;
    homeRendered = true;
    render();
    document.querySelector<HTMLElement>('#gen-copy')?.focus();
    return;
  }
  if (isUnlocked()) await refreshHome();
  homeRendered = true;
  render();
  focusDefault();
  void applySettings;
}

searchInput.addEventListener('input', onSearchInput);
searchInput.addEventListener('focus', updateHints);
searchInput.addEventListener('blur', updateHints);
vaultTab.addEventListener('click', () => switchTab('vault'));
generatorTab.addEventListener('click', () => switchTab('generator'));
newItemButton?.addEventListener('click', () => {
  if (!isUnlocked()) return;
  currentTab = 'vault';
  detailEntry = null;
  const site = home?.site ?? domainOf(tabUrl);
  saveData = { site, url: tabUrl, title: site, username: '', password: '' };
  showSave = true;
  render();
  document.querySelector<HTMLElement>('#save-username, .save-form input')?.focus();
});
lockButton?.addEventListener('click', async () => {
  try {
    session = await request('lock', {});
    await afterSessionChange();
    env.toast(t('vaultLocked'));
  } catch {
    env.toast(t('lockError'), true);
  }
});
settingsTab.addEventListener('click', () => {
  if (typeof chrome.runtime?.openOptionsPage === 'function') void chrome.runtime.openOptionsPage();
  else void chrome.tabs?.create({ url: chrome.runtime.getURL('options.html') });
});
matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', () =>
  applySystemTheme(document.documentElement),
);
setInterval(() => tickRowRings(document), 1000);
chrome.runtime.onMessage.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged') return;
  session = message.session;
  void afterSessionChange();
});
chrome.tabs?.onActivated?.addListener(() => {
  void updateActiveTab().then(async () => {
    if (isUnlocked()) {
      await refreshHome();
      selected = 0;
      render();
    }
  });
});
chrome.tabs?.onUpdated?.addListener((id, change) => {
  if (id === tabId && change?.url) {
    tabUrl = change.url;
    if (isUnlocked()) {
      void refreshHome().then(() => {
        selected = 0;
        render();
      });
    }
  }
});

void boot();
