import { defaults, request } from '../shared/messages';
import type { FrameMessage, Language, Settings, Theme, ViewState } from '../shared/messages';
import type { MessageKey } from '../shared/i18n';
import { appearance, button, darkScheme, icon, localizer, node, statusDot } from '../shared/ui';
import type { ClipboardClear } from '../shared/messages';

const main = document.querySelector<HTMLElement>('#settings')!;
const feedback = document.querySelector<HTMLElement>('#feedback')!;
let view: ViewState = { connection: 'disconnected', vaultName: '', id: '', settings: defaults };
let working = true;
let timer: ReturnType<typeof setTimeout> | undefined;
let commands: chrome.commands.Command[] = [];
render();
void request<ViewState>({ type: 'state' }).then(state => { view = state; }).catch(showError).finally(() => {
  working = false;
  render();
});
void (async () => {
  try {
    commands = await chrome.commands?.getAll() ?? [];
  } catch {
    commands = [];
  }
  render();
})();

function showError() {
  feedback.textContent = localizer(view.settings)('error');
  feedback.hidden = false;
  clearTimeout(timer);
  timer = setTimeout(() => { feedback.hidden = true; }, 3500);
}

async function change(operation: () => Promise<ViewState>, focusId: string) {
  if (working) return;
  working = true;
  render();
  try {
    view = await operation();
  } catch {
    showError();
  } finally {
    working = false;
    render();
    document.getElementById(focusId)?.focus();
  }
}

function card(title: string, graphic: 'link' | 'settings' | 'key' | 'globe', ...rows: HTMLElement[]) {
  return node('section', 'card', node('h2', '', icon(graphic), title), ...rows);
}

