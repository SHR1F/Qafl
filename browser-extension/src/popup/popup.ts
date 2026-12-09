import { defaultGenerator, generatePassword } from '../shared/generator';
import { defaults, request } from '../shared/messages';
import type { FrameMessage, Listing, LoginSummary, Settings, ViewState } from '../shared/messages';
import { appearance, avatar, button, clipboardClearSeconds, copyText, darkScheme, icon, localizer, node, otpSeconds, passwordPreview, statusDot } from '../shared/ui';
import { clampSelected, escapeAction, filterLogins, moveSelected, popupShortcut } from './navigation';

const toolbar = document.querySelector<HTMLElement>('#toolbar')!;
const tabs = document.querySelector<HTMLElement>('#tabs')!;
const panel = document.querySelector<HTMLElement>('#panel')!;
const feedback = document.querySelector<HTMLElement>('#feedback')!;
let view: ViewState = { connection: 'disconnected', vaultName: '', id: '', settings: defaults };
let listing: Listing = { entries: [], url: '', host: '', state: view };
let tab: 'logins' | 'generator' = 'logins';
let loading = true;
let busy = false;
let refreshVersion = 0;
let query = '';
let selected = 0;
let currentRows: LoginSummary[] = [];
let updateResults: (() => void) | undefined;
let pendingFocus = true;
let siteTitle = '';
let showSaveForm = false;
let saveTitle = '';
let saveUsername = '';
let savePassword = '';
let filling = false;
let otpTimer: ReturnType<typeof setInterval> | undefined;
let feedbackTimer: ReturnType<typeof setTimeout> | undefined;
const generatorOptions = { ...defaultGenerator };
let generated = generatePassword(generatorOptions);
const t = localizerForView;
void start();

async function start() {
  try {
    const stored = await chrome.storage?.local.get('popupView');
    if (stored?.popupView === 'generator') {
      tab = 'generator';
      await chrome.storage?.local.remove?.('popupView');
    }
  } catch {
    // Opening on the logins view is the default.
  }
  render();
  await refresh();
}

function localizerForView(...args: Parameters<ReturnType<typeof localizer>>) {
  return localizer(view.settings)(...args);
}

function notice(text: string, error = false) {
  clearTimeout(feedbackTimer);
  feedback.textContent = text;
  feedback.dataset.error = String(error);
  feedback.hidden = false;
  feedbackTimer = setTimeout(() => { feedback.hidden = true; }, 1800);
}

async function refresh() {
  const version = ++refreshVersion;
  try {
    const result = await request<Listing>({ type: 'matches' });
    if (version !== refreshVersion) return;
    if (result.url !== listing.url) {
      showSaveForm = false;
      savePassword = '';
    }
    listing = result;
    view = result.state;
    try {
      const page = listing.tabId === undefined ? undefined : await chrome.tabs?.get?.(listing.tabId);
      if (version === refreshVersion) siteTitle = page?.title || listing.host;
    } catch {
      if (version === refreshVersion) siteTitle = listing.host;
    }
  } catch {
    if (version === refreshVersion) listing = { entries: [], url: '', host: '', state: view };
  } finally {
    if (version === refreshVersion) {
      loading = false;
      render();
    }
  }
}

async function connectionAction(type: 'lock' | 'unlock' | 'pair' | 'retry') {
  if (busy) return;
  busy = true;
  render();
  try {
    view = await request<ViewState>({ type });
    await refresh();
  } catch {
    notice(t('error'), true);
  } finally {
    busy = false;
    render();
  }
}

async function setPreferences(patch: Partial<Settings>) {
  try {
    view = await request<ViewState>({ type: 'preferences', patch });
    render();
  } catch {
    notice(t('error'), true);
  }
}

function changeTab(value: 'logins' | 'generator', focus = false) {
  tab = value;
  render();
  if (focus) document.querySelector<HTMLElement>('#tab-' + tab)?.focus();
}

