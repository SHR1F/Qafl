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
  type SessionState,
  type Settings,
} from '../shared/contract';
import { applyLanguage, resolveLanguage, watchLanguage, type UiLanguage } from '../shared/language';
import { CLIPBOARD_CLEAR_CHOICES, type ClipboardClearSeconds, type LanguageSetting } from '../shared/contract';
import { en as STRINGS_EN, makeTranslator, type OptionsKey, type Translator } from './strings';
import { crest } from '../shared/ui';
import { cleanSite } from './sites';

const main = document.querySelector<HTMLElement>('#settings')!;
const feedback = document.querySelector<HTMLElement>('#feedback')!;

let language: UiLanguage = resolveLanguage('auto');
let t: Translator = makeTranslator(language);

function setLanguage(next: UiLanguage): void {
  language = next;
  t = makeTranslator(language);
  applyLanguage(document, language);
}

let session: SessionState | null = null;
let settings: Settings | null = null;
let commands: chrome.commands.Command[] = [];
let working = false;
let timer: ReturnType<typeof setTimeout> | undefined;

function applyTheme(): void {
  document.documentElement.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches
    ? 'dark'
    : 'light';
}

function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className = '',
  ...children: (Node | string)[]
): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

function showError(): void {
  feedback.textContent = t('error');
  feedback.hidden = false;
  clearTimeout(timer);
  timer = setTimeout(() => {
    feedback.hidden = true;
  }, 3500);
}

async function patch(patchValue: Partial<Settings>, focusId?: string): Promise<void> {
  if (working) return;
  working = true;
  render();
  try {
    settings = await request('setSettings', { patch: patchValue });
  } catch {
    showError();
  } finally {
    working = false;
    render();
    if (focusId) document.getElementById(focusId)?.focus();
  }
}

/**
 * A settings section in the Linear style (polish guide §D): a heading and a
 * one-line explanation on the canvas, then one bordered card of rows.
 */
function section(title: OptionsKey, ...rows: HTMLElement[]): HTMLElement {
  const descriptionKey = (title + 'Description') as OptionsKey;
  const heading = el('h2', 'card-title', t(title));
  heading.id = 'section-' + title;
  const head = el('div', 'section-head', heading);
  if (descriptionKey in STRINGS_EN) head.append(el('p', 'section-description', t(descriptionKey)));
  const card = el('div', 'card', ...rows);
  const wrap = el('section', 'settings-section', head, card);
  wrap.setAttribute('aria-labelledby', heading.id);
  return wrap;
}

/** A segmented control: one pressed pill on a grey track (polish rule 6). */
function segmented<T extends string | number>(
  id: string, label: string, choices: Array<[T, string, string?]>, current: T, onPick: (value: T) => void,
): HTMLElement {
  const group = el('div', 'segmented');
  group.id = id;
  group.setAttribute('role', 'radiogroup');
  group.setAttribute('aria-label', label);
  for (const [value, text, lang] of choices) {
    const option = el('button', 'segment', text);
    option.type = 'button';
    option.setAttribute('role', 'radio');
    option.dataset.value = String(value);
    option.setAttribute('aria-checked', String(value === current));
    option.tabIndex = value === current ? 0 : -1;
    option.disabled = working || !settings;
    if (lang) option.lang = lang;
    option.addEventListener('click', () => { if (value !== current) onPick(value); });
    option.addEventListener('keydown', event => {
      const keys = document.documentElement.dir === 'rtl' ? ['ArrowLeft', 'ArrowRight'] : ['ArrowRight', 'ArrowLeft'];
      const step = event.key === keys[0] ? 1 : event.key === keys[1] ? -1 : 0;
      if (!step) return;
      event.preventDefault();
      const index = (choices.findIndex(([choice]) => choice === value) + step + choices.length) % choices.length;
      onPick(choices[index][0]);
    });
    group.append(option);
  }
  return group;
}

function toggle(
  id: string,
  key: 'fieldIcon' | 'openMenuOnFocus' | 'offerToSave' | 'autoSignIn',
  label: OptionsKey,
  hint?: OptionsKey,
): HTMLElement {
  const input = el('input', 'setting-toggle');
  input.id = id;
  input.type = 'checkbox';
  input.setAttribute('role', 'switch');
  input.checked = settings?.[key] ?? false;
  input.disabled = working || !settings;
  input.addEventListener('change', () => void patch({ [key]: input.checked }, id));
  const text = el('label', '', t(label));
  text.htmlFor = id;
  if (!hint) return el('div', 'row', text, input);
  const hintEl = el('p', 'row-hint', t(hint));
  hintEl.id = id + '-hint';
  input.setAttribute('aria-describedby', hintEl.id);
  return el('div', 'row row-with-hint', el('div', 'row-text', text, hintEl), input);
}

