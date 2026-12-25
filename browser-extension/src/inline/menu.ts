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

import { request } from '../shared/contract';
import type {
  AccountMatch, BackgroundEvent, EntrySecrets, EntrySummary, FieldKind, GeneratorOptions, SessionState,
} from '../shared/contract';
import { avatar, icon } from '../shared/ui';
import { tokenizePassword } from '../shared/generator';
import { t } from './strings';
import type { MenuLanguage } from './strings';
import { applyLanguage, resolveLanguage, watchLanguage } from '../shared/language';
import { loadSettings } from '../shared/settings';

/**
 * Inline menu page. Runs in an extension-origin iframe: it asks the
 * background for the logins itself (`siteLogins`, `secrets` for the code,
 * `generate`, `getSession`, `unlock`), so neither the page nor the content
 * script ever sees a secret. Selection is posted to the content script,
 * which applies the clickjacking gate before relaying it to the background.
 */

const params = new URLSearchParams(location.hash.replace(/^#/, ''));
const token = params.get('token') ?? '';
const kind = (params.get('kind') ?? 'password') as FieldKind;
const url = params.get('url') ?? '';
// Set when the field sits in a frame from another site than the page: the
// person sees both sites and confirms before anything is filled there.
const crossFrame = params.get('xframe') ?? '';
const crossTop = params.get('xtop') ?? '';
const paramLang = params.get('lang');
// Settings → Language (Automatic follows the browser); never the page's language.
let language: MenuLanguage = paramLang === 'en' || paramLang === 'ar' ? paramLang : resolveLanguage('auto');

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

const parentOrigin = () => location.ancestorOrigins?.[0] ?? '*';

function postToParent(message: Record<string, unknown>): void {
  window.parent.postMessage({ token, ...message }, parentOrigin());
}

function reportHeight(): void {
  // Measure the card, not the document: scrollHeight floors at the viewport.
  const card = document.querySelector('#menu');
  const height = card ? card.getBoundingClientRect().height : document.body.getBoundingClientRect().height;
  if (height > 0) postToParent({ type: 'qafl:resize', height });
}

function applyAppearance(): void {
  const dark = matchMedia('(prefers-color-scheme: dark)').matches;
  document.documentElement.dataset.theme = dark ? 'dark' : 'light';
  applyLanguage(document, language);
  entriesEl.setAttribute('aria-label', t(language, 'menuLabel'));
}

function node<K extends keyof HTMLElementTagNameMap>(tag: K, className = '', ...children: (Node | string)[]): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

function hostOf(entry: EntrySummary): string {
  try {
    return new URL(entry.url).hostname;
  } catch {
    return entry.database ?? '';
  }
}

function paintSelection(): void {
  selectables.forEach((item, index) => {
    const active = index === selected;
    item.element.dataset.active = String(active);
    item.element.setAttribute('aria-selected', String(active));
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

let confirmEl: HTMLElement | undefined;

function clearConfirm(): void {
  confirmEl?.remove();
  confirmEl = undefined;
  reportHeight();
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
  const fill = node('button', 'primary confirm-fill',
    withHosts(node('span', 'confirm-label'), t(language, 'crossFill', { frame: crossFrame }), [crossFrame]));
  fill.type = 'button';
  fill.addEventListener('click', event => send(event.isTrusted, true));
  fill.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      event.preventDefault();
      event.stopPropagation();
      send(event.isTrusted, true);
    }
  });
  const cancel = node('button', 'ghost confirm-cancel', t(language, 'cancel'));
  cancel.type = 'button';
  cancel.addEventListener('click', () => clearConfirm());
  bar.append(fill, cancel);
  document.querySelector('#menu')?.append(bar);
  confirmEl = bar;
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
 * and keeps its order inside Arabic text.
 */
function withHosts(element: HTMLElement, text: string, hosts: string[]): HTMLElement {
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
    const bdi = node('bdi', 'host tech', found);
    bdi.dir = 'ltr';
    element.append(bdi);
    rest = rest.slice(at + found.length);
  }
  return element;
}

function crossNotice(): HTMLElement | undefined {
  if (!crossFrame) return undefined;
  const text = t(language, 'crossNotice', { frame: crossFrame, top: crossTop || '?' });
  return withHosts(node('p', 'cross-notice'), text, [crossFrame, crossTop]);
}

function closeMenu(): void {
  postToParent({ type: 'qafl:menu-close' });
}

function status(message: string): void {
  statusEl.textContent = message;
  reportHeight();
}

/** The uuid of the login last picked on this site, tagged "Last used here". */
let lastUsedUuid: string | undefined;

function captionNode(username: string, host: string): HTMLElement {
  const small = node('small', 'tech');
  const parts = [username, host].filter(Boolean);
  parts.forEach((part, index) => {
    if (index > 0) small.append(' · ');
    const bdi = node('bdi', '', part);
    bdi.dir = 'ltr';
    small.append(bdi);
  });
  return small;
}

function loginRow(entry: EntrySummary, register = true): HTMLElement {
  const row = node('button', 'row entry-row');
  row.type = 'button';
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', 'false');
  const host = hostOf(entry);
  const info = node('span', 'row-info',
    node('strong', '', entry.title || entry.username),
    captionNode(entry.username, host));
  row.append(avatar(entry.title || entry.username), info);
  if (entry.uuid === lastUsedUuid) row.append(node('small', 'last-used-tag', t(language, 'lastUsedHere')));
  // Shown on the row that Enter fills (CSS, on the active row only).
  row.append(node('kbd', 'fill-hint', t(language, 'fillHint')));
  row.addEventListener('click', event => selectEntry(entry.uuid, event.isTrusted));
  row.dataset.uuid = entry.uuid;
  if (register) selectables.push({ element: row, activate: isTrusted => selectEntry(entry.uuid, isTrusted) });
  return row;
}

/**
 * "Other accounts": the site's remaining logins, folded away. They are
 * listed only after the person asks, and never first.
 */
function otherAccountsRow(others: EntrySummary[]): HTMLElement {
  const row = node('button', 'row others-row');
  row.type = 'button';
  row.setAttribute('aria-expanded', 'false');
  row.append(node('span', 'others-label', t(language, 'otherAccounts')), node('small', 'others-count', String(others.length)));
  const expand = () => {
    const at = Math.max(0, selectables.findIndex(item => item.element === row));
    const shown = others.slice(0, 8);
    const rows = shown.map(entry => loginRow(entry, false));
    row.replaceWith(...rows);
    selectables.splice(at, 1, ...rows.map((element, index) => ({
      element, activate: (isTrusted: boolean) => selectEntry(shown[index].uuid, isTrusted),
    })));
    selected = at;
    paintSelection();
    reportHeight();
  };
  row.addEventListener('click', expand);
  selectables.push({ element: row, activate: () => expand() });
  return row;
}

function accountHeader(match: AccountMatch): HTMLElement | undefined {
  if (!match.identifier || match.mode === 'open') return undefined;
  if (match.mode === 'none') {
    return withHosts(node('p', 'account-none'), t(language, 'noLoginFor', { account: match.identifier }), [match.identifier]);
  }
  return withHosts(node('p', 'account-for'), t(language, 'signingInAs', { account: match.identifier }), [match.identifier]);
}

/** Where search results go; replaced on each query. */
let resultsEl: HTMLElement | undefined;
let searchInput: HTMLInputElement | undefined;
let searchTimer: ReturnType<typeof setTimeout> | undefined;
let searchSeq = 0;
/** The rows below the box are not yet the ones for what it says. */
let searchWaiting = false;
/** Enter pressed while waiting (with that key press's trust): the first result runs it. */
let pendingEnter: boolean | undefined;

/** Results come after the search box in the keyboard order. */
function resultsStart(): number {
  const box = selectables.findIndex(item => item.element.classList.contains('search-box'));
  return box < 0 ? selectables.length : box + 1;
}

function pageHost(): string {
  try {
    return new URL(url).hostname;
  } catch {
    return '';
  }
}

function matchesQuery(entry: EntrySummary, query: string): boolean {
  const needle = query.toLocaleLowerCase();
  return [entry.title, entry.username, hostOf(entry)].some(value => (value ?? '').toLocaleLowerCase().includes(needle));
}

/**
 * A login saved for another site: filled here only after the person
 * confirms on a bar naming both sites, never pressed for them, and never
 * inside a frame from another site.
 */
function confirmOtherSite(entry: EntrySummary): void {
  clearConfirm();
  const saved = hostOf(entry) || entry.title;
  const site = pageHost();
  const bar = node('div', 'cross-confirm other-site-confirm');
  bar.setAttribute('role', 'group');
  const question = withHosts(node('p', 'other-site-question'), t(language, 'otherSiteFill', { saved, site }), [saved, site]);
  const fill = node('button', 'primary confirm-fill', t(language, 'fillHere'));
  fill.type = 'button';
  const send = (trusted: boolean) => postToParent({
    type: 'qafl:menu-select', uuid: entry.uuid, isTrusted: trusted, confirmed: true, otherSite: true,
  });
  fill.addEventListener('click', event => send(event.isTrusted));
  fill.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      event.preventDefault();
      event.stopPropagation();
      send(event.isTrusted);
    }
  });
  const cancel = node('button', 'ghost confirm-cancel', t(language, 'cancel'));
  cancel.type = 'button';
  cancel.addEventListener('click', () => clearConfirm());
  bar.append(question, node('span', 'confirm-actions', fill, cancel));
  document.querySelector('#menu')?.append(bar);
  confirmEl = bar;
  fill.focus();
  reportHeight();
}