function render() {
  const t = localizer(view.settings);
  appearance(document.documentElement, view.settings);
  document.title = t('brand') + ' · ' + t('settings');
  const status = node('strong', '', statusDot(view.connection), t(view.connection));
  const pairing = node('div', 'connection-meta', status);
  if (view.vaultName || view.id) {
    if (view.vaultName) pairing.append(node('span', '', view.vaultName));
    if (view.id) pairing.append(node('small', '', t('vaultId') + ' ', node('bdi', 'tech', view.id)));
  }

  const operation = view.connection === 'locked' ? 'unlock' : view.connection === 'unpaired' ? 'pair' : 'retry';
  const connect = button(t(operation === 'retry' ? 'reconnect' : operation), operation === 'unlock' ? 'unlock' : 'link', 'primary');
  const disconnect = button(t('disconnect'), undefined, 'ghost');
  connect.id = 'connect';
  disconnect.id = 'disconnect';
  connect.disabled = working;
  disconnect.disabled = working || (!view.id && view.connection === 'disconnected');
  connect.addEventListener('click', event => {
    if (event.isTrusted) void change(() => request({ type: operation }), connect.id);
  });
  disconnect.addEventListener('click', event => {
    if (event.isTrusted) void change(() => request({ type: 'disconnect' }), connect.id);
  });
  const pairingRow = node('div', 'row connection', pairing, node('div', 'actions', connect, disconnect));
  if (working) status.append(node('span', 'visually-hidden', t('working')));

  function preferences(patch: Partial<Settings>, focusId: string) {
    void change(() => request({ type: 'preferences', patch }), focusId);
  }

  function select<K extends 'theme' | 'language'>(key: K, values: [Settings[K], MessageKey][]) {
    const label = node('label', '', t(key));
    const select = node('select');
    label.htmlFor = select.id = key;
    select.disabled = working;
    for (const [value, name] of values) {
      const option = node('option', '', t(name));
      option.value = value;
      select.append(option);
    }
    select.value = view.settings[key];
    select.addEventListener('change', () => preferences({ [key]: select.value }, key));
    return node('div', 'row', label, select);
  }

  function toggle(key: 'inline' | 'save' | 'otp' | 'passkeys' | 'autoSubmit', label: MessageKey, caption?: MessageKey) {
    const control = node('input');
    control.type = 'checkbox';
    control.id = key;
    control.setAttribute('role', 'switch');
    control.disabled = working;
    control.checked = view.settings[key];
    control.addEventListener('change', () => preferences({ [key]: control.checked }, key));
    const text = node('label', '', t(label));
    text.htmlFor = key;
    if (caption) {
      const hint = node('small', 'caption', t(caption));
      hint.id = key + '-hint';
      text.append(hint);
      control.setAttribute('aria-describedby', hint.id);
    }
    return node('div', 'row', text, node('span', 'toggle', control, node('span', 'track')));
  }

  const themes: [Theme, MessageKey][] = [['system', 'system'], ['light', 'light'], ['dark', 'dark']];
  const languages: [Language, MessageKey][] = [['en', 'english'], ['ar', 'arabic']];
  const clearRow = (() => {
    const label = node('label', '', t('clipboardClearTitle'));
    const select = node('select');
    label.htmlFor = select.id = 'clipboardClear';
    select.disabled = working;
    for (const [value, name] of [[10, 'clearIn10'], [30, 'clearIn30'], [60, 'clearIn60'], [0, 'clearNever']] as const) {
      const option = node('option', '', t(name));
      option.value = String(value);
      select.append(option);
    }
    select.value = String(view.settings.clipboardClear);
    select.addEventListener('change', () => {
      const value = Number(select.value) as ClipboardClear;
      preferences({ clipboardClear: value }, 'clipboardClear');
    });
    return node('div', 'row', label, select);
  })();
  const exclusions = view.settings.neverAsk.map((site, index) => {
    const remove = button(t('remove'), 'x', 'ghost');
    remove.id = 'remove-' + index;
    remove.setAttribute('aria-label', t('removeSite', { site }));
    remove.disabled = working;
    remove.addEventListener('click', event => {
      if (event.isTrusted) preferences({ neverAsk: view.settings.neverAsk.filter(origin => site !== origin) }, 'never-title');
    });
    return node('div', 'row', node('span', 'origin', icon('globe'), node('bdi', 'tech', site)), remove);
  });
  const never = card(t('neverAsk'), 'globe', ...exclusions.length ? exclusions
    : [node('div', 'row', node('p', 'exclusion-empty', t('noExclusions')))]);
  const neverTitle = never.querySelector('h2')!;
  neverTitle.id = 'never-title';
  neverTitle.tabIndex = -1;
  const commandLabel = (command: chrome.commands.Command) => {
    if (command.name === '_execute_action') return t('shortcutOpenPopup');
    if (command.name === 'fill-login') return t('shortcutFillLogin');
    if (command.name === 'generate-password') return t('shortcutGeneratePassword');
    return command.description || command.name || '';
  };
  const shortcutRows = commands.map(command => node('div', 'row',
    node('span', '', commandLabel(command)),
    command.shortcut?.trim()
      ? node('kbd', 'shortcut-key tech', command.shortcut)
      : node('span', 'caption', t('shortcutNotSet'))));
  const manage = button(t('manageShortcuts'), undefined, 'ghost link-button');
  manage.addEventListener('click', () => {
    void chrome.tabs.create({ url: 'chrome://extensions/shortcuts' });
  });
  const shortcuts = card(t('shortcuts'), 'key',
    ...(shortcutRows.length ? shortcutRows : [node('div', 'row', node('span', 'caption', t('shortcutNotSet')))]),
    node('div', 'row', node('span', ''), manage));

  main.replaceChildren(
    node('header', 'page-title', icon('crest', 36), node('div', '', node('h1', '', t('settings')), node('p', '', t('brand')))),
    card(t('connection'), 'link', pairingRow),
    card(t('appearance'), 'settings', select('theme', themes), select('language', languages)),
    card(t('autofill'), 'key', toggle('inline', 'inlineIcon'), toggle('save', 'saveLogins'),
      toggle('otp', 'otp'), toggle('passkeys', 'passkeys'), toggle('autoSubmit', 'autoSubmit', 'autoSubmitHint'), clearRow),
    shortcuts,
    never,
  );
}

darkScheme().addEventListener('change', render);
chrome.runtime.onMessage.addListener((message: FrameMessage, sender) => {
  if (sender.id !== chrome.runtime.id || sender.tab || message?.type !== 'stateChanged') return;
  view = message.state;
  render();
});