/** Add a site to a per-site list: a domain field and an Add button. */
function addSiteRow(id: string, label: OptionsKey, sites: string[], patchFor: (sites: string[]) => Partial<Settings>): HTMLElement {
  const input = el('input', 'site-input tech');
  input.id = id;
  input.type = 'text';
  input.inputMode = 'url';
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.dir = 'ltr';
  input.placeholder = 'example.com';
  input.disabled = working || !settings;
  const add = el('button', 'ghost add-site', t('add'));
  add.type = 'button';
  add.disabled = working || !settings;
  const errorEl = el('p', 'row-hint');
  errorEl.id = id + '-error';
  errorEl.setAttribute('role', 'alert');
  errorEl.hidden = true;
  const clearInvalid = () => {
    if (input.getAttribute('aria-invalid') === 'true') {
      input.removeAttribute('aria-invalid');
      input.removeAttribute('aria-describedby');
      errorEl.hidden = true;
      errorEl.textContent = '';
    }
  };
  input.addEventListener('input', clearInvalid);
  const submit = () => {
    const site = cleanSite(input.value);
    if (!site) {
      input.setAttribute('aria-invalid', 'true');
      input.setAttribute('aria-describedby', errorEl.id);
      errorEl.textContent = t('invalidSite');
      errorEl.hidden = false;
      input.focus();
      return;
    }
    clearInvalid();
    void patch(patchFor([...new Set([...sites, site])]), id);
  };
  add.addEventListener('click', submit);
  input.addEventListener('keydown', event => {
    if (event.key === 'Enter') submit();
  });
  const text = el('label', '', t(label));
  text.htmlFor = id;
  return el('div', 'row add-site-row', el('div', 'row-text', text, errorEl), el('div', 'add-site-controls', input, add));
}


function siteList(
  heading: OptionsKey,
  headingId: string,
  sites: string[],
  emptyText: OptionsKey,
  patchFor: (sites: string[]) => Partial<Settings>,
): HTMLElement[] {
  const title = el('h3', 'list-title', t(heading));
  title.id = headingId;
  title.tabIndex = -1;
  if (!sites.length) {
    const empty = el('p', 'empty', t(emptyText));
    empty.id = headingId;
    empty.tabIndex = -1;
    return [el('div', 'row', empty)];
  }
  return [
    el('div', 'row list-heading-row', title),
    ...sites.map(site => {
      const remove = el('button', 'ghost remove-site', t('remove'));
      remove.type = 'button';
      remove.setAttribute('aria-label', t('removeSite', { site }));
      remove.disabled = working;
      remove.addEventListener('click', () =>
        void patch(patchFor(sites.filter(item => item !== site)), headingId),
      );
      return el('div', 'row', el('bdi', 'site tech', site), remove);
    }),
  ];
}

/** Settings → Language: Automatic (the browser's language), English, العربية. */
function languageRow(): HTMLElement {
  const current = settings?.language ?? 'auto';
  const control = segmented<LanguageSetting>('language', t('language'), [
    ['auto', t('languageAutoShort')], ['en', 'English', 'en'], ['ar', 'العربية', 'ar'],
  ], current, value => {
    // Apply at once; the saved setting re-labels every other open surface.
    setLanguage(resolveLanguage(value));
    void patch({ language: value }, 'language');
  });
  const label = el('span', 'row-label', t('language'));
  label.id = 'language-label';
  const hint = el('p', 'row-hint', t('languageHint'));
  hint.id = 'language-hint';
  control.setAttribute('aria-describedby', hint.id);
  return el('div', 'row row-with-hint', el('div', 'row-text', label, hint), control);
}

function clipboardRow(): HTMLElement {
  const current = settings?.clipboardClearSeconds ?? 30;
  const choices = CLIPBOARD_CLEAR_CHOICES.map(seconds =>
    [seconds, seconds ? t('seconds', { seconds }) : t('never')] as [ClipboardClearSeconds, string]);
  const control = segmented<ClipboardClearSeconds>('clipboard-clear', t('clipboardClear'), choices, current,
    value => void patch({ clipboardClearSeconds: value }, 'clipboard-clear'));
  const hint = el('p', 'row-hint', t('clipboardClearHint'));
  hint.id = 'clipboard-clear-hint';
  control.setAttribute('aria-describedby', hint.id);
  return el('div', 'row row-with-hint', el('div', 'row-text', el('span', 'row-label', t('clipboardClear')), hint), control);
}

function commandLabel(command: chrome.commands.Command): string {
  if (command.name === '_execute_action') return t('shortcutOpenPopup');
  if (command.name === 'fill-login') return t('shortcutFillLogin');
  if (command.name === 'generate-password') return t('shortcutGeneratePassword');
  return command.description || command.name || '';
}

function valueRow(label: OptionsKey, value: string): HTMLElement {
  return el('div', 'row', el('span', 'row-label', t(label)), el('span', 'row-value tech', value));
}

function isFirefoxBrowser(): boolean {
  try {
    if (chrome.runtime?.getURL?.('').startsWith('moz-extension://')) return true;
  } catch {
    // Ignore missing runtime.getURL.
  }
  return typeof navigator !== 'undefined' && /\bFirefox\//i.test(navigator.userAgent);
}