function resultRow(entry: EntrySummary, forSite: boolean): HTMLElement {
  const row = node('button', 'row entry-row result-row');
  row.type = 'button';
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', 'false');
  const host = hostOf(entry);
  row.append(avatar(entry.title || entry.username), node('span', 'row-info',
    node('strong', '', entry.title || entry.username),
    captionNode(entry.username, host)));
  if (!forSite) row.append(node('small', 'other-site-tag', t(language, 'otherSite')));
  const activate = (isTrusted: boolean) => (forSite ? selectEntry(entry.uuid, isTrusted) : confirmOtherSite(entry));
  row.addEventListener('click', event => activate(event.isTrusted));
  row.dataset.uuid = entry.uuid;
  selectables.push({ element: row, activate });
  return row;
}

async function runSearch(query: string, siteEntries: EntrySummary[]): Promise<void> {
  const seq = ++searchSeq;
  const siteIds = new Set(siteEntries.map(entry => entry.uuid));
  let found: EntrySummary[] = [];
  try {
    found = await request('search', { query, limit: 8 });
  } catch {
    found = [];
  }
  if (seq !== searchSeq || !resultsEl) return;
  // The site's own logins first (also when the desktop cannot search the vault).
  const local = siteEntries.filter(entry => matchesQuery(entry, query));
  const seen = new Set<string>();
  const merged = [...local, ...found].filter(entry => !seen.has(entry.uuid) && !!seen.add(entry.uuid));
  // Another site's login is never offered inside a frame from another site.
  const offered = merged.filter(entry => siteIds.has(entry.uuid) || !crossFrame).slice(0, 6);
  selectables = selectables.slice(0, resultsStart());
  // A login above the box that the person arrowed to meanwhile stays chosen.
  if (selected >= resultsStart()) selected = -1;
  resultsEl.replaceChildren();
  if (!offered.length) {
    resultsEl.append(node('p', 'empty no-results', t(language, 'noResults')));
  } else {
    for (const entry of offered) resultsEl.append(resultRow(entry, siteIds.has(entry.uuid)));
  }
  paintSelection();
  reportHeight();
  searchWaiting = false;
  const enter = pendingEnter;
  pendingEnter = undefined;
  if (enter !== undefined) selectables[resultsStart()]?.activate(enter);
}

