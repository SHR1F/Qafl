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

import { otherLayout } from '../shared/keyboardLayout';
import { request } from '../shared/contract';
import type {
  AccountMatch, BackgroundEvent, EntrySecrets, EntrySummary, FieldKind, GeneratorOptions, SessionState, Settings, LookAlike } from '../shared/contract';
import { avatar, icon, liveMark, node, savedText } from '../shared/ui';
import type { IconName, LiveMarkState } from '../shared/ui';
import { codeCells, digitsMoment, refusedMoment, waitingMoment } from '../shared/motion';
import { tokenizePassword } from '../shared/generator';
import { t } from './strings';
import type { MenuLanguage } from './strings';
import { applyLanguage, resolveLanguage, watchLanguage } from '../shared/language';
import { loadSettings } from '../shared/settings';

/**
 * Inline menu page. Runs in an extension-origin iframe: it asks the
 * background for the logins itself (`menuLogins`, `secrets` for the code,
 * `generate`, `getSession`, `unlock`), so neither the page nor the content
 * script ever sees a secret. Selection is posted to the content script,
 * which applies the clickjacking gate before relaying it to the background.
 *
 * What it shows is one of: the logins for this field, a new password, the
 * one-time code, a search over the vault, or one plain sentence about why
 * it cannot fill. Below them at most two quiet actions.
 */

const params = new URLSearchParams(location.hash.replace(/^#/, ''));
const token = params.get('token') ?? '';
const kind = (params.get('kind') ?? 'password') as FieldKind;
const url = params.get('url') ?? '';
// The form changes a saved password: a new one is offered as an update later, not kept at once.
const changesPassword = params.get('change') === '1';
/** The page waits for a passkey picked from its sign-in field. */
const offersPasskey = params.get('passkey') === '1';
// Set when the field sits in a frame from another site than the page: the
// person sees both sites and confirms before anything is filled there.
const crossFrame = params.get('xframe') ?? '';
const crossTop = params.get('xtop') ?? '';
const paramLang = params.get('lang');
// Settings → Language (Automatic follows the browser); never the page's language.
let language: MenuLanguage = paramLang === 'en' || paramLang === 'ar' ? paramLang : resolveLanguage('auto');

const menuEl = document.querySelector<HTMLElement>('#menu')!;
const entriesEl = document.querySelector<HTMLElement>('#entries')!;
const statusEl = document.querySelector<HTMLElement>('#status')!;

interface Selectable {
  element: HTMLElement;
  activate: (isTrusted: boolean) => void;
}

let selectables: Selectable[] = [];
let selected = -1;
let otpTimer: ReturnType<typeof setInterval> | undefined;
let loadSeq = 0;
let lastSessionKind: SessionState['connection']['kind'] | undefined;
let unlockingInMenu = false;
let settings: Settings | undefined;

const parentOrigin = () => location.ancestorOrigins?.[0] ?? '*';

function postToParent(message: Record<string, unknown>): void {
  window.parent.postMessage({ token, ...message }, parentOrigin());
}

function reportHeight(): void {
  // Measure the card, not the document: scrollHeight floors at the viewport.
  const height = menuEl.getBoundingClientRect().height;
  if (height > 0) postToParent({ type: 'qafl:resize', height });
}

function applyAppearance(): void {
  const dark = matchMedia('(prefers-color-scheme: dark)').matches;
  document.documentElement.dataset.theme = dark ? 'dark' : 'light';
  applyLanguage(document, language);
  entriesEl.setAttribute('aria-label', t(language, 'menuLabel'));
}

function hostOf(entry: EntrySummary): string {
  try {
    return new URL(entry.url).hostname;
  } catch {
    return entry.database ?? '';
  }
}

function pageHost(): string {
  try {
    return new URL(url).hostname;
  } catch {
    return '';
  }
}

const plainHost = (host: string) => host.replace(/^www\./i, '');

/** Whether a per-site list names this page's site (the host, or a domain above it). */
function siteIn(list: string[] | undefined): boolean {
  const host = pageHost().toLowerCase();
  return !!host && !!list?.some(entry => host === entry || host.endsWith('.' + entry));
}

/** Qafl offers to save a login after a sign-in here. */
function offersToSave(): boolean {
  return (settings?.offerToSave ?? true) && !siteIn(settings?.neverSaveSites);
}

/**
 * The chosen row. Until the keyboard is in the menu nothing is chosen: the
 * first row only leads (it looks ready and says ↓), and Enter does nothing.
 */
function paintSelection(): void {
  const leads = selected < 0 && !confirmEl;
  selectables.forEach((item, index) => {
    const active = index === selected;
    item.element.dataset.active = String(active);
    item.element.dataset.lead = String(leads && index === 0);
    if (item.element.getAttribute('role') === 'option') item.element.setAttribute('aria-selected', String(active));
  });
  if (selected >= 0) selectables[selected]?.element.scrollIntoView?.({ block: 'nearest' });
}

function moveSelection(delta: number): void {
  if (!selectables.length) return;
  selected = selected < 0
    ? (delta > 0 ? 0 : selectables.length - 1)
    : (selected + delta + selectables.length) % selectables.length;
  paintSelection();
}

function button(className: string, ...children: (Node | string)[]): HTMLButtonElement {
  const element = node('button', className, ...children);
  element.type = 'button';
  return element;
}

let confirmEl: HTMLElement | undefined;

function clearConfirm(): void {
  if (!confirmEl) return;
  confirmEl.remove();
  confirmEl = undefined;
  entriesEl.hidden = false;
  footerEl.hidden = footerEl.childElementCount === 0;
  paintSelection();
  reportHeight();
}

/** A confirm button sends the choice on a click or on Enter, with that event's own trust. */
function wireConfirm(element: HTMLButtonElement, send: (isTrusted: boolean) => void): void {
  element.addEventListener('click', event => send(event.isTrusted));
  element.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      event.preventDefault();
      event.stopPropagation();
      send(event.isTrusted);
    }
  });
}

