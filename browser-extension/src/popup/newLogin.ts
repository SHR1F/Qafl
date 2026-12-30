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

import { request, type GeneratorOptions } from '../shared/contract';
import { el, icon, paneTitle, type PopupEnv } from './kit';

export interface SaveFormData {
  site: string;
  url: string;
  title: string;
  username: string;
  password: string;
}

export interface SaveFormHandlers {
  onSubmit(data: SaveFormData): void;
  onCancel(): void;
  onInput?(data: SaveFormData): void;
  generatorDefaults(): GeneratorOptions;
}

export function renderSaveForm(
  container: HTMLElement, env: PopupEnv, initial: SaveFormData, handlers: SaveFormHandlers,
): void {
  container.className = 'pane save-pane';

  const field = (id: string, value: string, tech = false) => {
    const input = el('input', tech ? 'tech' : '');
    if (tech) input.dir = 'ltr';
    input.id = id;
    input.type = 'text';
    input.value = value;
    input.spellcheck = false;
    input.autocomplete = 'off';
    return input;
  };
  const title = field('save-title', initial.title);
  const url = field('save-url', initial.url, true);
  url.type = 'url';
  url.placeholder = 'https://example.com';
  const username = field('save-username', initial.username, true);
  const password = field('save-password', initial.password, true);
  password.type = 'password';
  password.autocomplete = 'new-password';

  const inline = (iconName: 'eye' | 'dice', label: string) => {
    const button = el('button', 'ghost icon-button', icon(iconName, 17));
    button.type = 'button';
    button.setAttribute('aria-label', label);
    button.title = label;
    return button;
  };
  const reveal = inline('eye', env.t('revealPassword'));
  const show = (visible: boolean) => {
    password.type = visible ? 'text' : 'password';
    const label = env.t(visible ? 'hidePassword' : 'revealPassword');
    reveal.setAttribute('aria-label', label);
    reveal.setAttribute('aria-pressed', String(visible));
    reveal.title = label;
    reveal.replaceChildren(icon(visible ? 'eyeOff' : 'eye', 17));
  };
  show(false);
  reveal.addEventListener('click', () => show(password.type === 'password'));
  const another = inline('dice', env.t('makePassword'));
  another.id = 'save-make-password';
  another.addEventListener('click', () => {
    void request('generate', { options: handlers.generatorDefaults() })
      .then(result => {
        password.value = result.password;
        // A password nobody has seen yet is shown, so it can be checked before it is saved.
        show(true);
        report();
      })
      .catch(() => env.toast(env.t('generateError'), true));
  });

  const currentData = (): SaveFormData => {
    const rawUrl = url.value.trim();
    const fullUrl = rawUrl ? (rawUrl.includes('://') ? rawUrl : `https://${rawUrl}`) : initial.url;
    let site = initial.site;
    try {
      if (fullUrl) site = new URL(fullUrl).hostname.replace(/^www\./i, '');
    } catch {
      // Still being typed: the site it started with stands.
    }
    return {
      site: site || title.value.trim(), url: fullUrl, title: title.value,
      username: username.value, password: password.value,
    };
  };
  const report = () => handlers.onInput?.(currentData());
  for (const input of [title, url, username, password]) input.addEventListener('input', report);

  const row = (label: string, input: HTMLInputElement, ...extras: HTMLElement[]) => {
    const caption = el('label', 'field-label', label);
    caption.htmlFor = input.id;
    return el('div', 'field-line', caption, input, ...extras);
  };

  const save = el('button', 'primary', env.t('save'));
  save.type = 'submit';
  save.id = 'save-submit';
  const cancel = el('button', 'ghost', env.t('cancel'));
  cancel.type = 'button';
  cancel.id = 'save-cancel';
  cancel.addEventListener('click', () => handlers.onCancel());

  const form = el('form', 'save-form',
    el('div', 'group',
      row(env.t('saveFormTitle'), title),
      row(env.t('saveFormWebsite'), url),
      row(env.t('username'), username),
      row(env.t('password'), password, another, reveal)),
    el('div', 'pane-actions', save, cancel));
  form.id = 'save-form';
  form.noValidate = true;
  form.addEventListener('submit', event => {
    event.preventDefault();
    handlers.onSubmit(currentData());
  });

  container.replaceChildren(
    paneTitle([env.t('newItem')], env.t('back'), () => handlers.onCancel()), el('div', 'pane-scroll', form));
  username.focus();
}
