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
  CLIPBOARD_CLEAR_CHOICES, request,
  type BackgroundEvent, type ClipboardClearSeconds, type LanguageSetting, type SessionState, type Settings,
} from '../shared/contract';
import { applyLanguage, resolveLanguage, watchLanguage, type UiLanguage } from '../shared/language';
import { refusedMoment } from '../shared/motion';
import { normalizeSettings } from '../shared/settings';
import { icon, liveMark } from '../shared/ui';
import { makeTranslator, type OptionsKey, type Translator } from './strings';
import { cleanSite } from './sites';

/**
 * Settings, on one page. It opens with a sentence that says what Qafl does in this browser, whose
 * choices are the settings themselves, then one table for the sites that differ.
 */

const main = document.querySelector<HTMLElement>('#settings')!;

let language: UiLanguage = resolveLanguage('auto');
let t: Translator = makeTranslator(language);
let session: SessionState | null = null;
let settings: Settings | null = null;
let commands: chrome.commands.Command[] = [];
/** Sites added here or set back to normal: they stay in the table until the page is opened again. */
const kept = new Set<string>();
let problemTimer: ReturnType<typeof setTimeout> | undefined;
/** What stands in the add-site field, so drawing the page again never empties it. */
let typedSite = '';

/** The table's columns: the list each one writes to, and the setting that turns it off everywhere. */
const RULES = [
  { list: 'fieldIconOffSites', everywhere: 'fieldIcon', head: 'ruleIcon' },
  { list: 'autoSignInOffSites', everywhere: 'autoSignIn', head: 'ruleSignIn' },
  { list: 'neverSaveSites', everywhere: 'offerToSave', head: 'ruleSave' },
] as const satisfies readonly { list: keyof Settings; everywhere: keyof Settings; head: OptionsKey }[];

function setLanguage(next: UiLanguage): void {
  language = next;
  t = makeTranslator(language);
  applyLanguage(document, language);
}

