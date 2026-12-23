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
import { clipboardDigest } from '../shared/clipboard';
import { applyLanguage, resolveLanguage, watchLanguage, type UiLanguage } from '../shared/language';
import { renderDetail, renderEmptyDetail } from './detail';
import { renderGenerator } from './generator';
import {
  homeBuckets,
  renderHome,
  renderSaveForm,
  type SaveFormData,
  type SiteOption,
  type SiteOptions,
} from './home';
import {
  applySystemTheme,
  clampIndex,
  displayHost,
  el,
  icon,
  mark,
  moveIndex,
  wirePopoverMenu,
  type PopupEnv,
} from './kit';
import { renderResults, type MountedRows } from './results';
import { renderState, versionCard } from './states';
import { makeTranslator } from './strings';

const SKELETON_DELAY_MS = 150;
const SEARCH_DEBOUNCE_MS = 60;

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

const shellEl = document.querySelector<HTMLElement>('#popup-shell')!;
const markEl = document.querySelector<HTMLElement>('#popup-mark')!;
const searchIconEl = document.querySelector<HTMLElement>('#search-icon')!;
const searchInput = document.querySelector<HTMLInputElement>('#popup-search')!;
const searchKbd = document.querySelector<HTMLElement>('#search-kbd')!;
const searchClear = document.querySelector<HTMLButtonElement>('#search-clear')!;
const generatorBtn = document.querySelector<HTMLButtonElement>('#open-generator')!;
const newItemBtn = document.querySelector<HTMLButtonElement>('#new-item')!;
const headerMenuBtn = document.querySelector<HTMLButtonElement>('#header-menu-btn')!;
const headerMenuEl = document.querySelector<HTMLElement>('#header-menu')!;
const noticeEl = document.querySelector<HTMLElement>('#popup-notice')!;
const listPaneEl = document.querySelector<HTMLElement>('#popup-list-pane')!;
const listEl = document.querySelector<HTMLElement>('#popup-list')!;
const detailEl = document.querySelector<HTMLElement>('#popup-detail')!;
const stateEl = document.querySelector<HTMLElement>('#popup-state')!;
const toastEl = document.querySelector<HTMLElement>('#popup-toast')!;

let language: UiLanguage = resolveLanguage('auto');
let t = makeTranslator(language);
let rtl = language === 'ar';

function setLanguage(next: UiLanguage): void {
  language = next;
  t = makeTranslator(language);
  rtl = language === 'ar';
}

type RightMode = 'detail' | 'generator' | 'save';

let session: SessionState | null = null;
let settings: Settings | null = null;
let tabId = -1;
let tabUrl = '';
let home: PopupHome | null = null;
let homeError = false;
let loadingComplete = false;
let showSkeletons = false;
let skeletonTimer: ReturnType<typeof setTimeout> | undefined;

let rightMode: RightMode = location.hash === '#generator' ? 'generator' : 'detail';
let query = '';
let results: EntrySummary[] = [];
let searching = false;
/** Enter pressed before the results of what was typed arrived; they run it. */
let pendingEnter: 'fill' | 'open' | undefined;
let saving = false;
let selected = 0;

let mounted: MountedRows | undefined;
let detailCleanup: (() => void) | undefined;
let stateCleanup: (() => void) | undefined;
let renderedRightKey: string | undefined;
let renderedStateKey: string | undefined;
let saveData: SaveFormData = { site: '', url: '', title: '', username: '', password: '' };
let firstRowsMarked = false;

let searchTimer: ReturnType<typeof setTimeout> | undefined;
let searchSequence = 0;
let toastTimer: ReturnType<typeof setTimeout> | undefined;
let persistTimer: ReturnType<typeof setTimeout> | undefined;

function copiedToast(clearsInSeconds: number): string {
  return clearsInSeconds > 0 ? t('copiedClears', { seconds: clearsInSeconds }) : t('copied');
}

