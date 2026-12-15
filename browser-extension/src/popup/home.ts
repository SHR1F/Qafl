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

import type { EntrySummary, PopupHome } from '../shared/contract';
import { el, type PopupEnv } from './kit';
import { mountRows, type MountedRows, type RowHandlers } from './results';
import type { PopupKey } from './strings';

/** The three per-site switches under "Options for {site}". */
export type SiteOption = 'fieldIcon' | 'offerToSave' | 'autoSignIn';

export interface SiteOptions {
  /** Each switch as it stands for this site (on = Qafl does it here). */
  values: Record<SiteOption, boolean>;
  /** Switches whose global setting is off: shown off and not changeable here. */
  globallyOff: SiteOption[];
}

export interface HomeHandlers extends RowHandlers {
  onSaveLogin(): void;
  onReportSite?(): void;
  /** The site's options, when settings are known. */
  siteOptions?(): SiteOptions | undefined;
  onSiteOption?(option: SiteOption, on: boolean): void;
}

const SITE_OPTION_LABELS: Record<SiteOption, PopupKey> = {
  fieldIcon: 'siteShowIcon',
  offerToSave: 'siteOfferSave',
  autoSignIn: 'siteAutoSignIn',
};

/**
 * "Options for {site}": the site's own switches, folded under the lists.
 * Each one adds the site to (or removes it from) a list in Settings.
 */
function siteOptionsPanel(site: string, options: SiteOptions, env: PopupEnv, handlers: HomeHandlers): HTMLElement {
  const panel = el('details', 'site-options');
  const summary = el('summary', 'site-options-summary', env.t('siteOptionsPrefix'), el('bdi', 'tech', site));
  panel.append(summary);
  for (const option of ['fieldIcon', 'offerToSave', 'autoSignIn'] as const) {
    const input = el('input', 'site-option-toggle');
    input.type = 'checkbox';
    input.setAttribute('role', 'switch');
    input.id = `site-option-${option}`;
    const globallyOff = options.globallyOff.includes(option);
    input.checked = !globallyOff && options.values[option];
    input.disabled = globallyOff;
    input.addEventListener('change', () => handlers.onSiteOption?.(option, input.checked));
    const label = el('label', 'site-option', el('span', 'site-option-text', env.t(SITE_OPTION_LABELS[option])), input);
    label.htmlFor = input.id;
    if (globallyOff) label.append(el('small', 'site-option-note', env.t('siteOffEverywhere')));
    panel.append(label);
  }
  return panel;
}

const SECTION_LIMIT = 5;

export function renderHome(
  container: HTMLElement,
  scrollEl: HTMLElement,
  home: PopupHome,
  selected: number,
  env: PopupEnv,
  handlers: HomeHandlers,
): MountedRows {
  container.className = 'home';
  container.setAttribute('role', 'listbox');
  container.setAttribute('aria-label', env.t('vault'));
  container.replaceChildren();

  const mounts: MountedRows[] = [];
  let offset = 0;
  const section = (heading: (Node | string)[], entries: readonly EntrySummary[], headingId: string) => {
    if (!entries.length) return;
    const title = el('h2', 'section-title', ...heading);
    title.id = headingId;
    const rows = el('div', 'rows');
    rows.setAttribute('role', 'group');
    rows.setAttribute('aria-labelledby', headingId);
    container.append(el('section', 'home-section', title, rows));
    mounts.push(mountRows(rows, scrollEl, entries, offset, selected, env, handlers));
    offset += entries.length;
  };

  if (home.site && home.account?.mode === 'none' && home.account.identifier) {
    // A sign-in in progress for an account with no saved login: say so, and
    // list the site's other logins only below, never first.
    const save = el('button', 'save-login-link', env.t('saveLogin'));
    save.type = 'button';
    save.addEventListener('click', () => handlers.onSaveLogin());
    container.append(el('section', 'home-section no-logins',
      el('span', 'no-logins-text', env.t('noPasswordForPrefix'), el('bdi', 'tech', home.account.identifier)), save));
  } else if (home.site && home.forSite.length) {
    section([env.t('forSitePrefix'), el('bdi', 'tech', home.site)], home.forSite, 'section-for-site');
  } else if (home.site) {
    const save = el('button', 'save-login-link', env.t('saveLogin'));
    save.type = 'button';
    save.addEventListener('click', () => handlers.onSaveLogin());
    container.append(
      el(
        'section',
        'home-section no-logins',
        el('span', 'no-logins-text', env.t('noLoginsForSitePrefix'), el('bdi', 'tech', home.site)),
        save,
      ),
    );
  }

  section([env.t('otherAccounts')], (home.otherAccounts ?? []).slice(0, SECTION_LIMIT), 'section-other-accounts');
  section([env.t('favorites')], home.favorites.slice(0, SECTION_LIMIT), 'section-favorites');
  section([env.t('recentlyUsed')], home.recent.slice(0, SECTION_LIMIT), 'section-recent');

  const options = home.site ? handlers.siteOptions?.() : undefined;
  if (home.site && options) container.append(siteOptionsPanel(home.site, options, env, handlers));

  if (home.site && handlers.onReportSite) {
    const report = el('button', 'report-site-link', env.t('reportSite'));
    report.type = 'button';
    report.title = env.t('reportSiteHint');
    report.addEventListener('click', () => handlers.onReportSite?.());
    container.append(el('div', 'home-footer', report));
  }

  return {
    ensureVisible(index: number) {
      for (const mount of mounts) mount.ensureVisible(index);
    },
    setSelected(index: number) {
      for (const mount of mounts) mount.setSelected(index);
    },
    destroy() {
      for (const mount of mounts) mount.destroy();
    },
  };
}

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
}

export function renderSaveForm(
  container: HTMLElement,
  env: PopupEnv,
  initial: SaveFormData,
  handlers: SaveFormHandlers,
): void {
  container.className = 'save-form-wrap';
  container.removeAttribute('role');
  container.removeAttribute('aria-label');

  const title = el('input', 'save-title');
  title.id = 'save-title';
  title.value = initial.title;
  const username = el('input', 'save-username');
  username.id = 'save-username';
  username.value = initial.username;
  username.autocomplete = 'off';
  const password = el('input', 'save-password');
  password.id = 'save-password';
  password.type = 'password';
  password.value = initial.password;
  password.autocomplete = 'off';
  for (const input of [title, username, password]) input.spellcheck = false;
  const report = () =>
    handlers.onInput?.({
      site: initial.site,
      url: initial.url,
      title: title.value,
      username: username.value,
      password: password.value,
    });
  for (const input of [title, username, password]) input.addEventListener('input', report);

  const save = el('button', 'primary', env.t('save'));
  save.type = 'button';
  save.id = 'save-submit';
  save.addEventListener('click', () => {
    handlers.onSubmit({
      site: initial.site,
      url: initial.url,
      title: title.value,
      username: username.value,
      password: password.value,
    });
  });
  const cancel = el('button', 'ghost', env.t('cancel'));
  cancel.type = 'button';
  cancel.addEventListener('click', () => handlers.onCancel());

  const form = el(
    'form',
    'save-form',
    el('label', 'field', `${env.t('saveFormTitle')}`, title),
    el('label', 'field', `${env.t('username')}`, username),
    el('label', 'field', `${env.t('password')}`, password),
    el('div', 'save-form-actions', save, cancel),
  );
  form.id = 'save-form';
  form.addEventListener('submit', event => event.preventDefault());
  container.replaceChildren(form);
  username.focus();
}
