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

import type { EntrySummary } from '../shared/contract';
import { countdownRing, domainOf, el, icon, tile, type PopupEnv } from './kit';

export const ROW_HEIGHT = 52;
/** Rows are virtualised only beyond this count; search returns at most 50. */
export const VIRTUALIZE_AT = 50;

export interface RowHandlers {
  onSelect(index: number): void;
  onOpen(entry: EntrySummary): void;
}

const rowRingSetters = new WeakMap<SVGSVGElement, (remaining: number, period: number) => void>();

/** Updates every visible row countdown ring from the wall clock (30 s codes). */
export function tickRowRings(root: ParentNode = document): void {
  const remaining = 30 - (Math.floor(Date.now() / 1000) % 30);
  for (const svg of root.querySelectorAll<SVGSVGElement>('.row svg.ring')) {
    rowRingSetters.get(svg)?.(remaining, 30);
  }
}

function actionButton(
  env: PopupEnv,
  entry: EntrySummary,
  field: 'username' | 'password' | 'totp',
  label: string,
  withRing: boolean,
): HTMLButtonElement {
  const button = el('button', 'row-action');
  button.type = 'button';
  button.tabIndex = -1;
  button.setAttribute('aria-label', label);
  button.title = label;
  if (withRing) {
    const ring = countdownRing(18);
    rowRingSetters.set(ring.svg, ring.set);
    button.append(ring.svg, icon('copy', 13));
    button.classList.add('row-totp');
  } else {
    // Username and password get their own pictures, so the two copy
    // buttons cannot be mistaken for each other.
    button.append(icon(field === 'username' ? 'user' : 'key', 15));
  }
  button.addEventListener('click', event => {
    event.stopPropagation();
    if (!event.isTrusted) return;
    void env.copyField(entry, field).catch(() => env.toast(env.t('copyError'), true));
  });
  return button;
}

export function rowElement(
  entry: EntrySummary,
  globalIndex: number,
  selected: boolean,
  env: PopupEnv,
  handlers: RowHandlers,
): HTMLElement {
  const domain = domainOf(entry.url);
  const caption = [entry.username, domain].filter(Boolean).join(' · ');
  const row = el('div', 'row');
  row.id = `popup-row-${globalIndex}`;
  row.dataset.uuid = entry.uuid;
  row.dataset.index = String(globalIndex);
  row.dataset.selected = String(selected);
  row.setAttribute('role', 'option');
  row.setAttribute('aria-selected', String(selected));
  const displayTitle = entry.title || entry.username;
  const ariaParts = [displayTitle, caption, ...(entry.expired ? [env.t('expired')] : [])].filter(Boolean);
  row.setAttribute('aria-label', ariaParts.join(', '));

  const title = el('span', 'row-title', displayTitle);
  const captionEl = el('span', `row-caption${entry.expired ? ' expired' : ''}`, caption);
  if (entry.expired) captionEl.title = env.t('expired');
  const text = el('div', 'row-text', title, captionEl);

  const actions = el(
    'div',
    'row-actions',
    actionButton(env, entry, 'username', env.t('copyUsername'), false),
    actionButton(env, entry, 'password', env.t('copyPassword'), false),
  );
  if (entry.hasTotp) {
    actions.append(actionButton(env, entry, 'totp', env.t('copyCode'), true));
  }
  // Fill: the row's main action, shown with the copy buttons on hover (Enter does the same).
  const fill = el('button', 'row-action row-fill', env.t('fillAction'));
  fill.type = 'button';
  fill.tabIndex = -1;
  fill.addEventListener('click', event => {
    event.stopPropagation();
    if (!event.isTrusted) return;
    void env.fillEntry(entry, 'login').catch(() => env.toast(env.t('fillError'), true));
  });
  actions.append(fill);

  row.append(tile(displayTitle), text, actions);
  row.addEventListener('click', () => {
    if (row.dataset.selected === 'true') handlers.onOpen(entry);
    else handlers.onSelect(globalIndex);
  });
  return row;
}

const scrollCleanups = new WeakMap<HTMLElement, () => void>();

export interface MountedRows {
  ensureVisible(globalIndex: number): void;
  setSelected(globalIndex: number): void;
  destroy(): void;
}

/**
 * Renders rows into container. At most VIRTUALIZE_AT rows render directly;
 * beyond that only the window around the scroll position is rendered between
 * two spacers whose heights keep positions true.
 */
