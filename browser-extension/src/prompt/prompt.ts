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
import type { Group, SaveDraft, SaveTarget } from '../shared/contract';
import { crest, icon } from '../shared/ui';
import { t } from './strings';
import type { PromptLanguage } from './strings';
import { applyLanguage, resolveLanguage, watchLanguage } from '../shared/language';
import { loadSettings } from '../shared/settings';

/**
 * Save/update prompt page (360 px card in an extension-origin iframe).
 * The draft arrives from the content script by postMessage; the group list,
 * the old password (update only) and the save itself are requested from the
 * background. Closing posts `qafl:prompt-close` to the content script,
 * which removes the iframe and sends `promptDone`.
 */

const params = new URLSearchParams(location.hash.replace(/^#/, ''));
const token = params.get('token') ?? '';
const paramLang = params.get('lang');
// Settings → Language (Automatic follows the browser); never the page's language.
let language: PromptLanguage = paramLang === 'en' || paramLang === 'ar' ? paramLang : resolveLanguage('auto');
let lastDraft: SaveDraft | undefined;

const root = document.querySelector<HTMLElement>('#prompt')!;
let rendered = false;
let renderSeq = 0;

const parentOrigin = () => location.ancestorOrigins?.[0] ?? '*';

function postToParent(message: Record<string, unknown>): void {
  window.parent.postMessage({ token, ...message }, parentOrigin());
}

function reportHeight(): void {
  // Measure the card, not the document: scrollHeight floors at the viewport.
  const card = document.querySelector('#prompt');
  const height = card ? card.getBoundingClientRect().height : document.body.getBoundingClientRect().height;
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
  postToParent({ type: 'qafl:prompt-close' });
}

function status(message: string): void {
  const el = root.querySelector<HTMLElement>('#prompt-status');
  if (el) el.textContent = message;
  reportHeight();
}

function labelled(label: string, control: HTMLElement): HTMLElement {
  return node('label', 'field', label, control);
}

function withLtrTokens(element: HTMLElement, text: string, tokens: string[]): HTMLElement {
  const names = tokens.filter(Boolean);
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
    const bdi = node('bdi', 'tech', found);
    bdi.dir = 'ltr';
    element.append(bdi);
    rest = rest.slice(at + found.length);
  }
  return element;
}

function secretLabel(label: string, value: string, readOnly = false): { labelEl: HTMLElement; input: HTMLInputElement } {
  const input = node('input', 'tech');
  input.type = 'password';
  input.dir = 'ltr';
  input.value = value;
  input.readOnly = readOnly;
  input.autocomplete = 'off';
  input.spellcheck = false;
  input.setAttribute('aria-label', label);
  const wrap = node('span', 'secret-row');
  const reveal = node('button', 'ghost icon-button reveal');
  reveal.type = 'button';
  const paint = () => {
    const visible = input.type === 'text';
    reveal.replaceChildren(icon(visible ? 'eye' : 'eyeOff', 16));
    const text = t(language, visible ? 'hide' : 'reveal');
    reveal.setAttribute('aria-label', text);
    reveal.title = text;
  };
  paint();
  reveal.addEventListener('click', () => {
    input.type = input.type === 'password' ? 'text' : 'password';
    paint();
  });
  wrap.append(input, reveal);
  return { labelEl: node('label', 'field', label, wrap), input };
}

/** The site's saved logins, asked once per card; never their passwords. */
let targets: Promise<SaveTarget[]> | undefined;

/**
 * "Save to": a new login, or one of the site's saved logins to update.
 * Shown only when the site already has logins; changing it redraws the card.
 */
function saveTargetField(draft: SaveDraft, list: SaveTarget[]): HTMLElement | undefined {
  if (!list.length) return undefined;
  const select = node('select', 'target-select');
  select.id = 'save-target';
  select.setAttribute('aria-label', t(language, 'saveTo'));
  const fresh = node('option', '', t(language, 'saveAsNew'));
  fresh.value = '';
  select.append(fresh);
  for (const target of list) {
    const option = node('option', '', t(language, 'updateItem', {
      title: target.title || target.username, username: target.username || '—',
    }));
    option.value = target.uuid;
    select.append(option);
  }
  select.value = draft.updateUuid ?? '';
  select.addEventListener('change', () => {
    const next: SaveDraft = { ...draft };
    if (select.value) next.updateUuid = select.value;
    else delete next.updateUuid;
    lastDraft = next;
    void render(next).then(() => root.querySelector<HTMLSelectElement>('#save-target')?.focus())
      .catch(() => status(t(language, 'error')));
  });
  return labelled(t(language, 'saveTo'), select);
}

async function render(draft: SaveDraft): Promise<void> {
  const seq = ++renderSeq;
  rendered = true;
  targets ??= request('saveTargets', {}).catch(() => []);
  const answer = await targets;
  if (seq !== renderSeq) return;
  const list = Array.isArray(answer) ? answer : [];
  const targetField = saveTargetField(draft, list);
  const heading = node('h2', 'prompt-heading');
  // The Qafl mark tells the person this card is Qafl's, not the page's.
  const header = node('div', 'prompt-header', crest(20), heading);
  const statusEl = node('p', 'prompt-status');
  statusEl.id = 'prompt-status';
  statusEl.setAttribute('role', 'status');
  const actions = node('div', 'actions');
  let saveButton: HTMLButtonElement;
  let notify: () => Promise<void>;

  if (draft.updateUuid) {
    const chosen = list.find(target => target.uuid === draft.updateUuid);
    // A generated password kept before the account was typed: add the account.
    const addingAccount = !!chosen && !chosen.username && !!draft.username;
    const displayUser = chosen?.username || draft.username;
    withLtrTokens(
      heading,
      addingAccount
        ? t(language, 'addAccount', { username: draft.username, site: draft.site })
        : t(language, 'updateForUser', { username: displayUser }),
      [displayUser, draft.site],
    );
    let oldPassword = '';
    try {
      oldPassword = (await request('secrets', { uuid: draft.updateUuid, fields: ['password'] })).password ?? '';
    } catch {
      oldPassword = '';
    }
    if (seq !== renderSeq) return;
    const samePassword = oldPassword === draft.password;
    const oldField = secretLabel(t(language, 'currentPassword'), oldPassword, true);
    const newField = secretLabel(t(language, samePassword ? 'password' : 'newPassword'), draft.password);
    saveButton = node('button', 'primary', t(language, addingAccount ? 'save' : 'update'));
    saveButton.type = 'button';
    notify = async () => {
      // A login chosen by hand keeps its own username; only the password changes.
      const res = await request('saveLogin', {
        draft: { ...draft, username: chosen?.username || draft.username, password: newField.input.value },
        title: chosen?.title || draft.site,
      });
      if (!res.saved) throw new Error('Save refused');
    };
    const dismiss = node('button', 'ghost', t(language, 'notNow'));
    dismiss.type = 'button';
    dismiss.addEventListener('click', close);
    actions.append(saveButton, dismiss);
    // The same password twice tells the person nothing: show it once.
    const passwords = samePassword ? [newField.labelEl] : [oldField.labelEl, newField.labelEl];
    root.replaceChildren(header, ...(targetField ? [targetField] : []), ...passwords, actions, statusEl);
  } else {
    withLtrTokens(heading, t(language, 'saveForSite', { site: draft.site }), [draft.site]);
    const username = node('input', 'tech');
    username.type = 'text';
    username.dir = 'ltr';
    username.value = draft.username;
    username.autocomplete = 'off';
    username.spellcheck = false;
    username.setAttribute('aria-label', t(language, 'username'));
    const password = secretLabel(t(language, 'password'), draft.password);
    const title = node('input');
    title.type = 'text';
    title.value = draft.site;
    title.autocomplete = 'off';
    title.spellcheck = false;
    title.setAttribute('aria-label', t(language, 'title'));

    const folderSelect = node('select', 'folder-select');
    folderSelect.setAttribute('aria-label', t(language, 'folder'));
    let groups: Group[] = [];
    try {
      groups = await request('groups', {});
    } catch {
      groups = [];
    }
    if (seq !== renderSeq) return;
    for (const group of groups) {
      const option = node('option', '', group.path || group.name);
      option.value = group.uuid;
      folderSelect.append(option);
    }
    const preferred = groups.find(group => group.name === 'Browser')
      ?? groups.find(group => !group.path)
      ?? groups[0];
    if (preferred) folderSelect.value = preferred.uuid;

    saveButton = node('button', 'primary', t(language, 'save'));
    saveButton.type = 'button';
    notify = async () => {
      const res = await request('saveLogin', {
        draft: { ...draft, username: username.value, password: password.input.value },
        title: title.value,
        groupUuid: folderSelect.value || undefined,
      });
      if (!res.saved) throw new Error('Save refused');
    };
    const dismiss = node('button', 'ghost', t(language, 'notNow'));
    dismiss.type = 'button';
    dismiss.addEventListener('click', close);

    const moreWrap = node('span', 'more-wrap');
    const more = node('button', 'ghost icon-button more-button', icon('more', 16));
    more.type = 'button';
    more.setAttribute('aria-label', t(language, 'more'));
    more.title = t(language, 'more');
    more.setAttribute('aria-haspopup', 'menu');
    const moreMenu = node('div', 'more-menu');
    moreMenu.hidden = true;
    moreMenu.setAttribute('role', 'menu');
    const never = node('button', 'ghost more-item', t(language, 'neverForSite'));
    never.type = 'button';
    never.setAttribute('role', 'menuitem');
    never.addEventListener('click', async () => {
      try {
        await request('neverSave', { site: draft.site });
        close();
      } catch {
        status(t(language, 'error'));
      }
    });
    moreMenu.append(never);
    moreWrap.append(more, moreMenu);
    more.addEventListener('click', event => {
      event.stopPropagation();
      moreMenu.hidden = !moreMenu.hidden;
      reportHeight();
    });

    actions.append(saveButton, dismiss, moreWrap);
    const fields = [labelled(t(language, 'username'), username), password.labelEl];
    if (groups.length) fields.push(labelled(t(language, 'folder'), folderSelect));
    fields.push(labelled(t(language, 'title'), title));
    root.replaceChildren(header, ...(targetField ? [targetField] : []), ...fields, actions, statusEl);
  }

  saveButton.addEventListener('click', async () => {
    saveButton.disabled = true;
    try {
      await notify();
      close();
    } catch {
      saveButton.disabled = false;
      status(t(language, 'error'));
    }
  });
  reportHeight();
}

window.addEventListener('message', event => {
  if (event.source !== window.parent) return;
  const data = event.data as { type?: unknown; token?: unknown; draft?: unknown } | null;
  if (!data || typeof data !== 'object' || data.token !== token) return;
  if (data.type === 'qafl:prompt-draft' && !rendered) {
    const draft = data.draft as SaveDraft | undefined;
    if (draft && typeof draft.site === 'string') {
      lastDraft = draft;
      void render(draft).catch(() => status(t(language, 'error')));
    }
  }
});

document.addEventListener('pointerdown', event => {
  const menu = root.querySelector<HTMLElement>('.more-menu');
  if (!menu || menu.hidden) return;
  const wrap = menu.closest('.more-wrap');
  if (wrap && event.target instanceof Node && wrap.contains(event.target)) return;
  menu.hidden = true;
  reportHeight();
});

document.addEventListener('keydown', event => {
  if (event.key === 'Escape') {
    event.preventDefault();
    close();
  }
});

applyAppearance();
if (typeof ResizeObserver !== 'undefined') new ResizeObserver(reportHeight).observe(document.body);
matchMedia('(prefers-color-scheme: dark)').addEventListener?.('change', applyAppearance);
void loadSettings().catch(() => undefined).then(stored => {
  const nextLang = resolveLanguage(stored?.language);
  const changed = nextLang !== language;
  language = nextLang;
  applyAppearance();
  if (changed && lastDraft) void render(lastDraft).catch(() => status(t(language, 'error')));
  postToParent({ type: 'qafl:prompt-ready' });
  reportHeight();
  watchLanguage(next => {
    language = next;
    applyAppearance();
    if (lastDraft) void render(lastDraft).catch(() => status(t(language, 'error')));
  }, language);
});
