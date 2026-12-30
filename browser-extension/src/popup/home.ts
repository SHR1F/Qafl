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

import type { EntrySummary, PopupHome, LookAlike } from '../shared/contract';
import {
  copyBadge, displayHost, el, icon, lineRow, nameOf, savedText, showCopied, siteTile, type CopyField, type PopupEnv,
} from './kit';
import { mountRows, type MountedRows, type RowHandlers } from './results';
import { watchCode } from './totp';

export interface HomeHandlers extends RowHandlers {
  onOpenReal?(uuid: string): void;
  onSiteIsRight?(): void;
  onSaveLogin(): void;
  onBrowse(): void;
  onSiteOptions?(): void;
}

/** What the small popup shows, in order; `flat` is the order the arrow keys follow. */
export interface HomeBuckets {
  /** The site's login: the card on top, filled by Enter. */
  card?: EntrySummary;
  /** The site's other logins. */
  accounts: EntrySummary[];
  favorites: EntrySummary[];
  recent: EntrySummary[];
  flat: EntrySummary[];
}

/** Rows under the card (or without one): enough to be useful, few enough to be read at a glance. */
const ROOM_WITH_CARD = 4;
const ROOM = 7;

function unseen(): (items: readonly EntrySummary[] | undefined) => EntrySummary[] {
  const seen = new Set<string>();
  return items => (items ?? []).filter(item => !seen.has(item.uuid) && !!seen.add(item.uuid));
}

export function homeBuckets(home: PopupHome): HomeBuckets {
  const take = unseen();
  const [card, ...others] = take(home.forSite);
  const accounts = [...others, ...take(home.otherAccounts)];
  const room = card ? ROOM_WITH_CARD : ROOM;
  const favorites = take(home.favorites).slice(0, 3);
  const recent = take(home.recent).slice(0, room - favorites.length);
  return { card, accounts, favorites, recent, flat: [...(card ? [card] : []), ...accounts, ...favorites, ...recent] };
}

/** What the wide popup lists when nothing is typed: this site's logins, then the vault. */
export interface BrowseBuckets {
  site: EntrySummary[];
  all: EntrySummary[];
  flat: EntrySummary[];
}

export function browseBuckets(home: PopupHome, items: readonly EntrySummary[] | undefined): BrowseBuckets {
  const take = unseen();
  const site = take([...home.forSite, ...(home.otherAccounts ?? [])]);
  // What the small popup showed is never lost when the whole list arrives.
  const all = take([...(items ?? []), ...home.favorites, ...home.recent]);
  return { site, all, flat: [...site, ...all] };
}