function clearSearch(): void {
  clearTimeout(searchTimer);
  searchSeq += 1;
  searchWaiting = false;
  pendingEnter = undefined;
  if (searchInput) searchInput.value = '';
  resultsEl?.replaceChildren();
  selectables = selectables.slice(0, resultsStart());
  clearConfirm();
  reportHeight();
}

/** A search box over the whole vault; matches for another site ask before filling. */
function searchBox(siteEntries: EntrySummary[]): HTMLElement {
  const box = node('div', 'search-box');
  const input = node('input', 'search-input');
  input.type = 'search';
  input.id = 'menu-search';
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.placeholder = t(language, 'searchQafl');
  input.setAttribute('aria-label', t(language, 'searchLabel'));
  input.addEventListener('input', () => {
    clearTimeout(searchTimer);
    clearConfirm();
    pendingEnter = undefined;
    selected = -1;
    paintSelection();
    const query = input.value.trim();
    if (!query) {
      clearSearch();
      return;
    }
    searchWaiting = true;
    searchTimer = setTimeout(() => void runSearch(query, siteEntries), 120);
  });
  searchInput = input;
  resultsEl = node('div', 'search-results');
  resultsEl.setAttribute('role', 'group');
  box.append(input);
  selectables.push({ element: box, activate: () => input.focus() });
  const wrap = node('div', 'search-wrap', box, resultsEl);
  return wrap;
}