/**
 * In a frame from another site, a choice first asks: the bar names the
 * frame's site and only its own button (a trusted click or Enter) sends
 * the choice, marked as confirmed.
 */
function confirmThen(send: (isTrusted: boolean, confirmed: boolean) => void, isTrusted: boolean): void {
  if (!crossFrame) {
    send(isTrusted, false);
    return;
  }
  clearConfirm();
  const bar = node('div', 'cross-confirm');
  bar.setAttribute('role', 'group');
  // One inline label inside the button, so the flex gap never doubles the space before the site name.
  const fill = button('primary confirm-fill',
    withHosts(node('span', 'confirm-label'), t(language, 'crossFill', { frame: crossFrame }), [crossFrame]));
  wireConfirm(fill, trusted => send(trusted, true));
  const cancel = button('ghost confirm-cancel', t(language, 'cancel'));
  cancel.addEventListener('click', () => clearConfirm());
  bar.append(fill, cancel);
  menuEl.append(bar);
  confirmEl = bar;
  footerEl.hidden = true;
  fill.focus();
  reportHeight();
}

function selectEntry(uuid: string, isTrusted: boolean): void {
  confirmThen((trusted, confirmed) =>
    postToParent({ type: 'qafl:menu-select', uuid, isTrusted: trusted, confirmed }), isTrusted);
}

function selectGenerated(password: string, isTrusted: boolean): void {
  confirmThen((trusted, confirmed) =>
    postToParent({ type: 'qafl:menu-generated', password, isTrusted: trusted, confirmed }), isTrusted);
}

/**
 * Text with the site names kept whole: each host is an isolated, unbroken
 * left-to-right run, so "idp.example-auth.net" never splits at its hyphen
 * and keeps its order inside Arabic text. A login's name ('auto') reads its own way.
 */
function withHosts(element: HTMLElement, text: string, hosts: string[], dir: 'ltr' | 'auto' = 'ltr'): HTMLElement {
  const names = hosts.filter(Boolean);
  let rest = text;
  while (rest) {
    let at = -1;
    let found = '';
    for (const name of names) {
      const index = rest.indexOf(name);
      if (index >= 0 && (at < 0 || index < at)) { at = index; found = name; }
    }
    if (at < 0) {
      element.append(rest);
      break;
    }
    if (at > 0) element.append(rest.slice(0, at));
    const bdi = node('bdi', dir === 'ltr' ? 'host tech' : 'host', found);
    bdi.dir = dir;
    element.append(bdi);
    rest = rest.slice(at + found.length);
  }
  return element;
}

/** A short message that asks for a look (amber) or only informs. */
function note(tone: 'warn' | 'quiet', iconName: IconName, title: HTMLElement, body: HTMLElement): HTMLElement {
  return node('div', 'note note-' + tone, icon(iconName, 18), node('div', 'note-text', title, body));
}

function crossNotice(): HTMLElement | undefined {
  if (!crossFrame) return undefined;
  const hosts = [crossFrame, crossTop];
  const notice = note('warn', 'info',
    withHosts(node('strong'), t(language, 'crossNoticeTitle', { frame: crossFrame }), hosts),
    withHosts(node('p'), t(language, 'crossNoticeBody', { top: crossTop || '?' }), hosts));
  notice.classList.add('cross-notice');
  return notice;
}

function closeMenu(): void {
  postToParent({ type: 'qafl:menu-close' });
}

function status(message: string): void {
  statusEl.textContent = message;
  reportHeight();
}

/** The uuid of the login last picked on this site, listed first and said so. */
let lastUsedUuid: string | undefined;

/**
 * The account, and the site only when it is not simply this page's. "Last
 * used here" follows when all of it fits on the line; else it is left out.
 */
function captionNode(entry: EntrySummary): HTMLElement {
  const small = node('small', 'row-caption');
  const main = savedText('span', 'caption-main', 'ltr');
  const host = plainHost(hostOf(entry));
  const parts: string[] = [];
  if (entry.username) parts.push(entry.username);
  if (host && host !== plainHost(pageHost())) parts.push(host);
  parts.forEach((part, index) => {
    if (index > 0) main.append(' · ');
    const bdi = node('bdi', 'tech', part);
    bdi.dir = 'ltr';
    main.append(bdi);
  });
  if (parts.length > 0) small.append(main);
  if (entry.uuid === lastUsedUuid) {
    small.append(node('span', 'last-used-tag', (parts.length > 0 ? ' · ' : '') + t(language, 'lastUsedHere')));
  }
  return small;
}

/** "Fill ↓" while the keyboard is still in the page's field, "Fill ↵" once it is here (CSS picks one). */
function fillHint(): HTMLElement {
  const hint = node('span', 'fill-hint', t(language, 'fill'), node('kbd', 'key-down', '↓'), node('kbd', 'key-enter', '↵'));
  hint.setAttribute('aria-hidden', 'true');
  return hint;
}

function optionRow(className: string, ...children: (Node | string)[]): HTMLButtonElement {
  const row = button('row ' + className, ...children);
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', 'false');
  return row;
}