/** This page's login: who it is, one button that fills it, and its three values to copy. */
function siteCard(entry: EntrySummary, env: PopupEnv, onDetails: () => void, onFill: () => void):
{ element: HTMLElement; setSelected(selected: boolean): void; destroy(): void } {
  const title = nameOf(entry);
  const who = el('span', 'site-card-who', savedText('strong', 'site-card-title', 'auto', title));
  const account = entry.username || displayHost(entry.url);
  if (account && account !== title) who.append(savedText('small', 'site-card-account', 'ltr', el('bdi', 'tech', account)));
  const more = icon('chevron', 18);
  more.classList.add('mirror');
  const details = el('button', 'ghost icon-button site-card-details', more);
  details.type = 'button';
  details.setAttribute('aria-label', env.t('details'));
  details.title = env.t('details');
  details.addEventListener('click', onDetails);

  const fill = el('button', 'primary site-fill', env.t('fillPage'));
  fill.type = 'button';
  fill.id = 'site-fill';
  fill.addEventListener('click', onFill);

  const copies = el('div', 'site-copies');
  const copy = (field: CopyField, label: string, spoken: string, top: Node) => {
    const button = el('button', 'site-copy', top, el('span', 'site-copy-label', label));
    button.type = 'button';
    button.dataset.copy = field;
    button.setAttribute('aria-label', env.t('copyFieldAction', { label: spoken }));
    button.title = env.t('copyFieldAction', { label: spoken });
    button.addEventListener('click', () => {
      void env.copyField(entry, field)
        .then(() => showCopied(button))
        .catch(() => env.toast(env.t('copyError'), true));
    });
    copies.append(button);
    return button;
  };
  if (entry.username) copy('username', env.t('usernameShort'), env.t('username'), copyBadge());
  copy('password', env.t('password'), env.t('password'), copyBadge());
  let stop: (() => void) | undefined;
  if (entry.hasTotp) {
    const code = el('span', 'site-code tech', '••• •••');
    const button = copy('totp', env.t('codeShort'), env.t('oneTimeCode'), code);
    stop = watchCode(entry.uuid, state => {
      if (state.code) code.textContent = state.code;
      button.dataset.ending = String(state.remaining > 0 && state.remaining < 6);
      button.style.setProperty('--left', String(state.period > 0 ? state.remaining / state.period : 0));
    });
  }

  const element = el('section', 'site-card',
    el('div', 'site-card-head', siteTile(entry, 'lg'), who, details), fill, copies);
  element.setAttribute('aria-label', env.t('onSite', { site: displayHost(env.tabUrl) || title }));
  element.dataset.uuid = entry.uuid;
  if (entry.expired) who.append(el('small', 'row-expired', env.t('expired')));
  return {
    element,
    setSelected(selected) {
      element.dataset.selected = String(selected);
    },
    destroy() {
      stop?.();
    },
  };
}

/** A note in the popup: an icon, a sentence, and at most one thing to do about it. */
export function note(
  kind: '' | 'note-warn' | 'note-danger', iconName: Parameters<typeof icon>[0], title: string, body: string,
  action?: { label: string; id: string; onPress(): void },
): HTMLElement {
  const text = el('div', 'note-text', el('strong', 'note-title', title), el('p', '', body));
  const element = el('div', `note ${kind}`.trim(), icon(iconName, 18), text);
  if (action) {
    const button = el('button', 'quiet note-action', action.label);
    button.type = 'button';
    button.id = action.id;
    button.addEventListener('click', action.onPress);
    element.append(button);
  }
  return element;
}

export interface RowGroup {
  title?: (Node | string)[];
  entries: readonly EntrySummary[];
}

/** Groups of rows under their titles, as one list for the arrow keys. */
export function mountGroups(
  container: HTMLElement, scrollEl: HTMLElement, groups: readonly RowGroup[], offset: number, selected: number,
  env: PopupEnv, handlers: RowHandlers, name = 'popup-rows',
): MountedRows {
  const mounts: MountedRows[] = [];
  let start = offset;
  groups.forEach((group, index) => {
    if (!group.entries.length) return;
    const rows = el('div', 'rows group');
    rows.id = `${name}-${index}`;
    rows.setAttribute('role', 'listbox');
    if (group.title) {
      const title = el('h2', 'section-title', ...group.title);
      title.id = `${name}-${index}-title`;
      rows.setAttribute('aria-labelledby', title.id);
      container.append(title);
    } else rows.setAttribute('aria-label', env.t('vault'));
    container.append(rows);
    mounts.push(mountRows(rows, scrollEl, group.entries, start, selected, env, handlers));
    start += group.entries.length;
  });
  return {
    ensureVisible(index) {
      for (const mount of mounts) mount.ensureVisible(index);
    },
    setSelected(index) {
      for (const mount of mounts) mount.setSelected(index);
    },
    destroy() {
      for (const mount of mounts) mount.destroy();
    },
  };
}

export interface HomeView {
  home: PopupHome;
  /** Qafl offers to save a login after a sign-in on this site. */
  offersToSave: boolean;
  selected: number;
  /** The saved site that this page's address passes itself off as. */
  lookAlike?: LookAlike;
}

