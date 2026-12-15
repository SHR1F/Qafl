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

import { request, type EntrySummary, type GeneratorOptions, type PopupHome } from '../shared/contract';
import { el, icon, type PopupEnv } from './kit';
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

export interface HomeBuckets {
  accountMissing: boolean;
  forSite: EntrySummary[];
  otherAccounts: EntrySummary[];
  rest: EntrySummary[];
  restLabelKey: 'recentlyUsed' | 'allItems';
  flat: EntrySummary[];
}

/**
 * Single source of truth for left-pane ordering and deduplication so flat index
 * navigation always matches rendered rows.
 */
export function homeBuckets(home: PopupHome): HomeBuckets {
  const accountMissing = Boolean(home.site && home.account?.mode === 'none' && home.account.identifier);
  const seen = new Set<string>();
  const take = (items: readonly EntrySummary[] | undefined): EntrySummary[] => {
    const out: EntrySummary[] = [];
    for (const item of items ?? []) {
      if (seen.has(item.uuid)) continue;
      seen.add(item.uuid);
      out.push(item);
    }
    return out;
  };

  const forSite = accountMissing ? [] : take(home.forSite);
  const otherAccounts = take(home.otherAccounts);
  const rest = take([...home.favorites, ...home.recent]);
  const restLabelKey: 'recentlyUsed' | 'allItems' =
    forSite.length > 0 && home.recent.length > 0 ? 'recentlyUsed' : 'allItems';

  return {
    accountMissing,
    forSite,
    otherAccounts,
    rest,
    restLabelKey,
    flat: [...forSite, ...otherAccounts, ...rest],
  };
}

function siteOptionsPanel(site: string, options: SiteOptions, env: PopupEnv, handlers: HomeHandlers): HTMLElement {
  const panel = el('details', 'site-options');
  const chevron = icon('chevron', 13);
  chevron.classList.add('disclosure-chevron', 'mirror');
  const summary = el(
    'summary',
    'site-options-summary',
    chevron,
    el('span', 'site-options-title', env.t('siteOptionsPrefix'), el('bdi', 'tech', site)),
  );
  panel.append(summary);

  const list = el('div', 'site-options-list');
  for (const option of ['fieldIcon', 'offerToSave', 'autoSignIn'] as const) {
    const input = el('input', 'qafl-switch site-option-toggle');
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
    list.append(label);
  }
  if (handlers.onReportSite) {
    const report = el('button', 'text-action report-site-link', env.t('reportSite'));
    report.type = 'button';
    report.title = env.t('reportSiteHint');
    report.addEventListener('click', () => handlers.onReportSite?.());
    list.append(report);
  }
  panel.append(list);
  return panel;
}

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

  const buckets = homeBuckets(home);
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

  if (buckets.accountMissing && home.account?.identifier) {
    const save = el('button', 'text-action save-login-link', env.t('saveLoginForSite'));
    save.type = 'button';
    save.addEventListener('click', () => handlers.onSaveLogin());
    container.append(
      el(
        'section',
        'home-section no-logins',
        el('p', 'no-logins-text', env.t('noPasswordForPrefix'), el('bdi', 'tech', home.account.identifier)),
        save,
      ),
    );
  } else if (home.site && buckets.forSite.length) {
    section([env.t('forSitePrefix'), el('bdi', 'tech', home.site)], buckets.forSite, 'section-for-site');
  } else if (home.site) {
    const save = el('button', 'text-action save-login-link', env.t('saveLoginForSite'));
    save.type = 'button';
    save.addEventListener('click', () => handlers.onSaveLogin());
    container.append(
      el(
        'section',
        'home-section no-logins',
        el('p', 'no-logins-text', env.t('noLoginsForSitePrefix'), el('bdi', 'tech', home.site)),
        save,
      ),
    );
  }

  section([env.t('otherAccounts')], buckets.otherAccounts, 'section-other-accounts');
  section([env.t(buckets.restLabelKey)], buckets.rest, 'section-rest');

  if (!home.site && buckets.flat.length === 0) {
    const create = el('button', 'text-action save-login-link', env.t('newItem'));
    create.type = 'button';
    create.addEventListener('click', () => handlers.onSaveLogin());
    container.append(
      el('section', 'home-section no-logins', el('p', 'no-logins-text', env.t('noItemsYet')), create),
    );
  }

  const options = home.site ? handlers.siteOptions?.() : undefined;
  if (home.site && options) container.append(siteOptionsPanel(home.site, options, env, handlers));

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
  generatorDefaults?(): GeneratorOptions;
}