export function mountRows(
  container: HTMLElement,
  scrollEl: HTMLElement,
  entries: readonly EntrySummary[],
  offset: number,
  selected: number,
  env: PopupEnv,
  handlers: RowHandlers,
): MountedRows {
  scrollCleanups.get(container)?.();
  scrollCleanups.delete(container);
  let active = selected;
  const makeRow = (entry: EntrySummary, localIndex: number) =>
    rowElement(entry, offset + localIndex, offset + localIndex === active, env, handlers);

  const setSelected = (nextSelected: number) => {
    const prev = active;
    active = nextSelected;
    if (prev === nextSelected) return;
    if (prev >= offset && prev < offset + entries.length) {
      const prevRow = container.querySelector<HTMLElement>(`#popup-row-${prev}`);
      if (prevRow) {
        prevRow.dataset.selected = 'false';
        prevRow.setAttribute('aria-selected', 'false');
      }
    }
    if (nextSelected >= offset && nextSelected < offset + entries.length) {
      const nextRow = container.querySelector<HTMLElement>(`#popup-row-${nextSelected}`);
      if (nextRow) {
        nextRow.dataset.selected = 'true';
        nextRow.setAttribute('aria-selected', 'true');
      }
    }
  };

  if (entries.length <= VIRTUALIZE_AT) {
    container.replaceChildren(...entries.map((entry, i) => makeRow(entry, i)));
    tickRowRings(container);
    return {
      ensureVisible(globalIndex: number) {
        const local = globalIndex - offset;
        if (local < 0 || local >= entries.length) return;
        const row = container.querySelector<HTMLElement>(`#popup-row-${globalIndex}`);
        if (!row) return;
        const rowRect = row.getBoundingClientRect();
        const scrollRect = scrollEl.getBoundingClientRect();
        const viewHeight = scrollEl.clientHeight || 400;
        const rowHeight = rowRect.height || ROW_HEIGHT;
        const hasGeometry = rowRect.height > 0 || rowRect.top !== 0 || scrollRect.top !== 0;
        const rowTop = hasGeometry
          ? rowRect.top - scrollRect.top + scrollEl.scrollTop
          : (row.offsetTop || local * ROW_HEIGHT);
        const viewTop = scrollEl.scrollTop;
        if (rowTop < viewTop) scrollEl.scrollTop = rowTop;
        else if (rowTop + rowHeight > viewTop + viewHeight) {
          scrollEl.scrollTop = rowTop + rowHeight - viewHeight;
        }
      },
      setSelected,
      destroy() {},
    };
  }

  let rafPending = false;
  let rafId = 0;
  const renderWindow = () => {
    const viewport = scrollEl.clientHeight || 400;
    const containerRect = container.getBoundingClientRect();
    const scrollRect = scrollEl.getBoundingClientRect();
    const relTop = Math.max(0, containerRect.top - scrollRect.top + scrollEl.scrollTop);
    const start = Math.max(0, Math.floor((scrollEl.scrollTop - relTop) / ROW_HEIGHT) - 4);
    const end = Math.min(entries.length, start + Math.ceil(viewport / ROW_HEIGHT) + 8);
    const topSpacer = el('div', 'v-spacer');
    topSpacer.style.height = `${start * ROW_HEIGHT}px`;
    const bottomSpacer = el('div', 'v-spacer');
    bottomSpacer.style.height = `${(entries.length - end) * ROW_HEIGHT}px`;
    container.replaceChildren(
      topSpacer,
      ...entries.slice(start, end).map((entry, i) => makeRow(entry, start + i)),
      bottomSpacer,
    );
    tickRowRings(container);
  };
  renderWindow();
  const onScroll = () => {
    if (rafPending) return;
    rafPending = true;
    const schedule = typeof requestAnimationFrame === 'function'
      ? requestAnimationFrame
      : (cb: FrameRequestCallback) => setTimeout(() => cb(0), 0) as unknown as number;
    rafId = schedule(() => {
      rafPending = false;
      renderWindow();
    });
  };
  scrollEl.addEventListener('scroll', onScroll, { passive: true });
  const cleanup = () => {
    scrollEl.removeEventListener('scroll', onScroll);
    if (rafPending && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(rafId);
    rafPending = false;
    scrollCleanups.delete(container);
  };
  scrollCleanups.set(container, cleanup);

  return {
    ensureVisible(globalIndex: number) {
      const local = globalIndex - offset;
      if (local < 0 || local >= entries.length) return;
      const containerRect = container.getBoundingClientRect();
      const scrollRect = scrollEl.getBoundingClientRect();
      const relTop = containerRect.top - scrollRect.top + scrollEl.scrollTop;
      const rowTop = relTop + local * ROW_HEIGHT;
      const viewTop = scrollEl.scrollTop;
      const viewBottom = viewTop + (scrollEl.clientHeight || 400);
      if (rowTop < viewTop) scrollEl.scrollTop = rowTop;
      else if (rowTop + ROW_HEIGHT > viewBottom) {
        scrollEl.scrollTop = rowTop + ROW_HEIGHT - (scrollEl.clientHeight || 400);
      }
      renderWindow();
    },
    setSelected,
    destroy: cleanup,
  };
}

/** The single whole-vault result list shown while typing a query. */
export function renderResults(
  container: HTMLElement,
  scrollEl: HTMLElement,
  entries: readonly EntrySummary[],
  selected: number,
  env: PopupEnv,
  handlers: RowHandlers,
): MountedRows {
  container.className = 'rows';
  container.setAttribute('role', 'listbox');
  container.setAttribute('aria-label', env.t('vault'));
  if (!entries.length) {
    container.replaceChildren(el('div', 'no-results', env.t('noResults')));
    return { ensureVisible() {}, setSelected() {}, destroy() {} };
  }
  return mountRows(container, scrollEl, entries, 0, selected, env, handlers);
}