function loginRow(entry: EntrySummary, register = true): HTMLElement {
  const name = entry.title || entry.username;
  const row = optionRow('entry-row', avatar(name),
    node('span', 'row-info', savedText('strong', '', 'auto', name), captionNode(entry)), fillHint());
  row.addEventListener('click', event => selectEntry(entry.uuid, event.isTrusted));
  row.dataset.uuid = entry.uuid;
  if (register) selectables.push({ element: row, activate: isTrusted => selectEntry(entry.uuid, isTrusted) });
  return row;
}

function accountHeader(match: AccountMatch): HTMLElement | undefined {
  if (!match.identifier || match.mode === 'open') return undefined;
  if (match.mode === 'none') {
    return withHosts(node('p', 'account-none'), t(language, 'noLoginFor', { account: match.identifier }), [match.identifier]);
  }
  return withHosts(node('p', 'account-for'), t(language, 'signingInAs', { account: match.identifier }), [match.identifier]);
}

// --- One plain sentence, the logo, and what to do about it ---

interface StateParts {
  root: HTMLElement;
  mark: SVGSVGElement;
  title: HTMLElement;
  body: HTMLElement;
  actions: HTMLElement;
}

function stateBlock(className: string, look: LiveMarkState, title: HTMLElement, body: string, actions: HTMLElement[]): StateParts {
  const mark = liveMark(36, look);
  const bodyEl = node('p', 'state-body', body);
  title.classList.add('state-title');
  const actionsEl = node('div', 'state-actions', ...actions);
  const root = node('div', 'state ' + className,
    node('div', 'state-head', mark, node('div', 'state-text', title, bodyEl)), actionsEl);
  actionsEl.hidden = !actions.length;
  return { root, mark, title, body: bodyEl, actions: actionsEl };
}

/** A button of a state or of the footer: also reached with the arrows, after the rows. */
function action(className: string, label: string, run: (isTrusted: boolean) => void, iconName?: IconName): HTMLButtonElement {
  const glyph = iconName && icon(iconName, 16);
  // The way back points to where the text started: right in Arabic.
  if (iconName === 'back') glyph?.classList.add('mirror');
  const element = button(className, ...(glyph ? [glyph] : []), node('span', '', label));
  element.addEventListener('click', event => run(event.isTrusted));
  selectables.push({ element, activate: run });
  return element;
}

const footerEl = (() => {
  const footer = node('div', 'menu-footer');
  footer.hidden = true;
  menuEl.append(footer);
  return footer;
})();

function setFooter(...actions: HTMLElement[]): void {
  footerEl.replaceChildren(...actions);
  footerEl.hidden = !actions.length;
}

async function openQafl(): Promise<void> {
  try {
    await chrome.action.openPopup();
    closeMenu();
  } catch {
    status(t(language, 'openQaflFailed'));
  }
}

// --- Search over the whole vault ---

/** Where search results go; replaced on each query. */
let resultsEl: HTMLElement | undefined;
let searchInput: HTMLInputElement | undefined;
let searchTimer: ReturnType<typeof setTimeout> | undefined;
let searchSeq = 0;
/** The rows below the box are not yet the ones for what it says. */
let searchWaiting = false;
/** Enter pressed while waiting (with that key press's trust): the first result runs it. */
let pendingEnter: boolean | undefined;
/** Opens the search view; set only where a login can be filled. */
let openSearch: (() => void) | undefined;

function resetSearch(): void {
  clearTimeout(searchTimer);
  searchTimer = undefined;
  searchSeq += 1;
  searchWaiting = false;
  pendingEnter = undefined;
  resultsEl = undefined;
  searchInput = undefined;
}

function matchesQuery(entry: EntrySummary, query: string): boolean {
  const needle = query.toLocaleLowerCase();
  return [entry.title, entry.username, hostOf(entry)].some(value => (value ?? '').toLocaleLowerCase().includes(needle));
}

/**
 * A login saved for another site: filled here only after the person
 * confirms on a note naming both sites, never pressed for them, and never
 * inside a frame from another site. The keyboard starts on "Go back".
 */
function confirmOtherSite(entry: EntrySummary): void {
  clearConfirm();
  const saved = hostOf(entry) || entry.title;
  const site = pageHost();
  const warning = note('warn', 'warn',
    withHosts(node('strong', 'other-site-question'), t(language, 'otherSiteTitle', { saved }), [saved]),
    withHosts(node('p'), t(language, 'otherSiteBody', { site }), [site]));
  const fill = button('ghost confirm-fill', t(language, 'fillHereAnyway'));
  wireConfirm(fill, trusted => postToParent({
    type: 'qafl:menu-select', uuid: entry.uuid, isTrusted: trusted, confirmed: true, otherSite: true,
  }));
  const cancel = button('quiet confirm-cancel', t(language, 'goBack'));
  cancel.addEventListener('click', () => {
    clearConfirm();
    searchInput?.focus();
  });
  const panel = node('div', 'other-site-confirm', warning, node('div', 'state-actions', cancel, fill));
  panel.setAttribute('role', 'group');
  menuEl.append(panel);
  confirmEl = panel;
  entriesEl.hidden = true;
  footerEl.hidden = true;
  cancel.focus();
  reportHeight();
}

function resultRow(entry: EntrySummary, forSite: boolean): HTMLElement {
  const name = entry.title || entry.username;
  const row = optionRow('entry-row result-row', avatar(name),
    node('span', 'row-info', savedText('strong', '', 'auto', name), captionNode(entry)),
    forSite ? fillHint() : node('small', 'other-site-tag', t(language, 'otherSite')));
  const activate = (isTrusted: boolean) => (forSite ? selectEntry(entry.uuid, isTrusted) : confirmOtherSite(entry));
  row.addEventListener('click', event => activate(event.isTrusted));
  row.dataset.uuid = entry.uuid;
  selectables.push({ element: row, activate });
  return row;
}