function render() {
  const activeId = document.activeElement instanceof HTMLElement ? document.activeElement.id : '';
  clearInterval(otpTimer);
  appearance(document.documentElement, view.settings);
  document.title = t('brand');
  const status = view.connection;
  const identity = node('div', 'identity', node('strong', '', view.vaultName || t('brand')),
    node('small', '', statusDot(status), loading ? t('loading') : t(status)));
  const lock = button(t(status === 'locked' ? 'unlock' : 'lock'), status === 'locked' ? 'unlock' : 'lock', 'ghost icon-button', true);
  lock.id = 'toolbar-lock';
  lock.disabled = busy || !['connected', 'locked'].includes(status);
  lock.addEventListener('click', event => { if (event.isTrusted) void connectionAction(status === 'locked' ? 'unlock' : 'lock'); });
  const theme = button(t('theme') + ' · ' + t(view.settings.theme), document.documentElement.dataset.theme === 'dark' ? 'moon' : 'sun',
    'ghost icon-button', true);
  theme.id = 'toolbar-theme';
  theme.addEventListener('click', event => {
    if (!event.isTrusted) return;
    const current = view.settings.theme;
    void setPreferences({ theme: current === 'system' ? 'light' : current === 'light' ? 'dark' : 'system' });
  });
  const language = button(view.settings.language === 'en' ? 'EN' : 'ع', undefined, 'ghost icon-button language');
  language.id = 'toolbar-language';
  language.setAttribute('aria-label', t('language'));
  language.addEventListener('click', event => {
    if (event.isTrusted) void setPreferences({ language: view.settings.language === 'en' ? 'ar' : 'en' });
  });
  const settings = button(t('settings'), 'settings', 'ghost icon-button', true);
  settings.id = 'toolbar-settings';
  settings.addEventListener('click', event => { if (event.isTrusted) void chrome.runtime.openOptionsPage(); });
  toolbar.replaceChildren(icon('crest', 24), identity, node('div', 'toolbar-actions', lock, theme, language, settings));
  tabs.setAttribute('aria-label', t('brand'));
  tabs.replaceChildren(...(['logins', 'generator'] as const).map(value => {
    const control = button(t(value), value === 'logins' ? 'key' : undefined);
    control.id = 'tab-' + value;
    control.setAttribute('role', 'tab');
    control.setAttribute('aria-controls', 'panel');
    control.setAttribute('aria-selected', String(tab === value));
    control.tabIndex = tab === value ? 0 : -1;
    control.addEventListener('click', event => { if (event.isTrusted) changeTab(value, true); });
    control.addEventListener('keydown', event => {
      if (['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(event.key)) {
        event.preventDefault();
        changeTab(event.key === 'Home' ? 'logins' : event.key === 'End' ? 'generator'
          : value === 'logins' ? 'generator' : 'logins', true);
      }
    });
    return control;
  }));
  panel.setAttribute('role', 'tabpanel');
  panel.setAttribute('aria-labelledby', 'tab-' + tab);
  if (tab === 'logins') renderLogins();
  else renderGenerator();
  if (activeId && document.getElementById(activeId)) {
    pendingFocus = false;
    document.getElementById(activeId)?.focus();
  }
}

function focusDefault() {
  if (loading || busy || !pendingFocus) return;
  pendingFocus = false;
  if (tab === 'generator') {
    document.getElementById('generator-copy')?.focus();
    return;
  }
  if (view.connection !== 'connected') {
    document.getElementById('connection-action')?.focus();
    return;
  }
  const search = document.getElementById('search') as HTMLInputElement | null;
  if (search && !search.disabled) {
    search.focus();
    return;
  }
  (document.getElementById('save-new') ?? panel.querySelector<HTMLElement>('button.primary'))?.focus();
}

function paintSelection(scroll = false) {
  const rows = [...panel.querySelectorAll<HTMLElement>('.login[data-index]')];
  rows.forEach((row, index) => {
    const active = index === selected;
    row.dataset.active = String(active);
    row.setAttribute('aria-selected', String(active));
    if (active && scroll) row.scrollIntoView?.({ block: 'nearest' });
  });
  const search = panel.querySelector<HTMLInputElement>('#search');
  if (search) search.setAttribute('aria-activedescendant', selected >= 0 ? rows[selected]?.id ?? '' : '');
}

function emptyState(title: string, description: string, graphic: 'lock' | 'key' | 'link' | 'globe', action?: HTMLButtonElement) {
  const box = node('section', 'empty', node('span', 'glyph', icon(graphic, 22)), node('h2', '', title));
  if (description) box.append(node('p', '', description));
  if (action) box.append(action);
  return box;
}

function renderLogins() {
  const search = node('input');
  search.id = 'search';
  search.type = 'search';
  search.placeholder = t('search');
  search.setAttribute('aria-label', t('search'));
  search.value = query;
  search.spellcheck = false;
  search.autocomplete = 'off';
  search.disabled = view.connection !== 'connected' || !listing.entries.length;
  search.setAttribute('role', 'combobox');
  search.setAttribute('aria-expanded', 'true');
  search.setAttribute('aria-controls', 'matches');
  search.setAttribute('aria-autocomplete', 'list');
  search.setAttribute('aria-describedby', 'keyboard-hint');
  const shortcut = node('kbd', '', '/');
  shortcut.setAttribute('aria-hidden', 'true');
  const results = node('div', 'matches');
  results.id = 'matches';
  results.setAttribute('role', 'listbox');
  results.setAttribute('aria-label', t('logins'));
  const site = node('div', 'site');
  const count = node('span', 'tech');
  if (listing.host) site.append(node('div', 'host', icon('globe'), node('span', 'tech', listing.host)), count);
  else site.hidden = true;
  const hint = node('span', 'visually-hidden', t('keyboard'));
  hint.id = 'keyboard-hint';
  panel.replaceChildren(node('label', 'search', icon('search'), search, shortcut, hint), site, results, saveAreaElement());
  const update = () => {
    clearInterval(otpTimer);
    currentRows = [];
    const { connection } = view;
    if (loading || busy) {
      results.replaceChildren(emptyState(t(loading ? 'loading' : 'working'), '', 'link'));
      return;
    }
    if (connection !== 'connected') {
      const action = connection === 'locked' ? 'unlock' : connection === 'unpaired' ? 'pair' : 'retry';
      const control = button(t(action), action === 'unlock' ? 'unlock' : action === 'pair' ? 'link' : 'refresh', 'primary');
      control.id = 'connection-action';
      control.addEventListener('click', event => { if (event.isTrusted) void connectionAction(action); });
      results.replaceChildren(emptyState(t(connection), t(connection === 'locked' ? 'lockedHint'
        : connection === 'unpaired' ? 'unpairedHint' : 'disconnectedHint'), connection === 'locked' ? 'lock' : 'link', control));
      focusDefault();
      return;
    }
    if (!listing.host) {
      results.replaceChildren(emptyState(t('unsupported'), '', 'globe'));
      focusDefault();
      return;
    }
    const rows = filterLogins(listing.entries, query);
    selected = clampSelected(selected, rows.length);
    currentRows = rows;
    count.textContent = String(rows.length);
    if (!rows.length) {
      const action = button(t('generate'), 'key', 'primary');
      action.addEventListener('click', event => { if (event.isTrusted) changeTab('generator'); });
      results.replaceChildren(query.trim() ? emptyState(t('noResults'), '', 'key')
        : emptyState(t('empty'), view.settings.save ? t('emptyHint') : '', 'key', action));
      focusDefault();
      return;
    }
    const ticks: ((seconds: number) => void)[] = [];
    results.replaceChildren(...rows.map((entry, index) => loginRow(entry, ticks, index)));
    paintSelection();
    if (ticks.length) {
      const tick = () => ticks.forEach(updateTick => updateTick(otpSeconds()));
      tick();
      otpTimer = setInterval(tick, 1000);
    }
    focusDefault();
  };
  updateResults = update;
  search.addEventListener('input', () => { query = search.value; selected = 0; update(); });
  update();
}

function saveAreaElement() {
  if (view.connection !== 'connected' || !listing.host || !view.settings.save || tab !== 'logins') return node('div');
  if (!showSaveForm) {
    const action = button(t('saveNewLogin'), 'key', 'ghost save-new');
    action.id = 'save-new';
    action.addEventListener('click', event => { if (event.isTrusted) openSaveForm(); });
    return action;
  }
  const title = node('input');
  title.id = 'save-title';
  title.value = saveTitle;
  const username = node('input');
  username.id = 'save-username';
  username.value = saveUsername;
  const password = node('input');
  password.id = 'save-password';
  password.type = 'password';
  password.value = savePassword;
  for (const input of [title, username, password]) {
    input.autocomplete = 'off';
    input.spellcheck = false;
  }
  title.maxLength = 2048;
  username.maxLength = 2048;
  password.maxLength = 4096;
  title.addEventListener('input', () => { saveTitle = title.value; });
  username.addEventListener('input', () => { saveUsername = username.value; });
  password.addEventListener('input', () => { savePassword = password.value; });
  const save = button(t('save'), undefined, 'primary');
  save.id = 'save-submit';
  save.addEventListener('click', event => { if (event.isTrusted) void submitSaveForm(); });
  const cancel = button(t('cancel'), undefined, 'ghost');
  cancel.id = 'save-cancel';
  cancel.addEventListener('click', event => { if (event.isTrusted) closeSaveForm(); });
  const form = node('section', 'save-form',
    node('label', '', t('loginTitle'), title),
    node('label', '', t('username'), username),
    node('label', '', t('password'), password),
    node('div', 'save-form-actions', save, cancel));
  form.id = 'save-form';
  return form;
}

function openSaveForm() {
  saveTitle = siteTitle || listing.host;
  saveUsername = '';
  savePassword = '';
  showSaveForm = true;
  render();
  document.getElementById('save-username')?.focus();
}

function closeSaveForm(focusSearch = false) {
  showSaveForm = false;
  savePassword = '';
  render();
  const search = document.getElementById('search') as HTMLInputElement | null;
  const target = focusSearch && search && !search.disabled
    ? search : document.getElementById('save-new') ?? search;
  target?.focus();
}

async function submitSaveForm() {
  if (!savePassword) {
    notice(t('error'), true);
    return;
  }
  try {
    // No content-script draft exists for a popup save; the service worker
    // validates this popup-only save against the active site before saving.
    await request<boolean>({ type: 'save', token: '', title: saveTitle, username: saveUsername, password: savePassword });
    showSaveForm = false;
    savePassword = '';
    notice(t('saveSuccess'));
    await refresh();
    const search = document.getElementById('search') as HTMLInputElement | null;
    if (search && !search.disabled) search.focus();
    else document.getElementById('save-new')?.focus();
  } catch {
    notice(t('error'), true);
  }
}

async function fillEntry(entry: LoginSummary) {
  if (filling) return;
  filling = true;
  try {
    await request({ type: 'popupFill', uuid: entry.uuid, expectedUrl: listing.url, tabId: listing.tabId });
    window.close();
  } catch {
    filling = false;
    notice(t('fillError'), true);
  }
}

async function copyEntryPassword(entry: LoginSummary) {
  const value = await request<string>({ type: 'copyPassword', uuid: entry.uuid, expectedUrl: listing.url, tabId: listing.tabId });
  await copyText(value, view.settings);
  const seconds = clipboardClearSeconds(view.settings);
  notice(t('copied') + ' · ' + (seconds > 0 ? t('clipboardClear', { seconds }) : t('clipboardNever')));
}

async function copyEntryUsername(entry: LoginSummary) {
  await copyText(entry.username);
  notice(t('copied'));
}

function loginRow(entry: LoginSummary, ticks: ((seconds: number) => void)[], index: number) {
  const username = node('small', 'tech', entry.username);
  if (entry.expired) {
    username.classList.add('expiring');
    username.title = t('expired');
  }
  const fill = button(t('fill'), undefined, 'primary');
  const copy = button(t('copyPassword'), 'copy', 'ghost icon-button', true);
  const otp = button(t('copyOtp'), 'clock', 'ghost icon-button countdown', true);
  // Rows are navigated with the arrow keys; their actions stay click targets
  // without filling the Tab order ahead of Save and the Generator tab.
  for (const control of [fill, copy, otp]) control.tabIndex = -1;
  const hints = node('span', 'hints');
  hints.setAttribute('aria-hidden', 'true');
  hints.append(
    node('span', '', node('kbd', '', 'Enter'), ' ' + t('fill')),
    node('span', '', node('kbd', '', 'Ctrl+C'), ' ' + t('copyPassword')),
    node('span', '', node('kbd', '', 'Ctrl+B'), ' ' + t('copyUsername')),
  );
  const stamp = { uuid: entry.uuid, expectedUrl: listing.url, tabId: listing.tabId };
  const run = (control: HTMLButtonElement, type: 'popupFill' | 'copyPassword' | 'copyOtp') => {
    control.addEventListener('click', async event => {
      if (!event.isTrusted || control.disabled) return;
      control.disabled = true;
      try {
        if (type === 'popupFill') {
          await fillEntry(entry);
        } else if (type === 'copyPassword') {
          await copyEntryPassword(entry);
        } else {
          const value = await request<string>({ type, ...stamp });
          await copyText(value, view.settings);
          const seconds = clipboardClearSeconds(view.settings);
          notice(t('copied') + ' · ' + (seconds > 0 ? t('clipboardClear', { seconds }) : t('clipboardNever')));
        }
        if (type !== 'popupFill') {
          const original = control.firstElementChild;
          if (original) {
            const check = icon('check');
            original.replaceWith(check);
            setTimeout(() => check.replaceWith(original), 1150);
          }
        }
      } catch {
        notice(t(type === 'popupFill' ? 'fillError' : 'error'), true);
      } finally {
        control.disabled = false;
      }
    });
  };
  run(fill, 'popupFill');
  run(copy, 'copyPassword');
  const actions = node('div', 'actions', fill, copy);
  if (entry.hasOtp) {
    const ring = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    ring.setAttribute('viewBox', '0 0 26 26');
    ring.setAttribute('width', '26');
    ring.setAttribute('height', '26');
    ring.setAttribute('class', 'ring');
    ring.setAttribute('aria-hidden', 'true');
    const arc = document.createElementNS(ring.namespaceURI!, 'circle');
    for (const [key, value] of Object.entries({
      cx: '13', cy: '13', r: '11', fill: 'none', stroke: 'currentColor', 'stroke-width': '1.1', pathLength: '30',
    })) arc.setAttribute(key, value);
    ring.append(arc);
    otp.append(ring);
    ticks.push(seconds => {
      arc.setAttribute('stroke-dasharray', seconds + ' 30');
      otp.title = t('copyOtp') + ' · ' + t('otpCountdown', { seconds });
    });
    run(otp, 'copyOtp');
    actions.append(otp);
  }
  const row = node('article', 'login', avatar(entry.title),
    node('div', 'details', node('strong', '', entry.title || entry.username), username, hints), actions);
  row.id = 'login-option-' + index;
  row.dataset.index = String(index);
  row.dataset.uuid = entry.uuid;
  row.dataset.active = String(index === selected);
  row.tabIndex = -1;
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', String(index === selected));
  row.addEventListener('click', () => { selected = index; paintSelection(); });
  return row;
}

function renderGenerator() {
  const preview = node('div', 'secret-preview');
  const bar = node('div', 'strength-bar');
  bar.setAttribute('aria-hidden', 'true');
  const strength = node('span');
  const output = node('output', 'tech');
  const range = node('input');
  range.id = 'length';
  range.type = 'range';
  range.min = '8';
  range.max = '64';
  range.value = String(generatorOptions.length);
  const label = node('label', 'slider-label', t('length'), output);
  label.htmlFor = range.id;
  const sets = node('div', 'character-grid tech');
  sets.setAttribute('role', 'group');
  sets.setAttribute('aria-label', t('characterSets'));
  const ambiguous = node('input');
  ambiguous.type = 'checkbox';
  ambiguous.checked = generatorOptions.avoidAmbiguous;
  const classes = [['upper', 'A-Z'], ['lower', 'a-z'], ['digits', '0-9'], ['symbols', '!@#$']] as const;
  const controls = classes.map(([key, name]) => {
    const toggle = node('input');
    toggle.type = 'checkbox';
    toggle.checked = generatorOptions[key];
    toggle.addEventListener('change', () => {
      generatorOptions[key] = toggle.checked;
      regenerate();
    });
    sets.append(node('label', '', toggle, name));
    return toggle;
  });
  const copy = button(t('copy'), 'copy', 'primary');
  copy.id = 'generator-copy';
  const fill = button(t('fillPage'), 'arrow');
  const refresh = button(t('regenerate'), 'refresh', 'ghost icon-button', true);
  fill.disabled = !listing.url;
  fill.addEventListener('click', async event => {
    if (!event.isTrusted) return;
    try {
      await request({ type: 'generatedFill', expectedUrl: listing.url, tabId: listing.tabId, password: generated.password });
      window.close();
    } catch {
      notice(t('fillError'), true);
    }
  });
  copy.addEventListener('click', async event => {
    if (!event.isTrusted) return;
    try {
      await copyText(generated.password, view.settings);
      const seconds = clipboardClearSeconds(view.settings);
      notice(t('copied') + ' · ' + (seconds > 0 ? t('clipboardClear', { seconds }) : t('clipboardNever')));
    } catch {
      notice(t('error'), true);
    }
  });
  refresh.addEventListener('click', event => { if (event.isTrusted) regenerate(); });
  const card = node('section', 'generator-card', preview, node('div', 'strength-row', bar, strength),
    node('div', 'generator-actions', copy, fill, refresh));
  panel.replaceChildren(node('div', 'generator-form', card,
    node('section', 'character-card', label, range, sets, node('label', 'ambiguous', ambiguous, t('avoidAmbiguous')))));
  range.addEventListener('input', () => {
    generatorOptions.length = Number(range.value);
    regenerate();
  });
  ambiguous.addEventListener('change', () => {
    generatorOptions.avoidAmbiguous = ambiguous.checked;
    regenerate();
  });

  function regenerate() {
    generated = generatePassword(generatorOptions);
    update();
  }
  function update() {
    const active = controls.filter(control => control.checked);
    for (const control of controls) control.disabled = active.length === 1 && control.checked;
    preview.replaceChildren(passwordPreview(generated.password));
    output.value = String(generatorOptions.length);
    card.dataset.strength = String(generated.strength);
    const names = ['strength1', 'strength2', 'strength3', 'strength4', 'strength5'] as const;
    strength.textContent = t(names[generated.strength - 1]);
    strength.title = t('entropy', { bits: Math.floor(generated.entropy) });
    bar.replaceChildren(...Array.from({ length: 5 }, (_, index) => node('span', index < generated.strength ? 'active' : '')));
  }
  update();
  focusDefault();
}

panel.addEventListener('focusin', event => {
  const row = event.target instanceof HTMLElement ? event.target.closest<HTMLElement>('.login[data-index]') : null;
  if (!row) return;
  const index = Number(row.dataset.index);
  if (Number.isInteger(index) && index !== selected) {
    selected = index;
    paintSelection();
  }
});

document.addEventListener('keydown', event => {
  const target = event.target instanceof HTMLElement ? event.target : null;
  const inField = !!target && ['INPUT', 'TEXTAREA', 'SELECT'].includes(target.tagName);
  if (event.key === '/' && tab === 'logins' && !inField && !event.altKey && !event.ctrlKey && !event.metaKey) {
    const search = document.querySelector<HTMLInputElement>('#search');
    if (search && !search.disabled) {
      event.preventDefault();
      search.focus();
    }
    return;
  }
  if (event.key === 'Escape') {
    event.preventDefault();
    if (tab !== 'logins') {
      window.close();
      return;
    }
    if (showSaveForm) {
      closeSaveForm(true);
      return;
    }
    if (escapeAction(query) === 'clear') {
      query = '';
      selected = 0;
      const search = document.querySelector<HTMLInputElement>('#search');
      if (search) {
        search.value = '';
        search.focus();
      }
      updateResults?.();
      document.querySelector<HTMLInputElement>('#search')?.focus();
      return;
    }
    window.close();
    return;
  }
  if (tab !== 'logins' || loading || busy || view.connection !== 'connected') return;
  const inSaveForm = !!target?.closest('#save-form');
  if (inSaveForm) {
    if (event.key === 'Enter' && !event.ctrlKey && !event.metaKey && !event.altKey) {
      event.preventDefault();
      void submitSaveForm();
    }
    return;
  }
  if (event.key === 'Enter' && target?.closest('#save-new')) {
    event.preventDefault();
    openSaveForm();
    return;
  }
  if (target?.closest('#tabs, header')) return;
  const entry = currentRows[selected];
  const shortcut = popupShortcut(event);
  if (shortcut === 'moveDown' || shortcut === 'moveUp') {
    if (!currentRows.length) return;
    event.preventDefault();
    selected = moveSelected(selected, currentRows.length, shortcut === 'moveDown' ? 1 : -1);
    paintSelection(true);
    document.querySelector<HTMLInputElement>('#search')?.focus();
    return;
  }
  if (!entry) return;
  if (shortcut === 'copyPassword') {
    event.preventDefault();
    void copyEntryPassword(entry).catch(() => notice(t('error'), true));
    return;
  }
  if (shortcut === 'copyUsername') {
    event.preventDefault();
    void copyEntryUsername(entry).catch(() => notice(t('error'), true));
    return;
  }
  if (event.key === 'Enter' && !event.ctrlKey && !event.metaKey && !event.altKey && !target?.closest('button, a')) {
    event.preventDefault();
    void fillEntry(entry);
  }
});
darkScheme().addEventListener('change', render);
chrome.runtime.onMessage.addListener((message: FrameMessage, sender) => {
  if (sender.id !== chrome.runtime.id || sender.tab || message?.type !== 'stateChanged') return;
  const changed = message.state.connection !== view.connection || message.state.id !== view.id;
  view = message.state;
  if (changed) {
    listing.entries = [];
    if (!busy && !loading) void refresh();
  }
  render();
});
chrome.tabs.onActivated.addListener(() => { void refresh(); });
chrome.tabs.onUpdated.addListener((id, change) => {
  if (id === listing.tabId && (change.url || change.status === 'complete')) void refresh();
});
