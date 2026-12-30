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
import type { BackgroundEvent, Group, SaveDraft, SaveTarget } from '../shared/contract';
import { endMotion, openMoment, refusedMoment, savedMoment, waitingMoment } from '../shared/motion';
import { avatar, icon, liveMark } from '../shared/ui';
import type { IconName } from '../shared/ui';
import { t } from './strings';
import type { PromptLanguage } from './strings';
import { applyLanguage, resolveLanguage, watchLanguage } from '../shared/language';
import { loadSettings } from '../shared/settings';

/**
 * The save card (360 px, in an extension-origin iframe). It asks one question at a time: save this
 * login, or which saved login got a new password. The draft arrives from the content script by
 * postMessage; the site's saved logins, the folders and the save itself are asked of the
 * background. Once answered it says so (`qafl:prompt-done`) and goes by itself. Closing posts `qafl:prompt-close` to the content script, which removes the iframe
 * and sends `promptDone`.
 */

const params = new URLSearchParams(location.hash.replace(/^#/, ''));
const token = params.get('token') ?? '';
const paramLang = params.get('lang');
// Settings → Language (Automatic follows the browser); never the page's language.
let language: PromptLanguage = paramLang === 'en' || paramLang === 'ar' ? paramLang : resolveLanguage('auto');

/** How long the last word stays before the card goes; longer while it can still be taken back. */
const SAID_MS = 2600;
const UNDO_MS = 7000;
/** Qafl for desktop can ask the person first; only then is the wait worth showing. */
const SLOW_MS = 400;

interface Card {
  draft: SaveDraft;
  targets: SaveTarget[];
  groups: Group[];
  /** A new login, a new password for one that is saved, or the wait for a locked vault. */
  view: 'new' | 'update' | 'kept' | 'said';
  /** The question the wait goes back to. */
  asked: 'new' | 'update';
  /** The saved login to update; empty until one is picked. */
  chosen: string;
  title: string;
  username: string;
  password: string;
  group: string;
  said: string;
  /** The vault was opened from this card: its logo opens with the last word. */
  opened?: boolean;
  /** The last word offers Undo. */
  undo?: boolean;
}

const root = document.querySelector<HTMLElement>('#prompt')!;
let received = false;
let card: Card | undefined;
let busy = false;
let closing: ReturnType<typeof setTimeout> | undefined;

const parentOrigin = () => location.ancestorOrigins?.[0] ?? '*';

function postToParent(message: Record<string, unknown>): void {
  window.parent.postMessage({ token, ...message }, parentOrigin());
}

function reportHeight(): void {
  // Measure the card, not the document: scrollHeight floors at the viewport.
  const height = root.getBoundingClientRect().height;
  if (height > 0) postToParent({ type: 'qafl:resize', height });
}

function applyAppearance(): void {
  const dark = matchMedia('(prefers-color-scheme: dark)').matches;
  document.documentElement.dataset.theme = dark ? 'dark' : 'light';
  applyLanguage(document, language);
  root.setAttribute('aria-label', t(language, 'promptLabel'));
}

function node<K extends keyof HTMLElementTagNameMap>(tag: K, className = '', ...children: (Node | string)[]): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

function close(): void {
  clearTimeout(closing);
  postToParent({ type: 'qafl:prompt-close' });
}

/** Names of sites and accounts stay whole and left to right inside an Arabic sentence. */
function sentence(tag: 'h2' | 'p', className: string, text: string, names: string[]): HTMLElement {
  const element = node(tag, className);
  let rest = text;
  while (rest) {
    let at = -1;
    let found = '';
    for (const name of names.filter(Boolean)) {
      const index = rest.indexOf(name);
      if (index >= 0 && (at < 0 || index < at)) { at = index; found = name; }
    }
    if (at < 0) {
      element.append(rest);
      break;
    }
    if (at > 0) element.append(rest.slice(0, at));
    const bdi = node('bdi', 'tech', found);
    bdi.dir = 'ltr';
    element.append(bdi);
    rest = rest.slice(at + found.length);
  }
  return element;
}

function button(className: string, text: string, onClick?: () => void): HTMLButtonElement {
  const element = node('button', className, text);
  element.type = 'button';
  if (onClick) element.addEventListener('click', onClick);
  return element;
}

/** A name and what goes beside it, on one line. */
function fieldLine(label: string, control: HTMLInputElement | HTMLSelectElement, ...extras: HTMLElement[]): HTMLElement {
  control.setAttribute('aria-label', label);
  const caption = node('label', 'field-label', label);
  control.id = `field-${control.name}`;
  caption.htmlFor = control.id;
  return node('div', 'field-line', caption, control, ...extras);
}

function textInput(name: 'title' | 'username' | 'password', state: Card): HTMLInputElement {
  const input = node('input', name === 'title' ? '' : 'tech');
  input.name = name;
  input.type = name === 'password' ? 'password' : 'text';
  if (name !== 'title') input.dir = 'ltr';
  input.value = state[name];
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.addEventListener('input', () => { state[name] = input.value; });
  return input;
}

function passwordLine(state: Card, label: string): HTMLElement {
  const input = textInput('password', state);
  const reveal = button('ghost icon-button reveal', '');
  const paint = () => {
    const visible = input.type === 'text';
    reveal.replaceChildren(icon(visible ? 'eyeOff' : 'eye', 17));
    const text = t(language, visible ? 'hide' : 'reveal');
    reveal.setAttribute('aria-label', text);
    reveal.title = text;
  };
  paint();
  reveal.addEventListener('click', () => {
    input.type = input.type === 'password' ? 'text' : 'password';
    paint();
  });
  return fieldLine(label, input, reveal);
}

/** A line that leads to the other question. */
function turnLine(id: string, iconName: IconName, title: string, detail: string, onClick: () => void): HTMLButtonElement {
  const line = node('button', 'line line-button',
    node('span', 'line-icon', icon(iconName, 18)),
    node('span', 'line-text', node('span', '', title), ...(detail ? [node('span', 'line-detail', detail)] : [])));
  line.type = 'button';
  line.id = id;
  line.addEventListener('click', onClick);
  return line;
}

function headingFor(state: Card, target?: SaveTarget): HTMLElement {
  if (state.view === 'said') return sentence('h2', 'prompt-heading', state.said, [state.draft.site]);
  if (state.view === 'kept') return node('h2', 'prompt-heading', t(language, 'notSavedYet'));
  if (state.view === 'new') return node('h2', 'prompt-heading', t(language, 'saveQuestion'));
  if (!target) return node('h2', 'prompt-heading', t(language, 'whichAccount'));
  const title = target.title || state.draft.site;
  // A generated password kept before the account was typed: this adds the account.
  return addsAccount(state, target)
    ? sentence('h2', 'prompt-heading', t(language, 'addAccount', { username: state.draft.username, title }),
      [state.draft.username, state.draft.site])
    : sentence('h2', 'prompt-heading', t(language, 'newPasswordFor', { title }), [state.draft.site]);
}

const addsAccount = (state: Card, target: SaveTarget) => !target.username && !!state.draft.username;

function draw(focus?: string): void {
  const state = card;
  if (!state) return;
  const target = state.targets.find(item => item.uuid === state.chosen);
  // The live mark tells the person this card is Qafl's, not the page's.
  const mark = liveMark(28, state.view === 'kept' || (state.view === 'said' && state.opened) ? 'locked' : 'open');
  const site = node('bdi', 'prompt-site tech', state.draft.site);
  site.dir = 'ltr';
  const header = node('header', 'prompt-header', mark,
    node('div', 'prompt-words', headingFor(state, target), ...(state.view === 'said' ? [] : [site])));
  const statusEl = node('p', 'prompt-status');
  statusEl.id = 'prompt-status';
  statusEl.setAttribute('role', 'alert');
  root.dataset.view = state.view;
  if (state.view === 'said') {
    root.setAttribute('role', 'status');
    root.replaceChildren(header);
    if (state.undo) header.append(undoButton(state, mark, statusEl));
    if (state.opened) openMoment(mark);
    else savedMoment(mark);
    state.opened = false;
    reportHeight();
    return;
  }

  if (state.view === 'kept') {
    drawKept(state, header, mark, statusEl);
    return;
  }

  const actions = node('div', 'actions');
  const lines = node('div', 'group');
  const form = node('form', 'prompt-form', lines, actions, statusEl);
  form.noValidate = true;
  form.addEventListener('submit', event => {
    event.preventDefault();
    void save(state, mark);
  });
  const go = (label: string) => {
    const primary = node('button', 'primary', label);
    primary.type = 'submit';
    return primary;
  };
  const notNow = button('ghost', t(language, 'notNow'), close);

  if (state.view === 'new') {
    lines.append(
      fieldLine(t(language, 'title'), textInput('title', state)),
      fieldLine(t(language, 'username'), textInput('username', state)),
      passwordLine(state, t(language, 'password')));
    if (state.groups.length) {
      const folder = node('select');
      folder.name = 'folder';
      for (const group of state.groups) {
        const option = node('option', '', group.path || group.name);
        option.value = group.uuid;
        folder.append(option);
      }
      folder.value = state.group;
      folder.addEventListener('change', () => { state.group = folder.value; });
      lines.append(fieldLine(t(language, 'folder'), folder));
    }
    if (state.targets.length) {
      lines.append(turnLine('to-update', 'refresh', t(language, 'updateInstead'), '', () => {
        state.view = 'update';
        draw('.choice');
      }));
    }
    actions.append(go(t(language, 'save')), notNow, button('ghost never', t(language, 'neverHere'), () => void never(state)));
  } else {
    for (const item of state.targets) {
      const chosen = item.uuid === state.chosen;
      const name = item.title || state.draft.site;
      const account = node('bdi', 'line-detail', item.username || t(language, 'noUsername'));
      const choice = node('button', 'line line-button choice', avatar(name),
        node('span', 'line-text', node('span', 'choice-name', name), account),
        node('span', 'choice-check', ...(chosen ? [icon('check', 18)] : [])));
      choice.type = 'button';
      choice.dataset.uuid = item.uuid;
      choice.setAttribute('aria-pressed', String(chosen));
      choice.addEventListener('click', () => {
        state.chosen = item.uuid;
        draw('.choice[aria-pressed="true"]');
      });
      lines.append(choice);
    }
    lines.append(turnLine('save-new', 'plus',
      t(language, target ? 'secondAccount' : 'neither'),
      target ? t(language, 'secondAccountHint') : '', () => {
        state.view = 'new';
        draw('#field-username');
      }));
    if (target) {
      form.insertBefore(node('div', 'group', passwordLine(state, t(language, 'password'))), actions);
      form.insertBefore(node('p', 'prompt-note', t(language, 'oldStays')), actions);
      actions.append(go(t(language, addsAccount(state, target) ? 'add' : 'update')));
    }
    actions.append(notNow);
  }
  root.setAttribute('role', 'dialog');
  root.replaceChildren(header, form);
  if (focus) root.querySelector<HTMLElement>(focus)?.focus();
  reportHeight();
}

/** Takes the save back. A new login leaves the vault only after Qafl for desktop has asked. */
function undoButton(state: Card, mark: SVGSVGElement, statusEl: HTMLElement): HTMLButtonElement {
  const wasNew = state.asked === 'new';
  const undo = button('ghost undo', t(language, 'undo'), () => {
    if (busy) return;
    busy = true;
    clearTimeout(closing);
    undo.disabled = true;
    root.append(statusEl);
    const slow = setTimeout(() => {
      waitingMoment(mark);
      statusEl.className = 'prompt-status quiet';
      statusEl.textContent = t(language, 'undoAsks');
      reportHeight();
    }, SLOW_MS);
    void request('undoSave', {}).catch(() => ({ undone: false })).then(({ undone }) => {
      clearTimeout(slow);
      busy = false;
      if (card !== state) return;
      state.undo = false;
      say(state, t(language, undone ? (wasNew ? 'undoneNew' : 'undoneUpdate') : 'undoFailed'));
    });
  });
  return undo;
}

/** The vault is locked: the login stays on the card, and is saved by itself when the vault opens. */
function drawKept(state: Card, header: HTMLElement, mark: SVGSVGElement, statusEl: HTMLElement): void {
  const unlock = button('primary', t(language, 'openVault'), () => {
    if (busy) return;
    busy = true;
    unlock.disabled = true;
    statusEl.textContent = '';
    waitingMoment(mark);
    void request('unlock', {}).catch(() => undefined).then(session => {
      busy = false;
      if (card !== state || state.view !== 'kept') return;
      if (session?.connection.kind === 'unlocked') {
        void resume(state);
        return;
      }
      refusedMoment(mark);
      unlock.disabled = false;
      statusEl.textContent = t(language, 'stillLocked');
      reportHeight();
    });
  });
  root.setAttribute('role', 'dialog');
  root.replaceChildren(header, node('div', 'prompt-form',
    node('p', 'kept', icon('lock', 18), node('span', '', t(language, 'keptHere'))),
    node('div', 'actions', unlock, button('ghost', t(language, 'dropIt'), close)), statusEl));
  unlock.focus();
  reportHeight();
}

/** Back to the question that was answered, and through with the answer. */
async function resume(state: Card): Promise<void> {
  if (busy) return;
  state.view = state.asked;
  state.opened = true;
  draw();
  await save(state, root.querySelector<SVGSVGElement>('.live-mark')!);
}

async function save(state: Card, mark: SVGSVGElement): Promise<void> {
  if (busy || !state.password) return;
  const target = state.view === 'update' ? state.targets.find(item => item.uuid === state.chosen) : undefined;
  if (state.view === 'update' && !target) return;
  busy = true;
  const primary = root.querySelector<HTMLButtonElement>('button.primary');
  const statusEl = root.querySelector<HTMLElement>('#prompt-status');
  if (primary) primary.disabled = true;
  if (statusEl) statusEl.textContent = '';
  const slow = setTimeout(() => waitingMoment(mark), SLOW_MS);
  const { updateUuid: _, ...fresh } = state.draft;
  let saved = false;
  let undo: boolean | undefined;
  try {
    ({ saved, undo } = await request('saveLogin', target
      // A login picked by hand keeps its own name and username; only the password changes.
      ? {
        draft: { ...fresh, updateUuid: target.uuid, username: target.username || state.username, password: state.password },
        title: target.title || state.draft.site,
      }
      : {
        draft: { ...fresh, username: state.username, password: state.password },
        title: state.title,
        groupUuid: state.group || undefined,
      }));
  } catch {
    saved = false;
  }
  clearTimeout(slow);
  busy = false;
  if (saved) {
    const session = await request('getSession', {}).catch(() => undefined);
    const vault = session?.connection.kind === 'unlocked' ? session.connection.databases[0] : undefined;
    state.undo = undo === true;
    state.asked = target && (target.username || !state.draft.username) ? 'update' : 'new';
    say(state, vault ? t(language, 'savedIn', { vault }) : t(language, 'saved'));
    return;
  }
  const session = await request('getSession', {}).catch(() => undefined);
  if (session?.connection.kind === 'locked') {
    state.asked = state.view === 'update' ? 'update' : 'new';
    state.view = 'kept';
    draw();
    return;
  }
  state.opened = false;
  endMotion(mark);
  if (primary) primary.disabled = false;
  if (statusEl) statusEl.textContent = t(language, 'error');
  reportHeight();
}

async function never(state: Card): Promise<void> {
  try {
    await request('neverSave', { site: state.draft.site });
    say(state, t(language, 'neverDone', { site: state.draft.site }));
  } catch {
    const statusEl = root.querySelector<HTMLElement>('#prompt-status');
    if (statusEl) statusEl.textContent = t(language, 'neverError');
    reportHeight();
  }
}

/** The card goes by itself, but not from under the pointer or the keyboard. */
function leaveAfter(ms: number): void {
  closing = setTimeout(() => {
    if (busy) return;
    if (card?.undo && (root.querySelector('.undo')?.matches(':hover, :focus'))) leaveAfter(1000);
    else close();
  }, ms);
}

/** The last word, then the card goes by itself. */
function say(state: Card, text: string): void {
  state.view = 'said';
  state.said = text;
  postToParent({ type: 'qafl:prompt-done' });
  draw();
  clearTimeout(closing);
  leaveAfter(state.undo ? UNDO_MS : SAID_MS);
}

async function open(draft: SaveDraft): Promise<void> {
  const [answer, folders] = await Promise.all([
    request('saveTargets', {}).catch(() => []), request('groups', {}).catch(() => []),
  ]);
  const targets = Array.isArray(answer) ? answer : [];
  const groups = Array.isArray(folders) ? folders : [];
  const matched = draft.updateUuid
    ? targets.find(item => item.uuid === draft.updateUuid)
      // The site's list did not come: the match itself is enough to update it.
      ?? { uuid: draft.updateUuid, title: '', username: draft.username }
    : undefined;
  if (matched && !targets.includes(matched)) targets.unshift(matched);
  // The page never said which account this is, and some are saved: ask that first.
  const which = !matched && !draft.username && targets.length > 0;
  card = {
    draft, targets, groups,
    view: matched || which ? 'update' : 'new',
    chosen: matched?.uuid ?? (which && targets.length === 1 ? targets[0]!.uuid : ''),
    title: draft.site, username: draft.username, password: draft.password,
    group: (groups.find(group => group.name === 'Browser') ?? groups.find(group => !group.path) ?? groups[0])?.uuid ?? '',
    said: '',
    asked: 'new',
  };
  draw();
}

window.addEventListener('message', event => {
  if (event.source !== window.parent) return;
  const data = event.data as { type?: unknown; token?: unknown; draft?: unknown } | null;
  if (!data || typeof data !== 'object' || data.token !== token) return;
  if (data.type === 'qafl:prompt-draft' && !received) {
    const draft = data.draft as SaveDraft | undefined;
    if (draft && typeof draft.site === 'string') {
      received = true;
      void open(draft);
    }
  }
});

document.addEventListener('keydown', event => {
  if (event.key === 'Escape') {
    event.preventDefault();
    close();
  }
});

// Opened from the app or the popup: the card that waits goes on by itself.
chrome.runtime.onMessage?.addListener((message: BackgroundEvent) => {
  if (message?.type !== 'sessionChanged' || message.session.connection.kind !== 'unlocked') return;
  if (card?.view === 'kept') void resume(card);
});

applyAppearance();
if (typeof ResizeObserver !== 'undefined') new ResizeObserver(reportHeight).observe(document.body);
matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyAppearance);
void loadSettings().catch(() => undefined).then(stored => {
  const nextLang = resolveLanguage(stored?.language);
  const changed = nextLang !== language;
  language = nextLang;
  applyAppearance();
  if (changed) draw();
  postToParent({ type: 'qafl:prompt-ready' });
  reportHeight();
  watchLanguage(next => {
    language = next;
    applyAppearance();
    draw();
  }, language);
});