function render(): void {
  applyTheme();
  document.title = `${t('brand')} · ${t('settingsTitle')}`;
  main.replaceChildren();

  // The real Qafl mark (docs/design/qafl-logo/qafl-app.svg), never a typed letter.
  const pageTitle = el(
    'div',
    'page-title',
    crest(40),
    el('div', 'page-title-text', el('h1', '', t('settingsTitle')), el('p', '', t('pageDescription'))),
  );
  main.append(pageTitle);
  main.append(section('general', languageRow()));

  main.append(
    section(
      'autofill',
      toggle('field-icon', 'fieldIcon', 'fieldIcon', 'fieldIconHint'),
      toggle('open-menu-on-focus', 'openMenuOnFocus', 'openMenuOnFocus', 'openMenuOnFocusHint'),
      toggle('auto-sign-in', 'autoSignIn', 'autoSignIn', 'autoSignInHint'),
      addSiteRow('auto-sign-in-off-site', 'autoSignInOffAdd', settings?.autoSignInOffSites ?? [],
        sites => ({ autoSignInOffSites: sites })),
      ...siteList(
        'autoSignInOffSites',
        'auto-sign-in-off-title',
        settings?.autoSignInOffSites ?? [],
        'noAutoSignInOffSites',
        sites => ({ autoSignInOffSites: sites }),
      ),
      ...siteList(
        'iconExceptions',
        'icon-exceptions-title',
        settings?.fieldIconOffSites ?? [],
        'noExceptions',
        sites => ({ fieldIconOffSites: sites }),
      ),
    ),
    section(
      'saving',
      toggle('offer-to-save', 'offerToSave', 'offerToSave', 'offerToSaveHint'),
      ...siteList(
        'neverSaveSites',
        'never-save-title',
        settings?.neverSaveSites ?? [],
        'noNeverSaveSites',
        sites => ({ neverSaveSites: sites }),
      ),
    ),
    section('clipboard', clipboardRow()),
  );

  const shortcutsFooter = isFirefoxBrowser()
    ? el('div', 'row', el('p', 'row-hint manage-shortcuts-firefox', t('manageShortcutsFirefox')))
    : (() => {
        const manage = el('button', 'ghost manage-shortcuts', t('manageShortcuts'));
        manage.type = 'button';
        manage.addEventListener('click', () => {
          void chrome.tabs?.create({ url: 'chrome://extensions/shortcuts' })?.catch(() => {});
        });
        return el('div', 'row', el('span', ''), manage);
      })();
  main.append(
    section(
      'shortcuts',
      ...(commands.length
        ? commands.map(command =>
            el(
              'div',
              'row',
              el('span', '', commandLabel(command)),
              command.shortcut?.trim()
                ? el('kbd', 'shortcut-key tech', command.shortcut)
                : el('span', 'caption', t('shortcutNotSet')),
            ),
          )
        : [el('div', 'row', el('span', 'caption', t('shortcutNotSet')))]),
      shortcutsFooter,
    ),
  );

  let compatibility = t('compatUnknown');
  if (session?.compatibility === 'ok') compatibility = t('compatOk');
  else if (session?.compatibility === 'desktopTooOld') compatibility = t('compatDesktopTooOld');
  else if (session?.compatibility === 'extensionTooOld') compatibility = t('compatExtensionTooOld');
  const connection =
    session?.connection.kind === 'unlocked'
      ? t('statusUnlocked')
      : session?.connection.kind === 'locked'
        ? t('statusLocked')
        : session?.connection.kind === 'unassociated'
          ? t('statusUnassociated')
          : t('statusDisconnected');
  const extensionVersion = chrome.runtime.getManifest?.().version ?? t('unknown');
  main.append(
    section(
      'about',
      valueRow('extensionVersion', extensionVersion),
      valueRow('desktopVersion', session?.desktopVersion ?? t('unknown')),
      valueRow('protocol', session ? String(session.protocol) : t('unknown')),
      valueRow('compatibility', compatibility),
      valueRow('connection', connection),
    ),
  );
}

async function boot(): Promise<void> {
  applyLanguage(document, language);
  applyTheme();
  render();
  const [sessionResult, settingsResult] = await Promise.allSettled([
    request('getSession', {}),
    request('getSettings', {}),
  ]);
  if (sessionResult.status === 'fulfilled') session = sessionResult.value;
  if (settingsResult.status === 'fulfilled') {
    settings = settingsResult.value;
    setLanguage(resolveLanguage(settings.language));
  }
  watchLanguage(next => {
    setLanguage(next);
    render();
  }, language);
  try {
    commands = (await chrome.commands?.getAll?.()) ?? [];
  } catch {
    commands = [];
  }
  render();
}

matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyTheme);
chrome.runtime.onMessage.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged') return;
  session = message.session;
  render();
});

void boot();