const env: PopupEnv = {
  t: (key, values) => t(key, values),
  get language() {
    return language;
  },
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
    env.toast(copiedToast(result.clearsInSeconds));
  },
  async copyText(value) {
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
    env.toast(copiedToast(clearsInSeconds));
  },
  async copyPlainText(value, toastMessage) {
    try {
      await navigator.clipboard.writeText(value);
      env.toast(toastMessage);
    } catch {
      env.toast(t('copyError'), true);
    }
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
  async openInQafl(uuid) {
    if (uuid) {
      try {
        await request('openInQafl', { uuid });
        return;
      } catch {
        env.toast(t('openInQaflError'), true);
        return;
      }
    }
    const active = selectedEntry();
    if (active) {
      try {
        await request('openInQafl', { uuid: active.uuid });
        return;
      } catch {
        // Fall back to bringing the desktop window forward when showEntry is unavailable.
      }
    }
    try {
      await request('unlock', {});
    } catch {
      env.toast(t('openInQaflError'), true);
    }
  },
  openOptions() {
    if (typeof chrome.runtime?.openOptionsPage === 'function') void chrome.runtime.openOptionsPage();
    else void chrome.tabs?.create({ url: chrome.runtime.getURL('options.html') });
  },
  openSaveForm(prefill) {
    if (!isUnlocked()) return;
    const site = prefill?.site ?? home?.site ?? displayHost(tabUrl);
    const url = prefill?.url ?? tabUrl;
    const title = prefill?.title ?? site;
    saveData = { site, url, title, username: '', password: '' };
    rightMode = 'save';
    renderedRightKey = undefined;
    renderRightPane();
    updateHeaderChrome();
  },
  closeRightPane() {
    rightMode = 'detail';
    renderedRightKey = undefined;
    renderRightPane();
    updateHeaderChrome();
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
  async lock() {
    try {
      session = await request('lock', {});
      await afterSessionChange();
      env.toast(t('vaultLocked'));
    } catch {
      env.toast(t('lockError'), true);
    }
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

const headerMenu = wirePopoverMenu(headerMenuBtn, headerMenuEl);

function refreshHeaderMenuItems(): void {
  headerMenu.setItems([
    {
      id: 'menu-open-qafl',
      label: t('openQafl'),
      icon: 'external',
      onSelect: () => void env.openInQafl(),
    },
    {
      id: 'menu-settings',
      label: t('settings'),
      icon: 'settings',
      onSelect: () => env.openOptions(),
    },
    {
      id: 'menu-lock-qafl',
      label: t('lockQafl'),
      icon: 'lock',
      disabled: !isUnlocked(),
      onSelect: () => void env.lock(),
    },
  ]);
}

function isUnlocked(): boolean {
  return session?.connection.kind === 'unlocked';
}

function flatRows(): EntrySummary[] {
  if (query.trim()) return session?.protocol === 1 ? [] : results;
  if (!home) return [];
  return homeBuckets(home).flat;
}

function selectedEntry(): EntrySummary | undefined {
  const rows = flatRows();
  if (!rows.length) return undefined;
  return rows[clampIndex(selected, rows.length)];
}

function clearMounted(): void {
  mounted?.destroy();
  mounted = undefined;
}

function clearDetail(): void {
  detailCleanup?.();
  detailCleanup = undefined;
  renderedRightKey = undefined;
}

function clearState(): void {
  stateCleanup?.();
  stateCleanup = undefined;
  renderedStateKey = undefined;
}

function listSkeleton(): HTMLElement {
  const rows = el('div', 'skeleton-rows');
  rows.setAttribute('role', 'status');
  rows.setAttribute('aria-busy', 'true');
  rows.setAttribute('aria-label', t('loading'));
  for (let i = 0; i < 4; i++) {
    rows.append(
      el(
        'div',
        'skeleton-row',
        el('span', 'skeleton-tile'),
        el('span', 'skeleton-lines', el('span', 'skeleton-line'), el('span', 'skeleton-line short')),
      ),
    );
  }
  return rows;
}

function detailSkeleton(): HTMLElement {
  return el(
    'div',
    'skeleton-detail',
    el('div', 'skeleton-hero', el('span', 'skeleton-tile lg'), el('span', 'skeleton-lines', el('span', 'skeleton-line'), el('span', 'skeleton-line short'))),
    el('div', 'skeleton-card', el('span', 'skeleton-line'), el('span', 'skeleton-line short'), el('span', 'skeleton-line')),
  );
}

function updateSearchAffordances(): void {
  const hasText = searchInput.value.length > 0;
  searchKbd.hidden = hasText;
  searchClear.hidden = !hasText;
}

function updateHeaderChrome(): void {
  const unlocked = isUnlocked();
  searchInput.disabled = !unlocked;
  newItemBtn.disabled = !unlocked;
  generatorBtn.setAttribute('aria-pressed', String(rightMode === 'generator'));
  generatorBtn.classList.toggle('active', rightMode === 'generator');
  refreshHeaderMenuItems();
}

function updateSelection(nextIndex: number, scroll = false, focusRow = false): void {
  const rows = flatRows();
  selected = clampIndex(nextIndex, rows.length);
  mounted?.setSelected(selected);
  if (scroll) mounted?.ensureVisible(selected);
  const active = rows[selected];
  searchInput.setAttribute('aria-activedescendant', active ? `popup-row-${selected}` : '');
  if (focusRow && active) {
    listEl.querySelector<HTMLElement>(`#popup-row-${selected}`)?.focus();
  }
  renderRightPane();
}

function renderRightPane(): void {
  if (!loadingComplete && !session) {
    if (rightMode === 'generator') {
      // Wait for settings to avoid rendering twice with wrong defaults.
      return;
    }
    clearDetail();
    if (showSkeletons) {
      detailEl.className = 'pane-surface';
      detailEl.replaceChildren(detailSkeleton());
    } else {
      detailEl.replaceChildren();
    }
    return;
  }

  if (rightMode === 'generator') {
    const key = `generator:${language}`;
    if (renderedRightKey === key) return;
    clearDetail();
    renderedRightKey = key;
    detailCleanup = renderGenerator(detailEl, env, settings?.generator ?? DEFAULT_GENERATOR);
    return;
  }

  if (rightMode === 'save') {
    const key = `save:${saveData.site}:${saveData.url}:${saveData.title}:${language}`;
    if (renderedRightKey === key) return;
    clearDetail();
    renderedRightKey = key;
    renderSaveForm(detailEl, env, saveData, {
      generatorDefaults: () => settings?.generator ?? DEFAULT_GENERATOR,
      onInput: data => {
        saveData = data;
      },
      onSubmit: async data => {
        saveData = data;
        // A second press while the first is on its way would save it twice.
        if (saving) return;
        saving = true;
        try {
          const { saved } = await request('saveLogin', {
            draft: { site: data.site, url: data.url, username: data.username, password: data.password },
            title: data.title,
          });
          // Refused, or the desktop could not write it: keep what was typed.
          if (!saved) throw new Error('Save refused');
          rightMode = 'detail';
          renderedRightKey = undefined;
          query = '';
          searchInput.value = '';
          results = [];
          searching = false;
          updateSearchAffordances();
          env.toast(t('loginSaved'));
          await refreshHome();
          selected = clampIndex(selected, flatRows().length);
          render();
          searchInput.focus();
        } catch {
          env.toast(t('saveError'), true);
        } finally {
          saving = false;
        }
      },
      onCancel: () => {
        env.closeRightPane();
      },
    });
    return;
  }

  if (!home && !homeError && !query.trim()) {
    clearDetail();
    if (showSkeletons) {
      detailEl.className = 'pane-surface';
      detailEl.replaceChildren(detailSkeleton());
    } else {
      detailEl.replaceChildren();
    }
    return;
  }

  const entry = selectedEntry();
  if (!entry) {
    clearDetail();
    renderedRightKey = `empty:${language}`;
    renderEmptyDetail(detailEl, env);
    return;
  }

  const key = `detail:${entry.uuid}:${env.forThisSite(entry)}:${language}`;
  if (renderedRightKey === key) return;
  clearDetail();
  renderedRightKey = key;
  detailCleanup = renderDetail(detailEl, entry, env);
}

function render(): void {
  applySystemTheme(document.documentElement);
  updateSearchAffordances();

  // Standalone generator shortcut works even if the vault is locked/disconnected.
  const lockedNonGenerator = !!session && !isUnlocked() && rightMode !== 'generator';

  if (lockedNonGenerator && session) {
    document.body.dataset.state = session.connection.kind;
    headerMenu.close(false);
    clearMounted();
    clearDetail();
    shellEl.hidden = true;
    stateEl.hidden = false;
    const stateKey = `${session.connection.kind}:${session.connection.kind === 'unassociated' ? session.connection.databaseName ?? '' : ''}:${language}`;
    if (renderedStateKey !== stateKey) {
      clearState();
      renderedStateKey = stateKey;
      stateCleanup = renderState(stateEl, session, env, {
        onSession: async next => {
          session = next;
          await afterSessionChange();
        },
      });
    }
    return;
  }

  clearState();
  stateEl.hidden = true;
  shellEl.hidden = false;
  document.body.dataset.state = session ? session.connection.kind : 'loading';
  updateHeaderChrome();

  const card = session ? versionCard(session, env) : null;
  if (card) {
    noticeEl.hidden = false;
    noticeEl.replaceChildren(card);
  } else {
    noticeEl.hidden = true;
    noticeEl.replaceChildren();
  }

  clearMounted();
  listEl.removeAttribute('role');
  listEl.removeAttribute('aria-label');
  listEl.replaceChildren();

  if (!session) {
    if (showSkeletons) listEl.append(listSkeleton());
    renderRightPane();
    return;
  }

  if (!isUnlocked()) {
    // Opened via generator shortcut while vault is locked/disconnected.
    listEl.append(el('div', 'no-results', el('p', 'no-results-text', t(session.connection.kind === 'locked' ? 'lockedBody' : 'notRunningBody'))));
    renderRightPane();
    return;
  }

  selected = clampIndex(selected, flatRows().length);

  if (query.trim()) {
    if (session.protocol === 1) {
      listEl.append(el('div', 'protocol1-notice', t('protocol1Search')));
    } else if (!searching || results.length > 0) {
      mounted = renderResults(
        listEl,
        listPaneEl,
        results,
        selected,
        env,
        {
          onSelect: index => {
            if (rightMode !== 'detail') {
              rightMode = 'detail';
              renderedRightKey = undefined;
              updateHeaderChrome();
            }
            updateSelection(index);
          },
          onActivate: entry => void env.fillEntry(entry, 'login'),
          onCreateQuery: needle => env.openSaveForm({ title: needle }),
        },
        query,
      );
    }
  } else if (home) {
    mounted = renderHome(listEl, listPaneEl, home, selected, env, {
      onSelect: index => {
        if (rightMode !== 'detail') {
          rightMode = 'detail';
          renderedRightKey = undefined;
          updateHeaderChrome();
        }
        updateSelection(index);
      },
      onActivate: entry => void env.fillEntry(entry, 'login'),
      onSaveLogin: () => env.openSaveForm(),
      onReportSite: () => void reportSite(),
      siteOptions: () => siteOptions(),
      onSiteOption: (option, on) => void setSiteOption(option, on),
    });
  } else if (homeError) {
    listEl.append(el('div', 'no-results', el('p', 'no-results-text', t('loadError'))));
  } else if (showSkeletons) {
    listEl.append(listSkeleton());
  }

  const rows = flatRows();
  const active = rows[selected];
  searchInput.setAttribute('aria-activedescendant', active ? `popup-row-${selected}` : '');
  renderRightPane();

  if (!firstRowsMarked && rows.length > 0) {
    firstRowsMarked = true;
    try {
      performance.mark('qafl:popup-first-rows');
      performance.measure('qafl:popup-open-to-rows', 'qafl:popup-boot-start', 'qafl:popup-first-rows');
    } catch {}
  }
}

function focusDefault(): void {
  if (rightMode === 'generator') {
    document.querySelector<HTMLElement>('#gen-copy')?.focus();
    return;
  }
  if (isUnlocked()) searchInput.focus();
  else document.querySelector<HTMLElement>('#state-action')?.focus();
}

async function refreshHome(): Promise<void> {
  try {
    home = await request('popupHome', { tabId });
    homeError = false;
  } catch {
    homeError = true;
  }
}

async function afterSessionChange(): Promise<void> {
  loadingComplete = true;
  if (skeletonTimer !== undefined) {
    clearTimeout(skeletonTimer);
    skeletonTimer = undefined;
  }
  showSkeletons = false;
  // The save form outlives a lock: what was typed is there again after unlocking.
  const focusedInForm = document.activeElement?.closest('#save-form') ? document.activeElement.id : '';
  clearMounted();
  clearDetail();
  clearState();
  clearTimeout(searchTimer);
  searchSequence++;
  pendingEnter = undefined;
  results = [];
  // A search still in the box is asked again, not answered with "No items match".
  const needle = isUnlocked() && session?.protocol !== 1 ? query.trim() : '';
  searching = !!needle;
  selected = 0;
  if (isUnlocked()) {
    await refreshHome();
  } else {
    home = null;
  }
  render();
  if (needle && query.trim() === needle) void runSearch(needle);
  if (rightMode === 'save' && isUnlocked()) document.getElementById(focusedInForm || 'save-username')?.focus();
  else focusDefault();
}

function activateEntry(entry: EntrySummary, openPage: boolean): void {
  if (openPage) void env.openAndFill(entry);
  else void env.fillEntry(entry, 'login');
}

async function runSearch(needle: string): Promise<void> {
  const mine = ++searchSequence;
  if (session?.protocol === 1) {
    searching = false;
    render();
    return;
  }
  try {
    const found = await request('search', { query: needle, limit: 50 });
    if (mine !== searchSequence || query.trim() !== needle) return;
    results = found;
    searching = false;
    selected = 0;
    renderedRightKey = undefined;
    render();
    const enter = pendingEnter;
    pendingEnter = undefined;
    if (enter && results[0]) activateEntry(results[0], enter === 'open');
  } catch {
    if (mine === searchSequence) {
      searching = false;
      pendingEnter = undefined;
      env.toast(t('searchError'), true);
      render();
    }
  }
}

function clearSearchQuery(): void {
  query = '';
  searchInput.value = '';
  searchSequence++;
  pendingEnter = undefined;
  clearTimeout(searchTimer);
  searching = false;
  results = [];
  selected = 0;
  renderedRightKey = undefined;
  updateSearchAffordances();
  render();
  searchInput.focus();
}

function onSearchInput(): void {
  query = searchInput.value;
  updateSearchAffordances();
  clearTimeout(searchTimer);
  pendingEnter = undefined;
  const needle = query.trim();
  if (!needle) {
    searchSequence++;
    searching = false;
    results = [];
    selected = 0;
    renderedRightKey = undefined;
    render();
    return;
  }
  if (rightMode !== 'detail') {
    rightMode = 'detail';
    renderedRightKey = undefined;
    updateHeaderChrome();
  }
  if (session?.protocol === 1) {
    searching = false;
    render();
    return;
  }
  searching = true;
  searchTimer = setTimeout(() => void runSearch(needle), SEARCH_DEBOUNCE_MS);
}

function hasTextSelection(target: HTMLElement | null): boolean {
  if (target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement) {
    return target.selectionStart !== null && target.selectionEnd !== null
      && target.selectionStart !== target.selectionEnd;
  }
  return !!window.getSelection()?.toString();
}

function copySelected(field: 'username' | 'password' | 'totp'): void {
  const entry = selectedEntry();
  if (!entry) return;
  if (field === 'totp' && !entry.hasTotp) return;
  void env.copyField(entry, field).catch(() => env.toast(t('copyError'), true));
}

document.addEventListener('keydown', (event: KeyboardEvent) => {
  const target = event.target instanceof HTMLElement ? event.target : null;
  const inEditable = !!target?.closest('input:not([type="checkbox"]):not([type="range"]), textarea, select');
  const inMenu = !!target?.closest('[role="menu"]');
  const mod = (event.ctrlKey || event.metaKey) && !event.altKey;

  if (inMenu) return;

  if (event.key === '/' && !inEditable && !event.ctrlKey && !event.metaKey && !event.altKey && isUnlocked()) {
    event.preventDefault();
    searchInput.focus();
    return;
  }

  if (event.key === 'Escape') {
    event.preventDefault();
    if ((rightMode === 'save' && isUnlocked()) || rightMode === 'generator') {
      env.closeRightPane();
      return;
    }
    if (query) {
      clearSearchQuery();
      return;
    }
    window.close();
    return;
  }

  if (!isUnlocked()) return;

  if (rightMode === 'save') {
    if (event.key === 'Enter' && target?.closest('#save-form') && !target.closest('button')) {
      event.preventDefault();
      document.querySelector<HTMLButtonElement>('#save-submit')?.click();
    }
    return;
  }

  const rows = flatRows();
  const entry = rows[selected];
  const inListOrSearch = target === searchInput || !!target?.closest('.row');

  if ((event.key === 'ArrowDown' || event.key === 'ArrowUp') && inListOrSearch) {
    if (!rows.length) return;
    event.preventDefault();
    if (rightMode !== 'detail') {
      rightMode = 'detail';
      renderedRightKey = undefined;
      updateHeaderChrome();
    }
    const nextIdx = moveIndex(selected, rows.length, event.key === 'ArrowDown' ? 1 : -1);
    updateSelection(nextIdx, true, target !== searchInput);
    return;
  }

  if (mod) {
    const key = event.key.toLowerCase();
    if (key === 'c') {
      if (hasTextSelection(target)) return;
      if (rightMode === 'detail' && entry) {
        event.preventDefault();
        copySelected('password');
      }
      return;
    }
    if (key === 'b' && rightMode === 'detail' && entry) {
      event.preventDefault();
      copySelected('username');
      return;
    }
    if (key === 't' && rightMode === 'detail' && entry) {
      event.preventDefault();
      copySelected('totp');
      return;
    }
  }

  if (event.key === 'Enter' && inListOrSearch) {
    if (target?.closest('button, a, summary, label, input[type="checkbox"]')) return;
    if (searching && target === searchInput) {
      // The rows still show the previous search: wait for this one's.
      event.preventDefault();
      pendingEnter = event.shiftKey ? 'open' : 'fill';
      return;
    }
    if (entry) {
      event.preventDefault();
      activateEntry(entry, event.shiftKey);
    }
    return;
  }

  const detailKey = rtl ? 'ArrowLeft' : 'ArrowRight';
  const listKey = rtl ? 'ArrowRight' : 'ArrowLeft';
  if (event.key === detailKey && inListOrSearch && rightMode === 'detail' && entry) {
    if (target === searchInput && searchInput.value.length > 0) return;
    const primary = detailEl.querySelector<HTMLElement>('.detail-fill, .detail-row-action');
    if (primary) {
      event.preventDefault();
      primary.focus();
    }
    return;
  }
  if (event.key === listKey && !inEditable && target?.closest('#popup-detail') && !target.closest('input[type="range"]')) {
    const activeRow = listEl.querySelector<HTMLElement>(`#popup-row-${selected}`);
    if (activeRow) {
      event.preventDefault();
      activeRow.focus();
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

function siteNames(): string[] {
  const names = new Set<string>();
  if (home?.site) names.add(home.site);
  const host = displayHost(tabUrl);
  if (host) names.add(host);
  return [...names];
}

function siteOptions(): SiteOptions | undefined {
  if (!settings || !home?.site) return undefined;
  const current = settings;
  const names = siteNames();
  const options = ['fieldIcon', 'offerToSave', 'autoSignIn'] as const;
  const values = Object.fromEntries(
    options.map(option => [option, !current[SITE_LISTS[option]].some(entry => names.includes(entry))]),
  ) as Record<SiteOption, boolean>;
  return { values, globallyOff: options.filter(option => !current[GLOBAL_SWITCH[option]]) };
}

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

function paintChrome(): void {
  applyLanguage(document, language);
  document.title = t('vault');
  searchIconEl.replaceChildren(icon('search', 16));
  searchInput.placeholder = t('searchPlaceholder');
  searchInput.setAttribute('aria-label', t('searchPlaceholder'));
  searchInput.setAttribute('role', 'combobox');
  searchInput.setAttribute('aria-autocomplete', 'list');
  searchInput.setAttribute('aria-expanded', 'true');
  searchInput.setAttribute('aria-controls', 'popup-list');

  searchClear.replaceChildren(icon('x', 14));
  searchClear.setAttribute('aria-label', t('clearSearch'));
  searchClear.title = t('clearSearch');

  generatorBtn.replaceChildren(icon('dice', 16));
  generatorBtn.setAttribute('aria-label', t('passwordGenerator'));
  generatorBtn.title = t('passwordGenerator');

  newItemBtn.replaceChildren(icon('plus', 16));
  newItemBtn.setAttribute('aria-label', t('newItem'));
  newItemBtn.title = t('newItem');

  headerMenuBtn.replaceChildren(icon('more', 16));
  headerMenuBtn.setAttribute('aria-label', t('moreOptions'));
  headerMenuBtn.title = t('moreOptions');

  refreshHeaderMenuItems();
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
    // Storage unavailable; keep default mode.
  }
  return undefined;
}

async function boot(): Promise<void> {
  try {
    performance.mark('qafl:popup-boot-start');
  } catch {}

  // Render exactly one 20 px Qafl mark in the header.
  markEl.replaceChildren(mark(20));
  paintChrome();

  // Never show a blank popup; show skeletons only if loading exceeds 150 ms.
  skeletonTimer = setTimeout(() => {
    if (!loadingComplete) {
      showSkeletons = true;
      render();
    }
  }, SKELETON_DELAY_MS);
  render();

  watchLanguage(next => {
    setLanguage(next);
    paintChrome();
    renderedRightKey = undefined;
    renderedStateKey = undefined;
    render();
  }, language);

  const tabPromise = updateActiveTab();
  const sessionPromise = request('getSession', {});
  const settingsPromise = request('getSettings', {});
  const viewPromise = consumePopupView();

  let homeRendered = false;
  const applySettings = settingsPromise
    .then(loaded => {
      settings = loaded;
      const nextLanguage = resolveLanguage(loaded.language);
      const languageChanged = nextLanguage !== language;
      if (languageChanged) {
        setLanguage(nextLanguage);
        paintChrome();
        renderedRightKey = undefined;
        renderedStateKey = undefined;
      }
      if (homeRendered && (languageChanged || rightMode === 'generator' || isUnlocked())) {
        if (rightMode === 'generator') renderedRightKey = undefined;
        render();
      }
    })
    .catch(() => {});

  const [, sessionResult, viewResult] = await Promise.allSettled([
    tabPromise,
    sessionPromise,
    viewPromise,
  ]);

  if (viewResult.status === 'fulfilled' && viewResult.value === 'generator') {
    rightMode = 'generator';
  }
  if (sessionResult.status === 'fulfilled') {
    session = sessionResult.value;
  } else {
    session = { connection: { kind: 'disconnected', reason: 'hostError' }, protocol: 1, compatibility: 'unknown' };
  }

  if (rightMode === 'generator') {
    await applySettings;
    if (isUnlocked()) await refreshHome();
    loadingComplete = true;
    clearTimeout(skeletonTimer);
    showSkeletons = false;
    homeRendered = true;
    render();
    focusDefault();
    return;
  }

  if (isUnlocked()) await refreshHome();
  loadingComplete = true;
  clearTimeout(skeletonTimer);
  showSkeletons = false;
  homeRendered = true;
  render();
  focusDefault();
  void applySettings;
}

searchInput.addEventListener('input', onSearchInput);
searchClear.addEventListener('click', clearSearchQuery);

generatorBtn.addEventListener('click', () => {
  rightMode = rightMode === 'generator' ? 'detail' : 'generator';
  renderedRightKey = undefined;
  updateHeaderChrome();
  renderRightPane();
  if (rightMode === 'generator') document.querySelector<HTMLElement>('#gen-copy')?.focus();
});

newItemBtn.addEventListener('click', () => {
  env.openSaveForm();
});

matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', () =>
  applySystemTheme(document.documentElement),
);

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
      renderedRightKey = undefined;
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
        renderedRightKey = undefined;
        render();
      });
    }
  }
});

window.addEventListener('unload', () => {
  clearTimeout(skeletonTimer);
  clearTimeout(searchTimer);
  clearTimeout(toastTimer);
  clearTimeout(persistTimer);
  clearMounted();
  clearDetail();
  clearState();
  headerMenu.destroy();
});

void boot();
