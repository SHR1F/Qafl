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
  type LookAlike,
  type PopupHome,
  type SessionState,
  type Settings,
} from '../shared/contract';
import { clipboardDigest } from '../shared/clipboard';
import { endFold, foldDoor, pictureOf } from '../shared/door';
import { otherLayout } from '../shared/keyboardLayout';
import { applyLanguage, resolveLanguage, watchLanguage, type UiLanguage } from '../shared/language';
import { boltMoment, lockMoment } from '../shared/motion';
import { openableUrl } from '../shared/url';
import { renderDetail } from './detail';
import { renderGenerator } from './generator';
import { browseBuckets, homeBuckets, mountGroups, note, renderHome } from './home';
import { wireIsland } from './island';
import { applySystemTheme, clampIndex, displayHost, el, icon, moveIndex, nameOf, type CopyField, type PopupEnv } from './kit';
import { renderSaveForm, type SaveFormData } from './newLogin';
import { renderResults, type MountedRows, type RowHandlers } from './results';
import { renderSitePane, SITE_OPTIONS, type SiteOption, type SiteOptions } from './sitePane';
import { renderState, versionCard } from './states';
import { makeTranslator, type PopupKey } from './strings';

const SKELETON_DELAY_MS = 150;
const SEARCH_DEBOUNCE_MS = 60;
/** The most items one search answers with (session.ts). */
const LIST_LIMIT = 50;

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

const $ = <T extends HTMLElement>(id: string) => document.querySelector<T>('#' + id)!;
const shellEl = $('popup-shell');
const islandEl = $('island');
const markBtn = $<HTMLButtonElement>('popup-mark');
const nameBtn = $<HTMLButtonElement>('open-qafl');
const generatorBtn = $<HTMLButtonElement>('open-generator');
const newItemBtn = $<HTMLButtonElement>('new-item');
const settingsBtn = $<HTMLButtonElement>('open-settings');
const searchRow = $('search-row');
const backBtn = $<HTMLButtonElement>('popup-back');
const searchIconEl = $('search-icon');
const searchInput = $<HTMLInputElement>('popup-search');
const searchKbd = $('search-kbd');
const searchClear = $<HTMLButtonElement>('search-clear');
const enterHint = $('enter-hint');
const noticeEl = $('popup-notice');
const listPaneEl = $('popup-list-pane');
const listEl = $('popup-list');
const detailEl = $('popup-detail');
const stateEl = $('popup-state');

let language: UiLanguage = resolveLanguage('auto');
let t = makeTranslator(language);
let rtl = language === 'ar';

function setLanguage(next: UiLanguage): void {
  language = next;
  t = makeTranslator(language);
  rtl = language === 'ar';
}

/**
 * home: small, this page's login (or what matches the search). item: wide, a list beside one
 * item. The other three are small and take the whole popup.
 */
type View = 'home' | 'item' | 'generator' | 'save' | 'site';

let view: View = location.hash === '#generator' ? 'generator' : 'home';
let session: SessionState | null = null;
let settings: Settings | null = null;
let tabId = -1;
let tabUrl = '';
let lookAlike: { site: string; found: LookAlike } | undefined;
let home: PopupHome | null = null;
let homeError = false;
/** Everything in the vault (at most LIST_LIMIT), once the wide popup asked for it. */
let items: EntrySummary[] | undefined;
let loadingComplete = false;
let showSkeletons = false;
let skeletonTimer: ReturnType<typeof setTimeout> | undefined;

let query = '';
let results: EntrySummary[] = [];
/** What was searched instead, when only the other keyboard layout found something. */
let otherWords: string | undefined;
let searching = false;
/** Enter pressed before the results of what was typed arrived; they run it. */
let pendingEnter: 'fill' | 'open' | undefined;
let saving = false;
let locking = false;
let selected = 0;

let mounted: MountedRows | undefined;
let paneCleanup: (() => void) | undefined;
let stateCleanup: (() => void) | undefined;
let renderedPaneKey: string | undefined;
let renderedStateKey: string | undefined;
let saveData: SaveFormData = { site: '', url: '', title: '', username: '', password: '' };
let firstRowsMarked = false;