/** The small popup: this page's login first, then the few things a person comes here for. */
export function renderHome(
  container: HTMLElement, scrollEl: HTMLElement, view: HomeView, env: PopupEnv, handlers: HomeHandlers,
): MountedRows {
  const { home, selected } = view;
  container.className = 'home';
  container.replaceChildren();
  const buckets = homeBuckets(home);
  const card = buckets.card && siteCard(buckets.card, env,
    () => handlers.onSelect(0), () => handlers.onActivate?.(buckets.card!));
  if (card) {
    card.setSelected(selected === 0);
    container.append(card.element);
  } else if (home.site && view.lookAlike) {
    const real = view.lookAlike;
    const alarm = note('note-danger', 'warn', env.t('lookAlikeTitle', { title: real.title || real.site }),
      env.t('lookAlikeBody', { here: home.site, site: real.site }));
    alarm.setAttribute('role', 'alert');
    alarm.classList.add('look-alike');
    const open = el('button', 'primary', env.t('goToReal'));
    open.id = 'open-real';
    open.addEventListener('click', () => handlers.onOpenReal?.(real.uuid));
    const right = el('button', 'ghost', env.t('thisIsRight'));
    right.id = 'site-is-right';
    right.addEventListener('click', () => handlers.onSiteIsRight?.());
    for (const button of [open, right]) button.type = 'button';
    alarm.querySelector('.note-text')!.append(el('div', 'note-actions', open, right));
    container.append(alarm);
  } else if (home.site) {
    const account = home.account?.mode === 'none' ? home.account.identifier : undefined;
    const title = account ? env.t('noPasswordTitle', { account }) : env.t('noLoginsTitle', { site: home.site });
    container.append(note('', 'globe', title, env.t(view.offersToSave ? 'noLoginsBody' : 'noLoginsQuiet'),
      { label: env.t('add'), id: 'add-login', onPress: () => handlers.onSaveLogin() }));
  } else if (!buckets.flat.length) {
    const add = el('button', 'primary', env.t('newItem'));
    add.type = 'button';
    add.id = 'add-login';
    add.addEventListener('click', () => handlers.onSaveLogin());
    container.append(el('div', 'empty-state', el('h2', '', env.t('emptyTitle')), el('p', '', env.t('emptyBody')), add));
  }

  const offset = card ? 1 : 0;
  const accounts = el('div', 'stack');
  const accountRows = mountGroups(accounts, scrollEl,
    [{ title: [env.t('accountsHere')], entries: buckets.accounts }], offset, selected, env, handlers);
  if (accounts.childElementCount) container.append(accounts);
  if (home.site && handlers.onSiteOptions) {
    container.append(el('div', 'group', lineRow(
      { icon: 'globe', title: [env.t('siteOptions', { site: home.site })], id: 'site-options' }, handlers.onSiteOptions)));
  }
  const vault = el('div', 'stack');
  const vaultRows = mountGroups(vault, scrollEl, [
    { title: [env.t('favorites')], entries: buckets.favorites },
    { title: [env.t('usedLately')], entries: buckets.recent },
  ], offset + buckets.accounts.length, selected, env, handlers, 'popup-vault');
  if (vault.childElementCount) container.append(vault);
  if (buckets.flat.length) {
    const count = home.total === undefined ? [] : [el('span', 'line-count', String(home.total))];
    const more = icon('chevron', 16);
    more.classList.add('line-go', 'mirror');
    container.append(el('div', 'group', lineRow(
      { icon: 'vault', title: [env.t('allItems')], end: [...count, more], id: 'all-items' }, handlers.onBrowse)));
  }

  return {
    ensureVisible(index) {
      if (index === 0 && card) scrollEl.scrollTop = 0;
      accountRows.ensureVisible(index);
      vaultRows.ensureVisible(index);
    },
    setSelected(index) {
      card?.setSelected(index === 0);
      accountRows.setSelected(index);
      vaultRows.setSelected(index);
    },
    destroy() {
      card?.destroy();
      accountRows.destroy();
      vaultRows.destroy();
    },
  };
}