function applyTheme(): void {
  document.documentElement.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

function el<K extends keyof HTMLElementTagNameMap>(
  tag: K, className = '', ...children: (Node | string)[]
): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

/** Saves run one after the other, each from the settings the one before it left. */
let queue: Promise<unknown> = Promise.resolve();

function patch(change: (current: Settings) => Partial<Settings>, redraw: () => void = render): Promise<void> {
  const run = queue.then(async () => {
    if (!settings) return;
    try {
      settings = await request('setSettings', { patch: change(settings) });
      redraw();
    } catch {
      render();
      sayProblem();
    }
  });
  queue = run;
  return run;
}

/** Draws the page again and leaves the keyboard where it was. */
function render(): void {
  const focused = document.activeElement?.id;
  applyTheme();
  document.title = `${t('brand')} · ${t('settingsTitle')}`;
  main.replaceChildren(header(), sentence(), basics(), ...sites(), ...shortcuts(), ...about());
  if (focused) document.getElementById(focused)?.focus();
}

/**
 * The vault opened, locked or went away: only the logo's words and the versions say so. The rest of the page stays,
 * with an open list or a half-typed site in it.
 */
function renderSession(): void {
  document.querySelector('.page-title')?.replaceWith(header());
  document.querySelector('#about')?.replaceWith(aboutRow());
}

// --- The logo, and what it says ---

function connectionWords(): string {
  const connection = session?.connection;
  if (!connection) return t('connecting');
  if (connection.kind === 'unlocked') {
    return connection.databases[0] ? t('openVault', { vault: connection.databases[0] }) : t('open');
  }
  return t(connection.kind === 'locked' ? 'locked' : connection.kind === 'unassociated' ? 'notConnected' : 'notRunning');
}

function header(): HTMLElement {
  const words = el('p', 'page-state', connectionWords());
  words.id = 'page-state';
  words.setAttribute('role', 'status');
  const mark = liveMark(40, session?.connection.kind === 'unlocked' ? 'open' : 'locked');
  return el('header', 'page-title', mark, el('div', '', el('h1', '', t('settingsTitle')), words));
}

function sayProblem(): void {
  const words = document.querySelector<HTMLElement>('#page-state');
  const mark = document.querySelector<SVGSVGElement>('.page-title .live-mark');
  if (!words) return;
  words.textContent = t('error');
  words.dataset.problem = 'true';
  if (mark) refusedMoment(mark);
  clearTimeout(problemTimer);
  problemTimer = setTimeout(() => {
    const now = document.querySelector<HTMLElement>('#page-state');
    if (!now) return;
    now.textContent = connectionWords();
    delete now.dataset.problem;
  }, 5000);
}

// --- What Qafl does, as a sentence ---

/** A choice inside the sentence: the words are what is seen, the browser's own list does the choosing. */
function choice<T extends string>(
  id: string, label: OptionsKey, options: readonly (readonly [T, OptionsKey])[], current: T, onPick: (value: T) => void,
): HTMLElement {
  const words = el('span', 'choice-words', t(options.find(([value]) => value === current)![1]));
  words.setAttribute('aria-hidden', 'true');
  const select = el('select', 'choice-select');
  select.id = id;
  select.setAttribute('aria-label', t(label));
  select.disabled = !settings;
  for (const [value, text] of options) {
    const option = el('option', '', t(text));
    option.value = value;
    select.append(option);
  }
  select.value = current;
  select.addEventListener('change', () => onPick(select.value as T));
  return el('span', 'choice', words, icon('chevron', 16), select);
}

type InFields = 'click' | 'button' | 'quiet' | 'off';

function sentence(): HTMLElement {
  const now = settings ?? normalizeSettings({});
  const inFields: InFields = now.fieldIcon ? (now.openMenuOnFocus ? 'click' : 'button') : (now.openMenuOnFocus ? 'quiet' : 'off');
  const parts: Record<string, HTMLElement> = {
    fields: choice<InFields>('in-fields', 'inFields', [
      ['click', 'fieldsClick'], ['button', 'fieldsButton'], ['quiet', 'fieldsQuiet'], ['off', 'fieldsOff'],
    ], inFields, value => void patch(() => ({
      fieldIcon: value === 'click' || value === 'button',
      openMenuOnFocus: value === 'click' || value === 'quiet',
    }))),
    signIn: choice('sign-in', 'afterFilling', [['yes', 'signInYes'], ['no', 'signInNo']],
      now.autoSignIn ? 'yes' : 'no', value => void patch(() => ({ autoSignIn: value === 'yes' }))),
    save: choice('saving', 'newLogins', [['yes', 'saveYes'], ['no', 'saveNo']],
      now.offerToSave ? 'yes' : 'no', value => void patch(() => ({ offerToSave: value === 'yes' }))),
  };
  const words = el('p', 'sentence');
  // A choice keeps the comma after it, and in Arabic the "and" that is written joined to it.
  for (const piece of t('sentence').split(/(و?\{\w+\}[،,.]?)/)) {
    const [, and, name, stop] = /^(و?)\{(\w+)\}([،,.]?)$/.exec(piece) ?? [];
    if (!name) {
      words.append(piece);
      continue;
    }
    if (and) parts[name]!.querySelector('.choice-words')!.prepend(and);
    words.append(el('span', 'clause', parts[name]!, stop ?? ''));
  }
  return el('section', 'opening', words, el('p', 'fine', t(now.autoSignIn ? 'signInLimits' : 'signInOffNote')));
}

// --- Rows that every site shares ---

/** A segmented control: one pressed pill on a grey track. */
function segmented<T extends string | number>(
  id: string, label: string, hint: string, choices: readonly (readonly [T, string, string?])[], current: T,
  onPick: (value: T) => void,
): HTMLElement {
  const group = el('div', 'segmented');
  group.id = id;
  group.setAttribute('role', 'radiogroup');
  group.setAttribute('aria-label', label);
  group.setAttribute('aria-describedby', id + '-hint');
  choices.forEach(([value, text, lang], index) => {
    const option = el('button', 'segment', text);
    option.type = 'button';
    option.id = `${id}-${value}`;
    option.setAttribute('role', 'radio');
    option.dataset.value = String(value);
    option.setAttribute('aria-checked', String(value === current));
    option.tabIndex = value === current ? 0 : -1;
    option.disabled = !settings;
    if (lang) option.lang = lang;
    option.addEventListener('click', () => { if (value !== current) onPick(value); });
    option.addEventListener('keydown', event => {
      const [next, previous] = language === 'ar' ? ['ArrowLeft', 'ArrowRight'] : ['ArrowRight', 'ArrowLeft'];
      const step = event.key === next ? 1 : event.key === previous ? -1 : 0;
      if (!step) return;
      event.preventDefault();
      const [chosen] = choices[(index + step + choices.length) % choices.length]!;
      document.getElementById(`${id}-${chosen}`)?.focus();
      onPick(chosen);
    });
    group.append(option);
  });
  return group;
}

function line(title: string, detail: string, end?: Node, id?: string): HTMLElement {
  const words = el('span', 'line-text', el('span', '', title));
  if (detail) {
    const small = el('span', 'line-detail', detail);
    if (id) small.id = id + '-hint';
    words.append(small);
  }
  return el('div', 'line', words, ...(end ? [end] : []));
}

function basics(): HTMLElement {
  const now = settings ?? normalizeSettings({});
  const seconds = CLIPBOARD_CLEAR_CHOICES.map(value =>
    [value, value ? t('seconds', { seconds: value }) : t('never')] as const);
  return el('div', 'group',
    line(t('clipboardClear'), t('clipboardClearHint'), segmented<ClipboardClearSeconds>(
      'clipboard-clear', t('clipboardClear'), t('clipboardClearHint'), seconds, now.clipboardClearSeconds,
      value => void patch(() => ({ clipboardClearSeconds: value }))), 'clipboard-clear'),
    line(t('language'), t('languageHint'), segmented<LanguageSetting>(
      'language', t('language'), t('languageHint'),
      [['auto', t('languageAuto')], ['en', 'English', 'en'], ['ar', 'العربية', 'ar']], now.language, value => {
        // Applied at once; the saved setting re-labels every other open surface.
        setLanguage(resolveLanguage(value));
        void patch(() => ({ language: value }));
      }), 'language'));
}

// --- Sites with their own rules ---

function sitesInTable(now: Settings): string[] {
  return [...new Set([...RULES.flatMap(rule => now[rule.list]), ...kept])].sort((a, b) => a.localeCompare(b));
}

function siteRow(site: string, now: Settings): HTMLElement {
  const name = el('bdi', 'tech', site);
  name.dir = 'ltr';
  const head = el('th', 'site-name', name);
  head.scope = 'row';
  const cells = RULES.map((rule, index) => {
    const input = el('input', 'qafl-switch');
    input.type = 'checkbox';
    input.id = `rule-${index}-${site}`;
    input.setAttribute('role', 'switch');
    input.checked = now[rule.everywhere] && !now[rule.list].includes(site);
    input.disabled = !now[rule.everywhere];
    input.setAttribute('aria-label', t('ruleFor', { rule: t(rule.head), site }));
    if (input.disabled) input.title = t('offEverywhere');
    input.addEventListener('change', () => {
      kept.add(site);
      const on = input.checked;
      // The switch has already moved; nothing else on the page depends on it.
      void patch(current => ({
        [rule.list]: on ? current[rule.list].filter(item => item !== site) : [...new Set([...current[rule.list], site])],
      }), () => {});
    });
    return el('td', '', input);
  });
  const remove = el('button', 'ghost icon-button', icon('x', 16));
  remove.type = 'button';
  remove.className = 'ghost icon-button remove-site';
  remove.setAttribute('aria-label', t('removeSite', { site }));
  remove.title = t('removeSite', { site });
  remove.addEventListener('click', () => {
    kept.delete(site);
    const next = remove.closest('tr')?.nextElementSibling ?? remove.closest('tr')?.previousElementSibling;
    const nextId = next?.querySelector<HTMLElement>('.qafl-switch:not(:disabled)')?.id ?? 'add-site';
    void patch(current => Object.fromEntries(RULES
      .filter(rule => current[rule.list].includes(site))
      .map(rule => [rule.list, current[rule.list].filter(item => item !== site)])))
      .then(() => document.getElementById(nextId)?.focus());
  });
  return el('tr', '', head, ...cells, el('td', '', remove));
}

function addSite(): HTMLElement {
  const input = el('input', 'tech');
  input.id = 'add-site';
  input.type = 'text';
  input.inputMode = 'url';
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.dir = 'ltr';
  input.placeholder = 'example.com';
  input.value = typedSite;
  input.disabled = !settings;
  input.setAttribute('aria-describedby', 'add-site-help');
  const label = el('label', 'visually-hidden', t('addSite'));
  label.htmlFor = input.id;
  const help = el('p', 'fine', t('addSiteHelp'));
  help.id = 'add-site-help';
  help.setAttribute('role', 'status');
  const calm = () => {
    if (!input.hasAttribute('aria-invalid')) return;
    input.removeAttribute('aria-invalid');
    help.textContent = t('addSiteHelp');
    delete help.dataset.problem;
  };
  input.addEventListener('input', () => {
    typedSite = input.value;
    calm();
  });
  const add = el('button', 'quiet', t('add'));
  add.type = 'submit';
  add.disabled = !settings;
  const form = el('form', 'add-site', label, input, add, help);
  form.noValidate = true;
  form.addEventListener('submit', event => {
    event.preventDefault();
    const site = cleanSite(input.value);
    if (!site) {
      input.setAttribute('aria-invalid', 'true');
      help.textContent = t('invalidSite');
      help.dataset.problem = 'true';
      input.focus();
      return;
    }
    kept.add(site);
    typedSite = '';
    render();
    // Straight to what can be turned off there.
    [...document.querySelectorAll<HTMLInputElement>('.rules .qafl-switch')]
      .find(item => item.id.endsWith(`-${site}`) && /^rule-\d-/.test(item.id) && !item.disabled)?.focus();
  });
  return form;
}

function sites(): HTMLElement[] {
  const now = settings ?? normalizeSettings({});
  const rows = sitesInTable(now);
  const title = el('h2', '', t('sitesTitle'));
  title.id = 'sites-title';
  if (!rows.length) {
    return [title, el('div', 'group', el('div', 'line empty-sites', el('span', 'line-icon', icon('globe', 18)),
      el('span', 'line-text', el('span', '', t('noSites')), el('span', 'line-detail', t('noSitesHint'))))), addSite()];
  }
  const site = el('th', 'site-name', t('site'));
  const heads = RULES.map(rule => {
    const head = el('th', '', t(rule.head));
    if (!now[rule.everywhere]) head.append(el('span', 'line-detail', t('offEverywhere')));
    return head;
  });
  const last = el('td');
  const top = el('tr', '', site, ...heads, last);
  for (const head of [site, ...heads]) head.scope = 'col';
  const table = el('table', 'rules', el('thead', '', top), el('tbody', '', ...rows.map(row => siteRow(row, now))));
  table.setAttribute('aria-labelledby', title.id);
  return [title, table, addSite()];
}

// --- Shortcuts and versions ---

function commandLabel(command: chrome.commands.Command): string {
  if (command.name === '_execute_action') return t('shortcutOpenPopup');
  if (command.name === 'fill-login') return t('shortcutFillLogin');
  if (command.name === 'generate-password') return t('shortcutGeneratePassword');
  return command.description || command.name || '';
}

function isFirefoxBrowser(): boolean {
  try {
    if (chrome.runtime?.getURL?.('').startsWith('moz-extension://')) return true;
  } catch {
    // Ignore missing runtime.getURL.
  }
  return typeof navigator !== 'undefined' && /\bFirefox\//i.test(navigator.userAgent);
}

function shortcuts(): HTMLElement[] {
  const rows = commands.map(command => {
    const keys = command.shortcut?.trim();
    const shown = keys ? el('kbd', 'tech', keys) : el('span', 'line-count', t('shortcutNotSet'));
    if (keys) shown.dir = 'ltr';
    return line(commandLabel(command), '', shown);
  });
  if (isFirefoxBrowser()) {
    // Firefox lets no page open its shortcut settings.
    rows.push(line(t('manageShortcuts'), t('manageShortcutsFirefox')));
  } else {
    const manage = el('button', 'line line-button',
      el('span', 'line-text', t('manageShortcuts')), el('span', 'line-go', icon('external', 16)));
    manage.type = 'button';
    manage.id = 'manage-shortcuts';
    manage.addEventListener('click', () => {
      void chrome.tabs?.create({ url: 'chrome://extensions/shortcuts' })?.catch(() => {});
    });
    rows.push(manage);
  }
  return [el('h2', '', t('shortcuts')), el('div', 'group', ...rows)];
}

function aboutRow(): HTMLElement {
  const addon = chrome.runtime.getManifest?.().version ?? '?';
  const app = session?.desktopVersion;
  const compatibility = session?.compatibility;
  const versions = app ? t('versions', { addon, app }) : t('versionAlone', { addon });
  const words = compatibility === 'ok' ? t('compatOk')
    : compatibility === 'desktopTooOld' ? t('compatDesktopTooOld')
      : compatibility === 'extensionTooOld' ? t('compatExtensionTooOld') : t('compatUnknown');
  const old = compatibility === 'desktopTooOld' || compatibility === 'extensionTooOld';
  const row = line(versions, words, compatibility === 'ok' || old
    ? el('span', old ? 'about-old' : 'about-ok', icon(old ? 'warn' : 'check', 18)) : undefined);
  row.id = 'about';
  if (old) row.classList.add('line-warning');
  return row;
}

function about(): HTMLElement[] {
  return [el('h2', '', t('about')), el('div', 'group', aboutRow())];
}

async function boot(): Promise<void> {
  applyLanguage(document, language);
  render();
  const [sessionResult, settingsResult, commandsResult] = await Promise.allSettled([
    request('getSession', {}), request('getSettings', {}), Promise.resolve(chrome.commands?.getAll?.() ?? []),
  ]);
  if (sessionResult.status === 'fulfilled') session = sessionResult.value;
  if (commandsResult.status === 'fulfilled') commands = commandsResult.value;
  if (settingsResult.status === 'fulfilled') {
    settings = settingsResult.value;
    setLanguage(resolveLanguage(settings.language));
  }
  watchLanguage(next => {
    setLanguage(next);
    render();
  }, language);
  // A switch turned in the popup shows here too.
  chrome.storage?.onChanged?.addListener((changes, area) => {
    if (area !== 'sync' || !changes.settings || !settings) return;
    const next = normalizeSettings(changes.settings.newValue);
    if (JSON.stringify(next) === JSON.stringify(normalizeSettings(settings))) return;
    settings = next;
    render();
  });
  render();
  if (settingsResult.status === 'rejected') sayProblem();
}

matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyTheme);
chrome.runtime.onMessage.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged') return;
  session = message.session;
  renderSession();
});

void boot();