let searchTimer: ReturnType<typeof setTimeout> | undefined;
let searchSequence = 0;
let itemsSequence = 0;
let persistTimer: ReturnType<typeof setTimeout> | undefined;

const island = wireIsland(islandEl, seconds => t('copiedCount', { seconds }));

/** The door has its own line for what went wrong; everywhere else the logo says it. */
function say(text: string, kind: 'info' | 'error' | 'saved' = 'info', seconds = 0): void {
  const line = stateEl.hidden ? null : stateEl.querySelector<HTMLElement>('#state-message');
  if (line) {
    line.textContent = text;
    line.hidden = false;
    return;
  }
  island.say(text, { kind, seconds });
}

const COPIED: Record<CopyField, PopupKey> = {
  username: 'usernameCopied', password: 'passwordCopied', totp: 'codeCopied',
};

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
    say(text, error ? 'error' : 'info');
  },
  async copyField(entry, field) {
    const result = await request('copy', { uuid: entry.uuid, field });
    say(t(COPIED[field]), 'info', result.clearsInSeconds);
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
    say(t(kind === 'notes' ? 'notesCopied' : 'passwordCopied'), 'info', clearsInSeconds);
  },
  async copyPlainText(value, message) {
    try {
      await navigator.clipboard.writeText(value);
      say(message);
    } catch (error) {
      say(t('copyError'), 'error');
      throw error;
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
      else say(t('openFailed'), 'error');
    } catch {
      say(t('openFailed'), 'error');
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
      else say(t('fillError'), 'error');
    } catch {
      say(t('fillError'), 'error');
    }
  },
  async fillGenerated(password) {
    try {
      const result = await request('fillGenerated', { tabId, password });
      if (result.filled) window.close();
      else say(t('fillError'), 'error');
    } catch {
      say(t('fillError'), 'error');
    }
  },
  async openInQafl(uuid) {
    if (uuid) {
      try {
        await request('openInQafl', { uuid });
      } catch {
        say(t('openInQaflError'), 'error');
      }
      return;
    }
    const active = selectedEntry();
    if (active) {
      try {
        await request('openInQafl', { uuid: active.uuid });
        return;
      } catch {
        // Bring the desktop window forward instead, where it cannot show one item.
      }
    }
    try {
      await request('unlock', {});
    } catch {
      say(t('openInQaflError'), 'error');
    }
  },
  openOptions() {
    if (typeof chrome.runtime?.openOptionsPage === 'function') void chrome.runtime.openOptionsPage();
    else void chrome.tabs?.create({ url: chrome.runtime.getURL('options.html') });
  },
  openSaveForm(prefill) {
    if (!isUnlocked()) return;
    const site = prefill?.site ?? home?.site ?? displayHost(tabUrl);
    saveData = { site, url: prefill?.url ?? pageUrl(), title: prefill?.title ?? site, username: '', password: '' };
    show('save');
  },
  goHome() {
    show('home');
    focusDefault();
  },
  async refreshSession() {
    session = await request('getSession', {});
    await afterSessionChange();
  },
  async connect() {
    const next = await request('connect', {});
    const same = next.connection.kind === session?.connection.kind && next.connection.kind !== 'unlocked';
    session = next;
    // The same door stays, with its own word about it.
    if (!same) await afterSessionChange();
  },
  async unlock() {
    session = await request('unlock', {});
    await afterSessionChange();
  },
  async lock() {
    if (locking || !session || !isUnlocked()) return;
    const before = session;
    locking = true;
    // The door covers first; asking the app comes after (DESIGN.md 14.4).
    session = { ...session, connection: { kind: 'locked' } };
    forgetVault();
    render();
    focusDefault();
    try {
      session = await request('lock', {});
      locking = false;
      if (isUnlocked()) throw new Error('Still open');
      render();
    } catch {
      locking = false;
      session = before;
      await afterSessionChange();
      say(t('lockError'), 'error');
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

/** The tab's address when it is a web page, else ''. */
function pageUrl(): string {
  return openableUrl(tabUrl) ? tabUrl : '';
}

function isUnlocked(): boolean {
  return session?.connection.kind === 'unlocked';
}

/** The list the arrow keys follow: what matches the search, the wide list, or the small home. */
function flatRows(): EntrySummary[] {
  if (query.trim()) return session?.protocol === 1 ? [] : results;
  if (!home) return [];
  return view === 'item' ? browseBuckets(home, items).flat : homeBuckets(home).flat;
}

function selectedEntry(): EntrySummary | undefined {
  const rows = flatRows();
  return rows.length ? rows[clampIndex(selected, rows.length)] : undefined;
}

function clearMounted(): void {
  mounted?.destroy();
  mounted = undefined;
}

function clearPane(): void {
  paneCleanup?.();
  paneCleanup = undefined;
  renderedPaneKey = undefined;
}

function clearState(): void {
  stateCleanup?.();
  stateCleanup = undefined;
  renderedStateKey = undefined;
}

/** Nothing of the vault stays in the page behind the door; the new login being typed does. */
function forgetVault(): void {
  home = null;
  items = undefined;
  results = [];
  otherWords = undefined;
  selected = 0;
  clearMounted();
  clearPane();
  listEl.replaceChildren();
  detailEl.replaceChildren();
  island.quiet();
}

/** Goes to a view and draws it. The search box and what is typed in it stay. */
function show(next: View): void {
  if (view === 'item' && next === 'home') selected = 0;
  view = next;
  renderedPaneKey = undefined;
  render();
}

/** The wide popup, with `entry` open beside the list. */
function openItem(entry: EntrySummary | undefined): void {
  view = 'item';
  const rows = flatRows();
  selected = Math.max(0, entry ? rows.findIndex(row => row.uuid === entry.uuid) : 0);
  render();
  if (!query.trim()) void loadItems();
}

async function loadItems(): Promise<void> {
  if (items || session?.protocol === 1) return;
  const mine = ++itemsSequence;
  try {
    const found = await request('search', { query: '', limit: LIST_LIMIT });
    if (mine !== itemsSequence || !isUnlocked()) return;
    const open = selectedEntry();
    const browsing = view === 'item' && !query.trim();
    items = found;
    if (!browsing) return;
    selected = Math.max(0, flatRows().findIndex(row => row.uuid === open?.uuid));
    render();
  } catch {
    // The list keeps what the small popup already had.
  }
}

function skeleton(): HTMLElement {
  const rows = el('div', 'skeleton-rows');
  rows.setAttribute('role', 'status');
  rows.setAttribute('aria-busy', 'true');
  rows.setAttribute('aria-label', t('loading'));
  for (let index = 0; index < 4; index++) {
    rows.append(el('div', 'skeleton-row', el('span', 'skeleton-tile'),
      el('span', 'skeleton-lines', el('span', 'skeleton-line'), el('span', 'skeleton-line short'))));
  }
  return rows;
}

function updateSearchAffordances(): void {
  const hasText = searchInput.value.length > 0;
  searchKbd.hidden = hasText;
  searchClear.hidden = !hasText;
}

function paintHeader(): void {
  const unlocked = isUnlocked();
  const vaultName = session?.connection.kind === 'unlocked' ? session.connection.databases[0] : undefined;
  nameBtn.replaceChildren(el('bdi', '', vaultName?.replace(/\.kdbx$/i, '') || t('desktopName')));
  markBtn.disabled = !unlocked;
  boltMoment(island.mark, session && !unlocked ? 'locked' : 'open');
  searchInput.disabled = !unlocked;
  searchInput.placeholder = home?.total ? t('searchCount', { count: home.total }) : t('searchPlaceholder');
  newItemBtn.disabled = !unlocked;
  for (const [button, own] of [[generatorBtn, 'generator'], [newItemBtn, 'save']] as const) {
    button.setAttribute('aria-pressed', String(view === own));
  }
}

function updateSelection(nextIndex: number, scroll = false, focusRow = false): void {
  const rows = flatRows();
  selected = clampIndex(nextIndex, rows.length);
  mounted?.setSelected(selected);
  if (scroll) mounted?.ensureVisible(selected);
  paintActive(rows);
  if (focusRow && rows[selected]) focusSelected();
  if (view === 'item') renderPane();
}

function focusSelected(): void {
  (listEl.querySelector<HTMLElement>(`#popup-row-${selected}`) ?? $('site-fill'))?.focus();
}

/** Tells assistive technology which row the arrow keys are on, and what Enter does on the card. */
function paintActive(rows: EntrySummary[]): void {
  const row = rows.length ? document.getElementById(`popup-row-${selected}`) : null;
  searchInput.setAttribute('aria-activedescendant', row?.id ?? '');
  const lists = [...listEl.querySelectorAll('[role="listbox"]')].map(list => list.id);
  searchInput.setAttribute('aria-controls', lists.join(' ') || 'popup-list');
  searchInput.setAttribute('aria-expanded', String(lists.length > 0));
  const card = !row && rows[selected];
  enterHint.textContent = card ? t('enterFills', { title: nameOf(card) }) : '';
}

const rowHandlers: RowHandlers = {
  onSelect(index) {
    if (view === 'item') updateSelection(index);
    else openItem(flatRows()[index]);
  },
  onActivate: entry => void env.fillEntry(entry, 'login'),
  onCreateQuery: needle => env.openSaveForm({ title: needle }),
};

/** The part of the popup that is not the list: an item, the generator, a new login, a site's options. */
function renderPane(): void {
  // The generator needs the saved options and the tab before it is drawn, once.
  if (!loadingComplete) return;
  const entry = view === 'item' ? selectedEntry() : undefined;
  const key = `${view}:${language}:` + (view === 'item' ? `${entry?.uuid}:${entry ? env.forThisSite(entry) : ''}`
    : view === 'save' ? `${saveData.site}:${saveData.url}:${saveData.title}` : view === 'site' ? home?.site ?? '' : '');
  if (renderedPaneKey === key) return;
  clearPane();
  renderedPaneKey = key;
  if (view === 'item') {
    if (entry) paneCleanup = renderDetail(detailEl, entry, env);
    else {
      detailEl.className = 'pane';
      detailEl.replaceChildren();
    }
  } else if (view === 'generator') {
    paneCleanup = renderGenerator(detailEl, env, settings?.generator ?? DEFAULT_GENERATOR, !!pageUrl());
  } else if (view === 'save') {
    renderSaveForm(detailEl, env, saveData, {
      generatorDefaults: () => settings?.generator ?? DEFAULT_GENERATOR,
      onInput: data => {
        saveData = data;
      },
      onSubmit: data => void saveLogin(data),
      onCancel: () => env.goHome(),
    });
  } else if (view === 'site') {
    const options = siteOptions();
    if (options && home?.site) {
      renderSitePane(detailEl, home.site, options, env, {
        onSiteOption: (option, on) => void setSiteOption(option, on),
        onReportSite: reportSite,
      });
    }
  }
}

async function saveLogin(data: SaveFormData): Promise<void> {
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
    query = '';
    searchInput.value = '';
    results = [];
    searching = false;
    items = undefined;
    updateSearchAffordances();
    await refreshHome();
    selected = 0;
    show('home');
    say(t('loginSaved'), 'saved');
    focusDefault();
  } catch {
    say(t('saveError'), 'error');
  } finally {
    saving = false;
  }
}

function renderDoor(current: SessionState): void {
  const kind = current.connection.kind;
  const wasOpen = !shellEl.hidden && document.body.dataset.state === 'unlocked';
  document.body.dataset.state = kind;
  document.body.dataset.layout = 'small';
  const name = current.connection.kind === 'unassociated' ? current.connection.databaseName ?? '' : '';
  const key = `${kind}:${name}:${language}`;
  if (renderedStateKey !== key) {
    clearState();
    renderedStateKey = key;
    stateCleanup = renderState(stateEl, current, env, {
      onSession: async next => {
        session = next;
        await afterSessionChange();
      },
    });
  }
  // Shown before the vault is hidden: there is no frame with neither.
  stateEl.hidden = false;
  shellEl.hidden = true;
  if (wasOpen && kind === 'locked') {
    const lock = stateEl.querySelector<SVGSVGElement>('.door-lock');
    if (lock) lockMoment(lock);
  }
}

function render(): void {
  applySystemTheme(document.documentElement);
  updateSearchAffordances();

  // The generator works with the vault locked or out of reach.
  if (session && !isUnlocked() && view !== 'generator') {
    renderDoor(session);
    return;
  }
  clearState();
  stateEl.hidden = true;
  stateEl.replaceChildren();
  shellEl.hidden = false;
  document.body.dataset.state = session ? session.connection.kind : 'loading';
  document.body.dataset.layout = view === 'item' ? 'wide' : 'small';
  document.body.dataset.view = view;
  paintHeader();

  const listed = view === 'home' || view === 'item';
  searchRow.hidden = !listed || (view === 'home' && home?.total === 0);
  backBtn.hidden = view !== 'item';
  listPaneEl.hidden = !listed;
  detailEl.hidden = view === 'home';
  const card = session && view === 'home' ? versionCard(session, env) : null;
  noticeEl.hidden = !card;
  noticeEl.replaceChildren(...(card ? [card] : []));

  clearMounted();
  if (listed) renderList();
  else {
    listEl.replaceChildren();
    paintActive([]);
  }
  if (view === 'home') {
    clearPane();
    detailEl.replaceChildren();
  } else renderPane();
}

function renderList(): void {
  listEl.className = '';
  listEl.replaceChildren();
  if (!session) {
    if (showSkeletons) listEl.append(skeleton());
    return;
  }
  const rows = flatRows();
  selected = clampIndex(selected, rows.length);
  if (query.trim()) {
    if (session.protocol === 1) listEl.append(el('p', 'protocol1-notice', t('protocol1Search')));
    else if (!searching || results.length > 0) {
      mounted = renderResults(listEl, listPaneEl, results, selected, env, rowHandlers, query, otherWords);
    }
  } else if (home && view === 'item') {
    const buckets = browseBuckets(home, items);
    listEl.className = 'browse';
    mounted = mountGroups(listEl, listPaneEl, [
      { title: home.site ? [t('onSite', { site: home.site })] : undefined, entries: buckets.site },
      { title: [t('allItems')], entries: buckets.all },
    ], 0, selected, env, rowHandlers);
    if ((items?.length ?? 0) >= LIST_LIMIT) {
      listEl.append(el('p', 'list-end', t('firstItems', { count: items!.length })));
    }
  } else if (home) {
    const names = siteNames();
    mounted = renderHome(listEl, listPaneEl, {
      home, selected,
      offersToSave: (settings?.offerToSave ?? true) && !settings?.neverSaveSites.some(site => names.includes(site)),
      lookAlike: lookAlike && lookAlike.site === home?.site ? lookAlike.found : undefined,
    }, env, {
      ...rowHandlers,
      onSaveLogin: () => env.openSaveForm(),
      onBrowse: () => openItem(undefined),
      onOpenReal: uuid => void env.openAndFill({ uuid }),
      onSiteIsRight: () => {
        lookAlike = undefined;
        void request('siteIsRight', { tabId }).catch(() => {});
        render();
        focusDefault();
      },
      onSiteOptions: settings ? () => {
        show('site');
        focusDefault();
      } : undefined,
    });
  } else if (homeError) {
    listEl.append(note('note-warn', 'warn', t('loadError'), t('loadErrorBody'), {
      label: t('tryAgain'),
      id: 'load-again',
      onPress: () => void env.refreshSession().catch(() => {}),
    }));
  } else if (showSkeletons) listEl.append(skeleton());
  paintActive(rows);

  if (!firstRowsMarked && rows.length > 0) {
    firstRowsMarked = true;
    try {
      performance.mark('qafl:popup-first-rows');
      performance.measure('qafl:popup-open-to-rows', 'qafl:popup-boot-start', 'qafl:popup-first-rows');
    } catch {}
  }
}

function focusDefault(): void {
  if (!stateEl.hidden) $('state-action')?.focus();
  else if (view === 'generator') (document.querySelector<HTMLElement>('#gen-fill') ?? $('gen-copy'))?.focus();
  else if (view === 'site') detailEl.querySelector<HTMLElement>('input:not(:disabled)')?.focus();
  else if (view !== 'save') {
    if (searchRow.hidden) listEl.querySelector<HTMLElement>('button')?.focus();
    else searchInput.focus();
  }
}

/** Nothing is saved for this page: is its address dressed up as a site that is? */
async function checkAddress(): Promise<void> {
  const site = home?.site;
  if (!site || home!.forSite.length || home!.otherAccounts?.length || session?.protocol === 1) return;
  const found = await request('lookAlike', { tabId }).catch(() => null);
  if (home?.site !== site || (!found && !lookAlike)) return;
  lookAlike = found ? { site, found } : undefined;
  render();
}

async function refreshHome(): Promise<void> {
  try {
    home = await request('popupHome', { tabId });
    homeError = false;
    void checkAddress();
  } catch {
    homeError = true;
  }
}

async function afterSessionChange(): Promise<void> {
  if (locking) return;
  loadingComplete = true;
  clearTimeout(skeletonTimer);
  showSkeletons = false;
  // The save form outlives a lock: what was typed is there again after unlocking.
  const focusedInForm = document.activeElement?.closest('#save-form') ? document.activeElement.id : '';
  clearTimeout(searchTimer);
  searchSequence++;
  itemsSequence++;
  pendingEnter = undefined;
  if (view === 'item' || view === 'site') view = 'home';
  if (!isUnlocked()) {
    endFold();
    forgetVault();
    searching = false;
    render();
    focusDefault();
    return;
  }
  // A search still in the box is asked again, not answered with "Nothing matches".
  const needle = session?.protocol !== 1 ? query.trim() : '';
  results = [];
  otherWords = undefined;
  items = undefined;
  searching = !!needle;
  selected = 0;
  await refreshHome();
  if (!isUnlocked()) return;
  // The vault is drawn first and works at once; the door then folds over it into the logo.
  const door = stateEl.hidden ? null : stateEl.querySelector<HTMLElement>('.door');
  const picture = door ? pictureOf(door) : undefined;
  clearPane();
  render();
  // The app often says "open" twice. The second time the door is gone already, and its fold goes on.
  if (picture) foldDoor(picture, island.mark);
  if (needle && query.trim() === needle) void runSearch(needle);
  if (view === 'save') document.getElementById(focusedInForm || 'save-username')?.focus();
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
  const current = () => mine === searchSequence && query.trim() === needle;
  try {
    let found = await request('search', { query: needle, limit: LIST_LIMIT });
    if (!current()) return;
    let words: string | undefined;
    const flipped = found.length ? undefined : otherLayout(needle);
    if (flipped) {
      const again = await request('search', { query: flipped, limit: LIST_LIMIT }).catch(() => []);
      if (!current()) return;
      if (again.length) {
        found = again;
        words = flipped;
      }
    }
    results = found;
    otherWords = words;
    searching = false;
    selected = 0;
    render();
    const enter = pendingEnter;
    pendingEnter = undefined;
    if (enter && results[0]) activateEntry(results[0], enter === 'open');
  } catch {
    if (mine !== searchSequence) return;
    searching = false;
    pendingEnter = undefined;
    say(t('searchError'), 'error');
    render();
  }
}

function resetSearch(): void {
  searchSequence++;
  pendingEnter = undefined;
  clearTimeout(searchTimer);
  searching = false;
  results = [];
  otherWords = undefined;
  selected = 0;
}

function clearSearchQuery(): void {
  query = '';
  searchInput.value = '';
  resetSearch();
  render();
  if (view === 'item') void loadItems();
  searchInput.focus();
}

function onSearchInput(): void {
  query = searchInput.value;
  updateSearchAffordances();
  clearTimeout(searchTimer);
  pendingEnter = undefined;
  const needle = query.trim();
  if (!needle) {
    resetSearch();
    render();
    if (view === 'item') void loadItems();
    return;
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

function copySelected(field: CopyField): void {
  const entry = selectedEntry();
  if (!entry || (field === 'totp' && !entry.hasTotp)) return;
  void env.copyField(entry, field).catch(() => say(t('copyError'), 'error'));
}

const COPY_KEYS: Record<string, CopyField> = { c: 'password', b: 'username', t: 'totp' };

document.addEventListener('keydown', (event: KeyboardEvent) => {
  const target = event.target instanceof HTMLElement ? event.target : null;
  const inEditable = !!target?.closest('input:not([type="checkbox"]):not([type="range"]), textarea, select');
  const listed = view === 'home' || view === 'item';

  if (event.key === '/' && !inEditable && !event.ctrlKey && !event.metaKey && !event.altKey && isUnlocked() && listed) {
    event.preventDefault();
    searchInput.focus();
    return;
  }

  if (event.key === 'Escape') {
    event.preventDefault();
    if (!stateEl.hidden) {
      const cancel = document.querySelector<HTMLButtonElement>('#state-cancel');
      if (cancel && !cancel.hidden) cancel.click();
      else window.close();
    } else if (view !== 'home') env.goHome();
    else if (query) clearSearchQuery();
    else window.close();
    return;
  }

  if (!isUnlocked() || !listed) return;

  const rows = flatRows();
  const entry = rows[selected];
  const onCard = !!target?.closest('.site-card');
  const inListOrSearch = target === searchInput || onCard || !!target?.closest('.row');

  if ((event.key === 'ArrowDown' || event.key === 'ArrowUp') && inListOrSearch) {
    if (!rows.length) return;
    event.preventDefault();
    updateSelection(moveIndex(selected, rows.length, event.key === 'ArrowDown' ? 1 : -1), true, target !== searchInput);
    return;
  }

  if ((event.ctrlKey || event.metaKey) && !event.altKey) {
    const field = COPY_KEYS[event.key.toLowerCase()];
    if (!field || !entry || (field === 'password' && hasTextSelection(target))) return;
    event.preventDefault();
    copySelected(field);
    return;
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

  // Forward goes into the item, back comes out of it (mirrored in Arabic).
  const inward = rtl ? 'ArrowLeft' : 'ArrowRight';
  const outward = rtl ? 'ArrowRight' : 'ArrowLeft';
  if (event.key === inward && inListOrSearch && entry) {
    if (onCard || (target === searchInput && searchInput.value.length > 0)) return;
    event.preventDefault();
    if (view === 'home') openItem(entry);
    detailEl.querySelector<HTMLElement>('.detail-fill')?.focus();
    return;
  }
  if (event.key === outward && view === 'item' && !inEditable) {
    if (target?.closest('#popup-detail')) {
      event.preventDefault();
      focusSelected();
    } else if (target?.closest('.row')) {
      event.preventDefault();
      env.goHome();
    }
  }
});

const SITE_LISTS: Record<SiteOption, 'fieldIconOffSites' | 'neverSaveSites' | 'autoSignInOffSites'> = {
  fieldIcon: 'fieldIconOffSites',
  offerToSave: 'neverSaveSites',
  autoSignIn: 'autoSignInOffSites',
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
  const values = Object.fromEntries(
    SITE_OPTIONS.map(option => [option, !current[SITE_LISTS[option]].some(entry => names.includes(entry))]),
  ) as Record<SiteOption, boolean>;
  return { values, globallyOff: SITE_OPTIONS.filter(option => !current[option]) };
}

async function setSiteOption(option: SiteOption, on: boolean): Promise<void> {
  if (!settings || !home?.site) return;
  const key = SITE_LISTS[option];
  const names = siteNames();
  const without = settings[key].filter(entry => !names.includes(entry));
  const next = on ? without : [...without, home.site];
  try {
    settings = await request('setSettings', { patch: { [key]: next } });
    say(t('siteOptionSaved'));
  } catch {
    say(t('settingError'), 'error');
    // The switch goes back to what is really saved.
    if (view === 'site') show('site');
  }
}

async function reportSite(): Promise<void> {
  try {
    const { text } = await request('siteReport', { tabId });
    await navigator.clipboard.writeText(text);
    say(t('reportCopied'));
  } catch (error) {
    say(t('error'), 'error');
    throw error;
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
  document.title = 'Qafl';
  searchIconEl.replaceChildren(icon('search', 17));
  searchInput.setAttribute('aria-label', t('searchPlaceholder'));
  searchInput.setAttribute('aria-describedby', 'enter-hint');
  searchInput.setAttribute('role', 'combobox');
  searchInput.setAttribute('aria-autocomplete', 'list');

  const dress = (button: HTMLButtonElement, name: Parameters<typeof icon>[0], label: string) => {
    const glyph = icon(name, name === 'x' ? 14 : 18);
    if (name === 'back') glyph.classList.add('mirror');
    button.replaceChildren(glyph);
    button.setAttribute('aria-label', label);
    button.title = label;
  };
  dress(searchClear, 'x', t('clearSearch'));
  dress(generatorBtn, 'dice', t('makePassword'));
  dress(newItemBtn, 'plus', t('newItem'));
  dress(settingsBtn, 'settings', t('settings'));
  dress(backBtn, 'back', t('back'));
  markBtn.setAttribute('aria-label', t('lockNow'));
  markBtn.title = t('lockNow');
  nameBtn.title = t('openQafl');
}

async function consumePopupView(): Promise<'generator' | undefined> {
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
  paintChrome();

  // Never a blank popup; a skeleton only when loading takes longer than 150 ms.
  skeletonTimer = setTimeout(() => {
    if (!loadingComplete) {
      showSkeletons = true;
      render();
    }
  }, SKELETON_DELAY_MS);
  render();

  const redress = (next: UiLanguage) => {
    setLanguage(next);
    paintChrome();
    renderedPaneKey = undefined;
    renderedStateKey = undefined;
  };
  watchLanguage(next => {
    redress(next);
    render();
  }, language);

  const tabPromise = updateActiveTab();
  const sessionPromise = request('getSession', {});
  const settingsPromise = request('getSettings', {});
  const viewPromise = consumePopupView();

  let drawn = false;
  const applySettings = settingsPromise
    .then(loaded => {
      settings = loaded;
      const nextLanguage = resolveLanguage(loaded.language);
      const languageChanged = nextLanguage !== language;
      if (languageChanged) redress(nextLanguage);
      if (drawn && (languageChanged || view === 'generator' || view === 'home')) {
        if (view === 'generator') renderedPaneKey = undefined;
        render();
      }
    })
    .catch(() => {});

  const [, sessionResult, viewResult] = await Promise.allSettled([tabPromise, sessionPromise, viewPromise]);
  if (viewResult.status === 'fulfilled' && viewResult.value === 'generator') view = 'generator';
  session = sessionResult.status === 'fulfilled' ? sessionResult.value
    : { connection: { kind: 'disconnected', reason: 'hostError' }, protocol: 1, compatibility: 'unknown' };

  // The generator waits for its saved options, so it is not drawn twice.
  if (view === 'generator') await applySettings;
  if (isUnlocked()) await refreshHome();
  loadingComplete = true;
  clearTimeout(skeletonTimer);
  showSkeletons = false;
  drawn = true;
  render();
  focusDefault();
  void applySettings;
}

searchInput.addEventListener('input', onSearchInput);
searchClear.addEventListener('click', clearSearchQuery);
backBtn.addEventListener('click', () => env.goHome());
markBtn.addEventListener('click', () => void env.lock());
nameBtn.addEventListener('click', () => void env.openInQafl());
settingsBtn.addEventListener('click', () => env.openOptions());
generatorBtn.addEventListener('click', () => {
  if (view === 'generator') env.goHome();
  else {
    show('generator');
    focusDefault();
  }
});
newItemBtn.addEventListener('click', () => {
  if (view === 'save') env.goHome();
  else env.openSaveForm();
});

matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', () =>
  applySystemTheme(document.documentElement),
);

chrome.runtime.onMessage.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged' || locking) return;
  session = message.session;
  void afterSessionChange();
});

/** Another page is in front: its own login, from the start. */
async function pageChanged(): Promise<void> {
  if (!isUnlocked()) return;
  await refreshHome();
  selected = 0;
  if (view === 'site') view = 'home';
  // A new login being typed stays as it is.
  if (view !== 'save') renderedPaneKey = undefined;
  render();
}

chrome.tabs?.onActivated?.addListener(() => {
  void updateActiveTab().then(pageChanged);
});
chrome.tabs?.onUpdated?.addListener((id, change) => {
  if (id !== tabId || !change?.url) return;
  tabUrl = change.url;
  void pageChanged();
});

window.addEventListener('unload', () => {
  clearTimeout(skeletonTimer);
  clearTimeout(searchTimer);
  clearTimeout(persistTimer);
  clearMounted();
  clearPane();
  clearState();
});

void boot();