export function renderSaveForm(
  container: HTMLElement,
  env: PopupEnv,
  initial: SaveFormData,
  handlers: SaveFormHandlers,
): void {
  container.className = 'pane-surface pane-fade';

  const topTitle = el('h2', 'pane-title', env.t('newItem'));
  const closeBtn = el('button', 'pane-icon-btn');
  closeBtn.type = 'button';
  closeBtn.id = 'save-close';
  closeBtn.setAttribute('aria-label', env.t('close'));
  closeBtn.title = env.t('close');
  closeBtn.append(icon('x', 16));
  closeBtn.addEventListener('click', () => handlers.onCancel());
  const topBar = el('div', 'detail-top', topTitle, el('div', 'detail-top-actions', closeBtn));

  const title = el('input', 'form-input save-title');
  title.id = 'save-title';
  title.type = 'text';
  title.value = initial.title;

  const url = el('input', 'form-input save-url tech');
  url.id = 'save-url';
  url.type = 'url';
  url.value = initial.url;
  url.placeholder = 'https://example.com';

  const username = el('input', 'form-input save-username tech');
  username.id = 'save-username';
  username.type = 'text';
  username.value = initial.username;
  username.autocomplete = 'off';

  const password = el('input', 'form-input save-password tech');
  password.id = 'save-password';
  password.type = 'password';
  password.value = initial.password;
  password.autocomplete = 'new-password';

  for (const input of [title, url, username, password]) input.spellcheck = false;

  let revealed = false;
  const revealBtn = el('button', 'field-inline-btn');
  revealBtn.type = 'button';
  revealBtn.setAttribute('aria-label', env.t('revealPassword'));
  revealBtn.setAttribute('aria-pressed', 'false');
  revealBtn.title = env.t('revealPassword');
  revealBtn.append(icon('eye', 15));
  revealBtn.addEventListener('click', () => {
    revealed = !revealed;
    password.type = revealed ? 'text' : 'password';
    revealBtn.setAttribute('aria-label', env.t(revealed ? 'hidePassword' : 'revealPassword'));
    revealBtn.setAttribute('aria-pressed', String(revealed));
    revealBtn.title = env.t(revealed ? 'hidePassword' : 'revealPassword');
    revealBtn.replaceChildren(icon(revealed ? 'eyeOff' : 'eye', 15));
  });

  const genBtn = el('button', 'field-inline-btn');
  genBtn.type = 'button';
  genBtn.setAttribute('aria-label', env.t('generatePasswordShort'));
  genBtn.title = env.t('generatePasswordShort');
  genBtn.append(icon('dice', 15));
  genBtn.addEventListener('click', () => {
    const opts: GeneratorOptions = handlers.generatorDefaults?.() ?? {
      mode: 'password',
      length: 20,
      letters: true,
      digits: true,
      symbols: true,
      avoidLookAlikes: true,
      words: 4,
      separator: '-',
      capitalize: true,
    };
    void request('generate', { options: opts })
      .then(result => {
        password.value = result.password;
        report();
      })
      .catch(() => env.toast(env.t('generateError'), true));
  });

  const currentData = (): SaveFormData => {
    const rawUrl = url.value.trim();
    const normalizedUrl = rawUrl
      ? (rawUrl.includes('://') ? rawUrl : `https://${rawUrl}`)
      : initial.url;
    let derivedSite = initial.site;
    if (normalizedUrl) {
      try {
        const parsed = new URL(normalizedUrl);
        derivedSite = parsed.hostname.replace(/^www\./i, '');
      } catch {
        // Keep initial site when URL is still being edited.
      }
    }
    return {
      site: derivedSite || title.value.trim(),
      url: normalizedUrl,
      title: title.value,
      username: username.value,
      password: password.value,
    };
  };

  const report = () => handlers.onInput?.(currentData());
  for (const input of [title, url, username, password]) input.addEventListener('input', report);

  const makeRow = (labelText: string, inputEl: HTMLInputElement, extras: HTMLElement[] = []) => {
    const label = el('label', 'form-field-label', labelText);
    label.htmlFor = inputEl.id;
    const control = extras.length
      ? el('div', 'form-input-wrap', inputEl, ...extras)
      : inputEl;
    return el('div', 'form-group-row', label, control);
  };

  const group = el(
    'div',
    'detail-group form-group',
    makeRow(env.t('saveFormTitle'), title),
    makeRow(env.t('username'), username),
    makeRow(env.t('password'), password, [genBtn, revealBtn]),
    makeRow(env.t('saveFormWebsite'), url),
  );

  const save = el('button', 'primary save-submit', env.t('save'));
  save.type = 'button';
  save.id = 'save-submit';
  save.addEventListener('click', () => handlers.onSubmit(currentData()));

  const cancel = el('button', 'btn-quiet', env.t('cancel'));
  cancel.type = 'button';
  cancel.id = 'save-cancel';
  cancel.addEventListener('click', () => handlers.onCancel());

  const form = el('form', 'save-form', group, el('div', 'save-form-actions', save, cancel));
  form.id = 'save-form';
  form.addEventListener('submit', event => {
    event.preventDefault();
    handlers.onSubmit(currentData());
  });

  container.replaceChildren(topBar, el('div', 'pane-scroll', form));
  username.focus();
}