/** The site's own label above its logins: "FOR EXAMPLE.COM" (open mode only). */
function siteLabel(match: AccountMatch): HTMLElement | undefined {
  const host = pageHost();
  if (match.mode !== 'open' || !match.matches.length || !host) return undefined;
  return withHosts(node('p', 'section-label'), t(language, 'forSite', { site: host }), [host]);
}

const footerEl = (() => {
  const footer = node('div', 'menu-footer');
  footer.hidden = true;
  document.querySelector('#menu')?.append(footer);
  return footer;
})();

async function openQafl(): Promise<void> {
  try {
    await chrome.action.openPopup();
    closeMenu();
  } catch {
    status(t(language, 'openQaflFailed'));
  }
}

/** Two halves of one bar: "Open Qafl" | "Generate password" (new-password fields) or "Search all logins". */
function footerActions(): HTMLElement[] {
  const open = node('button', 'footer-action', t(language, 'openQaflAction'));
  open.type = 'button';
  open.addEventListener('click', () => void openQafl());
  const second = node('button', 'footer-action',
    t(language, kind === 'newPassword' ? 'generatePassword' : 'searchAll'));
  second.type = 'button';
  second.addEventListener('click', () => {
    if (kind === 'newPassword') {
      document.querySelector<HTMLButtonElement>('.generated-row .regenerate')?.click();
      selected = selectables.findIndex(item => item.element.classList.contains('generated-row'));
      paintSelection();
    } else {
      searchInput?.focus();
    }
  });
  return [open, node('span', 'footer-sep'), second];
}

function divider(): HTMLElement {
  return node('div', 'divider');
}

const generatorOptions: GeneratorOptions = {
  mode: 'password', length: 20, letters: true, digits: true, symbols: true,
  avoidLookAlikes: true, words: 3, separator: '-', capitalize: true,
};

function passwordPreview(password: string): HTMLElement {
  const preview = node('span', 'password-preview tech');
  preview.dir = 'ltr';
  for (const character of password.slice(0, 5)) {
    const part = tokenizePassword(character)[0];
    preview.append(node('span', part.kind, character));
  }
  preview.append(node('span', 'preview-dots', '…'));
  return preview;
}