function showResults(rows: EntrySummary[], siteIds: Set<string>, query: string, other?: string): void {
  if (!resultsEl) return;
  selectables = [];
  selected = -1;
  resultsEl.replaceChildren(...rows.map(entry => resultRow(entry, siteIds.has(entry.uuid))));
  if (other) resultsEl.prepend(node('p', 'other-layout', t(language, 'otherLayout', { other })));
  if (!rows.length && query) {
    resultsEl.append(node('div', 'empty no-results',
      node('strong', '', t(language, 'noResults')), node('p', '', t(language, 'noResultsBody'))));
  }
  setFooter(action('footer-action', t(language, 'back'), () => void load(), 'back'));
  paintSelection();
  reportHeight();
}

/** This site's logins that match, then the vault's; none from another site inside a foreign frame. */
async function findLogins(query: string, siteEntries: EntrySummary[], siteIds: Set<string>): Promise<EntrySummary[]> {
  const found = await request('search', { query, limit: 8 }).catch((): EntrySummary[] => []);
  // The site's own logins first (also when the desktop cannot search the vault).
  const local = siteEntries.filter(entry => matchesQuery(entry, query));
  const seen = new Set<string>();
  return [...local, ...found]
    .filter(entry => !seen.has(entry.uuid) && !!seen.add(entry.uuid))
    // Another site's login is never offered inside a frame from another site.
    .filter(entry => siteIds.has(entry.uuid) || !crossFrame)
    .slice(0, 6);
}

async function runSearch(query: string, siteEntries: EntrySummary[]): Promise<void> {
  const seq = ++searchSeq;
  const siteIds = new Set(siteEntries.map(entry => entry.uuid));
  let rows = await findLogins(query, siteEntries, siteIds);
  let other: string | undefined;
  if (!rows.length && seq === searchSeq) {
    const flipped = otherLayout(query);
    if (flipped) {
      rows = await findLogins(flipped, siteEntries, siteIds);
      if (rows.length) other = flipped;
    }
  }
  if (seq !== searchSeq || !resultsEl) return;
  showResults(rows, siteIds, query, other);
  searchWaiting = false;
  const enter = pendingEnter;
  pendingEnter = undefined;
  if (enter !== undefined && resultsEl.querySelector('.result-row')) selectables[0]?.activate(enter);
}

/** The search view: one box, and this site's logins until something is typed. */
function showSearch(siteEntries: EntrySummary[]): void {
  resetSearch();
  clearInterval(otpTimer);
  otpTimer = undefined;
  clearConfirm();
  statusEl.textContent = '';
  const siteIds = new Set(siteEntries.map(entry => entry.uuid));
  const input = node('input', 'search-input');
  input.type = 'search';
  input.id = 'menu-search';
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.placeholder = t(language, 'searchHint');
  input.setAttribute('aria-label', t(language, 'searchLabel'));
  input.addEventListener('input', () => {
    clearTimeout(searchTimer);
    pendingEnter = undefined;
    selected = -1;
    paintSelection();
    const query = input.value.trim();
    if (!query) {
      searchSeq += 1;
      searchWaiting = false;
      showResults(siteEntries.slice(0, 5), siteIds, '');
      return;
    }
    searchWaiting = true;
    searchTimer = setTimeout(() => void runSearch(query, siteEntries), 120);
  });
  searchInput = input;
  resultsEl = node('div', 'search-results rows');
  resultsEl.setAttribute('role', 'group');
  entriesEl.replaceChildren(node('label', 'search-box', icon('search', 16), input), resultsEl);
  showResults(siteEntries.slice(0, 5), siteIds, '');
  input.focus();
}

// --- A new password ---

const generatorOptions: GeneratorOptions = {
  mode: 'password', length: 20, letters: true, digits: true, symbols: true,
  avoidLookAlikes: true, words: 3, separator: '-', capitalize: true,
};

/** The password itself, so the person can see what goes into the page and the vault. */
function passwordPreview(password: string): HTMLElement {
  const preview = node('span', 'password-preview tech');
  preview.dir = 'ltr';
  for (const character of password) {
    const part = tokenizePassword(character)[0];
    preview.append(node('span', part.kind, character));
  }
  return preview;
}

async function renderGenerated(seq: number, prefetched?: string): Promise<void> {
  let generated = prefetched ?? (await request('generate', { options: generatorOptions })).password;
  if (seq !== loadSeq) return;
  const row = node('div', 'row generated-row');
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', 'false');
  const tile = node('span', 'avatar tile-0', icon('dice', 18));
  tile.setAttribute('aria-hidden', 'true');
  const previewSlot = node('span', 'preview-slot');
  const paintPreview = () => previewSlot.replaceChildren(passwordPreview(generated));
  paintPreview();
  const main = button('generated-main', tile,
    node('span', 'row-info', node('small', '', t(language, 'strongPassword')), previewSlot), fillHint());
  main.addEventListener('click', event => selectGenerated(generated, event.isTrusted));
  const again = button('ghost icon-button regenerate', icon('refresh', 16));
  again.setAttribute('aria-label', t(language, 'generateAnother'));
  again.title = t(language, 'generateAnother');
  again.addEventListener('click', async () => {
    try {
      generated = (await request('generate', { options: generatorOptions })).password;
      paintPreview();
      reportHeight();
    } catch {
      status(t(language, 'errorTitle'));
    }
  });
  row.append(main, again);
  selectables.unshift({ element: row, activate: isTrusted => selectGenerated(generated, isTrusted) });
  const rows: HTMLElement[] = [row];
  // Said only where it is true: Qafl keeps it at once, except on a form that changes a password.
  if (offersToSave()) {
    rows.push(node('p', 'kept-line', icon('shield', 15), t(language, changesPassword ? 'keptAfterChange' : 'keptAsUsed')));
  }
  entriesEl.prepend(...rows);
}

