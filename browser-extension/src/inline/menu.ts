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

import { defaultGenerator, generatePassword } from '../shared/generator';
import { defaults, request } from '../shared/messages';
import type { MenuListing, ViewState } from '../shared/messages';
import { appearance, avatar, button, clipboardClearSeconds, copyText, icon, localizer, node, otpSeconds, passwordPreview } from '../shared/ui';

/**
 * Inline credential menu, rendered inside an extension-origin iframe so the
 * page cannot read or style it. Data arrives from the service worker via
 * chrome.runtime messages keyed by a per-open token that the content script
 * placed in this page's URL fragment. Clicks are relayed through the service
 * worker to the content script, which applies the visibility and delay
 * gates before filling anything.
 */

const entriesEl = document.querySelector<HTMLElement>('#entries')!;
const statusEl = document.querySelector<HTMLElement>('#status')!;
const token = new URLSearchParams(location.hash.replace(/^#/, '')).get('token') ?? '';

let view: ViewState | undefined;
let buttons: HTMLButtonElement[] = [];
let selected = -1;
let ticker: ReturnType<typeof setInterval> | undefined;
let generated = '';

function settings() {
  return view?.settings ?? defaults;
}

function t(key: Parameters<ReturnType<typeof localizer>>[0], values?: Record<string, string | number>) {
  return localizer(settings())(key, values);
}

if (token) void load();

async function load() {
  try {
    const listing = await request<MenuListing>({ type: 'menuRequest', token });
    view = listing.state;
    appearance(document.documentElement, view.settings);
    render(listing);
  } catch {
    entriesEl.replaceChildren(node('div', 'panel-body', node('p', '', t('error'))));
  }
}

function render(listing: MenuListing) {
  clearInterval(ticker);
  buttons = [];
  selected = -1;
  entriesEl.replaceChildren();
  statusEl.className = '';
  statusEl.textContent = '';
  const { kind, entries } = listing;
  const header = node('div', 'panel-header', icon('crest', 20),
    node('strong', kind === 'new-password' ? '' : 'tech', kind === 'new-password' ? t('strongPassword') : listing.host));
  const close = button(t('dismiss'), 'x', 'ghost icon-button', true);
  close.addEventListener('click', event => { if (event.isTrusted) dismiss(); });
  header.append(close);
  entriesEl.append(header);

  if (listing.confirmation) {
    // Cross-origin frame: confirm before any login is listed. Neither button
    // joins the keyboard list and Fill is never focused by default, so an
    // Enter keypress cannot fill from this screen.
    const fill = button(t('fill'), 'arrow', 'primary');
    const cancel = button(t('cancel'), undefined, 'ghost');
    fill.addEventListener('click', event => { if (event.isTrusted) void confirmFill(event.isTrusted); });
    cancel.addEventListener('click', event => { if (event.isTrusted) dismiss(); });
    entriesEl.append(node('div', 'panel-body',
      node('p', '', t('crossOriginConfirm', {
        frameOrigin: listing.confirmation.frameOrigin, topOrigin: listing.confirmation.topOrigin,
      })),
      node('div', 'actions', fill, cancel)));
  } else if (kind === 'new-password') {
    generated ||= generatePassword(defaultGenerator).password;
    const preview = node('div', 'preview', passwordPreview(generated));
    const fill = button(t('fill'), 'arrow', 'primary');
    const copy = button(t('copy'), 'copy');
    const refresh = button(t('regenerate'), 'refresh', 'ghost icon-button', true);
    fill.addEventListener('click', event => { if (event.isTrusted) selectGenerated(generated, event.isTrusted); });
    copy.addEventListener('click', event => { if (event.isTrusted) void copyGenerated(); });
    refresh.addEventListener('click', event => {
      if (!event.isTrusted) return;
      generated = generatePassword(defaultGenerator).password;
      preview.replaceChildren(passwordPreview(generated));
      statusEl.textContent = '';
    });
    buttons.push(fill, copy, refresh);
    entriesEl.append(node('div', 'panel-body', preview, node('div', 'actions', fill, copy, refresh)));
  } else if (view?.connection !== 'connected') {
    const status = view?.connection ?? 'disconnected';
    const hint = status === 'locked' ? 'lockedHint' : status === 'unpaired' ? 'unpairedHint' : 'disconnectedHint';
    const body = node('div', 'panel-body', node('strong', '', t(status)), node('p', '', t(hint)));
    if (status === 'locked') {
      const unlock = button(t('unlock'), 'unlock', 'primary');
      unlock.addEventListener('click', event => { if (event.isTrusted) unlockMenu(event.isTrusted); });
      buttons.push(unlock);
      body.append(unlock);
    }
    entriesEl.append(body);
  } else if (!entries.length) {
    entriesEl.append(node('div', 'panel-body', node('p', '', t('unavailable'))));
  } else {
    const otpNodes: HTMLElement[] = [];
    for (const entry of entries) {
      const row = button('', undefined, 'entry');
      row.setAttribute('role', 'option');
      row.setAttribute('aria-selected', 'false');
      row.append(avatar(entry.title), node('span', 'entry-info',
        node('strong', '', entry.title || entry.username), node('small', 'tech', entry.username)));
      if (entry.hasOtp && settings().otp) {
        const otp = node('span', 'otp tech');
        row.append(otp);
        otpNodes.push(otp);
      }
      row.addEventListener('click', event => { if (event.isTrusted) selectEntry(entry.uuid, event.isTrusted); });
      buttons.push(row);
      entriesEl.append(row);
    }
    if (otpNodes.length) {
      const tick = () => {
        const seconds = otpSeconds();
        for (const otp of otpNodes) {
          otp.textContent = '2FA · ' + seconds + 's';
          otp.title = t('otpCountdown', { seconds });
        }
      };
      tick();
      ticker = setInterval(tick, 1000);
    }
    statusEl.textContent = t('keyboard');
  }
}

async function copyGenerated() {
  try {
    await copyText(generated, settings());
    const seconds = clipboardClearSeconds(settings());
    statusEl.textContent = t('copied') + ' · ' + (seconds > 0 ? t('clipboardClear', { seconds }) : t('clipboardNever'));
  } catch {
    statusEl.textContent = t('error');
    statusEl.classList.add('error');
  }
}

async function confirmFill(isTrusted: boolean) {
  try {
    if (await request<boolean>({ type: 'menuConfirm', token, isTrusted }) !== true) throw new Error('Not confirmed');
    await load();
  } catch {
    statusEl.textContent = t('error');
    statusEl.classList.add('error');
  }
}

async function selectEntry(uuid: string, isTrusted: boolean) {
  try {
    const allowed = await request<boolean>({ type: 'menuSelect', token, uuid, isTrusted });
    if (!allowed) {
      statusEl.textContent = t('fillError');
      statusEl.classList.add('error');
    }
  } catch {
    statusEl.textContent = t('fillError');
    statusEl.classList.add('error');
  }
}

async function selectGenerated(password: string, isTrusted: boolean) {
  try {
    const allowed = await request<boolean>({ type: 'menuGenerated', token, password, isTrusted });
    if (!allowed) {
      statusEl.textContent = t('fillError');
      statusEl.classList.add('error');
    }
  } catch {
    statusEl.textContent = t('fillError');
    statusEl.classList.add('error');
  }
}

function dismiss() {
  void request({ type: 'menuDismiss', token }).catch(() => {});
}

function unlockMenu(isTrusted: boolean) {
  void request({ type: 'menuUnlock', token, isTrusted }).catch(() => {});
  void isTrusted;
}

document.addEventListener('keydown', event => {
  if (!event.isTrusted) return;
  if (event.key === 'Escape') {
    event.preventDefault();
    dismiss();
    return;
  }
  if (!buttons.length) return;
  if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
    selected = selected < 0 && event.key === 'ArrowUp' ? buttons.length - 1
      : (selected + (event.key === 'ArrowDown' ? 1 : -1) + buttons.length) % buttons.length;
    buttons.forEach((item, index) => {
      item.dataset.active = String(index === selected);
      item.setAttribute('aria-selected', String(index === selected));
    });
    buttons[selected].scrollIntoView({ block: 'nearest' });
    event.preventDefault();
  } else if (event.key === 'Enter' && selected >= 0) {
    buttons[selected].click();
    event.preventDefault();
  }
});