async function renderGenerated(seq: number, prefetched?: string): Promise<void> {
  let generated = prefetched ?? (await request('generate', { options: generatorOptions })).password;
  if (seq !== loadSeq) return;
  const row = node('div', 'row generated-row');
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', 'false');
  const main = node('button', 'generated-main');
  main.type = 'button';
  const previewSlot = node('span', 'preview-slot');
  const paintPreview = () => previewSlot.replaceChildren(passwordPreview(generated));
  paintPreview();
  main.append(node('strong', '', t(language, 'strongPassword')), previewSlot);
  main.addEventListener('click', event => selectGenerated(generated, event.isTrusted));
  const regenerate = node('button', 'ghost icon-button regenerate');
  regenerate.type = 'button';
  regenerate.setAttribute('aria-label', t(language, 'generateAnother'));
  regenerate.title = t(language, 'generateAnother');
  regenerate.append(icon('refresh', 16));
  regenerate.addEventListener('click', async () => {
    try {
      generated = (await request('generate', { options: generatorOptions })).password;
      paintPreview();
      reportHeight();
    } catch {
      status(t(language, 'error'));
    }
  });
  row.append(main, regenerate);
  selectables.unshift({ element: row, activate: isTrusted => selectGenerated(generated, isTrusted) });
  entriesEl.prepend(row);
}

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

  const box = node('div', 'otp-box');
  box.setAttribute('role', 'option');
  box.setAttribute('aria-selected', 'false');
  const code = node('div', 'otp-code tech', groupCode(secrets.totp));
  code.dir = 'ltr';
  const ring = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  ring.setAttribute('viewBox', '0 0 36 36');
  ring.classList.add('otp-ring');
  ring.setAttribute('aria-hidden', 'true');
  const track = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
  track.setAttribute('cx', '18'); track.setAttribute('cy', '18'); track.setAttribute('r', '15.5');
  track.classList.add('ring-track');
  const arc = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
  arc.setAttribute('cx', '18'); arc.setAttribute('cy', '18'); arc.setAttribute('r', '15.5');
  arc.classList.add('ring-arc');
  const circumference = 2 * Math.PI * 15.5;
  arc.style.strokeDasharray = String(circumference);
  ring.append(track, arc);
  const fill = node('button', 'primary fill-code', t(language, 'fillCode'));
  fill.type = 'button';
  fill.addEventListener('click', event => selectEntry(entry.uuid, event.isTrusted));
  box.append(code, node('span', 'otp-meta', ring, fill));
  selectables.push({ element: box, activate: isTrusted => selectEntry(entry.uuid, isTrusted) });
  entriesEl.append(box);

  const paint = () => {
    if (seq !== loadSeq) {
      clearInterval(otpTimer);
      otpTimer = undefined;
      return;
    }
    remaining = Math.max(0, Math.ceil((expiresAt - Date.now()) / 1000));
    arc.style.strokeDashoffset = String(circumference * (1 - remaining / period));
    code.title = t(language, 'codeRefreshes', { seconds: remaining });
    if (remaining <= 0 && !refreshing) {
      refreshing = true;
      void (async () => {
        try {
          const fresh = await request('secrets', { uuid: entry.uuid, fields: ['totp'] });
          if (seq !== loadSeq) return;
          if (fresh.totp) {
            code.textContent = groupCode(fresh.totp);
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

async function renderLocked(): Promise<void> {
  const row = node('button', 'row locked-row');
  row.type = 'button';
  row.append(t(language, 'unlockToFill'));
  const unlockThenFill = async (isTrusted: boolean) => {
    unlockingInMenu = true;
    try {
      await request('unlock', {});
      // "Unlock Qafl to fill": once unlocked, carry on with the fill the
      // person asked for when one login is clearly the one.
      await load(isTrusted);
    } catch {
      status(t(language, 'error'));
    } finally {
      unlockingInMenu = false;
    }
  };
  row.addEventListener('click', event => void unlockThenFill(event.isTrusted));
  selectables.push({ element: row, activate: isTrusted => void unlockThenFill(isTrusted) });
  entriesEl.append(row);
}

/**
 * After "Unlock Qafl to fill": the login to fill without asking again, when
 * exactly one fits (the signing-in account's, or the site's only login).
 */
function soleLogin(match: AccountMatch): EntrySummary | undefined {
  if (match.mode === 'exact' && match.matches.length === 1) return match.matches[0];
  if (match.mode === 'open' && match.matches.length === 1 && !match.others.length) return match.matches[0];
  return undefined;
}

/** `afterUnlock`: set when the person just unlocked from this menu (with that click's trust). */
async function load(afterUnlock?: boolean): Promise<void> {
  const seq = ++loadSeq;
  clearInterval(otpTimer);
  otpTimer = undefined;
  clearTimeout(searchTimer);
  searchTimer = undefined;
  searchSeq += 1;
  searchWaiting = false;
  pendingEnter = undefined;
  resultsEl = undefined;
  searchInput = undefined;
  selectables = [];
  selected = -1;
  entriesEl.replaceChildren();
  footerEl.hidden = true;
  footerEl.replaceChildren();
  statusEl.textContent = '';
  document.querySelector('.cross-notice')?.remove();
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

    const session: SessionState = await sessionPromise;
    if (seq !== loadSeq) return;
    lastSessionKind = session.connection.kind;
    if (session.connection.kind === 'locked') {
      await renderLocked();
    } else if (session.connection.kind !== 'unlocked') {
      entriesEl.append(node('p', 'empty', t(language,
        session.connection.kind === 'disconnected' ? 'connectDesktop' : 'unavailable')));
    } else if (kind === 'otp') {
      const loginsResult = await loginsPromise;
      if (seq !== loadSeq) return;
      if ('__err' in loginsResult) throw loginsResult.__err;
      const match = loginsResult;
      const withCode = match.matches.filter(item => item.hasTotp);
      const renderedOtp = await renderOtp(seq, withCode);
      if (seq !== loadSeq) return;
      if (renderedOtp && withCode.length > 1) {
        // Several accounts have a code: say whose this one is, and offer the others.
        const shown = withCode[0].username || withCode[0].title;
        entriesEl.prepend(withHosts(node('p', 'account-for'), shown, [shown]));
        for (const entry of withCode.slice(1, 5)) entriesEl.append(loginRow(entry));
      }
      if (!renderedOtp) entriesEl.append(node('p', 'empty', t(language, 'noCode')));
      else if (afterUnlock !== undefined) {
        if (withCode.length === 1) selectEntry(withCode[0].uuid, afterUnlock);
      }
    } else {
      // Only the account being signed in to, when one is known; the site's
      // other logins wait behind "Other accounts" and are never first.
      const [loginsResult, genResult] = await Promise.all([loginsPromise, genPromise]);
      if (seq !== loadSeq) return;
      if ('__err' in loginsResult) throw loginsResult.__err;
      const match = loginsResult;
      if (kind === 'newPassword') {
        await renderGenerated(seq, genResult?.password).catch(() => {});
        if (seq !== loadSeq) return;
      }
      lastUsedUuid = match.mode === 'open' ? match.lastUsed : undefined;
      const header = accountHeader(match) ?? siteLabel(match);
      if (header) entriesEl.append(header);
      const offered = match.mode === 'open' ? match.matches.slice(0, 5) : match.matches;
      if (!offered.length && match.mode !== 'none') {
        entriesEl.append(node('p', 'empty', t(language, 'noLogins')));
      } else {
        for (const entry of offered) entriesEl.append(loginRow(entry));
      }
      // Step two of a sign-in: the one account being signed in to is already chosen,
      // so ↓ then Enter (or one click) fills it. Nothing is filled until then.
      if (match.mode === 'exact' && offered.length === 1 && kind !== 'newPassword') {
        selected = selectables.findIndex(item => item.element.dataset.uuid === offered[0].uuid);
      }
      if (match.mode === 'none') entriesEl.append(node('p', 'empty save-later', t(language, 'saveAfterSignIn')));
      if (match.mode !== 'open' && match.others.length) entriesEl.append(otherAccountsRow(match.others));
      entriesEl.append(divider());
      entriesEl.append(searchBox([...match.matches, ...match.others]));
      footerEl.replaceChildren(...footerActions());
      footerEl.hidden = false;
      const sole = afterUnlock !== undefined && kind !== 'newPassword' ? soleLogin(match) : undefined;
      if (sole) selectEntry(sole.uuid, afterUnlock === true);
    }
  } catch (error) {
    if (seq !== loadSeq) return;
    if (error instanceof Error && /locked/i.test(error.message)) {
      lastSessionKind = 'locked';
      entriesEl.replaceChildren();
      selectables = [];
      await renderLocked();
    } else {
      entriesEl.replaceChildren(node('p', 'empty', t(language, 'error')));
    }
  }
  if (seq !== loadSeq) return;
  paintSelection();
  reportHeight();
  try { performance.mark('qafl:menu-rows-ready'); } catch {}
}

applyAppearance();
if (typeof ResizeObserver !== 'undefined') {
  new ResizeObserver(reportHeight).observe(document.body);
}
matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyAppearance);
if (paramLang === 'en' || paramLang === 'ar') {
  // Language arrived in the iframe URL from the content script: load right away.
  if (token) void load(); else status(t(language, 'error'));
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
    if (token) void load(); else status(t(language, 'error'));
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
    if (confirmEl) clearConfirm();
    else if (searchInput?.value) clearSearch();
    else closeMenu();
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
    // Enter in the box activates whichever row the user highlighted (including
    // a login row above the search box), else the first search result.
    event.preventDefault();
    const start = resultsStart();
    const boxIndex = start - 1;
    if (searchWaiting && !(selected >= 0 && selected < boxIndex)) {
      pendingEnter = event.isTrusted;
      return;
    }
    const pick = selected >= 0 && selected !== boxIndex
      ? selected
      : (selectables.length > start ? start : -1);
    if (pick >= 0) selectables[pick]?.activate(event.isTrusted);
  } else if (event.key === 'Enter' && selected >= 0) {
    event.preventDefault();
    selectables[selected]?.activate(event.isTrusted);
  } else if (searchInput && !inSearch && event.key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
    // Typing anywhere in the menu starts a search.
    searchInput.focus();
  }
});