/** "New password" on a sign-in field: for a sign-up form that Qafl took for a sign-in. */
async function showNewPassword(): Promise<void> {
  const seq = ++loadSeq;
  resetSearch();
  selectables = [];
  selected = -1;
  try {
    const { password } = await request('generate', { options: generatorOptions });
    if (seq !== loadSeq) return;
    entriesEl.replaceChildren();
    await renderGenerated(seq, password);
    setFooter(action('footer-action', t(language, 'back'), () => void load(), 'back'));
  } catch {
    if (seq === loadSeq) renderError();
  }
  if (seq !== loadSeq) return;
  paintSelection();
  reportHeight();
}

// --- The one-time code ---

function groupCode(code: string): string {
  // Steam codes hold letters, so only spaces go.
  const plain = code.replace(/\s/g, '');
  return plain.length > 3 ? plain.replace(/(.{3})(?=.)/g, '$1 ') : plain;
}

async function renderOtp(seq: number, entries: EntrySummary[]): Promise<boolean> {
  const entry = entries.find(item => item.hasTotp);
  if (!entry) return false;
  let secrets: EntrySecrets;
  try {
    secrets = await request('secrets', { uuid: entry.uuid, fields: ['totp'] });
  } catch {
    return false;
  }
  if (seq !== loadSeq || !secrets.totp) return false;

  const period = secrets.totpPeriod && secrets.totpPeriod > 0 ? secrets.totpPeriod : 30;
  let remaining = typeof secrets.totpRemaining === 'number' && secrets.totpRemaining > 0
    ? secrets.totpRemaining : period;
  let expiresAt = Date.now() + remaining * 1000;
  let refreshing = false;

  const name = entry.title || entry.username;
  const code = node('span', 'otp-code tech', ...codeCells(groupCode(secrets.totp)));
  code.dir = 'ltr';
  const whose = node('small', 'otp-title', name);
  if (entries.length > 1 && entry.username && entry.username !== name) {
    // Several accounts have a code: say whose this one is.
    const account = node('bdi', 'tech account-for', entry.username);
    account.dir = 'ltr';
    whose.append(' · ', account);
  }
  const box = optionRow('otp-box fill-code', avatar(name), node('span', 'row-info', whose, code), fillHint());
  box.setAttribute('aria-label', t(language, 'fillCode', { title: name }) + ', ' + groupCode(secrets.totp));
  box.addEventListener('click', event => selectEntry(entry.uuid, event.isTrusted));
  selectables.push({ element: box, activate: isTrusted => selectEntry(entry.uuid, isTrusted) });
  const left = node('i');
  const bar = node('div', 'time-bar', left);
  bar.setAttribute('aria-hidden', 'true');
  entriesEl.append(box, bar);

  const paint = () => {
    if (seq !== loadSeq) {
      clearInterval(otpTimer);
      otpTimer = undefined;
      return;
    }
    const ms = Math.max(0, expiresAt - Date.now());
    remaining = Math.ceil(ms / 1000);
    left.style.width = Math.min(100, ms / (period * 10)).toFixed(1) + '%';
    code.title = t(language, 'codeRefreshes', { seconds: remaining });
    if (remaining <= 0 && !refreshing) {
      refreshing = true;
      void (async () => {
        try {
          const fresh = await request('secrets', { uuid: entry.uuid, fields: ['totp'] });
          if (seq !== loadSeq) return;
          if (fresh.totp) {
            const text = groupCode(fresh.totp);
            if (text !== code.textContent) {
              code.replaceChildren(...codeCells(text));
              digitsMoment(code);
              box.setAttribute('aria-label', t(language, 'fillCode', { title: name }) + ', ' + text);
            }
            const freshPeriod = fresh.totpPeriod && fresh.totpPeriod > 0 ? fresh.totpPeriod : period;
            const freshRemaining = typeof fresh.totpRemaining === 'number' && fresh.totpRemaining > 0
              ? fresh.totpRemaining : freshPeriod;
            expiresAt = Date.now() + freshRemaining * 1000;
          } else {
            expiresAt = Date.now() + 1000;
          }
        } catch {
          // Keep showing the last code until the next tick retries.
          expiresAt = Date.now() + 1000;
        } finally {
          refreshing = false;
        }
      })();
    }
  };
  paint();
  clearInterval(otpTimer);
  otpTimer = setInterval(paint, 250);
  return true;
}

// --- Why it cannot fill, and the way on ---

function renderLocked(): void {
  let parts: StateParts;
  const unlockThenFill = async (isTrusted: boolean) => {
    if (unlockingInMenu) return;
    unlockingInMenu = true;
    parts.title.textContent = t(language, 'waitingTitle');
    parts.body.textContent = t(language, 'waitingBody');
    parts.actions.hidden = true;
    statusEl.textContent = '';
    waitingMoment(parts.mark);
    reportHeight();
    const stillLocked = () => {
      parts.title.textContent = t(language, 'lockedTitle');
      parts.body.textContent = t(language, 'lockedBody');
      parts.actions.hidden = false;
      refusedMoment(parts.mark);
      status(t(language, 'unlockFailed'));
    };
    try {
      const session = await request('unlock', {});
      // "Open the vault": once it is open, carry on with the fill the
      // person asked for when one login is clearly the one.
      if (session.connection.kind === 'locked') stillLocked();
      else await load(isTrusted);
    } catch {
      stillLocked();
    } finally {
      unlockingInMenu = false;
    }
  };
  parts = stateBlock('locked-row', 'locked', node('strong', '', t(language, 'lockedTitle')), t(language, 'lockedBody'),
    [action('primary', t(language, 'openVault'), isTrusted => void unlockThenFill(isTrusted))]);
  entriesEl.append(parts.root);
}

function renderNotRunning(): void {
  entriesEl.append(stateBlock('empty not-running', 'locked', node('strong', '', t(language, 'notRunningTitle')),
    t(language, 'notRunningBody'), [action('primary', t(language, 'tryAgain'), () => void load())]).root);
}

function renderNotPaired(): void {
  entriesEl.append(stateBlock('empty not-paired', 'open', node('strong', '', t(language, 'notPairedTitle')),
    t(language, 'notPairedBody'), [action('primary', t(language, 'openQafl'), () => void openQafl())]).root);
}

function renderError(): void {
  selectables = [];
  selected = -1;
  setFooter();
  entriesEl.replaceChildren(stateBlock('empty not-answered', 'open', node('strong', '', t(language, 'errorTitle')),
    t(language, 'errorBody'), [action('primary', t(language, 'tryAgain'), () => void load())]).root);
}

/** The Qafl button is not wanted on this site: off here, and how to have it back. */
async function turnOffHere(): Promise<void> {
  const site = plainHost(pageHost());
  try {
    const current = await request('getSettings', {});
    await request('setSettings', { patch: { fieldIconOffSites: [...new Set([...current.fieldIconOffSites, site])] } });
  } catch {
    status(t(language, 'errorTitle'));
    return;
  }
  selectables = [];
  selected = -1;
  setFooter();
  const text = withHosts(node('p', 'kept-line off-here'), t(language, 'offHere', { site }), [site]);
  text.setAttribute('role', 'status');
  entriesEl.replaceChildren(text);
  reportHeight();
}

/**
 * Nothing is saved here, but the address passes itself off as a site that is. Both answers are
 * drawn from the start, one over the other: the menu is as tall either way, so the page cannot
 * read off its height that another site is saved in the vault.
 */
function warnOfLookAlike(seq: number, calm: HTMLElement, siteEntries: EntrySummary[]): void {
  const here = plainHost(pageHost());
  const own = selectables.slice();
  const title = node('strong');
  const isHere = node('span', 'one-line');
  const isTheirs = node('span', 'one-line');
  let saved: LookAlike | null = null;
  const leave = action('primary', t(language, 'goToReal'), () => {
    if (saved) void chrome.tabs?.create({ url: `https://${saved.site}/` }).then(closeMenu, closeMenu);
  });
  const right = action('ghost', t(language, 'thisIsRight'), isTrusted => {
    if (!isTrusted) return;
    show(null);
    void request('siteIsRight', { token }).catch(() => {});
  });
  const alarm = stateBlock('look-alike', 'open', title, '', [leave, right]).root;
  alarm.querySelector('.state-head .live-mark')?.replaceWith(node('span', 'state-warn', icon('warn', 24)));
  alarm.querySelector('.state-body')!.append(isHere, isTheirs);
  const alarmed = selectables.filter(item => !own.includes(item));
  const stack = node('div', 'either');
  calm.replaceWith(stack);
  stack.append(calm, alarm);
  const show = (found: LookAlike | null) => {
    saved = found;
    for (const line of [title, isHere, isTheirs]) line.replaceChildren();
    const name = found?.title || found?.site || here;
    withHosts(title, t(language, 'lookAlikeTitle', { title: name }), [name], 'auto');
    withHosts(isHere, t(language, 'lookAlikeHere', { site: here }), [here]);
    withHosts(isTheirs, t(language, 'lookAlikeTheirs', { site: found?.site ?? here }), [found?.site ?? here]);
    for (const [element, on] of [[calm, !found], [alarm, !!found]] as const) {
      element.toggleAttribute('inert', !on);
      element.setAttribute('aria-hidden', String(!on));
    }
    alarm.setAttribute('role', found ? 'alert' : 'presentation');
    const rest = selectables.filter(item => !own.includes(item) && !alarmed.includes(item));
    selectables = [...(found ? alarmed : own), ...rest];
    selected = -1;
    paintSelection();
  };
  openSearch = () => showSearch(siteEntries);
  show(null);
  void request('lookAlike', { token }).then(found => {
    if (seq === loadSeq && found && stack.isConnected) show(found);
  }, () => {});
}

function renderNothingSaved(siteEntries: EntrySummary[]): void {
  const site = plainHost(pageHost());
  const actions = [action('quiet', t(language, 'searchVault'), () => showSearch(siteEntries))];
  if (!crossFrame) actions.push(action('ghost', t(language, 'notOnThisSite'), () => void turnOffHere()));
  const calm = stateBlock('empty nothing-saved', 'open',
    withHosts(node('strong'), t(language, 'noLogins', { site }), [site]),
    t(language, offersToSave() ? 'noLoginsBody' : 'noLoginsQuiet'), actions).root;
  entriesEl.append(calm);
  // A sign-in frame from another site has its own address for its own reasons.
  if (!crossFrame) warnOfLookAlike(loadSeq, calm, siteEntries);
}

/**
 * After "Open the vault": the login to fill without asking again, when
 * exactly one fits (the signing-in account's, or the site's only login).
 */
function soleLogin(match: AccountMatch): EntrySummary | undefined {
  if (match.mode === 'exact' && match.matches.length === 1) return match.matches[0];
  if (match.mode === 'open' && match.matches.length === 1 && !match.others.length) return match.matches[0];
  return undefined;
}

/** The site's other logins, listed only after the person asks, and never first. */
function showOthers(others: EntrySummary[]): void {
  const rows = others.slice(0, 8).map(entry => loginRow(entry, false));
  const at = selectables.findIndex(item => !item.element.classList.contains('entry-row'));
  const where = at < 0 ? selectables.length : at;
  footerEl.querySelector('.others-row')?.remove();
  footerEl.hidden = footerEl.childElementCount === 0;
  selectables = selectables.filter(item => !item.element.classList.contains('others-row'));
  selectables.splice(where, 0, ...rows.map((element, index) => ({
    element, activate: (isTrusted: boolean) => selectEntry(others[index]!.uuid, isTrusted),
  })));
  entriesEl.append(...rows);
  if (selected < 0) selected = where;
  paintSelection();
  reportHeight();
}

async function renderLogins(seq: number, match: AccountMatch, generated: Promise<{ password: string } | undefined>): Promise<void> {
  const siteEntries = [...match.matches, ...match.others];
  openSearch = () => showSearch(siteEntries);
  const offered = match.mode === 'open' ? match.matches.slice(0, 5) : match.matches;
  const header = accountHeader(match);
  if (header) entriesEl.append(header);
  lastUsedUuid = match.mode === 'open' && match.matches.length > 1 ? match.lastUsed : undefined;
  if (kind !== 'newPassword' && match.mode === 'open' && !offered.length) {
    renderNothingSaved(siteEntries);
  } else {
    for (const entry of offered) entriesEl.append(loginRow(entry));
    if (match.mode === 'none') {
      entriesEl.append(node('p', 'empty save-later', t(language, offersToSave() ? 'noLoginsBody' : 'noLoginsQuiet')));
    }
  }
  if (kind === 'newPassword') {
    const ready = await generated;
    if (seq !== loadSeq) return;
    await renderGenerated(seq, ready?.password).catch(() => {});
    if (seq !== loadSeq) return;
  }
  // Step two of a sign-in: the one account being signed in to is already chosen,
  // so ↓ then Enter (or one click) fills it. Nothing is filled until then.
  if (match.mode === 'exact' && offered.length === 1 && kind !== 'newPassword') {
    selected = selectables.findIndex(item => item.element.dataset.uuid === offered[0]!.uuid);
  }
  const actions: HTMLElement[] = [];
  const others = match.mode === 'open' ? [] : match.others;
  if (others.length) {
    actions.push(action('footer-action others-row',
      t(language, 'anotherAccount', { count: others.length }), () => showOthers(others), 'user'));
  }
  const nothingSaved = !!entriesEl.querySelector('.nothing-saved');
  if (!nothingSaved) actions.push(action('footer-action', t(language, 'search'), () => showSearch(siteEntries), 'search'));
  if (kind === 'password' && !others.length) {
    actions.push(action('footer-action', t(language, 'newPassword'), () => void showNewPassword(), 'dice'));
  } else if (kind === 'username' && !others.length && !nothingSaved) {
    actions.push(action('footer-action', t(language, 'openQafl'), () => void openQafl(), 'vault'));
  }
  // Where the page waits for a passkey the foot is always there, so finding one changes no height.
  if (offersPasskey && !actions.length) actions.push(action('footer-action', t(language, 'openQafl'), () => void openQafl(), 'vault'));
  setFooter(...actions);
  if (offersPasskey) void showPasskey(seq, actions.at(-1)!);
}

/**
 * "Use a passkey": the page is waiting for one and the vault holds one for this site. It takes the
 * place of the foot's last button, so the page cannot read off the menu's size that there is one.
 * Choosing it passes the same gate as filling, then Qafl for desktop asks the person.
 */
async function showPasskey(seq: number, last: HTMLElement): Promise<void> {
  const { count } = await request('menuPasskeys', { token }).catch(() => ({ count: 0 }));
  if (seq !== loadSeq || !count || !last.isConnected) return;
  const at = selectables.findIndex(item => item.element === last);
  const use = action('footer-action use-passkey', t(language, 'usePasskey'),
    isTrusted => postToParent({ type: 'qafl:menu-passkey', isTrusted }), 'passkey');
  const added = selectables.pop()!;
  if (at >= 0) selectables[at] = added;
  else selectables.push(added);
  last.replaceWith(use);
  paintSelection();
}

/** `afterUnlock`: set when the person just unlocked from this menu (with that click's trust). */
async function load(afterUnlock?: boolean): Promise<void> {
  const seq = ++loadSeq;
  clearInterval(otpTimer);
  otpTimer = undefined;
  resetSearch();
  openSearch = undefined;
  clearConfirm();
  selectables = [];
  selected = -1;
  entriesEl.replaceChildren();
  setFooter();
  statusEl.textContent = '';
  menuEl.querySelector('.cross-notice')?.remove();
  const notice = crossNotice();
  if (notice) entriesEl.before(notice);
  applyAppearance();
  try {
    // Ask session, site logins, and (when needed) a generated password in parallel
    // so opening the menu on focus takes one round-trip instead of three.
    const sessionPromise = request('getSession', {});
    const loginsPromise = request('menuLogins', { token }).catch(error => ({ __err: error }));
    const genPromise = kind === 'newPassword'
      ? request('generate', { options: generatorOptions }).catch(() => undefined)
      : Promise.resolve(undefined);
    const settingsPromise = loadSettings().catch(() => undefined);

    const session: SessionState = await sessionPromise;
    if (seq !== loadSeq) return;
    lastSessionKind = session.connection.kind;
    if (session.connection.kind === 'locked') {
      renderLocked();
    } else if (session.connection.kind === 'disconnected') {
      renderNotRunning();
    } else if (session.connection.kind === 'unassociated') {
      renderNotPaired();
    } else {
      const [match, stored] = await Promise.all([loginsPromise, settingsPromise]);
      if (seq !== loadSeq) return;
      if ('__err' in match) throw match.__err;
      settings = stored;
      if (kind === 'otp') {
        const withCode = match.matches.filter(item => item.hasTotp);
        const renderedOtp = await renderOtp(seq, withCode);
        if (seq !== loadSeq) return;
        if (renderedOtp) {
          for (const entry of withCode.slice(1, 5)) entriesEl.append(loginRow(entry));
          if (afterUnlock !== undefined && withCode.length === 1) selectEntry(withCode[0]!.uuid, afterUnlock);
        } else {
          entriesEl.append(stateBlock('empty', 'open', node('strong', '', t(language, 'noCode')), t(language, 'noCodeBody'), []).root);
        }
      } else {
        await renderLogins(seq, match, genPromise);
        if (seq !== loadSeq) return;
        const sole = afterUnlock !== undefined && kind !== 'newPassword' ? soleLogin(match) : undefined;
        if (sole) selectEntry(sole.uuid, afterUnlock === true);
      }
    }
  } catch (error) {
    if (seq !== loadSeq) return;
    if (error instanceof Error && /locked/i.test(error.message)) {
      lastSessionKind = 'locked';
      entriesEl.replaceChildren();
      selectables = [];
      setFooter();
      renderLocked();
    } else {
      renderError();
    }
  }
  if (seq !== loadSeq) return;
  paintSelection();
  reportHeight();
  try { performance.mark('qafl:menu-rows-ready'); } catch {}
}

/** Whether the keyboard is in the menu or still in the page's field; the hints follow it. */
function paintKeyboard(inMenu: boolean): void {
  document.body.dataset.keys = inMenu ? 'menu' : 'page';
}

applyAppearance();
paintKeyboard(document.hasFocus?.() ?? false);
window.addEventListener('focus', () => paintKeyboard(true));
window.addEventListener('blur', () => paintKeyboard(false));
if (typeof ResizeObserver !== 'undefined') {
  new ResizeObserver(reportHeight).observe(document.body);
}
matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyAppearance);
if (paramLang === 'en' || paramLang === 'ar') {
  // Language arrived in the iframe URL from the content script: load right away.
  if (token) void load(); else renderError();
  void loadSettings().catch(() => undefined).then(stored => {
    const resolved = resolveLanguage(stored?.language);
    if (resolved !== language) {
      language = resolved;
      if (token) void load();
    }
    watchLanguage(next => {
      language = next;
      if (token) void load();
    }, language);
  });
} else {
  void loadSettings().catch(() => undefined).then(stored => {
    language = resolveLanguage(stored?.language);
    if (token) void load(); else renderError();
    watchLanguage(next => {
      language = next;
      if (token) void load();
    }, language);
  });
}

window.addEventListener('pagehide', () => {
  loadSeq += 1;
  clearInterval(otpTimer);
  otpTimer = undefined;
  clearTimeout(searchTimer);
  searchTimer = undefined;
});

chrome.runtime?.onMessage?.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged' || !token || unlockingInMenu) return;
  if (message.session.connection.kind === lastSessionKind) return;
  void load();
});

window.addEventListener('message', event => {
  const data = event.data as { type?: unknown; token?: unknown } | null;
  if (!data || typeof data !== 'object') return;
  if (event.source !== window.parent || data.token !== token) return;
  if (data.type === 'qafl:menu-focus') {
    if (selected < 0 && selectables.length) selected = 0;
    paintSelection();
  }
});

document.addEventListener('keydown', event => {
  // isTrusted is forwarded with Enter activation; the content script's gate
  // refuses untrusted selection. Arrows/Esc only move or close.
  const inSearch = !!searchInput && event.target === searchInput;
  if (event.key === 'Escape') {
    event.preventDefault();
    if (confirmEl) {
      clearConfirm();
      searchInput?.focus();
    } else if (searchInput?.value) {
      searchInput.value = '';
      searchInput.dispatchEvent(new window.Event('input'));
    } else {
      closeMenu();
    }
    return;
  }
  if (confirmEl) return;
  if (event.key === 'ArrowDown') {
    event.preventDefault();
    moveSelection(1);
  } else if (event.key === 'ArrowUp') {
    event.preventDefault();
    moveSelection(-1);
  } else if (event.key === 'Enter' && inSearch) {
    // Enter in the box takes the row the person arrowed to, else the first
    // result of what was typed. An empty box takes nothing.
    event.preventDefault();
    if (selected >= 0) {
      selectables[selected]?.activate(event.isTrusted);
    } else if (searchWaiting) {
      pendingEnter = event.isTrusted;
    } else if (searchInput?.value.trim() && resultsEl?.querySelector('.result-row')) {
      selectables[0]?.activate(event.isTrusted);
    }
  } else if (event.key === 'Enter' && selected >= 0) {
    // A button reached with Tab does its own job.
    const focused = (event.target as Element | null)?.closest?.('button');
    if (focused && !selectables[selected]?.element.contains(focused)) return;
    event.preventDefault();
    selectables[selected]?.activate(event.isTrusted);
  } else if (openSearch && !inSearch && event.key.length === 1 && event.key !== ' '
    && !event.ctrlKey && !event.metaKey && !event.altKey) {
    // Typing anywhere in the menu starts a search with that letter.
    openSearch();
  }
});
